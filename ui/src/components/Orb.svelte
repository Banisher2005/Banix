<script lang="ts">
  import { onDestroy, onMount } from 'svelte';

  export let level = 0;
  export let hue = 0;
  export let micError = false;
  export let muted = false;

  let canvas: HTMLCanvasElement | null = null;
  let fallback2d = false;
  let rafId = 0;

  const VERT = `
    attribute vec2 position;
    varying vec2 vUv;
    void main() {
      vUv = position * 0.5 + 0.5;
      gl_Position = vec4(position, 0.0, 1.0);
    }
  `;

  // Voice-powered orb shader: palette #9c43fe, #4cc2e9, #101399 driven strictly by `uLevel`.
  const FRAG = `
    precision highp float;
    varying vec2 vUv;
    uniform float uTime;
    uniform float uLevel;
    uniform float uHue;
    uniform float uError;
    uniform float uMuted;

    vec3 rgb2yiq(vec3 c) {
      return vec3(
        dot(c, vec3(0.299, 0.587, 0.114)),
        dot(c, vec3(0.596, -0.274, -0.322)),
        dot(c, vec3(0.211, -0.523, 0.312))
      );
    }
    vec3 yiq2rgb(vec3 c) {
      return vec3(
        c.x + 0.956 * c.y + 0.621 * c.z,
        c.x - 0.272 * c.y - 0.647 * c.z,
        c.x - 1.106 * c.y + 1.703 * c.z
      );
    }
    vec3 adjustHue(vec3 col, float deg) {
      float rad = deg * 3.14159265 / 180.0;
      vec3 yiq = rgb2yiq(col);
      float c = cos(rad), s = sin(rad);
      return clamp(yiq2rgb(vec3(yiq.x, yiq.y * c - yiq.z * s, yiq.y * s + yiq.z * c)), 0.0, 1.0);
    }

    float hash(vec2 p) { return fract(sin(dot(p, vec2(41.1, 289.7))) * 43758.5453); }
    float vnoise(vec2 p) {
      vec2 i = floor(p), f = fract(p);
      vec2 u = f * f * (3.0 - 2.0 * f);
      return mix(mix(hash(i), hash(i + vec2(1, 0)), u.x),
                 mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), u.x), u.y);
    }

    void main() {
      vec2 uv = (vUv - 0.5) * 2.0;
      float len = length(uv);
      float ang = atan(uv.y, uv.x);

      vec3 cViolet = adjustHue(vec3(0.612, 0.263, 0.996), uHue); // #9c43fe
      vec3 cCyan   = adjustHue(vec3(0.298, 0.761, 0.914), uHue); // #4cc2e9
      vec3 cDeep   = adjustHue(vec3(0.063, 0.075, 0.600), uHue); // #101399

      // Strict truthfulness: when uLevel == 0, wave modulation vanishes into a calm static ring
      float n = vnoise(vec2(cos(ang), sin(ang)) * 2.2 + vec2(uTime * 0.6, -uTime * 0.4));
      float distort = (n - 0.5) * 0.22 * uLevel;
      float targetR = 0.54 + uLevel * 0.14 + distort;

      float ringDist = abs(len - targetR);
      float ringGlow = exp(-ringDist * mix(16.0, 7.5, uLevel));
      float innerFill = smoothstep(targetR + 0.04, 0.0, len) * (0.14 + uLevel * 0.46);

      vec3 col = mix(cDeep, cViolet, 0.5 + 0.5 * sin(ang + uTime * 0.5));
      col = mix(col, cCyan, 0.35 + 0.45 * cos(ang * 2.0 - uTime * 0.35) * (0.25 + uLevel));

      float alpha = clamp(ringGlow * mix(0.28, 0.95, uLevel) + innerFill, 0.0, 1.0);
      if (uError > 0.5) {
        col = vec3(0.45, 0.48, 0.54);
        alpha = clamp(exp(-abs(len - 0.54) * 14.0) * 0.42, 0.0, 0.6);
      } else if (uMuted > 0.5) {
        col = mix(col, vec3(0.48, 0.52, 0.58), 0.65);
        alpha *= 0.62;
      }

      gl_FragColor = vec4(col * alpha, alpha);
    }
  `;

  onMount(async () => {
    if (!canvas || typeof window === 'undefined') {
      fallback2d = true;
      return;
    }
    const reducedMotion = window.matchMedia?.('(prefers-reduced-motion: reduce)').matches ?? false;
    let phaseTime = 0;
    let lastTs = 0;

    try {
      const { Renderer, Program, Mesh, Triangle } = await import('ogl');
      const dpr = Math.min(window.devicePixelRatio || 1, 1.5);
      const renderer = new Renderer({
        canvas,
        dpr,
        alpha: true,
        premultipliedAlpha: true,
        antialias: true,
        depth: false,
      });
      const gl = renderer.gl;
      if (!gl) throw new Error('no webgl');
      renderer.setSize(160, 160);

      const geometry = new Triangle(gl);
      const program = new Program(gl, {
        vertex: VERT,
        fragment: FRAG,
        uniforms: {
          uTime: { value: 0 },
          uLevel: { value: 0 },
          uHue: { value: hue },
          uError: { value: micError ? 1 : 0 },
          uMuted: { value: muted ? 1 : 0 },
        },
      });
      const mesh = new Mesh(gl, { geometry, program });

      let lastStateKey = '';
      const tick = (now: number) => {
        if (reducedMotion) {
          program.uniforms.uLevel.value = micError ? 0 : Math.min(1, level);
          program.uniforms.uError.value = micError ? 1 : 0;
          program.uniforms.uMuted.value = muted ? 1 : 0;
          renderer.render({ scene: mesh });
          return;
        }
        rafId = requestAnimationFrame(tick);
        if (lastTs > 0 && now - lastTs < 40) return;
        const dt = lastTs > 0 ? Math.min(0.1, (now - lastTs) / 1000) : 0.04;
        lastTs = now;
        const clamped = micError ? 0 : Math.max(0, Math.min(1, level * 1.9));
        const errVal = micError ? 1 : 0;
        const muteVal = muted ? 1 : 0;
        const stateKey = clamped < 0.002 ? `idle:${errVal}:${muteVal}:${hue}` : 'active';
        if (stateKey === lastStateKey && stateKey.startsWith('idle:')) {
          return;
        }
        lastStateKey = stateKey;
        // Only rotate fluid when live sound is present
        phaseTime += dt * (clamped > 0.01 ? 0.5 + clamped * 2.2 : 0);

        program.uniforms.uTime.value = phaseTime;
        program.uniforms.uLevel.value = clamped;
        program.uniforms.uHue.value = hue;
        program.uniforms.uError.value = errVal;
        program.uniforms.uMuted.value = muteVal;
        renderer.render({ scene: mesh });
      };
      rafId = requestAnimationFrame(tick);
    } catch {
      fallback2d = true;
      const draw2d = () => {
        rafId = requestAnimationFrame(draw2d);
        if (!canvas) return;
        const ctx = canvas.getContext('2d');
        if (!ctx) return;
        const w = canvas.width, h = canvas.height;
        ctx.clearRect(0, 0, w, h);
        const amp = micError ? 0 : Math.min(1, level * 1.9);
        const r = 42 + amp * 16;
        ctx.strokeStyle = micError ? 'rgba(130,138,154,0.4)' : `rgba(76,194,233,${0.32 + amp * 0.65})`;
        ctx.lineWidth = 3;
        ctx.beginPath();
        ctx.arc(w / 2, h / 2, r, 0, Math.PI * 2);
        ctx.stroke();
      };
      rafId = requestAnimationFrame(draw2d);
    }
  });

  onDestroy(() => {
    if (rafId) cancelAnimationFrame(rafId);
  });
</script>

<canvas bind:this={canvas} width="160" height="160" class="orb-canvas" class:fallback={fallback2d} aria-hidden="true"></canvas>

<style>
  .orb-canvas {
    width: 152px;
    height: 152px;
    display: block;
    margin: 0 auto;
  }
</style>
