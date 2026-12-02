<script lang="ts">
  import { onDestroy, onMount } from 'svelte';
  import topoFallbackPng from '../assets/topo-bg.png';

  export let micLevel = 0;
  export let muted = false;

  let canvas: HTMLCanvasElement | null = null;
  let webglFailed = false;
  let rafId = 0;
  let cleanupFns: Array<() => void> = [];

  const VERT = `
    attribute vec2 position;
    varying vec2 vUv;
    void main() {
      vUv = position * 0.5 + 0.5;
      gl_Position = vec4(position, 0.0, 1.0);
    }
  `;

  const FRAG = `
    #ifdef GL_OES_standard_derivatives
    #extension GL_OES_standard_derivatives : enable
    #endif
    precision highp float;

    varying vec2 vUv;
    uniform float uTime;
    uniform vec2 uRes;
    uniform vec2 uMouse;
    uniform float uMouseActive;
    uniform vec2 uRipplePos;
    uniform float uRippleAge;
    uniform float uVoice;

    float hash(vec2 p) {
      return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453123);
    }

    float noise(vec2 p) {
      vec2 i = floor(p);
      vec2 f = fract(p);
      vec2 u = f * f * (3.0 - 2.0 * f);
      float a = hash(i);
      float b = hash(i + vec2(1.0, 0.0));
      float c = hash(i + vec2(0.0, 1.0));
      float d = hash(i + vec2(1.0, 1.0));
      return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
    }

    float fbm(vec2 p) {
      float v = 0.0;
      float amp = 0.52;
      mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
      for (int i = 0; i < 4; i++) {
        v += amp * noise(p);
        p = rot * p * 2.02 + vec2(1.7, 9.2);
        amp *= 0.5;
      }
      return v;
    }

    void main() {
      float shortSide = max(1.0, min(uRes.x, uRes.y));
      vec2 aspectUv = (vUv - 0.5) * (uRes / shortSide);
      vec2 mouseAspect = (uMouse - 0.5) * (uRes / shortSide);
      vec2 rippleAspect = (uRipplePos - 0.5) * (uRes / shortSide);

      vec2 drift = vec2(uTime * 0.018, -uTime * 0.012);
      float h = fbm(aspectUv * 2.35 + drift);

      // Cursor Gaussian bump (~18% of short side)
      float dMouse = length(aspectUv - mouseAspect);
      float bump = exp(-(dMouse * dMouse) / (2.0 * 0.18 * 0.18));
      h += bump * (0.13 + min(0.06, uVoice * 0.06)) * uMouseActive;

      // Expanding click ripple
      if (uRippleAge >= 0.0 && uRippleAge < 1.6) {
        float dRip = length(aspectUv - rippleAspect);
        float radius = uRippleAge * 0.55;
        float ring = exp(-pow((dRip - radius) / 0.045, 2.0));
        float fade = 1.0 - (uRippleAge / 1.6);
        h += ring * 0.075 * fade;
      }

      float levels = 20.0;
      float scaled = h * levels;
      float f = fract(scaled);
      float dist = min(f, 1.0 - f);

      #ifdef GL_OES_standard_derivatives
        float fw = max(fwidth(scaled), 0.004);
      #else
        float fw = 0.035;
      #endif

      float idx = floor(scaled + 0.5);
      float isFifth = step(mod(abs(idx), 5.0), 0.5);

      float lineHalf = mix(0.035, 0.068, isFifth);
      float lineMask = 1.0 - smoothstep(lineHalf - fw * 0.75, lineHalf + fw * 0.75, dist);

      float voiceBoost = 1.0 + min(0.25, uVoice * 0.25) * isFifth;
      float baseAlpha = mix(0.11, 0.36, isFifth) * voiceBoost;
      baseAlpha = clamp(baseAlpha, 0.0, 0.55);

      vec3 bg = vec3(0.028, 0.033, 0.046);
      vec3 lineCol = mix(vec3(0.56, 0.62, 0.72), vec3(0.84, 0.90, 0.96), isFifth);
      vec3 col = mix(bg, lineCol, lineMask * baseAlpha);

      // Soft vignette
      float r = length(vUv - 0.5);
      float vig = smoothstep(0.85, 0.22, r);
      col *= mix(0.48, 1.0, vig);

      gl_FragColor = vec4(col, 1.0);
    }
  `;

  onMount(async () => {
    if (!canvas || typeof window === 'undefined') {
      webglFailed = true;
      return;
    }

    let smoothVoice = 0;
    let targetMouse = [0.5, 0.5];
    let curMouse = [0.5, 0.5];
    let mouseActive = 0;
    let ripplePos = [0.5, 0.5];
    let rippleAge = 99;
    let simTime = 0;
    let lastDrawMs = 0;
    let paused = false;

    const reducedMotion = window.matchMedia?.('(prefers-reduced-motion: reduce)').matches ?? false;

    try {
      const { Renderer, Program, Mesh, Triangle } = await import('ogl');
      const dpr = Math.min(window.devicePixelRatio || 1, 1.5);
      const renderer = new Renderer({
        canvas,
        dpr,
        alpha: false,
        antialias: false,
        depth: false,
        powerPreference: 'low-power',
      });
      const gl = renderer.gl;
      if (!gl) throw new Error('no webgl');
      gl.getExtension('OES_standard_derivatives');

      const geometry = new Triangle(gl);
      const program = new Program(gl, {
        vertex: VERT,
        fragment: FRAG,
        uniforms: {
          uTime: { value: 0 },
          uRes: { value: [window.innerWidth * dpr, window.innerHeight * dpr] },
          uMouse: { value: [0.5, 0.5] },
          uMouseActive: { value: 0 },
          uRipplePos: { value: [0.5, 0.5] },
          uRippleAge: { value: 99 },
          uVoice: { value: 0 },
        },
      });
      const mesh = new Mesh(gl, { geometry, program });

      const resize = () => {
        const w = Math.max(1, window.innerWidth);
        const h = Math.max(1, window.innerHeight);
        renderer.setSize(w, h);
        program.uniforms.uRes.value = [gl.drawingBufferWidth, gl.drawingBufferHeight];
      };
      resize();

      const onMove = (e: PointerEvent) => {
        targetMouse = [
          Math.max(0, Math.min(1, e.clientX / Math.max(1, window.innerWidth))),
          1 - Math.max(0, Math.min(1, e.clientY / Math.max(1, window.innerHeight))),
        ];
        mouseActive = 1;
      };
      const onDown = (e: PointerEvent) => {
        ripplePos = [
          Math.max(0, Math.min(1, e.clientX / Math.max(1, window.innerWidth))),
          1 - Math.max(0, Math.min(1, e.clientY / Math.max(1, window.innerHeight))),
        ];
        rippleAge = 0;
      };
      const onVis = () => {
        paused = document.hidden;
      };
      const onBlur = () => {
        paused = true;
      };
      const onFocus = () => {
        paused = document.hidden;
      };

      window.addEventListener('resize', resize);
      window.addEventListener('pointermove', onMove, { passive: true });
      window.addEventListener('pointerdown', onDown, { passive: true });
      document.addEventListener('visibilitychange', onVis);
      window.addEventListener('blur', onBlur);
      window.addEventListener('focus', onFocus);

      cleanupFns.push(() => {
        window.removeEventListener('resize', resize);
        window.removeEventListener('pointermove', onMove);
        window.removeEventListener('pointerdown', onDown);
        document.removeEventListener('visibilitychange', onVis);
        window.removeEventListener('blur', onBlur);
        window.removeEventListener('focus', onFocus);
      });

      const renderFrame = (now: number) => {
        if (reducedMotion) {
          renderer.render({ scene: mesh });
          return;
        }
        rafId = requestAnimationFrame(renderFrame);
        if (paused) {
          lastDrawMs = now;
          return;
        }
        // Cap strictly at 30 fps (>= 33.3 ms) for < 3% idle CPU
        if (lastDrawMs > 0 && now - lastDrawMs < 33) {
          return;
        }
        const dt = lastDrawMs > 0 ? Math.min(0.1, (now - lastDrawMs) / 1000) : 0.033;
        lastDrawMs = now;

        const targetVoice = muted ? 0 : Math.max(0, Math.min(1, micLevel * 2.2));
        smoothVoice += (targetVoice - smoothVoice) * Math.min(1, dt * 10);
        simTime += dt * (1 + smoothVoice * 1.4);

        // Smooth spring easing toward pointer
        curMouse[0] += (targetMouse[0] - curMouse[0]) * Math.min(1, dt * 8);
        curMouse[1] += (targetMouse[1] - curMouse[1]) * Math.min(1, dt * 8);
        if (rippleAge < 2.0) rippleAge += dt;

        program.uniforms.uTime.value = simTime;
        program.uniforms.uMouse.value = [curMouse[0], curMouse[1]];
        program.uniforms.uMouseActive.value = mouseActive;
        program.uniforms.uRipplePos.value = [ripplePos[0], ripplePos[1]];
        program.uniforms.uRippleAge.value = rippleAge;
        program.uniforms.uVoice.value = smoothVoice;

        renderer.render({ scene: mesh });
      };

      rafId = requestAnimationFrame(renderFrame);
    } catch {
      webglFailed = true;
    }
  });

  onDestroy(() => {
    if (rafId) cancelAnimationFrame(rafId);
    for (const fn of cleanupFns) fn();
  });
</script>

<div
  class="topo-layer"
  aria-hidden="true"
  style={webglFailed ? `background-image: url(${topoFallbackPng}); background-size: cover;` : ''}
>
  {#if !webglFailed}
    <canvas bind:this={canvas} class="topo-canvas"></canvas>
  {/if}
</div>

<style>
  .topo-layer {
    position: fixed;
    inset: 0;
    z-index: 0;
    pointer-events: none;
    background-color: #07080c;
  }
  .topo-canvas {
    width: 100%;
    height: 100%;
    display: block;
  }
  :global(:root[data-theme='light']) .topo-layer {
    opacity: 0.14;
  }
</style>
