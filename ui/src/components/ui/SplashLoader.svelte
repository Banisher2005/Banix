<script lang="ts">
  import { onDestroy } from 'svelte';

  export let visible = false;
  export let statusText = 'Connecting to audio engine...';

  let mounted = visible;
  let fading = false;
  let hideTimer: ReturnType<typeof setTimeout> | null = null;

  $: {
    if (visible) {
      if (hideTimer) {
        clearTimeout(hideTimer);
        hideTimer = null;
      }
      mounted = true;
      fading = false;
    } else if (mounted && !fading) {
      fading = true;
      hideTimer = setTimeout(() => {
        mounted = false;
        fading = false;
        hideTimer = null;
      }, 450);
    }
  }

  onDestroy(() => {
    if (hideTimer) clearTimeout(hideTimer);
  });
</script>

{#if mounted}
  <div
    class="splash-curtain"
    class:fading
    role="status"
    aria-live="polite"
    data-testid="splash-loader"
  >
    <div class="splash-aura" aria-hidden="true"></div>

    <div class="splash-core">
      <div class="splash-icon-ring">
        <img src="/banix-icon.png" alt="Banix" class="splash-icon" />
      </div>

      <div class="splash-brand">
        <span class="splash-wordmark">Banix</span>
        <div class="eq-bars" aria-hidden="true">
          <span class="eq-bar b1"></span>
          <span class="eq-bar b2"></span>
          <span class="eq-bar b3"></span>
          <span class="eq-bar b4"></span>
          <span class="eq-bar b5"></span>
        </div>
      </div>

      <p class="splash-status">{statusText}</p>
    </div>
  </div>
{/if}

<style>
  .splash-curtain {
    position: fixed;
    inset: 0;
    width: 100vw;
    height: 100vh;
    height: 100svh;
    z-index: 120;
    display: grid;
    place-items: center;
    background: hsla(232, 34%, 3%, 0.86);
    backdrop-filter: blur(22px) saturate(140%);
    -webkit-backdrop-filter: blur(22px) saturate(140%);
    opacity: 1;
    transform: scale(1);
    filter: blur(0px);
    transition:
      opacity 450ms cubic-bezier(0.22, 1, 0.36, 1),
      transform 450ms cubic-bezier(0.22, 1, 0.36, 1),
      filter 450ms cubic-bezier(0.22, 1, 0.36, 1);
  }

  :global(:root[data-theme='light']) .splash-curtain {
    background: hsla(232, 36%, 97%, 0.88);
  }

  .splash-curtain.fading {
    opacity: 0;
    transform: scale(1.03);
    filter: blur(10px);
    pointer-events: none;
  }

  .splash-aura {
    position: absolute;
    width: 340px;
    height: 340px;
    border-radius: 50%;
    background: radial-gradient(
      circle,
      rgba(99, 102, 241, 0.24) 0%,
      rgba(56, 189, 248, 0.16) 28%,
      rgba(16, 185, 129, 0.09) 54%,
      rgba(16, 185, 129, 0.03) 74%,
      transparent 100%
    );
    filter: blur(28px);
    pointer-events: none;
  }

  .splash-core {
    position: relative;
    isolation: isolate;
    display: flex;
    flex-direction: column;
    align-items: center;
    gap: 14px;
    padding: 28px 34px;
    border-radius: 20px;
    background: var(--bg-card-glass);
    border: 1px solid var(--border-strong);
    box-shadow:
      0 24px 64px -16px hsla(232, 48%, 2%, 0.78),
      0 8px 28px -10px rgba(99, 102, 241, 0.22),
      inset 0 1px 0 var(--border-specular);
  }

  .splash-icon-ring {
    width: 60px;
    height: 60px;
    border-radius: 16px;
    padding: 4px;
    display: grid;
    place-items: center;
    background: linear-gradient(
      135deg,
      rgba(99, 102, 241, 0.28),
      rgba(56, 189, 248, 0.2),
      rgba(16, 185, 129, 0.22)
    );
    border: 1px solid rgba(255, 255, 255, 0.16);
    box-shadow:
      0 10px 28px -8px rgba(99, 102, 241, 0.45),
      inset 0 1px 0 rgba(255, 255, 255, 0.22);
  }

  .splash-icon {
    width: 48px;
    height: 48px;
    border-radius: 12px;
    display: block;
    object-fit: contain;
  }

  .splash-brand {
    display: flex;
    flex-direction: column;
    align-items: center;
    gap: 10px;
  }

  .splash-wordmark {
    font-family: var(--font-display);
    font-size: 22px;
    font-weight: 800;
    letter-spacing: -0.03em;
    color: var(--text-primary);
    line-height: 1;
  }

  .eq-bars {
    display: inline-flex;
    align-items: flex-end;
    justify-content: center;
    gap: 4px;
    height: 20px;
  }

  .eq-bar {
    width: 3.5px;
    height: 100%;
    border-radius: 9999px;
    transform-origin: center bottom;
    animation: banix-eq 920ms cubic-bezier(0.45, 0.05, 0.55, 0.95) infinite;
  }

  .eq-bar.b1 {
    background: linear-gradient(180deg, #818cf8, #6366f1);
    animation-delay: 0ms;
  }
  .eq-bar.b2 {
    background: linear-gradient(180deg, #60a5fa, #6366f1);
    animation-delay: 140ms;
  }
  .eq-bar.b3 {
    background: linear-gradient(180deg, #38bdf8, #6366f1);
    animation-delay: 280ms;
  }
  .eq-bar.b4 {
    background: linear-gradient(180deg, #2dd4bf, #38bdf8);
    animation-delay: 420ms;
  }
  .eq-bar.b5 {
    background: linear-gradient(180deg, #34d399, #10b981);
    animation-delay: 560ms;
  }

  .splash-status {
    margin: 0;
    font-size: 12px;
    font-weight: 500;
    color: var(--text-secondary);
    letter-spacing: -0.005em;
  }

  @keyframes banix-eq {
    0%,
    100% {
      transform: scaleY(0.28);
      opacity: 0.6;
    }
    50% {
      transform: scaleY(1);
      opacity: 1;
    }
  }

  @media (prefers-reduced-motion: reduce) {
    .splash-curtain {
      transition: opacity 150ms ease;
      transform: none !important;
      filter: none !important;
    }
    .eq-bar {
      animation: none;
      transform: scaleY(0.68);
    }
  }
</style>
