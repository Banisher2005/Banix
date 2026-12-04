<script lang="ts">
  import { onDestroy, onMount } from 'svelte';

  export let level = 0;
  export let micError = false;
  export let muted = false;

  let canvas: HTMLCanvasElement | null = null;
  let rafId = 0;

  onMount(() => {
    if (!canvas || typeof window === 'undefined') return;
    const reducedMotion = window.matchMedia?.('(prefers-reduced-motion: reduce)').matches ?? false;
    let phase = 0;
    let lastTs = 0;

    const drawRing = (now: number) => {
      if (!reducedMotion) {
        rafId = requestAnimationFrame(drawRing);
      }
      if (lastTs > 0 && now - lastTs < 16) return;
      const dt = lastTs > 0 ? Math.min(0.08, (now - lastTs) / 1000) : 0.016;
      lastTs = now;

      if (!canvas) return;
      const ctx = canvas.getContext('2d');
      if (!ctx) return;

      const dpr = Math.min(window.devicePixelRatio || 1, 2);
      const cssW = 176;
      const cssH = 176;
      if (canvas.width !== Math.round(cssW * dpr)) {
        canvas.width = Math.round(cssW * dpr);
        canvas.height = Math.round(cssH * dpr);
      }
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
      ctx.clearRect(0, 0, cssW, cssH);

      const amp = micError ? 0 : Math.max(0, Math.min(1, level * 1.9));
      if (!reducedMotion && amp > 0.01) {
        phase += dt * (1.2 + amp * 3.0);
      }

      const cx = cssW / 2;
      const cy = cssH / 2;
      const styles = getComputedStyle(document.documentElement);
      const accent = styles.getPropertyValue('--accent-primary').trim() || '#e3b23c';
      const danger = styles.getPropertyValue('--danger').trim() || '#e0525e';
      const mutedCol = styles.getPropertyValue('--viz-muted').trim() || '#788296';
      const trackCol = styles.getPropertyValue('--border-subtle').trim() || '#2a303c';

      // Crisp calibrated concentric bezel rings
      ctx.strokeStyle = trackCol;
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.arc(cx, cy, 38, 0, Math.PI * 2);
      ctx.stroke();

      ctx.lineWidth = 1.5;
      ctx.beginPath();
      ctx.arc(cx, cy, 56, 0, Math.PI * 2);
      ctx.stroke();

      // Matte voice response ring (no gradients, no purple/blue washes)
      const pts = 64;
      const baseR = 56 + amp * 11;
      ctx.strokeStyle = micError ? mutedCol : muted ? danger : accent;
      ctx.globalAlpha = micError ? 0.45 : muted ? 0.65 : 0.42 + amp * 0.58;
      ctx.lineWidth = 2.4 + amp * 1.6;
      ctx.beginPath();
      for (let i = 0; i <= pts; i++) {
        const a = (i / pts) * Math.PI * 2;
        const wave = amp > 0.01 ? Math.sin(a * 3 + phase) * amp * 4.5 + Math.cos(a * 5 - phase * 0.7) * amp * 2.5 : 0;
        const r = baseR + wave;
        const x = cx + Math.cos(a) * r;
        const y = cy + Math.sin(a) * r;
        if (i === 0) ctx.moveTo(x, y);
        else ctx.lineTo(x, y);
      }
      ctx.closePath();
      ctx.stroke();
      ctx.globalAlpha = 1;
    };

    if (reducedMotion) {
      drawRing(0);
    } else {
      rafId = requestAnimationFrame(drawRing);
    }
  });

  onDestroy(() => {
    if (rafId) cancelAnimationFrame(rafId);
  });
</script>

<canvas bind:this={canvas} width="176" height="176" class="orb-canvas" aria-hidden="true"></canvas>

<style>
  .orb-canvas {
    width: 176px;
    height: 176px;
    display: block;
    margin: 0 auto;
  }
</style>
