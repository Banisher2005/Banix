<script lang="ts">
  import { onDestroy, onMount } from 'svelte';
  import Orb from './Orb.svelte';

  type VizStyle = 'orb' | 'bars' | 'radial' | 'grid' | 'line' | 'dots';

  export let level = 0;
  export let bands: number[] = [];
  export let micError = false;
  export let muted = false;

  const STYLES: { id: VizStyle; label: string }[] = [
    { id: 'orb', label: 'Orb' },
    { id: 'bars', label: 'Bars' },
    { id: 'radial', label: 'Radial' },
    { id: 'grid', label: 'Grid' },
    { id: 'line', label: 'Line' },
    { id: 'dots', label: 'Dots' },
  ];

  let style: VizStyle = 'orb';
  let canvas: HTMLCanvasElement | null = null;
  let smoothLevel = 0;
  let smoothBands: number[] = Array(32).fill(0);
  let rafId = 0;
  let lastFrameTs = 0;
  let reducedMotion = false;

  function loadStyle() {
    if (typeof localStorage === 'undefined') return;
    try {
      const saved = localStorage.getItem('banix.vizStyle') as VizStyle | null;
      if (saved && STYLES.some((s) => s.id === saved)) {
        style = saved;
      }
    } catch {
      // Ignore storage failures
    }
  }

  function pickStyle(next: VizStyle) {
    style = next;
    if (typeof localStorage !== 'undefined') {
      try {
        localStorage.setItem('banix.vizStyle', next);
      } catch {
        // Ignore
      }
    }
  }

  function stepSmoothing(dtMs: number) {
    const target = micError ? 0 : Math.max(0, Math.min(1, level));
    const attack = 1 - Math.exp(-dtMs / 60);
    const release = 1 - Math.exp(-dtMs / 250);
    const coef = target > smoothLevel ? attack : release;
    smoothLevel += (target - smoothLevel) * coef;

    if (style !== 'orb') {
      for (let i = 0; i < 32; i++) {
        const bTarget = micError ? 0 : Math.max(0, Math.min(1, bands[i] ?? target));
        const bCoef = bTarget > smoothBands[i] ? attack : release;
        smoothBands[i] += (bTarget - smoothBands[i]) * bCoef;
      }
    }
  }

  function draw(now: number) {
    if (!reducedMotion) {
      rafId = requestAnimationFrame(draw);
    }
    if (lastFrameTs > 0 && now - lastFrameTs < 33) return;
    const dt = lastFrameTs > 0 ? Math.min(100, now - lastFrameTs) : 33;
    lastFrameTs = now;
    stepSmoothing(dt);
    if (!canvas) return;
    const ctx = canvas.getContext('2d');
    if (!ctx) return;

    const w = canvas.width;
    const h = canvas.height;
    ctx.clearRect(0, 0, w, h);

    const cx = w / 2;
    const cy = h / 2;

    if (style === 'bars') {
      const n = 24;
      const gap = 4;
      const barW = Math.max(4, (w - 40 - gap * (n - 1)) / n);
      const startX = (w - (n * barW + (n - 1) * gap)) / 2;
      for (let i = 0; i < n; i++) {
        const band = smoothBands[Math.floor((i / n) * 32)] ?? 0;
        const dimEdge = i === 0 || i === n - 1 ? 0.35 : 1;
        const bh = Math.max(4, Math.min(h - 24, (4 + band * (h - 28)) * dimEdge));
        const x = startX + i * (barW + gap);
        const y = cy - bh / 2;
        ctx.fillStyle = micError
          ? 'rgba(130, 138, 154, 0.25)'
          : `rgba(${band > 0.45 ? '76,194,233' : '156,67,254'}, ${(0.28 + band * 0.7) * dimEdge})`;
        ctx.beginPath();
        ctx.roundRect(x, y, barW, bh, 999);
        ctx.fill();
      }
    } else if (style === 'radial') {
      const spokes = 32;
      const baseR = Math.min(w, h) * 0.22;
      const maxLen = Math.min(w, h) * 0.24;
      for (let i = 0; i < spokes; i++) {
        const a = (i / spokes) * Math.PI * 2 - Math.PI / 2;
        const val = smoothBands[i] ?? 0;
        const len = 3 + val * maxLen;
        ctx.strokeStyle = micError ? 'rgba(140,148,165,0.28)' : `rgba(76,194,233,${0.25 + val * 0.75})`;
        ctx.lineWidth = 3;
        ctx.lineCap = 'round';
        ctx.beginPath();
        ctx.moveTo(cx + Math.cos(a) * baseR, cy + Math.sin(a) * baseR);
        ctx.lineTo(cx + Math.cos(a) * (baseR + len), cy + Math.sin(a) * (baseR + len));
        ctx.stroke();
      }
    } else if (style === 'grid') {
      const cols = 8;
      const rows = 4;
      const cellW = (w - 60) / cols;
      const cellH = (h - 32) / rows;
      for (let c = 0; c < cols; c++) {
        const band = smoothBands[c * 4] ?? 0;
        const activeRows = Math.round(band * rows);
        for (let r = 0; r < rows; r++) {
          const lit = !micError && rows - 1 - r < activeRows;
          ctx.fillStyle = lit ? 'rgba(76,194,233,0.92)' : 'rgba(255,255,255,0.12)';
          ctx.beginPath();
          ctx.arc(30 + (c + 0.5) * cellW, 16 + (r + 0.5) * cellH, lit ? 5 : 3.5, 0, Math.PI * 2);
          ctx.fill();
        }
      }
    } else if (style === 'line') {
      const n = 32;
      ctx.strokeStyle = micError ? 'rgba(140,148,165,0.3)' : '#4cc2e9';
      ctx.lineWidth = 2.2;
      for (const sign of [-1, 1]) {
        ctx.beginPath();
        for (let i = 0; i < n; i++) {
          const x = 20 + (i / (n - 1)) * (w - 40);
          const v = (smoothBands[i] ?? 0) * (h * 0.38);
          const y = cy + sign * v;
          if (i === 0) ctx.moveTo(x, y);
          else ctx.lineTo(x, y);
        }
        ctx.stroke();
      }
    } else if (style === 'dots') {
      const n = 16;
      const step = (w - 48) / (n - 1);
      for (let i = 0; i < n; i++) {
        const band = smoothBands[i * 2] ?? 0;
        const r = 3 + band * 11;
        ctx.fillStyle = micError
          ? 'rgba(140,148,165,0.28)'
          : `rgba(156,67,254,${0.32 + band * 0.68})`;
        ctx.beginPath();
        ctx.arc(24 + i * step, cy, r, 0, Math.PI * 2);
        ctx.fill();
      }
    }
  }

  onMount(() => {
    loadStyle();
    reducedMotion = typeof window !== 'undefined' && (window.matchMedia?.('(prefers-reduced-motion: reduce)').matches ?? false);
    if (reducedMotion) {
      draw(0);
    } else {
      rafId = requestAnimationFrame(draw);
    }
  });

  onDestroy(() => {
    if (rafId) cancelAnimationFrame(rafId);
  });
</script>

<div class="viz-wrap" data-testid="voice-visualizer">
  <div class="viz-stage">
    {#if style === 'orb'}
      <Orb level={smoothLevel} {micError} {muted} />
    {:else}
      <canvas bind:this={canvas} width="420" height="158" class="viz-canvas" aria-hidden="true"></canvas>
    {/if}
    {#if micError}
      <div class="mic-off-badge" aria-hidden="true">Mic off</div>
    {/if}
  </div>

  <div class="style-seg" role="radiogroup" aria-label="Visualizer style">
    {#each STYLES as s}
      <button
        type="button"
        role="radio"
        aria-checked={style === s.id}
        class="seg-btn"
        class:active={style === s.id}
        on:click={() => pickStyle(s.id)}
      >
        {s.label}
      </button>
    {/each}
  </div>
</div>

<style>
  .viz-wrap {
    position: relative;
    display: flex;
    flex-direction: column;
    align-items: center;
    justify-content: center;
    flex: 1;
    gap: 10px;
    padding: 8px 0 4px;
  }
  .viz-stage {
    position: relative;
    width: 100%;
    max-width: 420px;
    height: 158px;
    border-radius: 12px;
    background: rgba(8, 10, 14, 0.42);
    border: 1px solid rgba(255, 255, 255, 0.07);
    display: flex;
    align-items: center;
    justify-content: center;
  }
  .viz-canvas {
    width: 100%;
    height: 158px;
    display: block;
  }
  .mic-off-badge {
    position: absolute;
    top: 50%;
    left: 50%;
    transform: translate(-50%, -50%);
    pointer-events: none;
    padding: 4px 10px;
    border-radius: 999px;
    background: rgba(16, 18, 22, 0.88);
    border: 1px solid rgba(255, 255, 255, 0.16);
    color: var(--text-secondary);
    font-size: 12px;
    font-weight: 600;
  }
  .style-seg {
    display: inline-flex;
    flex-wrap: wrap;
    gap: 4px;
    padding: 4px;
    border-radius: 10px;
    background: rgba(10, 12, 16, 0.55);
    border: 1px solid var(--border-subtle);
  }
  @media (max-height: 660px) {
    .viz-wrap {
      gap: 6px;
      padding: 2px 0 0;
    }
    .viz-stage,
    .viz-canvas {
      height: 118px;
    }
  }
  .seg-btn {
    padding: 4px 10px;
    border-radius: 7px;
    border: 1px solid transparent;
    background: transparent;
    color: var(--text-secondary);
    font-size: 12px;
    font-weight: 500;
    cursor: pointer;
  }
  .seg-btn:hover {
    color: var(--text-primary);
  }
  .seg-btn.active {
    background: rgba(56, 189, 248, 0.16);
    border-color: rgba(56, 189, 248, 0.55);
    color: var(--text-primary);
  }
  @media (max-height: 660px) {
    .viz-wrap {
      padding: 2px 0;
      gap: 6px;
    }
    .viz-stage,
    .viz-canvas {
      height: 124px;
    }
  }
</style>
