/*!
 * Banix — WebGL1 Animated Shader Background & Acoustic Harmonic Field
 * Zero-dependency browser script for <canvas id="bg-shader-canvas">.
 * Exposes window.BanixBgReady (Promise resolved after first rendered frame).
 */
(function () {
  'use strict';

  var CANVAS_ID = 'bg-shader-canvas';
  var MAX_DPR = 1.75;
  var READY_TIMEOUT_MS = 1200;
  var STATIC_FRAME_TIME = 14.5;

  // Expose window.BanixBgReady immediately so preloader.js can await it regardless of load order.
  var resolveBgReady;
  var bgReadySettled = false;
  window.BanixBgReady = new Promise(function (resolve) {
    resolveBgReady = resolve;
  });

  function signalBgReady(mode) {
    if (bgReadySettled) return;
    bgReadySettled = true;
    resolveBgReady({ ready: true, mode: mode || 'unknown' });
  }

  // Safety timeout fallback so consumers never hang indefinitely.
  var readySafetyTimer = window.setTimeout(function () {
    signalBgReady('timeout');
  }, READY_TIMEOUT_MS);

  function markFirstFrameRendered(mode) {
    if (readySafetyTimer) {
      window.clearTimeout(readySafetyTimer);
      readySafetyTimer = null;
    }
    signalBgReady(mode);
  }

  var VERTEX_SHADER_SRC = [
    'attribute vec2 aPosition;',
    'void main() {',
    '  gl_Position = vec4(aPosition, 0.0, 1.0);',
    '}'
  ].join('\n');

  var FRAGMENT_SHADER_SRC = [
    '#ifdef GL_FRAGMENT_PRECISION_HIGH',
    'precision highp float;',
    '#else',
    'precision mediump float;',
    '#endif',
    '',
    'uniform vec2 uResolution;',
    'uniform float uTime;',
    'uniform vec2 uMouse;',
    'uniform float uMouseActive;',
    '',
    '// Banix studio palette',
    'const vec3 COL_OBSIDIAN = vec3(0.0235, 0.0235, 0.0392); // #06060a',
    'const vec3 COL_INDIGO   = vec3(0.3882, 0.4000, 0.9451); // #6366f1',
    'const vec3 COL_CYAN     = vec3(0.2196, 0.7412, 0.9725); // #38bdf8',
    'const vec3 COL_EMERALD  = vec3(0.0627, 0.7255, 0.5059); // #10b981',
    '',
    'const mat2 ROT_MAT = mat2(0.80, -0.60, 0.60, 0.80);',
    '',
    'float hash21(vec2 p) {',
    '  p = fract(p * vec2(123.34, 456.21));',
    '  p += dot(p, p + 45.32);',
    '  return fract(p.x * p.y);',
    '}',
    '',
    'float valueNoise(vec2 p) {',
    '  vec2 i = floor(p);',
    '  vec2 f = fract(p);',
    '  vec2 u = f * f * (3.0 - 2.0 * f);',
    '',
    '  float a = hash21(i);',
    '  float b = hash21(i + vec2(1.0, 0.0));',
    '  float c = hash21(i + vec2(0.0, 1.0));',
    '  float d = hash21(i + vec2(1.0, 1.0));',
    '',
    '  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);',
    '}',
    '',
    'float fbm(vec2 p) {',
    '  float v = 0.0;',
    '  float amp = 0.5;',
    '  for (int i = 0; i < 4; i++) {',
    '    v += amp * valueNoise(p);',
    '    p = ROT_MAT * p * 2.02 + vec2(17.1, 31.7);',
    '    amp *= 0.5;',
    '  }',
    '  return v;',
    '}',
    '',
    '// Interleaved gradient noise for banding-free dark dithering',
    'float ign(vec2 fragCoord) {',
    '  vec3 magic = vec3(0.06711056, 0.00583715, 52.9829189);',
    '  return fract(magic.z * fract(dot(fragCoord, magic.xy)));',
    '}',
    '',
    'void main() {',
    '  vec2 uv = gl_FragCoord.xy / max(uResolution, vec2(1.0));',
    '  float scale = max(uResolution.y, uResolution.x * 0.56);',
    '  vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / max(scale, 1.0);',
    '',
    '  // Spring-damped cursor coordinates in aspect-corrected space',
    '  vec2 mouseP = (uMouse * uResolution - 0.5 * uResolution) / max(scale, 1.0);',
    '  vec2 parallax = (uMouse - 0.5) * mix(0.25, 1.0, uMouseActive);',
    '  float mouseDist = length(p - mouseP);',
    '  float mouseField = exp(-mouseDist * mouseDist * 3.8) * mix(0.32, 1.0, uMouseActive);',
    '',
    '  float t = uTime * 0.42;',
    '',
    '  // 1. Domain-warped flowing fBm aurora bed',
    '  vec2 flowP = p * vec2(1.05, 1.25) - parallax * vec2(0.18, 0.14);',
    '  vec2 q = vec2(',
    '    fbm(flowP * 1.15 + vec2(t * 0.22, -t * 0.11)),',
    '    fbm(flowP * 1.15 + vec2(5.2, 1.3) + vec2(-t * 0.16, t * 0.14))',
    '  );',
    '  vec2 r = vec2(',
    '    fbm(flowP * 1.45 + 1.75 * q + vec2(1.7, 9.2) + vec2(t * 0.18, t * 0.07)),',
    '    fbm(flowP * 1.45 + 1.75 * q + vec2(8.3, 2.8) + vec2(-t * 0.15, -t * 0.09))',
    '  );',
    '  float f = fbm(flowP * 1.25 + 1.55 * r);',
    '',
    '  // Soft vertical studio envelope so upper/mid canvas breathes while text stays crisp',
    '  float auroraEnv = smoothstep(-0.68, 0.42, p.y + 0.16 * sin(p.x * 1.6 + t * 0.4));',
    '  float nebulaMask = smoothstep(0.24, 0.88, f) * (0.34 + 0.66 * auroraEnv);',
    '',
    '  vec3 auroraCol = mix(COL_INDIGO, COL_CYAN, smoothstep(0.22, 0.78, q.x));',
    '  auroraCol = mix(auroraCol, COL_EMERALD, smoothstep(0.38, 0.86, r.y) * 0.62);',
    '',
    '  vec3 col = COL_OBSIDIAN;',
    '  col += auroraCol * nebulaMask * 0.30;',
    '',
    '  // 2. Layered trigonometric audio-ribbon aurora',
    '  vec2 rp = p - parallax * vec2(0.11, 0.08);',
    '  float stereoEnv = 0.72 + 0.28 * cos(rp.x * 1.35);',
    '',
    '  float yIndigo = 0.15 * sin(rp.x * 2.15 + t * 1.15 + q.x * 1.65)',
    '                + 0.055 * cos(rp.x * 4.40 - t * 0.85)',
    '                + 0.11;',
    '  float dIndigo = abs(rp.y - yIndigo);',
    '  float gIndigo = exp(-dIndigo * 6.8) * 0.30 + exp(-dIndigo * 30.0) * 0.20;',
    '',
    '  float yCyan = 0.125 * sin(rp.x * 2.85 - t * 0.96 + r.y * 1.55)',
    '              + 0.045 * sin(rp.x * 5.70 + t * 1.25)',
    '              + 0.01;',
    '  float dCyan = abs(rp.y - yCyan);',
    '  float gCyan = exp(-dCyan * 8.2) * 0.26 + exp(-dCyan * 38.0) * 0.22;',
    '',
    '  float yEmerald = 0.105 * sin(rp.x * 1.75 + t * 0.74 + q.y * 1.75)',
    '                 + 0.042 * cos(rp.x * 3.85 + t * 1.05)',
    '                 - 0.11;',
    '  float dEmerald = abs(rp.y - yEmerald);',
    '  float gEmerald = exp(-dEmerald * 8.8) * 0.22 + exp(-dEmerald * 36.0) * 0.16;',
    '',
    '  float ribbonBoost = 1.0 + mouseField * 0.42;',
    '  col += COL_INDIGO  * gIndigo  * stereoEnv * ribbonBoost;',
    '  col += COL_CYAN    * gCyan    * stereoEnv * ribbonBoost;',
    '  col += COL_EMERALD * gEmerald * stereoEnv * ribbonBoost;',
    '',
    '  // 3. Subtle high-frequency acoustic wave interference lines across the horizon',
    '  float horizonY = -0.03 + parallax.y * 0.06;',
    '  float horizonEnv = exp(-abs(p.y - horizonY) * 5.2);',
    '  float edgeFade = smoothstep(1.15, 0.12, abs(p.x));',
    '  float harmonicSum = 0.0;',
    '  float lineWidth = 1.0 / max(scale, 420.0);',
    '',
    '  for (int i = 0; i < 5; i++) {',
    '    float fi = float(i) - 2.0;',
    '    float freq = 6.5 + fi * 1.35;',
    '    float speed = (1.2 + fi * 0.22) * t;',
    '    float carrier = sin(p.x * freq + speed);',
    '    float modulator = 0.55 + 0.45 * sin(p.x * 2.4 - t * 0.75 + fi * 1.1);',
    '    float amp = (0.022 + 0.014 * (1.0 - abs(fi) * 0.3)) * (0.65 + 0.55 * mouseField);',
    '    float waveY = horizonY + fi * 0.026 + carrier * modulator * amp;',
    '    float dist = abs(p.y - waveY);',
    '    float filament = exp(-dist / max(lineWidth * 2.6, 0.0024));',
    '    harmonicSum += filament * (0.34 - abs(fi) * 0.06);',
    '  }',
    '',
    '  // High-frequency acoustic standing-wave shimmer',
    '  float beat = 0.5 + 0.5 * sin(p.x * 26.0 - t * 2.2) * cos(p.x * 19.0 + t * 1.6);',
    '  vec3 waveTint = mix(COL_CYAN, COL_EMERALD, 0.42 + 0.35 * sin(p.x * 1.8 - t * 0.6));',
    '  waveTint = mix(waveTint, COL_INDIGO, 0.28 * (1.0 - uv.x));',
    '  col += waveTint * harmonicSum * edgeFade * (0.20 + 0.12 * beat);',
    '  col += waveTint * horizonEnv * edgeFade * beat * 0.028;',
    '',
    '  // 4. Cursor-reactive spotlight bloom',
    '  vec3 spotCol = mix(COL_INDIGO, COL_CYAN, 0.58);',
    '  col += spotCol * mouseField * 0.14;',
    '  col += COL_EMERALD * exp(-mouseDist * mouseDist * 11.0) * mix(0.15, 0.65, uMouseActive) * 0.08;',
    '',
    '  // 5. Soft studio vignette & highlight rolloff',
    '  vec2 vig = uv - 0.5;',
    '  float vignette = 1.0 - dot(vig, vig) * 1.18;',
    '  col = mix(COL_OBSIDIAN, col, clamp(vignette, 0.22, 1.0));',
    '  col = col / (1.0 + col * 0.32);',
    '',
    '  // 6. Banding-free film-grain dithering (triangular PDF)',
    '  float n1 = ign(gl_FragCoord.xy + fract(uTime * 13.7) * 19.0);',
    '  float n2 = ign(gl_FragCoord.xy * 1.37 + vec2(37.0, 17.0) + fract(uTime * 7.3) * 11.0);',
    '  float dither = (n1 - n2) * (1.35 / 255.0);',
    '  col += vec3(dither);',
    '',
    '  gl_FragColor = vec4(clamp(col, 0.0, 1.0), 1.0);',
    '}'
  ].join('\n');

  function createShader(gl, type, source) {
    var shader = gl.createShader(type);
    if (!shader) return null;
    gl.shaderSource(shader, source);
    gl.compileShader(shader);
    if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) {
      gl.deleteShader(shader);
      return null;
    }
    return shader;
  }

  function createProgram(gl, vsSrc, fsSrc) {
    var vs = createShader(gl, gl.VERTEX_SHADER, vsSrc);
    if (!vs) return null;
    var fs = createShader(gl, gl.FRAGMENT_SHADER, fsSrc);
    if (!fs) {
      gl.deleteShader(vs);
      return null;
    }
    var program = gl.createProgram();
    if (!program) {
      gl.deleteShader(vs);
      gl.deleteShader(fs);
      return null;
    }
    gl.attachShader(program, vs);
    gl.attachShader(program, fs);
    gl.linkProgram(program);
    gl.deleteShader(vs);
    gl.deleteShader(fs);
    if (!gl.getProgramParameter(program, gl.LINK_STATUS)) {
      gl.deleteProgram(program);
      return null;
    }
    return program;
  }

  function replaceCanvasElement(oldCanvas) {
    var fresh = document.createElement('canvas');
    fresh.id = oldCanvas.id;
    fresh.className = oldCanvas.className;
    if (oldCanvas.getAttribute('aria-hidden') !== null) {
      fresh.setAttribute('aria-hidden', oldCanvas.getAttribute('aria-hidden'));
    } else {
      fresh.setAttribute('aria-hidden', 'true');
    }
    if (oldCanvas.parentNode) {
      oldCanvas.parentNode.replaceChild(fresh, oldCanvas);
    }
    return fresh;
  }

  function initShaderBackground() {
    var canvas = document.getElementById(CANVAS_ID);
    if (!canvas) {
      markFirstFrameRendered('missing-canvas');
      return;
    }

    var reducedMotionQuery = window.matchMedia
      ? window.matchMedia('(prefers-reduced-motion: reduce)')
      : { matches: false };
    var prefersReducedMotion = Boolean(reducedMotionQuery.matches);

    // Smooth pointer state (normalized [0, 1], Y-up for WebGL, flipped for 2D)
    var pointer = {
      targetX: 0.52,
      targetY: 0.60,
      x: 0.52,
      y: 0.60,
      targetActive: 0.0,
      active: 0.0
    };

    var width = 0;
    var height = 0;
    var dpr = 1;
    var rafId = null;
    var lastFrameTime = 0;
    var elapsedTime = STATIC_FRAME_TIME;
    var isHidden = Boolean(document.hidden);
    var contextLost = false;
    var renderer = null;

    function updateCanvasSize() {
      dpr = Math.min(window.devicePixelRatio || 1, MAX_DPR);
      var rect = canvas.getBoundingClientRect();
      var cssW = Math.max(1, Math.round(rect.width || window.innerWidth || 1));
      var cssH = Math.max(1, Math.round(rect.height || window.innerHeight || 1));
      var pixelW = Math.max(1, Math.round(cssW * dpr));
      var pixelH = Math.max(1, Math.round(cssH * dpr));

      if (canvas.width !== pixelW || canvas.height !== pixelH) {
        canvas.width = pixelW;
        canvas.height = pixelH;
      }
      width = pixelW;
      height = pixelH;

      if (renderer && renderer.resize) {
        renderer.resize(width, height, dpr);
      }
    }

    // Attempt WebGL1 initialization
    function createWebGLRenderer(targetCanvas) {
      var gl = null;
      var opts = {
        alpha: false,
        antialias: false,
        depth: false,
        stencil: false,
        powerPreference: 'high-performance',
        preserveDrawingBuffer: false
      };
      try {
        gl = targetCanvas.getContext('webgl', opts) || targetCanvas.getContext('experimental-webgl', opts);
      } catch (_err) {
        gl = null;
      }
      if (!gl) return null;

      var program = createProgram(gl, VERTEX_SHADER_SRC, FRAGMENT_SHADER_SRC);
      if (!program) return null;

      var positionBuffer = gl.createBuffer();
      if (!positionBuffer) {
        gl.deleteProgram(program);
        return null;
      }

      // Full-screen oversized triangle (faster than 2-triangle quad, zero diagonal seam)
      var vertices = new Float32Array([-1, -1, 3, -1, -1, 3]);
      gl.bindBuffer(gl.ARRAY_BUFFER, positionBuffer);
      gl.bufferData(gl.ARRAY_BUFFER, vertices, gl.STATIC_DRAW);

      var aPosition = gl.getAttribLocation(program, 'aPosition');
      var uResolution = gl.getUniformLocation(program, 'uResolution');
      var uTime = gl.getUniformLocation(program, 'uTime');
      var uMouse = gl.getUniformLocation(program, 'uMouse');
      var uMouseActive = gl.getUniformLocation(program, 'uMouseActive');

      gl.useProgram(program);
      gl.enableVertexAttribArray(aPosition);
      gl.vertexAttribPointer(aPosition, 2, gl.FLOAT, false, 0, 0);
      gl.disable(gl.DEPTH_TEST);
      gl.disable(gl.BLEND);
      gl.clearColor(0.0235, 0.0235, 0.0392, 1.0);

      return {
        mode: 'webgl',
        resize: function (w, h) {
          gl.viewport(0, 0, w, h);
        },
        render: function (timeSec) {
          if (gl.isContextLost && gl.isContextLost()) return;
          gl.useProgram(program);
          gl.uniform2f(uResolution, width, height);
          gl.uniform1f(uTime, timeSec);
          gl.uniform2f(uMouse, pointer.x, pointer.y);
          gl.uniform1f(uMouseActive, pointer.active);
          gl.drawArrays(gl.TRIANGLES, 0, 3);
        }
      };
    }

    // Graceful Canvas 2D fallback (radial aurora blobs + acoustic wave ribbons + cursor bloom)
    function createCanvas2DRenderer(targetCanvas) {
      var ctx = null;
      try {
        ctx = targetCanvas.getContext('2d', { alpha: false });
      } catch (_err) {
        ctx = null;
      }
      if (!ctx) return null;

      return {
        mode: '2d',
        resize: function () {},
        render: function (timeSec) {
          var w = width;
          var h = height;
          var t = timeSec * 0.45;
          var px = (pointer.x - 0.5) * w * 0.08 * (0.25 + 0.75 * pointer.active);
          var py = (0.5 - pointer.y) * h * 0.08 * (0.25 + 0.75 * pointer.active);

          ctx.globalCompositeOperation = 'source-over';
          ctx.fillStyle = '#06060a';
          ctx.fillRect(0, 0, w, h);

          ctx.globalCompositeOperation = 'screen';

          var blobs = [
            {
              x: w * (0.28 + 0.14 * Math.sin(t * 0.62)) - px,
              y: h * (0.30 + 0.10 * Math.cos(t * 0.48)) - py,
              r: Math.max(w, h) * 0.52,
              inner: 'rgba(99, 102, 241, 0.30)',
              mid: 'rgba(99, 102, 241, 0.10)'
            },
            {
              x: w * (0.68 + 0.12 * Math.cos(t * 0.54)) - px * 0.8,
              y: h * (0.34 + 0.11 * Math.sin(t * 0.60)) - py * 0.8,
              r: Math.max(w, h) * 0.48,
              inner: 'rgba(56, 189, 248, 0.26)',
              mid: 'rgba(56, 189, 248, 0.08)'
            },
            {
              x: w * (0.50 + 0.16 * Math.sin(t * 0.41 + 1.4)) - px * 0.6,
              y: h * (0.58 + 0.09 * Math.cos(t * 0.52 + 0.7)) - py * 0.6,
              r: Math.max(w, h) * 0.46,
              inner: 'rgba(16, 185, 129, 0.20)',
              mid: 'rgba(16, 185, 129, 0.06)'
            }
          ];

          for (var b = 0; b < blobs.length; b++) {
            var blob = blobs[b];
            var grad = ctx.createRadialGradient(blob.x, blob.y, 0, blob.x, blob.y, blob.r);
            grad.addColorStop(0, blob.inner);
            grad.addColorStop(0.45, blob.mid);
            grad.addColorStop(1, 'rgba(6, 6, 10, 0)');
            ctx.fillStyle = grad;
            ctx.fillRect(0, 0, w, h);
          }

          // Cursor spotlight bloom
          var mx = pointer.x * w;
          var my = (1.0 - pointer.y) * h;
          var spotAlpha = 0.08 + 0.12 * pointer.active;
          var spotRadius = Math.max(w, h) * 0.34;
          var spotGrad = ctx.createRadialGradient(mx, my, 0, mx, my, spotRadius);
          spotGrad.addColorStop(0, 'rgba(56, 189, 248, ' + spotAlpha.toFixed(3) + ')');
          spotGrad.addColorStop(0.5, 'rgba(99, 102, 241, ' + (spotAlpha * 0.45).toFixed(3) + ')');
          spotGrad.addColorStop(1, 'rgba(6, 6, 10, 0)');
          ctx.fillStyle = spotGrad;
          ctx.fillRect(0, 0, w, h);

          // Layered acoustic wave ribbons across the horizon
          var ribbons = [
            { color: 'rgba(99, 102, 241, 0.34)', yOff: -0.07, freq: 2.2, speed: 1.0, amp: 0.08, width: 2.2 },
            { color: 'rgba(56, 189, 248, 0.30)', yOff: 0.0, freq: 3.1, speed: -0.85, amp: 0.065, width: 1.8 },
            { color: 'rgba(16, 185, 129, 0.24)', yOff: 0.075, freq: 1.8, speed: 0.65, amp: 0.055, width: 1.6 }
          ];

          var steps = 72;
          for (var r = 0; r < ribbons.length; r++) {
            var rb = ribbons[r];
            ctx.beginPath();
            for (var s = 0; s <= steps; s++) {
              var frac = s / steps;
              var x = frac * w;
              var normX = (frac - 0.5) * 2.0;
              var env = Math.cos(normX * Math.PI * 0.48);
              var y =
                h * (0.5 + rb.yOff) +
                Math.sin(normX * rb.freq * Math.PI + t * rb.speed) * h * rb.amp * env +
                Math.cos(normX * rb.freq * 2.1 * Math.PI - t * 0.7) * h * rb.amp * 0.32 * env -
                py * 0.45;
              if (s === 0) ctx.moveTo(x, y);
              else ctx.lineTo(x, y);
            }
            ctx.strokeStyle = rb.color;
            ctx.lineWidth = rb.width * dpr;
            ctx.stroke();
          }

          ctx.globalCompositeOperation = 'source-over';
        }
      };
    }

    function bootRenderer() {
      renderer = createWebGLRenderer(canvas);
      if (!renderer) {
        // If WebGL grabbed a context but shader/program failed, clone canvas so 2D context succeeds.
        var fallback2d = createCanvas2DRenderer(canvas);
        if (!fallback2d) {
          canvas = replaceCanvasElement(canvas);
          fallback2d = createCanvas2DRenderer(canvas);
        }
        renderer = fallback2d;
      }
    }

    bootRenderer();
    if (!renderer) {
      markFirstFrameRendered('none');
      return;
    }

    updateCanvasSize();

    // Render first frame immediately so BanixBgReady resolves without delay
    renderer.render(elapsedTime);
    markFirstFrameRendered(renderer.mode);

    function step(now) {
      rafId = null;
      if (isHidden || prefersReducedMotion || contextLost) return;

      if (!lastFrameTime) lastFrameTime = now;
      var dt = Math.min(0.05, Math.max(0.001, (now - lastFrameTime) * 0.001));
      lastFrameTime = now;

      elapsedTime += dt;

      // Framerate-independent spring damping for cursor parallax & spotlight
      var posEase = 1.0 - Math.exp(-5.2 * dt);
      var actEase = 1.0 - Math.exp(-3.4 * dt);
      pointer.x += (pointer.targetX - pointer.x) * posEase;
      pointer.y += (pointer.targetY - pointer.y) * posEase;
      pointer.active += (pointer.targetActive - pointer.active) * actEase;

      renderer.render(elapsedTime);
      rafId = window.requestAnimationFrame(step);
    }

    function startLoop() {
      if (rafId !== null || isHidden || prefersReducedMotion || contextLost) return;
      lastFrameTime = 0;
      rafId = window.requestAnimationFrame(step);
    }

    function stopLoop() {
      if (rafId !== null) {
        window.cancelAnimationFrame(rafId);
        rafId = null;
      }
    }

    // Pointer tracking (mouse + touch)
    function handlePointerMove(e) {
      var w = window.innerWidth || 1;
      var h = window.innerHeight || 1;
      pointer.targetX = Math.max(0, Math.min(1, e.clientX / w));
      pointer.targetY = Math.max(0, Math.min(1, 1.0 - e.clientY / h));
      pointer.targetActive = 1.0;
    }

    function handlePointerLeave() {
      pointer.targetActive = 0.0;
    }

    window.addEventListener('pointermove', handlePointerMove, { passive: true });
    window.addEventListener('pointerleave', handlePointerLeave, { passive: true });
    window.addEventListener('blur', handlePointerLeave, { passive: true });

    // Resize handling
    var resizePending = false;
    function handleResize() {
      if (resizePending) return;
      resizePending = true;
      window.requestAnimationFrame(function () {
        resizePending = false;
        updateCanvasSize();
        if (prefersReducedMotion && !contextLost) {
          renderer.render(STATIC_FRAME_TIME);
        }
      });
    }
    window.addEventListener('resize', handleResize, { passive: true });

    // Pause when tab is hidden for zero idle battery drain
    document.addEventListener('visibilitychange', function () {
      isHidden = Boolean(document.hidden);
      if (isHidden) {
        stopLoop();
      } else if (!prefersReducedMotion) {
        startLoop();
      }
    });

    // Handle live reduced-motion preference changes
    function handleReducedMotionChange(event) {
      prefersReducedMotion = Boolean(event.matches);
      if (prefersReducedMotion) {
        stopLoop();
        renderer.render(STATIC_FRAME_TIME);
      } else if (!isHidden) {
        startLoop();
      }
    }
    if (reducedMotionQuery && typeof reducedMotionQuery.addEventListener === 'function') {
      reducedMotionQuery.addEventListener('change', handleReducedMotionChange);
    } else if (reducedMotionQuery && typeof reducedMotionQuery.addListener === 'function') {
      reducedMotionQuery.addListener(handleReducedMotionChange);
    }

    // WebGL context loss recovery
    canvas.addEventListener(
      'webglcontextlost',
      function (e) {
        e.preventDefault();
        contextLost = true;
        stopLoop();
      },
      false
    );

    canvas.addEventListener(
      'webglcontextrestored',
      function () {
        contextLost = false;
        bootRenderer();
        if (renderer) {
          updateCanvasSize();
          renderer.render(elapsedTime);
          if (!prefersReducedMotion && !isHidden) {
            startLoop();
          }
        }
      },
      false
    );

    if (!prefersReducedMotion && !isHidden) {
      startLoop();
    }
  }

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', initShaderBackground, { once: true });
  } else {
    initShaderBackground();
  }
})();
