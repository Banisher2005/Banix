(() => {
  'use strict';

  const canvas = document.getElementById('bg-shader-canvas');
  const REDUCED_MOTION =
    typeof window !== 'undefined' &&
    window.matchMedia &&
    window.matchMedia('(prefers-reduced-motion: reduce)').matches;

  // Shared real-time audio & interaction bus written by app.js and read by the WebGL shader
  window.BanixAudioBus = window.BanixAudioBus || {
    energy: 0.16,
    talking: 0.0,
    phaseOffsetNorm: 0.35,
    demoPlaying: false,
    scenario: 'outputs',
    boost: 0.0,
  };

  let resolveReady;
  let readyResolved = false;
  window.BanixBgReady = new Promise((resolve) => {
    resolveReady = resolve;
  });

  function markReady() {
    if (readyResolved) return;
    readyResolved = true;
    resolveReady();
  }

  // Safety timeout so preloader never stalls even on slow GPU init
  const readyFallbackTimer = setTimeout(markReady, 1000);

  if (!canvas) {
    clearTimeout(readyFallbackTimer);
    markReady();
    return;
  }

  const MAX_DPR = 1.75;
  let width = 1;
  let height = 1;
  let dpr = 1;
  let rafId = 0;
  let paused = false;
  let startTime = performance.now();

  // Smooth physical pointer, scroll inertia & audio followers
  const pointer = {
    tx: 0.5,
    ty: 0.42,
    x: 0.5,
    y: 0.42,
    activeTarget: 0.0,
    active: 0.0,
  };

  const scrollState = {
    y: window.scrollY || 0,
    smoothY: window.scrollY || 0,
    vel: 0.0,
  };

  let smoothEnergy = 0.16;
  let smoothTalk = 0.0;
  let smoothBoost = 0.0;
  let smoothDemo = 0.0;

  window.addEventListener(
    'pointermove',
    (ev) => {
      if (ev.pointerType === 'touch') return;
      pointer.tx = Math.max(0, Math.min(1, ev.clientX / Math.max(1, window.innerWidth)));
      pointer.ty = Math.max(0, Math.min(1, 1.0 - ev.clientY / Math.max(1, window.innerHeight)));
      pointer.activeTarget = 1.0;
    },
    { passive: true },
  );

  window.addEventListener(
    'pointerleave',
    () => {
      pointer.activeTarget = 0.0;
    },
    { passive: true },
  );

  window.addEventListener(
    'scroll',
    () => {
      scrollState.y = window.scrollY || 0;
    },
    { passive: true },
  );

  function stepSignals() {
    const bus = window.BanixAudioBus || {};
    const targetEnergy = typeof bus.energy === 'number' ? bus.energy : 0.16;
    const targetTalk = typeof bus.talking === 'number' ? bus.talking : 0.0;
    const targetDemo = bus.demoPlaying ? 1.0 : 0.0;

    // Decay transient fader/toggle interaction boost smoothly
    if (typeof bus.boost === 'number' && bus.boost > 0.001) {
      bus.boost *= 0.91;
    } else if (typeof bus.boost === 'number') {
      bus.boost = 0;
    }
    const targetBoost = typeof bus.boost === 'number' ? bus.boost : 0.0;

    // Silky damped pointer lerp (0.06)
    pointer.x += (pointer.tx - pointer.x) * 0.06;
    pointer.y += (pointer.ty - pointer.y) * 0.06;
    pointer.active += (pointer.activeTarget - pointer.active) * 0.05;

    // Scroll inertia
    const prevSmoothY = scrollState.smoothY;
    scrollState.smoothY += (scrollState.y - scrollState.smoothY) * 0.07;
    const instantVel = (scrollState.smoothY - prevSmoothY) / Math.max(1, height);
    scrollState.vel += (instantVel * 18.0 - scrollState.vel) * 0.12;

    // Audio & interaction bloom
    smoothEnergy += (targetEnergy - smoothEnergy) * 0.09;
    smoothTalk += (targetTalk - smoothTalk) * 0.11;
    smoothBoost += (targetBoost - smoothBoost) * 0.16;
    smoothDemo += (targetDemo - smoothDemo) * 0.08;
  }

  // =========================================================================
  // WEBGL1 FRAGMENT SHADER - LINEAR / RAYCAST x 21ST.DEV ACOUSTIC AURORA
  // =========================================================================
  const VERT_SRC = `
    attribute vec2 a_pos;
    void main() {
      gl_Position = vec4(a_pos, 0.0, 1.0);
    }
  `;

  const FRAG_SRC = `
    precision highp float;

    uniform vec2 u_res;
    uniform float u_time;
    uniform vec2 u_mouse;
    uniform float u_mouseActive;
    uniform float u_scroll;
    uniform float u_scrollVel;
    uniform float u_energy;
    uniform float u_talk;
    uniform float u_boost;
    uniform float u_demo;

    // Fast hash + value noise for silky GPU fBm
    float hash21(vec2 p) {
      p = fract(p * vec2(123.34, 456.21));
      p += dot(p, p + 45.32);
      return fract(p.x * p.y);
    }

    float noise(vec2 p) {
      vec2 i = floor(p);
      vec2 f = fract(p);
      vec2 u = f * f * (3.0 - 2.0 * f);
      float a = hash21(i);
      float b = hash21(i + vec2(1.0, 0.0));
      float c = hash21(i + vec2(0.0, 1.0));
      float d = hash21(i + vec2(1.0, 1.0));
      return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
    }

    mat2 rot2(float a) {
      float c = cos(a);
      float s = sin(a);
      return mat2(c, -s, s, c);
    }

    float fbm(vec2 p) {
      float v = 0.0;
      float amp = 0.52;
      mat2 m = mat2(0.80, -0.60, 0.60, 0.80);
      for (int i = 0; i < 4; i++) {
        v += amp * noise(p);
        p = m * p * 2.04 + vec2(1.7, 9.2);
        amp *= 0.49;
      }
      return v;
    }

    // ACES Filmic Tone Mapping for ultra-expensive highlight rolloff
    vec3 acesFilm(vec3 x) {
      return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
    }

    void main() {
      vec2 uv = gl_FragCoord.xy / u_res.xy;
      float aspect = u_res.x / max(1.0, u_res.y);

      // Aspect-corrected space centered slightly above viewport midpoint
      vec2 p = (uv - vec2(0.5, 0.54)) * vec2(aspect, 1.0);
      vec2 mPos = (u_mouse - vec2(0.5, 0.54)) * vec2(aspect, 1.0);

      // Scroll depth parallax, gentle inertia warp & harmonic ribbon phase
      float scrollClamped = clamp(u_scroll, 0.0, 1.0);
      float scrollVelClamped = clamp(u_scrollVel, -0.4, 0.4);
      float scrollShift = scrollClamped * 0.34;
      p.y -= scrollShift;
      p.x += sin(scrollClamped * 3.14159) * 0.06;
      p.y += scrollVelClamped * 0.14;

      // Damped cursor gravitational lens warp
      vec2 toMouse = p - mPos;
      float mDist = length(toMouse);
      float mPull = exp(-mDist * mDist * 2.4) * u_mouseActive;
      p -= toMouse * (mPull * 0.085);

      float t = u_time * 0.13;
      float scrollPhase = scrollClamped * 2.15 + scrollVelClamped * 0.55;
      float reactive = clamp(u_energy * 0.85 + u_talk * 0.65 + u_boost * 0.7 + u_demo * 0.32, 0.0, 1.6);

      // Two-stage domain-warped fBm acoustic aurora curtains with multi-depth scroll parallax
      vec2 pFar = p + vec2(0.0, scrollClamped * 0.14);
      vec2 q = vec2(
        fbm(pFar * 1.45 + vec2(t * 0.85, -t * 0.45)),
        fbm(pFar * 1.45 + vec2(-t * 0.55 + 3.1, t * 0.65 + 1.4))
      );

      vec2 pNear = p - vec2(0.0, scrollClamped * 0.18);
      vec2 r = vec2(
        fbm(pNear * 2.15 + q * 1.75 + vec2(t * 0.5 + scrollClamped * 0.25, 2.3)),
        fbm(pNear * 2.15 + q * 1.65 + vec2(-t * 0.42, -1.9 - scrollClamped * 0.22))
      );

      float f = fbm(p * 1.7 + r * 1.45);

      // Unified 232deg indigo-obsidian base (#05060b -> #0b0d1a)
      vec3 obsidianDeep = vec3(0.0196, 0.0235, 0.0431);
      vec3 obsidianMid  = vec3(0.0431, 0.0510, 0.1020);
      vec3 col = mix(obsidianDeep, obsidianMid, smoothstep(0.0, 1.0, uv.y * 0.82 + f * 0.24 - scrollClamped * 0.08));

      // Banix custom squircle palette: Linear Indigo, Electric Cyan, Studio Emerald
      vec3 cIndigo  = vec3(0.388, 0.400, 0.945); // #6366f1
      vec3 cLinear  = vec3(0.369, 0.416, 0.824); // #5e6ad2
      vec3 cCyan    = vec3(0.220, 0.741, 0.973); // #38bdf8
      vec3 cEmerald = vec3(0.063, 0.725, 0.506); // #10b981

      // Hero crown aurora curtain (soft volumetric glow anchored behind hero & console top)
      vec2 crownP = (uv - vec2(0.5, 0.78 - scrollClamped * 0.16)) * vec2(aspect * 0.65, 1.25);
      float crownMask = exp(-dot(crownP, crownP) * 1.55);

      // Flowing harmonic curtains
      float curtainA = smoothstep(0.36, 0.86, f + q.x * 0.25) * (0.55 + crownMask * 0.95);
      float curtainB = smoothstep(0.42, 0.90, r.x * 0.7 + r.y * 0.45) * (0.42 + crownMask * 0.8);

      // Sweeping diagonal acoustic light beams (scroll-phased harmonic standing wave ribbons)
      vec2 bp = rot2(-0.34 + scrollClamped * 0.14) * (p + vec2(0.0, 0.15));
      float wave1 = sin(bp.x * 3.1 + t * 2.1 + scrollPhase * 0.9 + q.x * 2.4) * 0.16;
      float beam1 = exp(-pow(abs(bp.y - wave1 - 0.12) * 5.8, 1.6));

      float wave2 = cos(bp.x * 2.3 - t * 1.6 - scrollPhase * 0.7 + r.y * 2.6) * 0.21;
      float beam2 = exp(-pow(abs(bp.y - wave2 + 0.14) * 6.4, 1.65));

      float wave3 = sin(bp.x * 4.4 + t * 2.9 + scrollPhase * 1.15 - q.y * 2.1) * 0.11;
      float beam3 = exp(-pow(abs(bp.y - wave3 + 0.02) * 9.5, 1.5));

      // Audio-reactive harmonic energy multiplier + gentle scroll-velocity phosphor lift
      float velEnergy = abs(scrollVelClamped);
      float audioLift = 1.0 + reactive * 0.62 + velEnergy * 0.24;

      // Compose curtains with Banix Indigo -> Cyan -> Emerald spectrum across screen X
      vec3 spectrumMain = mix(cIndigo, cCyan, smoothstep(0.18, 0.68, uv.x + (q.x - 0.5) * 0.22));
      spectrumMain = mix(spectrumMain, cEmerald, smoothstep(0.55, 0.96, uv.x + (r.y - 0.5) * 0.25) * (0.58 + u_talk * 0.42));

      vec3 aurora = vec3(0.0);
      aurora += mix(cLinear, cIndigo, r.x) * curtainA * 0.145 * audioLift;
      aurora += spectrumMain * curtainB * 0.12 * audioLift;

      // Sweeping luminous harmonic beams
      aurora += mix(cIndigo, cCyan, 0.45) * beam1 * (0.082 + reactive * 0.068) * (0.45 + 0.55 * crownMask);
      aurora += mix(cCyan, cEmerald, 0.65) * beam2 * (0.064 + (u_energy + u_talk) * 0.08) * (0.38 + 0.62 * smoothstep(0.1, 0.9, uv.x));
      aurora += mix(cCyan, vec3(0.82, 0.93, 1.0), 0.3) * beam3 * (0.032 + (u_boost + u_demo * 0.5 + velEnergy * 0.35) * 0.05);

      // Subtle retro analog phosphor bloom & micro scanline resonance modulated by scroll travel
      float phosphorBand = exp(-pow(abs(uv.y - (0.76 - scrollClamped * 0.48)) * 3.8, 1.8));
      float scanWave = 0.985 + 0.015 * sin(gl_FragCoord.y * 1.5708);
      vec3 phosphorTint = mix(cIndigo, cCyan, smoothstep(0.15, 0.85, scrollClamped));
      aurora += phosphorTint * phosphorBand * (0.022 + velEnergy * 0.048) * scanWave;

      // Subtle voice-active emerald bloom when user clicks Simulate Talking
      float voiceHalo = exp(-dot(p * vec2(0.85, 1.35), p * vec2(0.85, 1.35)) * 1.9);
      aurora += cEmerald * voiceHalo * u_talk * 0.115;

      // Damped cursor-reactive volumetric spotlight
      float spot = exp(-mDist * mDist * 4.2) * u_mouseActive;
      vec3 spotColor = mix(cIndigo, cCyan, smoothstep(0.2, 0.85, u_mouse.x));
      spotColor = mix(spotColor, cEmerald, smoothstep(0.65, 1.0, u_mouse.x) * 0.55);
      aurora += spotColor * spot * (0.105 + reactive * 0.04);

      // Keep the hero typography corridor deep and calm so copy & glass buttons pop cleanly
      float heroCradle = mix(0.58, 1.0, smoothstep(0.10, 0.72, length((uv - vec2(0.5, 0.64)) * vec2(1.15, 1.55))));
      col += aurora * heroCradle;

      // Soft atmospheric edge vignette so obsidian depth stays rich
      float vignette = 1.0 - smoothstep(0.42, 1.38, length((uv - 0.5) * vec2(1.18, 1.05)));
      col *= mix(0.62, 1.0, vignette);

      // ACES Filmic Tone Mapping
      col = acesFilm(col * 1.02);

      // Micro film-grain dithering (~1.5/255) to eliminate 8-bit dark-gradient banding
      float grain = (hash21(gl_FragCoord.xy + fract(u_time) * 197.3) - 0.5) * (1.8 / 255.0);
      col = clamp(col + grain, 0.0, 1.0);

      gl_FragColor = vec4(col, 1.0);
    }
  `;

  function compileShader(gl, type, source) {
    const sh = gl.createShader(type);
    if (!sh) return null;
    gl.shaderSource(sh, source);
    gl.compileShader(sh);
    if (!gl.getShaderParameter(sh, gl.COMPILE_STATUS)) {
      gl.deleteShader(sh);
      return null;
    }
    return sh;
  }

  function initWebGL() {
    const gl =
      canvas.getContext('webgl', {
        alpha: false,
        antialias: false,
        depth: false,
        stencil: false,
        powerPreference: 'high-performance',
        preserveDrawingBuffer: false,
      }) || canvas.getContext('experimental-webgl');

    if (!gl) return null;

    const vs = compileShader(gl, gl.VERTEX_SHADER, VERT_SRC);
    const fs = compileShader(gl, gl.FRAGMENT_SHADER, FRAG_SRC);
    if (!vs || !fs) return null;

    const prog = gl.createProgram();
    gl.attachShader(prog, vs);
    gl.attachShader(prog, fs);
    gl.linkProgram(prog);

    if (!gl.getProgramParameter(prog, gl.LINK_STATUS)) {
      gl.deleteProgram(prog);
      return null;
    }

    const buf = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, buf);
    gl.bufferData(
      gl.ARRAY_BUFFER,
      new Float32Array([-1, -1, 1, -1, -1, 1, -1, 1, 1, -1, 1, 1]),
      gl.STATIC_DRAW,
    );

    const posLoc = gl.getAttribLocation(prog, 'a_pos');
    gl.useProgram(prog);
    gl.enableVertexAttribArray(posLoc);
    gl.vertexAttribPointer(posLoc, 2, gl.FLOAT, false, 0, 0);

    const uniforms = {
      res: gl.getUniformLocation(prog, 'u_res'),
      time: gl.getUniformLocation(prog, 'u_time'),
      mouse: gl.getUniformLocation(prog, 'u_mouse'),
      mouseActive: gl.getUniformLocation(prog, 'u_mouseActive'),
      scroll: gl.getUniformLocation(prog, 'u_scroll'),
      scrollVel: gl.getUniformLocation(prog, 'u_scrollVel'),
      energy: gl.getUniformLocation(prog, 'u_energy'),
      talk: gl.getUniformLocation(prog, 'u_talk'),
      boost: gl.getUniformLocation(prog, 'u_boost'),
      demo: gl.getUniformLocation(prog, 'u_demo'),
    };

    function resizeGL() {
      dpr = Math.min(window.devicePixelRatio || 1, MAX_DPR);
      width = Math.max(1, window.innerWidth);
      height = Math.max(1, window.innerHeight);
      canvas.width = Math.max(1, Math.floor(width * dpr));
      canvas.height = Math.max(1, Math.floor(height * dpr));
      canvas.style.width = `${width}px`;
      canvas.style.height = `${height}px`;
      gl.viewport(0, 0, canvas.width, canvas.height);
    }

    function renderGL(now) {
      stepSignals();
      const t = REDUCED_MOTION ? 4.2 : (now - startTime) * 0.001;
      const docScrollRange = Math.max(1, document.documentElement.scrollHeight - height);
      const scrollNorm = Math.max(0, Math.min(1, scrollState.smoothY / docScrollRange));

      gl.useProgram(prog);
      gl.uniform2f(uniforms.res, canvas.width, canvas.height);
      gl.uniform1f(uniforms.time, t);
      gl.uniform2f(uniforms.mouse, pointer.x, pointer.y);
      gl.uniform1f(uniforms.mouseActive, pointer.active);
      gl.uniform1f(uniforms.scroll, scrollNorm);
      gl.uniform1f(uniforms.scrollVel, scrollState.vel);
      gl.uniform1f(uniforms.energy, smoothEnergy);
      gl.uniform1f(uniforms.talk, smoothTalk);
      gl.uniform1f(uniforms.boost, smoothBoost);
      gl.uniform1f(uniforms.demo, smoothDemo);

      gl.drawArrays(gl.TRIANGLES, 0, 6);

      clearTimeout(readyFallbackTimer);
      markReady();

      if (!REDUCED_MOTION && !paused) {
        rafId = requestAnimationFrame(renderGL);
      }
    }

    canvas.addEventListener('webglcontextlost', (ev) => {
      ev.preventDefault();
      paused = true;
      cancelAnimationFrame(rafId);
    });

    canvas.addEventListener('webglcontextrestored', () => {
      paused = document.hidden;
      if (!paused && !REDUCED_MOTION) {
        rafId = requestAnimationFrame(renderGL);
      }
    });

    resizeGL();
    renderGL(performance.now());

    return {
      resize: resizeGL,
      renderOnce: () => renderGL(performance.now()),
      resume: () => {
        cancelAnimationFrame(rafId);
        rafId = requestAnimationFrame(renderGL);
      },
    };
  }

  // =========================================================================
  // CANVAS 2D AURORA FALLBACK (When WebGL1 is unavailable)
  // =========================================================================
  function initCanvas2DFallback() {
    const ctx = canvas.getContext('2d', { alpha: false });
    if (!ctx) {
      clearTimeout(readyFallbackTimer);
      markReady();
      return null;
    }

    function resize2D() {
      dpr = Math.min(window.devicePixelRatio || 1, MAX_DPR);
      width = Math.max(1, window.innerWidth);
      height = Math.max(1, window.innerHeight);
      canvas.width = Math.max(1, Math.floor(width * dpr));
      canvas.height = Math.max(1, Math.floor(height * dpr));
      canvas.style.width = `${width}px`;
      canvas.style.height = `${height}px`;
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    }

    function drawAuroraOrb(cx, cy, radius, r, g, b, alpha) {
      const grad = ctx.createRadialGradient(cx, cy, 0, cx, cy, radius);
      grad.addColorStop(0, `rgba(${r}, ${g}, ${b}, ${alpha.toFixed(3)})`);
      grad.addColorStop(0.5, `rgba(${r}, ${g}, ${b}, ${(alpha * 0.35).toFixed(3)})`);
      grad.addColorStop(1, 'rgba(5, 6, 11, 0)');
      ctx.fillStyle = grad;
      ctx.fillRect(0, 0, width, height);
    }

    function render2D(now) {
      stepSignals();
      const t = REDUCED_MOTION ? 0 : (now - startTime) * 0.0005;
      const docRange = Math.max(1, document.documentElement.scrollHeight - height);
      const scrollNorm = Math.max(0, Math.min(1, scrollState.smoothY / docRange));
      const boost = 1 + smoothEnergy * 0.45 + smoothTalk * 0.55 + smoothBoost * 0.4;

      const bg = ctx.createLinearGradient(0, 0, 0, height);
      bg.addColorStop(0, '#090b16');
      bg.addColorStop(0.55, '#05060b');
      bg.addColorStop(1, '#040509');
      ctx.fillStyle = bg;
      ctx.fillRect(0, 0, width, height);

      ctx.globalCompositeOperation = 'screen';
      const maxDim = Math.max(width, height);

      drawAuroraOrb(
        width * (0.28 + Math.sin(t + scrollNorm * 1.4) * 0.08),
        height * (0.2 + scrollNorm * 0.14 + Math.cos(t * 0.8) * 0.05),
        maxDim * 0.56,
        99,
        102,
        241,
        Math.min(0.32, 0.17 * boost),
      );

      drawAuroraOrb(
        width * (0.56 + Math.cos(t * 0.7) * 0.09),
        height * (0.24 + Math.sin(t * 0.9) * 0.06),
        maxDim * 0.48,
        56,
        189,
        248,
        Math.min(0.26, 0.13 * boost),
      );

      drawAuroraOrb(
        width * (0.78 + Math.sin(t * 0.6) * 0.06),
        height * (0.32 + Math.cos(t * 0.65) * 0.05),
        maxDim * 0.44,
        16,
        185,
        129,
        Math.min(0.24, (0.09 + smoothTalk * 0.1) * boost),
      );

      if (pointer.active > 0.02) {
        drawAuroraOrb(
          pointer.x * width,
          (1 - pointer.y) * height,
          maxDim * 0.34,
          99,
          102,
          241,
          0.11 * pointer.active,
        );
      }

      ctx.globalCompositeOperation = 'source-over';

      clearTimeout(readyFallbackTimer);
      markReady();

      if (!REDUCED_MOTION && !paused) {
        rafId = requestAnimationFrame(render2D);
      }
    }

    resize2D();
    render2D(performance.now());

    return {
      resize: resize2D,
      renderOnce: () => render2D(performance.now()),
      resume: () => {
        cancelAnimationFrame(rafId);
        rafId = requestAnimationFrame(render2D);
      },
    };
  }

  const renderer = initWebGL() || initCanvas2DFallback();
  if (!renderer) return;

  let resizeTimer = null;
  window.addEventListener('resize', () => {
    if (resizeTimer) clearTimeout(resizeTimer);
    resizeTimer = setTimeout(() => {
      renderer.resize();
      if (REDUCED_MOTION) renderer.renderOnce();
    }, 90);
  });

  document.addEventListener('visibilitychange', () => {
    paused = document.hidden;
    if (!paused && !REDUCED_MOTION) {
      renderer.resume();
    } else if (paused) {
      cancelAnimationFrame(rafId);
    }
  });
})();
