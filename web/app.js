(() => {
  'use strict';

  const REPO_SLUG = 'Banisher2005/Banix';
  const FALLBACK_VERSION = 'v0.5.0';
  const REDUCED_MOTION =
    typeof window !== 'undefined' &&
    window.matchMedia &&
    window.matchMedia('(prefers-reduced-motion: reduce)').matches;

  const SHOTS = {
    outputs: {
      src: '/assets/ui-outputs.png',
      alt: 'Banix v0.5.0 Outputs Hub toggling multiple speakers and Bluetooth earbuds with linked master volume and sync delay',
      title: 'Banix v0.5.0 — Outputs Hub',
      badge: '48 kHz • WASAPI • 14 Outputs',
      tag: '01 / 04',
      caption:
        'Toggle 2, 3, or up to 14 speakers & Bluetooth earbuds simultaneously with linked master volume and 0–500 ms sync delay.',
    },
    'mic-apps': {
      src: '/assets/ui-mic-apps.png',
      alt: 'Banix v0.5.0 Mic & Apps broadcaster streaming Spotify and YouTube into virtual microphone with auto-ducking',
      title: 'Banix v0.5.0 — Mic & Apps',
      badge: 'Process Loopback • Auto-Duck -10 dB',
      tag: '02 / 04',
      caption:
        'One click streams Spotify, YouTube, or Soundpad straight into your Valorant or Discord mic with smooth auto-ducking.',
    },
    studio: {
      src: '/assets/ui-studio.png',
      alt: 'Banix v0.5.0 For Nerds studio console with calibrated faders, P1 mix-minus lock, DSP chain, and routing matrix',
      title: 'Banix v0.5.0 — For Nerds Studio Console',
      badge: 'P1 Mix-Minus • 0 RT Allocs',
      tag: '03 / 04',
      caption:
        'Pro channel strips, P1 mix-minus protection, full Mic Clarity DSP chain, routing matrix, and Win32 global hotkeys.',
    },
    light: {
      src: '/assets/ui-light.png',
      alt: 'Banix v0.5.0 Light Mode console showing multi-output audio cards with crisp high-contrast styling',
      title: 'Banix v0.5.0 — Studio Light Mode',
      badge: 'WCAG AA • Instant Theme Toggle',
      tag: '04 / 04',
      caption:
        'Crisp studio light mode with accessible WCAG AA contrast and instant theme switching.',
    },
  };

  function initNavbar() {
    const topbar = document.querySelector('[data-topbar]');
    if (topbar) {
      const syncScroll = () => {
        topbar.classList.toggle('is-scrolled', window.scrollY > 18);
      };
      syncScroll();
      window.addEventListener('scroll', syncScroll, { passive: true });
    }

    const toggleBtn = document.querySelector('[data-mobile-toggle]');
    const drawer = document.getElementById('mobile-nav-drawer');
    if (toggleBtn && drawer) {
      const setOpen = (open) => {
        toggleBtn.setAttribute('aria-expanded', String(open));
        drawer.hidden = !open;
      };
      toggleBtn.addEventListener('click', () => {
        setOpen(drawer.hidden);
      });
      drawer.querySelectorAll('[data-mobile-link]').forEach((link) => {
        link.addEventListener('click', () => setOpen(false));
      });
    }
  }

  function initConsoleShowcase() {
    const tabBar = document.querySelector('[data-tab-bar]');
    const indicator = document.querySelector('[data-tab-indicator]');
    const img = document.querySelector('[data-shot-img]');
    const titleEl = document.querySelector('[data-shot-title]');
    const badgeEl = document.querySelector('[data-shot-badge]');
    const tagEl = document.querySelector('[data-shot-tag]');
    const captionEl = document.querySelector('[data-shot-caption]');
    const viewport = document.getElementById('console-viewport');
    if (!tabBar || !img) return;

    const tabs = Array.from(tabBar.querySelectorAll('.tab-btn'));

    // Preload all 4 screenshots cleanly in the background after reveal
    const preloadAll = () => {
      Object.values(SHOTS).forEach((s) => {
        const i = new Image();
        i.src = s.src;
      });
    };
    window.addEventListener('banix:revealed', preloadAll, { once: true });

    function moveIndicator(activeBtn) {
      if (!indicator || !activeBtn) return;
      const barRect = tabBar.getBoundingClientRect();
      const btnRect = activeBtn.getBoundingClientRect();
      const left = btnRect.left - barRect.left + tabBar.scrollLeft - 5;
      indicator.style.width = `${btnRect.width}px`;
      indicator.style.transform = `translateX(${left}px)`;
    }

    let swapTimer = null;
    function selectShot(key, activeBtn) {
      const shot = SHOTS[key];
      if (!shot) return;

      tabs.forEach((btn) => {
        const isCurrent = btn === activeBtn;
        btn.classList.toggle('active', isCurrent);
        btn.setAttribute('aria-selected', String(isCurrent));
      });
      if (viewport && activeBtn?.id) {
        viewport.setAttribute('aria-labelledby', activeBtn.id);
      }
      moveIndicator(activeBtn);

      if (titleEl) titleEl.textContent = shot.title;
      if (badgeEl) badgeEl.textContent = shot.badge;
      if (tagEl) tagEl.textContent = shot.tag;
      if (captionEl) captionEl.textContent = shot.caption;

      if (img.getAttribute('src') === shot.src) return;
      if (swapTimer) clearTimeout(swapTimer);

      if (REDUCED_MOTION) {
        img.src = shot.src;
        img.alt = shot.alt;
        return;
      }

      img.classList.add('is-swapping');
      swapTimer = setTimeout(() => {
        img.src = shot.src;
        img.alt = shot.alt;
        const finish = () => img.classList.remove('is-swapping');
        if (img.complete) {
          requestAnimationFrame(finish);
        } else {
          img.addEventListener('load', finish, { once: true });
          img.addEventListener('error', finish, { once: true });
        }
      }, 130);
    }

    tabs.forEach((btn, idx) => {
      btn.addEventListener('click', () => selectShot(btn.dataset.shot, btn));
      btn.addEventListener('keydown', (ev) => {
        let next = -1;
        if (ev.key === 'ArrowRight') next = (idx + 1) % tabs.length;
        else if (ev.key === 'ArrowLeft') next = (idx - 1 + tabs.length) % tabs.length;
        else if (ev.key === 'Home') next = 0;
        else if (ev.key === 'End') next = tabs.length - 1;
        if (next >= 0) {
          ev.preventDefault();
          tabs[next].focus();
          selectShot(tabs[next].dataset.shot, tabs[next]);
        }
      });
    });

    const initialActive = tabs.find((t) => t.classList.contains('active')) || tabs[0];
    requestAnimationFrame(() => moveIndicator(initialActive));
    window.addEventListener('resize', () => {
      const current = tabs.find((t) => t.classList.contains('active')) || tabs[0];
      moveIndicator(current);
    });
  }

  function initStudioTilt() {
    if (REDUCED_MOTION) return;
    const frame = document.querySelector('[data-tilt-frame]');
    if (!frame) return;

    const isTouch = window.matchMedia && window.matchMedia('(pointer: coarse)').matches;
    if (isTouch) return;

    frame.addEventListener('pointermove', (ev) => {
      const rect = frame.getBoundingClientRect();
      const px = (ev.clientX - rect.left) / rect.width;
      const py = (ev.clientY - rect.top) / rect.height;
      const rotY = (px - 0.5) * 4.5;
      const rotX = (0.5 - py) * 3.5;
      frame.style.transform = `rotateX(${rotX.toFixed(2)}deg) rotateY(${rotY.toFixed(2)}deg)`;
      frame.style.setProperty('--gx', `${(px * 100).toFixed(1)}%`);
      frame.style.setProperty('--gy', `${(py * 100).toFixed(1)}%`);
    });

    frame.addEventListener('pointerleave', () => {
      frame.style.transform = 'rotateX(0deg) rotateY(0deg)';
    });
  }

  function initBentoSpotlight() {
    if (REDUCED_MOTION) return;
    const cards = document.querySelectorAll('[data-bento-card]');
    cards.forEach((card) => {
      card.addEventListener('pointermove', (ev) => {
        const rect = card.getBoundingClientRect();
        card.style.setProperty('--mx', `${ev.clientX - rect.left}px`);
        card.style.setProperty('--my', `${ev.clientY - rect.top}px`);
      });
    });
  }

  function initMagneticButtons() {
    if (REDUCED_MOTION) return;
    const isTouch = window.matchMedia && window.matchMedia('(pointer: coarse)').matches;
    if (isTouch) return;

    document.querySelectorAll('.btn-magnetic').forEach((btn) => {
      btn.addEventListener('pointermove', (ev) => {
        const rect = btn.getBoundingClientRect();
        const dx = ((ev.clientX - rect.left) / rect.width - 0.5) * 6;
        const dy = ((ev.clientY - rect.top) / rect.height - 0.5) * 5;
        btn.style.transform = `translate3d(${dx.toFixed(1)}px, ${dy.toFixed(1)}px, 0)`;
      });
      btn.addEventListener('pointerleave', () => {
        btn.style.transform = '';
      });
    });
  }

  function initScrollReveal() {
    const els = Array.from(document.querySelectorAll('.reveal-on-scroll'));
    if (els.length === 0) return;

    if (REDUCED_MOTION || typeof IntersectionObserver === 'undefined') {
      els.forEach((el) => el.classList.add('is-visible'));
      return;
    }

    const observer = new IntersectionObserver(
      (entries) => {
        entries.forEach((entry) => {
          if (entry.isIntersecting) {
            entry.target.classList.add('is-visible');
            observer.unobserve(entry.target);
          }
        });
      },
      { threshold: 0.08, rootMargin: '0px 0px -32px 0px' },
    );

    els.forEach((el) => observer.observe(el));
  }

  function initShareCopy() {
    const btn = document.querySelector('[data-copy-share]');
    const label = document.querySelector('[data-copy-share-label]');
    if (!btn || !label) return;

    const defaultText = label.textContent || 'Copy share link for friends';
    let timer = null;

    btn.addEventListener('click', async () => {
      const shareUrl = window.location.origin + window.location.pathname;
      try {
        await navigator.clipboard.writeText(shareUrl);
      } catch {
        const tmp = document.createElement('input');
        tmp.value = shareUrl;
        document.body.appendChild(tmp);
        tmp.select();
        document.execCommand('copy');
        tmp.remove();
      }
      btn.classList.add('is-copied');
      label.textContent = 'Link copied — ready to send!';
      if (timer) clearTimeout(timer);
      timer = setTimeout(() => {
        btn.classList.remove('is-copied');
        label.textContent = defaultText;
      }, 2400);
    });
  }

  function formatBytes(bytes) {
    if (!bytes || typeof bytes !== 'number') return '';
    const mb = bytes / (1024 * 1024);
    return `${mb.toFixed(1)} MB`;
  }

  async function hydrateLatestRelease() {
    try {
      const res = await fetch(`https://api.github.com/repos/${REPO_SLUG}/releases/latest`, {
        headers: { Accept: 'application/vnd.github+json' },
      });
      if (!res.ok) return;
      const release = await res.json();
      const tag = typeof release.tag_name === 'string' && release.tag_name ? release.tag_name : FALLBACK_VERSION;
      const assets = Array.isArray(release.assets) ? release.assets : [];

      const portable = assets.find((a) => /portable.*\.zip$/i.test(a.name || '')) ||
        assets.find((a) => /\.zip$/i.test(a.name || ''));
      const installer = assets.find((a) => /setup.*\.exe$/i.test(a.name || '')) ||
        assets.find((a) => /\.exe$/i.test(a.name || ''));
      const sums = assets.find((a) => /sha256sums/i.test(a.name || ''));

      document.querySelectorAll('[data-release-tag]').forEach((el) => {
        el.textContent = tag;
      });

      const ctaLabel = document.querySelector('[data-portable-cta-label]');
      if (ctaLabel) ctaLabel.textContent = `Download Banix ${tag}`;

      if (portable?.browser_download_url) {
        document.querySelectorAll('[data-portable-link]').forEach((el) => {
          el.setAttribute('href', portable.browser_download_url);
        });
        const pLabel = document.querySelector('[data-portable-label]');
        if (pLabel) pLabel.textContent = `Download Portable ZIP (${tag})`;
        const pMeta = document.querySelector('[data-portable-meta]');
        if (pMeta) {
          const sz = formatBytes(portable.size);
          pMeta.textContent = `${portable.name}${sz ? ` • ${sz}` : ''} • Recommended — no install`;
        }
      }

      if (installer?.browser_download_url) {
        document.querySelectorAll('[data-installer-link]').forEach((el) => {
          el.setAttribute('href', installer.browser_download_url);
        });
        const iLabel = document.querySelector('[data-installer-label]');
        if (iLabel) iLabel.textContent = `Windows Installer (${tag})`;
        const iMeta = document.querySelector('[data-installer-meta]');
        if (iMeta) {
          const sz = formatBytes(installer.size);
          iMeta.textContent = `${installer.name}${sz ? ` • ${sz}` : ''} • Start Menu shortcut`;
        }
      }

      if (sums?.browser_download_url) {
        document.querySelectorAll('[data-sums-link]').forEach((el) => {
          el.setAttribute('href', sums.browser_download_url);
        });
      }

      if (release.html_url) {
        document.querySelectorAll('[data-release-notes-link]').forEach((el) => {
          el.setAttribute('href', release.html_url);
        });
      }
    } catch {
      // Keep static fallback links pointing to GitHub Releases /latest
    }
  }

  document.addEventListener('DOMContentLoaded', () => {
    initNavbar();
    initConsoleShowcase();
    initStudioTilt();
    initBentoSpotlight();
    initMagneticButtons();
    initScrollReveal();
    initShareCopy();
    void hydrateLatestRelease();
  });
})();
