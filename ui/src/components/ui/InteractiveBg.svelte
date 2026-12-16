<script lang="ts">
  import { onDestroy, onMount } from 'svelte';

  export let theme: 'dark' | 'light' = 'dark';
  export let audioEnergy = 0;

  let canvasEl: HTMLCanvasElement | null = null;
  let targetTheme = theme === 'light' ? 1 : 0;
  let targetEnergy = 0;

  $: targetTheme = theme === 'light' ? 1 : 0;
  $: targetEnergy = Number.isFinite(audioEnergy) ? Math.max(0, Math.min(1, audioEnergy)) : 0;

  const VERT_SRC = `
    attribute vec2 aPos;
    varying vec2 vUv;
    void main() {
      vUv = aPos * 0.5 + 0.5;
      gl_Position = vec4(aPos, 0.0, 1.0);
    }
  `;

  const FRAG_SRC = `
    precision mediump float;

    varying vec2 vUv;
    uniform vec2 uResolution;
    uniform float uTime;
    uniform vec2 uMouse;
    uniform float uScroll;
    uniform float uEnergy;
    uniform float uTheme;

    float hash12(vec2 p) {
      vec3 p3 = fract(vec3(p.xyx) * 0.1031);
      p3 += dot(p3, p3.yzx + 33.33);
      return fract((p3.x + p3.y) * p3.z);
    }

    float noise(vec2 p) {
      vec2 i = floor(p);
      vec2 f = fract(p);
      vec2 u = f * f * (3.0 - 2.0 * f);
      float a = hash12(i);
      float b = hash12(i + vec2(1.0, 0.0));
      float c = hash12(i + vec2(0.0, 1.0));
      float d = hash12(i + vec2(1.0, 1.0));
      return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
    }

    float fbm(vec2 p) {
      float v = 0.0;
      float amp = 0.5;
      mat2 rot = mat2(0.8, 0.6, -0.6, 0.8);
      for (int i = 0; i < 3; i++) {
        v += amp * noise(p);
        p = rot * p * 2.02 + vec2(1.7, 9.2);
        amp *= 0.5;
      }
      return v;
    }

    vec3 aces(vec3 x) {
      const float a = 2.51;
      const float b = 0.03;
      const float c = 2.43;
      const float d = 0.59;
      const float e = 0.14;
      return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
    }

    void main() {
      vec2 uv = vUv;
      float aspect = uResolution.x / max(1.0, uResolution.y);
      vec2 p = (uv - 0.5) * vec2(aspect, 1.0);
      vec2 m = (uMouse - 0.5) * vec2(aspect, 1.0);

      // Subtle vertical scroll parallax for workspace scroll containers
      float scrollShift = uScroll * 0.18;
      p.y -= scrollShift;

      float t = uTime * 0.22;
      float breath = 1.0 + uEnergy * 0.42;

      // Subtle architectural perspective beams originating from upper studio horizon
      vec2 beamOrigin = vec2(m.x * 0.18, 0.62 - scrollShift * 0.35);
      vec2 rel = p - beamOrigin;
      float angle = atan(rel.x, -rel.y + 0.001);
      float beamWave = sin(angle * 7.5 + t * 0.85) * 0.5 + 0.5;
      float beamWave2 = cos(angle * 4.2 - t * 0.55 + m.x * 1.1) * 0.5 + 0.5;
      float beams = pow(beamWave * 0.6 + beamWave2 * 0.4, 2.4) * exp(-length(rel) * 1.35);

      // Flowing acoustic aurora ribbons
      vec2 warpUv = p * 1.15 + vec2(t * 0.35, -t * 0.18 - scrollShift * 0.45);
      float n1 = fbm(warpUv + m * 0.25);
      float n2 = fbm(warpUv * 1.45 - vec2(n1 * 0.7, t * 0.24));

      float ribbonA = exp(-pow((p.y - 0.14 + (n1 - 0.5) * 0.46) * 3.1, 2.0));
      float ribbonB = exp(-pow((p.y + 0.22 + (n2 - 0.5) * 0.52) * 2.8, 2.0));

      // Cursor-reactive volumetric halo
      float mouseDist = length((uv - 0.5) * vec2(aspect, 1.0) - m);
      float cursorGlow = exp(-mouseDist * 2.1) * (0.58 + uEnergy * 0.28);

      // Corner ambient studio orbs
      float topLeftOrb = exp(-length(p - vec2(-0.55 * aspect, 0.36)) * 1.5);
      float bottomRightOrb = exp(-length(p - vec2(0.54 * aspect, -0.34)) * 1.6);

      // Banix palette: Linear Electric Indigo, Sky Cyan, Luminous Emerald
      vec3 cIndigo = vec3(0.388, 0.400, 0.945);
      vec3 cCyan = vec3(0.220, 0.741, 0.973);
      vec3 cEmerald = vec3(0.063, 0.725, 0.506);

      // Dark Studio Hue-Locked 232deg Obsidian Composition (hsl(232, 34%, 3%))
      vec3 darkBase = vec3(0.020, 0.023, 0.041);
      vec3 darkGlow = vec3(0.0);
      darkGlow += cIndigo * (topLeftOrb * 0.28 + ribbonA * 0.20 + beams * 0.14 + cursorGlow * 0.26);
      darkGlow += cCyan * (cursorGlow * 0.56 + ribbonA * n2 * 0.18 + beams * 0.11);
      darkGlow += cEmerald * (bottomRightOrb * 0.19 + ribbonB * 0.16);
      darkGlow *= breath;

      // Soft radial vignette to keep cards grounded and readable
      float vig = 1.0 - smoothstep(0.48, 1.5, length((uv - 0.5) * vec2(aspect, 1.0)));
      vec3 darkCol = aces(darkBase + darkGlow * 0.68 * (0.68 + 0.32 * vig));

      // Light Studio Hue-Locked 232deg Alabaster Atmospheric Mesh
      vec3 lightBase = vec3(0.959, 0.963, 0.981);
      vec3 lightTint = vec3(0.0);
      lightTint += (vec3(0.88, 0.90, 1.0) - lightBase) * (topLeftOrb * 0.85 + ribbonA * 0.55 + cursorGlow * 0.35);
      lightTint += (vec3(0.86, 0.96, 1.0) - lightBase) * (cursorGlow * 1.05 + beams * 0.42);
      lightTint += (vec3(0.88, 0.98, 0.95) - lightBase) * (bottomRightOrb * 0.72 + ribbonB * 0.45);
      vec3 lightCol = clamp(lightBase + lightTint * breath, 0.0, 1.0);

      vec3 col = mix(darkCol, lightCol, uTheme);

      // Anti-banding micro film grain
      float grain = (hash12(gl_FragCoord.xy + fract(uTime * 17.3) * 100.0) - 0.5) * 0.008;
      col = clamp(col + grain, 0.0, 1.0);

      gl_FragColor = vec4(col, 1.0);
    }
  `;

  let rafId: number | null = null;
  let gl: WebGLRenderingContext | null = null;
  let ctx2d: CanvasRenderingContext2D | null = null;
  let program: WebGLProgram | null = null;
  let vertexBuffer: WebGLBuffer | null = null;
  let destroyed = false;

  let uResolution: WebGLUniformLocation | null = null;
  let uTime: WebGLUniformLocation | null = null;
  let uMouse: WebGLUniformLocation | null = null;
  let uScroll: WebGLUniformLocation | null = null;
  let uEnergy: WebGLUniformLocation | null = null;
  let uTheme: WebGLUniformLocation | null = null;

  const DPR_CAP = 1.5;
  const FRAME_INTERVAL_MS = 1000 / 60;

  let curMouseX = 0.5;
  let curMouseY = 0.5;
  let tgtMouseX = 0.5;
  let tgtMouseY = 0.5;
  let curScroll = 0;
  let tgtScroll = 0;
  let curEnergy = 0;
  let curTheme = targetTheme;
  let reducedMotion = false;
  let pageHidden = false;
  let lastFrameAt = 0;
  let startAt = 0;

  function compileShader(
    context: WebGLRenderingContext,
    type: number,
    source: string,
  ): WebGLShader | null {
    const shader = context.createShader(type);
    if (!shader) return null;
    context.shaderSource(shader, source);
    context.compileShader(shader);
    if (!context.getShaderParameter(shader, context.COMPILE_STATUS)) {
      context.deleteShader(shader);
      return null;
    }
    return shader;
  }

  function initWebGL(canvas: HTMLCanvasElement): boolean {
    try {
      const context = (canvas.getContext('webgl', {
        alpha: false,
        antialias: false,
        depth: false,
        stencil: false,
        preserveDrawingBuffer: false,
        powerPreference: 'low-power',
      }) ||
        canvas.getContext('experimental-webgl')) as WebGLRenderingContext | null;
      if (!context) return false;

      const vert = compileShader(context, context.VERTEX_SHADER, VERT_SRC);
      const frag = compileShader(context, context.FRAGMENT_SHADER, FRAG_SRC);
      if (!vert || !frag) {
        if (vert) context.deleteShader(vert);
        if (frag) context.deleteShader(frag);
        return false;
      }

      const prog = context.createProgram();
      if (!prog) {
        context.deleteShader(vert);
        context.deleteShader(frag);
        return false;
      }

      context.attachShader(prog, vert);
      context.attachShader(prog, frag);
      context.linkProgram(prog);
      context.deleteShader(vert);
      context.deleteShader(frag);

      if (!context.getProgramParameter(prog, context.LINK_STATUS)) {
        context.deleteProgram(prog);
        return false;
      }

      const buffer = context.createBuffer();
      if (!buffer) {
        context.deleteProgram(prog);
        return false;
      }

      context.bindBuffer(context.ARRAY_BUFFER, buffer);
      context.bufferData(
        context.ARRAY_BUFFER,
        new Float32Array([-1, -1, 1, -1, -1, 1, -1, 1, 1, -1, 1, 1]),
        context.STATIC_DRAW,
      );

      const posLoc = context.getAttribLocation(prog, 'aPos');
      context.useProgram(prog);
      context.enableVertexAttribArray(posLoc);
      context.vertexAttribPointer(posLoc, 2, context.FLOAT, false, 0, 0);

      gl = context;
      program = prog;
      vertexBuffer = buffer;
      uResolution = context.getUniformLocation(prog, 'uResolution');
      uTime = context.getUniformLocation(prog, 'uTime');
      uMouse = context.getUniformLocation(prog, 'uMouse');
      uScroll = context.getUniformLocation(prog, 'uScroll');
      uEnergy = context.getUniformLocation(prog, 'uEnergy');
      uTheme = context.getUniformLocation(prog, 'uTheme');
      return true;
    } catch {
      return false;
    }
  }

  function initCanvas2D(canvas: HTMLCanvasElement): boolean {
    try {
      const ctx = canvas.getContext('2d');
      if (!ctx) return false;
      ctx2d = ctx;
      return true;
    } catch {
      return false;
    }
  }

  function resizeCanvas() {
    if (!canvasEl || typeof window === 'undefined') return;
    const dpr = Math.min(window.devicePixelRatio || 1, DPR_CAP);
    const width = Math.max(1, Math.floor(window.innerWidth * dpr));
    const height = Math.max(1, Math.floor(window.innerHeight * dpr));
    if (canvasEl.width !== width || canvasEl.height !== height) {
      canvasEl.width = width;
      canvasEl.height = height;
    }
    if (gl) {
      gl.viewport(0, 0, width, height);
    }
  }

  function renderFrame(elapsedSec: number) {
    if (!canvasEl) return;

    // Smooth damped mouse & scroll lerp (0.08 fluid studio response)
    curMouseX += (tgtMouseX - curMouseX) * 0.08;
    curMouseY += (tgtMouseY - curMouseY) * 0.08;
    curScroll += (tgtScroll - curScroll) * 0.07;
    curEnergy += (targetEnergy - curEnergy) * 0.1;
    curTheme += (targetTheme - curTheme) * 0.1;

    if (gl && program) {
      gl.useProgram(program);
      if (uResolution) gl.uniform2f(uResolution, canvasEl.width, canvasEl.height);
      if (uTime) gl.uniform1f(uTime, elapsedSec);
      if (uMouse) gl.uniform2f(uMouse, curMouseX, 1.0 - curMouseY);
      if (uScroll) gl.uniform1f(uScroll, curScroll);
      if (uEnergy) gl.uniform1f(uEnergy, curEnergy);
      if (uTheme) gl.uniform1f(uTheme, curTheme);
      gl.drawArrays(gl.TRIANGLES, 0, 6);
      return;
    }

    if (ctx2d) {
      const w = canvasEl.width;
      const h = canvasEl.height;
      const isLight = curTheme > 0.5;
      ctx2d.fillStyle = isLight ? '#f4f6fa' : '#05060a';
      ctx2d.fillRect(0, 0, w, h);

      const mx = curMouseX * w;
      const my = curMouseY * h;
      const scrollPx = curScroll * h * 0.14;
      const boost = 1 + curEnergy * 0.35;

      const drawOrb = (x: number, y: number, r: number, color: string) => {
        if (!ctx2d) return;
        const grad = ctx2d.createRadialGradient(x, y, 0, x, y, r);
        grad.addColorStop(0, color);
        grad.addColorStop(1, 'rgba(0,0,0,0)');
        ctx2d.fillStyle = grad;
        ctx2d.fillRect(0, 0, w, h);
      };

      const maxDim = Math.max(w, h);
      if (isLight) {
        drawOrb(w * 0.18, h * 0.16 - scrollPx, maxDim * 0.55, `rgba(99, 102, 241, ${(0.11 * boost).toFixed(3)})`);
        drawOrb(mx, my, maxDim * 0.46, `rgba(56, 189, 248, ${(0.12 * boost).toFixed(3)})`);
        drawOrb(w * 0.84, h * 0.84 - scrollPx * 0.7, maxDim * 0.5, `rgba(16, 185, 129, ${(0.09 * boost).toFixed(3)})`);
      } else {
        drawOrb(w * 0.16, h * 0.18 - scrollPx, maxDim * 0.58, `rgba(99, 102, 241, ${(0.24 * boost).toFixed(3)})`);
        drawOrb(mx, my, maxDim * 0.46, `rgba(56, 189, 248, ${(0.22 * boost).toFixed(3)})`);
        drawOrb(mx, my, maxDim * 0.34, `rgba(99, 102, 241, ${(0.14 * boost).toFixed(3)})`);
        drawOrb(w * 0.85, h * 0.82 - scrollPx * 0.7, maxDim * 0.5, `rgba(16, 185, 129, ${(0.16 * boost).toFixed(3)})`);
      }
    }
  }

  function scheduleLoop() {
    if (destroyed || reducedMotion || pageHidden || rafId !== null) return;
    if (typeof requestAnimationFrame === 'undefined') return;
    rafId = requestAnimationFrame(tickLoop);
  }

  function stopLoop() {
    if (rafId !== null && typeof cancelAnimationFrame !== 'undefined') {
      cancelAnimationFrame(rafId);
      rafId = null;
    }
  }

  function tickLoop(now: number) {
    rafId = null;
    if (destroyed || reducedMotion || pageHidden) return;
    if (!startAt) startAt = now;

    if (now - lastFrameAt >= FRAME_INTERVAL_MS) {
      lastFrameAt = now;
      renderFrame((now - startAt) * 0.001);
    }

    scheduleLoop();
  }

  // Re-render a single static frame when theme changes under reduced motion
  $: if (reducedMotion && (gl || ctx2d) && !destroyed) {
    curTheme = targetTheme;
    renderFrame(0);
  }

  onMount(() => {
    if (!canvasEl || typeof window === 'undefined') return;
    // Skip canvas context acquisition in jsdom test environments (no GPU/canvas implementation)
    if (typeof navigator !== 'undefined' && /jsdom/i.test(navigator.userAgent)) {
      return;
    }

    let motionQuery: MediaQueryList | null = null;
    try {
      if (typeof window.matchMedia === 'function') {
        motionQuery = window.matchMedia('(prefers-reduced-motion: reduce)');
        reducedMotion = motionQuery.matches;
      }
    } catch {
      reducedMotion = false;
    }

    pageHidden = typeof document !== 'undefined' ? Boolean(document.hidden) : false;

    const ok = initWebGL(canvasEl) || initCanvas2D(canvasEl);
    if (!ok) return;

    resizeCanvas();
    renderFrame(0);

    const onPointerMove = (e: PointerEvent) => {
      const w = Math.max(1, window.innerWidth);
      const h = Math.max(1, window.innerHeight);
      tgtMouseX = Math.max(0, Math.min(1, e.clientX / w));
      tgtMouseY = Math.max(0, Math.min(1, e.clientY / h));
    };

    const onScroll = (e: Event) => {
      const target = e.target;
      if (
        target instanceof HTMLElement &&
        (target.classList.contains('console-body') ||
          target.classList.contains('workspace-scroll'))
      ) {
        const vh = Math.max(1, window.innerHeight);
        tgtScroll = Math.max(0, Math.min(2.2, target.scrollTop / vh));
      } else if (target === document || target === window) {
        const vh = Math.max(1, window.innerHeight);
        tgtScroll = Math.max(0, Math.min(2.2, (window.scrollY || 0) / vh));
      }
    };

    const onResize = () => {
      resizeCanvas();
      if (reducedMotion) renderFrame(0);
    };

    const onVisibility = () => {
      pageHidden = typeof document !== 'undefined' ? Boolean(document.hidden) : false;
      if (pageHidden) {
        stopLoop();
      } else if (!reducedMotion) {
        lastFrameAt = 0;
        scheduleLoop();
      }
    };

    const onMotionChange = (e: MediaQueryListEvent) => {
      reducedMotion = e.matches;
      if (reducedMotion) {
        stopLoop();
        renderFrame(0);
      } else if (!pageHidden) {
        scheduleLoop();
      }
    };

    window.addEventListener('pointermove', onPointerMove, { passive: true });
    window.addEventListener('resize', onResize, { passive: true });
    if (typeof document !== 'undefined') {
      document.addEventListener('scroll', onScroll, { passive: true, capture: true });
      document.addEventListener('visibilitychange', onVisibility);
    }
    if (motionQuery && typeof motionQuery.addEventListener === 'function') {
      motionQuery.addEventListener('change', onMotionChange);
    }

    if (!reducedMotion && !pageHidden) {
      scheduleLoop();
    }

    return () => {
      window.removeEventListener('pointermove', onPointerMove);
      window.removeEventListener('resize', onResize);
      if (typeof document !== 'undefined') {
        document.removeEventListener('scroll', onScroll, true);
        document.removeEventListener('visibilitychange', onVisibility);
      }
      if (motionQuery && typeof motionQuery.removeEventListener === 'function') {
        motionQuery.removeEventListener('change', onMotionChange);
      }
    };
  });

  onDestroy(() => {
    destroyed = true;
    stopLoop();
    if (gl) {
      try {
        if (vertexBuffer) gl.deleteBuffer(vertexBuffer);
        if (program) gl.deleteProgram(program);
      } catch {
        // Ignore teardown errors
      }
    }
    gl = null;
    ctx2d = null;
    program = null;
    vertexBuffer = null;
  });
</script>

<div
  class="interactive-bg"
  class:light={theme === 'light'}
  class:paused={pageHidden || reducedMotion}
  aria-hidden="true"
>
  <canvas bind:this={canvasEl} class="bg-canvas"></canvas>

  <!-- Lightweight Sweeping Acoustic Signal Beams -->
  <svg
    class="bg-beams"
    viewBox="0 0 1440 900"
    fill="none"
    preserveAspectRatio="xMidYMid slice"
    aria-hidden="true"
  >
    <defs>
      <linearGradient id="banix-beam-indigo" x1="0%" y1="0%" x2="100%" y2="0%">
        <stop offset="0%" stop-color="#6366f1" stop-opacity="0" />
        <stop offset="35%" stop-color="#6366f1" stop-opacity="0.85" />
        <stop offset="70%" stop-color="#38bdf8" stop-opacity="0.95" />
        <stop offset="100%" stop-color="#38bdf8" stop-opacity="0" />
      </linearGradient>
      <linearGradient id="banix-beam-cyan" x1="0%" y1="0%" x2="100%" y2="0%">
        <stop offset="0%" stop-color="#38bdf8" stop-opacity="0" />
        <stop offset="45%" stop-color="#38bdf8" stop-opacity="0.9" />
        <stop offset="80%" stop-color="#10b981" stop-opacity="0.8" />
        <stop offset="100%" stop-color="#10b981" stop-opacity="0" />
      </linearGradient>
      <linearGradient id="banix-beam-emerald" x1="100%" y1="0%" x2="0%" y2="100%">
        <stop offset="0%" stop-color="#10b981" stop-opacity="0" />
        <stop offset="45%" stop-color="#10b981" stop-opacity="0.82" />
        <stop offset="78%" stop-color="#6366f1" stop-opacity="0.72" />
        <stop offset="100%" stop-color="#6366f1" stop-opacity="0" />
      </linearGradient>
    </defs>

    <!-- Faint static acoustic guide rails -->
    <path
      class="beam-track"
      d="M-120 220 C 260 110, 560 410, 960 250 C 1180 162, 1340 240, 1560 175"
      pathLength="1000"
    />
    <path
      class="beam-track"
      d="M-140 560 C 220 430, 580 680, 980 480 C 1220 360, 1360 440, 1580 390"
      pathLength="1000"
    />
    <path
      class="beam-track"
      d="M-80 790 C 310 640, 680 820, 1080 645 C 1270 562, 1410 610, 1560 555"
      pathLength="1000"
    />

    <!-- Gliding luminous signal pulses -->
    <path
      class="beam-pulse beam-pulse-1"
      d="M-120 220 C 260 110, 560 410, 960 250 C 1180 162, 1340 240, 1560 175"
      stroke="url(#banix-beam-indigo)"
      pathLength="1000"
    />
    <path
      class="beam-pulse beam-pulse-2"
      d="M-140 560 C 220 430, 580 680, 980 480 C 1220 360, 1360 440, 1580 390"
      stroke="url(#banix-beam-cyan)"
      pathLength="1000"
    />
    <path
      class="beam-pulse beam-pulse-3"
      d="M-80 790 C 310 640, 680 820, 1080 645 C 1270 562, 1410 610, 1560 555"
      stroke="url(#banix-beam-emerald)"
      pathLength="1000"
    />
  </svg>

  <div class="bg-grid-overlay"></div>
</div>

<style>
  .interactive-bg {
    position: fixed;
    inset: 0;
    width: 100vw;
    height: 100vh;
    height: 100svh;
    z-index: 0;
    pointer-events: none;
    overflow: hidden;
    background: var(--bg-canvas);
  }

  .bg-canvas {
    display: block;
    width: 100%;
    height: 100%;
  }

  /* Translucent sweeping acoustic signal beams */
  .bg-beams {
    position: absolute;
    inset: 0;
    width: 100%;
    height: 100%;
    pointer-events: none;
    opacity: 0.42;
    transition: opacity 320ms ease;
  }

  .interactive-bg.light .bg-beams {
    opacity: 0.18;
  }

  .beam-track {
    stroke: rgba(148, 163, 255, 0.12);
    stroke-width: 1;
  }

  .interactive-bg.light .beam-track {
    stroke: rgba(79, 70, 229, 0.16);
  }

  .beam-pulse {
    stroke-width: 1.75;
    stroke-linecap: round;
    stroke-dasharray: 210 1000;
    stroke-dashoffset: 1000;
    will-change: stroke-dashoffset;
    animation: banix-beam-glide 13s linear infinite;
  }

  .beam-pulse-1 {
    animation-duration: 12.5s;
    animation-delay: -2s;
  }

  .beam-pulse-2 {
    stroke-dasharray: 250 1000;
    animation-duration: 16s;
    animation-delay: -7.5s;
  }

  .beam-pulse-3 {
    stroke-dasharray: 185 1000;
    animation-duration: 19s;
    animation-delay: -11s;
  }

  .interactive-bg.paused .beam-pulse {
    animation-play-state: paused;
  }

  @keyframes banix-beam-glide {
    0% {
      stroke-dashoffset: 1000;
    }
    100% {
      stroke-dashoffset: -260;
    }
  }

  @media (prefers-reduced-motion: reduce) {
    .beam-pulse {
      animation: none;
      stroke-dasharray: none;
      stroke-dashoffset: 0;
      opacity: 0.25;
    }
  }

  /* Subtle Raycast/Linear architectural micro-dot grid (Hue-Locked 232deg) */
  .bg-grid-overlay {
    position: absolute;
    inset: 0;
    background-image: radial-gradient(hsla(232, 45%, 94%, 0.055) 1px, transparent 1px);
    background-size: 28px 28px;
    mask-image: radial-gradient(ellipse 80% 70% at 50% 25%, #000 15%, transparent 85%);
    -webkit-mask-image: radial-gradient(ellipse 80% 70% at 50% 25%, #000 15%, transparent 85%);
    opacity: 0.65;
  }

  .interactive-bg.light .bg-grid-overlay {
    background-image: radial-gradient(hsla(232, 32%, 14%, 0.065) 1px, transparent 1px);
    opacity: 0.55;
  }
</style>
