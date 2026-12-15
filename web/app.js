(() => {
  'use strict';

  const REPO_SLUG = 'Banisher2005/Banix';
  const FALLBACK_VERSION = 'v1.0.0';
  const BOOKMARK_STORAGE_KEY = 'banix:bookmarked';

  const REDUCED_MOTION =
    typeof window !== 'undefined' &&
    window.matchMedia &&
    window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  const COARSE_POINTER =
    typeof window !== 'undefined' &&
    window.matchMedia &&
    window.matchMedia('(pointer: coarse)').matches;

  function pulseShader(amount = 0.5) {
    if (window.BanixAudioBus) {
      window.BanixAudioBus.boost = Math.min(1.15, Math.max(window.BanixAudioBus.boost || 0, amount));
    }
  }

  // =========================================================================
  // SHOWCASE MODE & HOTSPOT DEFINITIONS (REAL BANIX DESKTOP SCREENS)
  // =========================================================================
  const SHOWCASE_MODES = {
    outputs: {
      label: 'Multi-Output',
      tabId: 'mode-tab-outputs',
      src: '/assets/ui-outputs.png',
      shaderEnergy: 0.24,
      hotspots: [
        {
          title: '14 Simultaneous Outputs',
          desc: 'Toggle Bluetooth earbuds, USB headsets, desk speakers, and HDMI outputs at once with independent level sliders and master linking.',
        },
        {
          title: '0–500 ms Bluetooth Sync',
          desc: 'Delay wired speakers to match Bluetooth latency so earbuds and room speakers stay phase-locked with zero echo.',
        },
        {
          title: 'Windows Volume Boost',
          desc: 'Detects muted or 2% Windows speaker endpoints automatically and restores usable volume in a single click.',
        },
      ],
      routing: {
        badge: 'Multi-Output · 3 synced buses',
        caption:
          'Windows Audio mirrors simultaneously to A1 Bluetooth Earbuds, A2 Desk Speakers (+160 ms sync delay), and A3 USB Headset with zero echo.',
        showMixMinus: false,
        nodes: {
          'src-windows': 'is-active',
          'out-bt': 'is-active',
          'out-speakers': 'is-active-cyan',
          'out-usb': 'is-active',
        },
        inLinks: [{ from: 'src-windows', tone: 'indigo', active: true }],
        outLinks: [
          { to: 'out-bt', tone: 'indigo', active: true },
          { to: 'out-speakers', tone: 'cyan', active: true },
          { to: 'out-usb', tone: 'indigo', active: true },
        ],
      },
    },
    'mic-apps': {
      label: 'App → Mic',
      tabId: 'mode-tab-mic-apps',
      src: '/assets/ui-mic-apps.png',
      shaderEnergy: 0.34,
      hotspots: [
        {
          title: '48 kHz Crystal Clock',
          desc: 'Locks Virtual Mic B1 to crystal master timing so Spotify and browser music sound full-bandwidth and smooth in Discord or Valorant.',
        },
        {
          title: 'One-Click App to Mic',
          desc: 'Per-process WASAPI loopback isolation sends only Spotify, YouTube, or Soundpad to your mic without leaking desktop audio.',
        },
        {
          title: 'Auto-Duck + RNNoise',
          desc: 'Lowers music by -8 to -14 dB automatically the moment you talk, paired with real-time RNNoise voice clarity.',
        },
      ],
      routing: {
        badge: 'App → Mic · 48 kHz Crystal Clock',
        caption:
          'Spotify / YouTube and RNNoise-cleaned Voice merge into Virtual Mic B1 with automatic -8 to -14 dB ducking whenever you speak.',
        showMixMinus: false,
        nodes: {
          'src-apps': 'is-active-cyan',
          'src-mic': 'is-active-emerald',
          'out-b1': 'is-active-emerald',
          'out-bt': 'is-active',
        },
        inLinks: [
          { from: 'src-apps', tone: 'cyan', active: true },
          { from: 'src-mic', tone: 'emerald', active: true },
        ],
        outLinks: [
          { to: 'out-bt', tone: 'indigo', active: true },
          { to: 'out-b1', tone: 'emerald', active: true },
        ],
      },
    },
    studio: {
      label: 'For Nerds',
      tabId: 'mode-tab-studio',
      src: '/assets/ui-studio.png',
      shaderEnergy: 0.3,
      hotspots: [
        {
          title: 'P1 Mix-Minus Echo Lock',
          desc: 'Hardware-blocks Discord and team chat from feeding back into Virtual Mic B1 so teammates never hear themselves echo.',
        },
        {
          title: '6-Channel Fader Deck',
          desc: 'Independent calibrated dB faders, Solo, Mute, and per-bus routing matrix across Mic, System, Game, Chat, Media, and Aux.',
        },
        {
          title: 'Unlimited Physical Rack',
          desc: 'Add A1–A14 physical outputs in the right rack with individual delay sync, gain sliders, and master volume linking.',
        },
      ],
      routing: {
        badge: 'For Nerds · 6×5 Matrix + Mix-Minus',
        caption:
          'Full 6-channel bus routing across A1–A3 and B1 while P1 Mix-Minus hardware-blocks Discord Chat from looping into Virtual Mic B1.',
        showMixMinus: true,
        nodes: {
          'src-windows': 'is-active',
          'src-apps': 'is-active-cyan',
          'src-mic': 'is-active-emerald',
          'src-chat': 'is-blocked-rose',
          'out-bt': 'is-active',
          'out-speakers': 'is-active-cyan',
          'out-usb': 'is-active',
          'out-b1': 'is-active-emerald',
        },
        inLinks: [
          { from: 'src-windows', tone: 'indigo', active: true },
          { from: 'src-apps', tone: 'cyan', active: true },
          { from: 'src-mic', tone: 'emerald', active: true },
          { from: 'src-chat', tone: 'indigo', active: true },
        ],
        outLinks: [
          { to: 'out-bt', tone: 'indigo', active: true },
          { to: 'out-speakers', tone: 'cyan', active: true },
          { to: 'out-usb', tone: 'indigo', active: true },
          { to: 'out-b1', tone: 'emerald', active: true },
        ],
      },
    },
    light: {
      label: 'Light Mode',
      tabId: 'mode-tab-light',
      src: '/assets/ui-light.png',
      shaderEnergy: 0.22,
      hotspots: [
        {
          title: 'Daylight WCAG AA Theme',
          desc: 'Full frosted light surface calibrated for bright rooms with crisp WCAG AA contrast across meters, sliders, and toggles.',
        },
        {
          title: 'Linked Master Volume',
          desc: 'Scales every linked speaker, USB headset, and Bluetooth output together from the top-right master slider.',
        },
        {
          title: 'One-Click Mic Copy',
          desc: 'Copies the exact VB-Cable virtual microphone name from the bottom dock so you can pick it immediately in Discord or Valorant.',
        },
      ],
      routing: {
        badge: 'Daylight Theme · Master Linked',
        caption:
          'Linked Master Volume scales A1 Bluetooth Earbuds, A2 Desk Speakers (+160 ms), and A3 USB Headset together in one daylight console.',
        showMixMinus: false,
        nodes: {
          'src-windows': 'is-active-cyan',
          'out-bt': 'is-active-cyan',
          'out-speakers': 'is-active-cyan',
          'out-usb': 'is-active-cyan',
        },
        inLinks: [{ from: 'src-windows', tone: 'cyan', active: true }],
        outLinks: [
          { to: 'out-bt', tone: 'cyan', active: true },
          { to: 'out-speakers', tone: 'cyan', active: true },
          { to: 'out-usb', tone: 'cyan', active: true },
        ],
      },
    },
  };

  const ALL_SOURCES = ['src-windows', 'src-apps', 'src-mic', 'src-chat'];
  const ALL_OUTPUTS = ['out-bt', 'out-speakers', 'out-usb', 'out-b1'];

  // Shared refresh hooks triggered after fonts / preloader / resize
  const layoutRefreshes = [];
  function registerRefresh(fn) {
    if (typeof fn === 'function') layoutRefreshes.push(fn);
  }
  function runAllRefreshes() {
    layoutRefreshes.forEach((fn) => fn());
  }

  // =========================================================================
  // PRELOAD ALL 4 REAL APP SCREENSHOTS IMMEDIATELY
  // =========================================================================
  function preloadShowcaseImages() {
    Object.values(SHOWCASE_MODES).forEach((cfg) => {
      const img = new Image();
      img.decoding = 'async';
      img.src = cfg.src;
    });
  }

  // =========================================================================
  // GENERIC ANIMATED SLIDING-PILL HELPER
  // =========================================================================
  function createSlidingPillController(container, indicator, getActiveEl) {
    if (!container || !indicator) return () => {};

    const position = () => {
      const active = getActiveEl();
      if (!active || active.offsetWidth === 0) return;
      indicator.style.width = `${active.offsetWidth}px`;
      indicator.style.height = `${active.offsetHeight}px`;
      indicator.style.transform = `translate3d(${active.offsetLeft}px, ${active.offsetTop}px, 0)`;
      indicator.classList.add('is-ready');
    };

    position();
    window.addEventListener('resize', position, { passive: true });
    if (document.fonts && document.fonts.ready) {
      document.fonts.ready.then(position);
    }
    if (typeof ResizeObserver !== 'undefined') {
      const ro = new ResizeObserver(position);
      ro.observe(container);
    }
    registerRefresh(position);
    return position;
  }

  // =========================================================================
  // TOP NAVBAR: SLIDING PILL + INTERSECTIONOBSERVER + MOBILE DRAWER
  // =========================================================================
  function initNavbar() {
    const topbar = document.querySelector('[data-topbar]');
    if (topbar) {
      const syncScroll = () => topbar.classList.toggle('is-scrolled', window.scrollY > 14);
      syncScroll();
      window.addEventListener('scroll', syncScroll, { passive: true });
    }

    // Animated sliding-pill tab bar
    const mainNav = document.querySelector('[data-main-nav]');
    const navPill = mainNav ? mainNav.querySelector('[data-nav-pill]') : null;
    const navLinks = mainNav ? Array.from(mainNav.querySelectorAll('[data-nav-target]')) : [];

    if (mainNav && navPill && navLinks.length) {
      let currentNavId = navLinks[0].getAttribute('data-nav-target') || 'showcase';
      let clickLockUntil = 0;

      const positionNavPill = createSlidingPillController(mainNav, navPill, () => {
        return navLinks.find((el) => el.classList.contains('is-active')) || navLinks[0];
      });

      const setActiveNav = (targetId) => {
        if (!targetId) return;
        currentNavId = targetId;
        navLinks.forEach((link) => {
          const isMatch = link.getAttribute('data-nav-target') === targetId;
          link.classList.toggle('is-active', isMatch);
          if (isMatch) {
            link.setAttribute('aria-current', 'location');
          } else {
            link.removeAttribute('aria-current');
          }
        });
        positionNavPill();
      };

      navLinks.forEach((link) => {
        link.addEventListener('click', () => {
          const id = link.getAttribute('data-nav-target');
          if (!id) return;
          clickLockUntil = performance.now() + 720;
          setActiveNav(id);
          pulseShader(0.35);
        });
      });

      const sectionEls = navLinks
        .map((link) => document.getElementById(link.getAttribute('data-nav-target') || ''))
        .filter(Boolean);

      if (sectionEls.length && typeof IntersectionObserver !== 'undefined') {
        const ratios = new Map();
        const observer = new IntersectionObserver(
          (entries) => {
            entries.forEach((entry) => {
              ratios.set(entry.target.id, entry.isIntersecting ? entry.intersectionRatio : 0);
            });
            if (performance.now() < clickLockUntil) return;

            let bestId = '';
            let bestRatio = 0;
            sectionEls.forEach((sec) => {
              const r = ratios.get(sec.id) || 0;
              if (r > bestRatio) {
                bestRatio = r;
                bestId = sec.id;
              }
            });
            if (bestId && bestId !== currentNavId) {
              setActiveNav(bestId);
            }
          },
          { rootMargin: '-18% 0px -42% 0px', threshold: [0, 0.12, 0.3, 0.55, 0.85] },
        );

        sectionEls.forEach((sec) => observer.observe(sec));
      }

      window.addEventListener(
        'scroll',
        () => {
          if (performance.now() < clickLockUntil) return;
          if (window.scrollY < 140) {
            if (currentNavId !== 'showcase') setActiveNav('showcase');
          } else if (window.innerHeight + window.scrollY >= document.documentElement.scrollHeight - 40) {
            if (currentNavId !== 'download') setActiveNav('download');
          }
        },
        { passive: true },
      );

      setActiveNav('showcase');
    }

    // Mobile drawer (closes on Escape, outside click, link click, and resize >= 900px)
    const toggleBtn = document.querySelector('[data-mobile-toggle]');
    const drawer = document.getElementById('mobile-nav-drawer');
    if (toggleBtn && drawer) {
      const setOpen = (open) => {
        toggleBtn.setAttribute('aria-expanded', String(open));
        drawer.hidden = !open;
      };
      toggleBtn.addEventListener('click', (ev) => {
        ev.stopPropagation();
        setOpen(drawer.hidden);
      });
      drawer.querySelectorAll('[data-mobile-link]').forEach((link) => {
        link.addEventListener('click', () => setOpen(false));
      });
      document.addEventListener('click', (ev) => {
        if (!drawer.hidden && !drawer.contains(ev.target) && !toggleBtn.contains(ev.target)) {
          setOpen(false);
        }
      });
      document.addEventListener('keydown', (ev) => {
        if (ev.key === 'Escape' && !drawer.hidden) setOpen(false);
      });
      window.addEventListener('resize', () => {
        if (!drawer.hidden && window.innerWidth >= 900) {
          setOpen(false);
        }
      });
    }
  }

  // =========================================================================
  // LIVE ANIMATED AUDIO-ROUTING BEAM DIAGRAM
  // =========================================================================
  let updateRoutingMode = () => {};

  function initRoutingBeams() {
    const card = document.getElementById('routing-beam');
    const stage = card ? card.querySelector('[data-routing-stage]') : null;
    const svg = card ? card.querySelector('[data-routing-svg]') : null;
    const pathsGroup = card ? card.querySelector('[data-routing-paths]') : null;
    const modeLabel = card ? card.querySelector('[data-beam-mode-label]') : null;
    const mixMinusBadge = card ? card.querySelector('[data-beam-mixminus]') : null;
    const captionEl = card ? card.querySelector('[data-beam-caption]') : null;

    if (!card || !stage || !svg || !pathsGroup) return;

    const SVG_NS = 'http://www.w3.org/2000/svg';
    let activeModeKey = 'outputs';

    function elRectRelative(el, parentRect) {
      const r = el.getBoundingClientRect();
      return {
        left: r.left - parentRect.left,
        right: r.right - parentRect.left,
        top: r.top - parentRect.top,
        bottom: r.bottom - parentRect.top,
        cx: r.left - parentRect.left + r.width / 2,
        cy: r.top - parentRect.top + r.height / 2,
        width: r.width,
        height: r.height,
      };
    }

    function makeCurvePath(x1, y1, x2, y2, vertical) {
      if (vertical) {
        const midY = (y1 + y2) / 2;
        return `M ${x1.toFixed(1)} ${y1.toFixed(1)} C ${x1.toFixed(1)} ${midY.toFixed(1)}, ${x2.toFixed(1)} ${midY.toFixed(1)}, ${x2.toFixed(1)} ${y2.toFixed(1)}`;
      }
      const dx = Math.abs(x2 - x1) * 0.52;
      return `M ${x1.toFixed(1)} ${y1.toFixed(1)} C ${(x1 + dx).toFixed(1)} ${y1.toFixed(1)}, ${(x2 - dx).toFixed(1)} ${y2.toFixed(1)}, ${x2.toFixed(1)} ${y2.toFixed(1)}`;
    }

    function appendPath(d, className, strokeUrl) {
      const p = document.createElementNS(SVG_NS, 'path');
      p.setAttribute('d', d);
      p.setAttribute('class', className);
      if (strokeUrl) {
        p.setAttribute('stroke', `url(#${strokeUrl})`);
      }
      pathsGroup.appendChild(p);
      return p;
    }

    function renderDiagram() {
      const cfg = SHOWCASE_MODES[activeModeKey] || SHOWCASE_MODES.outputs;
      const rt = cfg.routing;

      card.setAttribute('data-routing-mode', activeModeKey);
      if (modeLabel) modeLabel.textContent = rt.badge;
      if (mixMinusBadge) mixMinusBadge.hidden = !rt.showMixMinus;
      if (captionEl) captionEl.textContent = rt.caption;

      // Update active/inactive node styling
      stage.querySelectorAll('[data-node]').forEach((nodeEl) => {
        const key = nodeEl.getAttribute('data-node');
        if (key === 'hub-banix') return;
        nodeEl.classList.remove('is-active', 'is-active-cyan', 'is-active-emerald', 'is-blocked-rose');
        const cls = rt.nodes[key];
        if (cls) nodeEl.classList.add(cls);
      });

      const stageRect = stage.getBoundingClientRect();
      if (stageRect.width < 10 || stageRect.height < 10) return;

      svg.setAttribute('viewBox', `0 0 ${stageRect.width.toFixed(1)} ${stageRect.height.toFixed(1)}`);
      pathsGroup.textContent = '';

      const hubEl = stage.querySelector('[data-node="hub-banix"]');
      if (!hubEl) return;
      const hubRect = elRectRelative(hubEl, stageRect);
      const isVertical = window.innerWidth <= 760;

      const activeInMap = new Map(rt.inLinks.map((l) => [l.from, l]));
      const activeOutMap = new Map(rt.outLinks.map((l) => [l.to, l]));

      // 1. Source -> Hub paths
      ALL_SOURCES.forEach((srcKey, idx) => {
        const srcEl = stage.querySelector(`[data-node="${srcKey}"]`);
        if (!srcEl) return;
        const r = elRectRelative(srcEl, stageRect);

        const x1 = isVertical ? r.cx : r.right;
        const y1 = isVertical ? r.bottom : r.cy;
        const x2 = isVertical ? hubRect.cx + (idx - 1.5) * 26 : hubRect.left;
        const y2 = isVertical ? hubRect.top : hubRect.cy + (idx - 1.5) * 14;

        const d = makeCurvePath(x1, y1, x2, y2, isVertical);
        const link = activeInMap.get(srcKey);

        if (link && link.active) {
          appendPath(d, `rt-rail rt-rail-active-${link.tone}`);
          if (!REDUCED_MOTION) {
            const speedCls = idx % 2 === 0 ? 'rt-packet' : 'rt-packet rt-packet-alt';
            appendPath(d, speedCls, `rt-grad-${link.tone}`);
          }
        } else {
          appendPath(d, 'rt-rail');
        }
      });

      // 2. Hub -> Output paths
      ALL_OUTPUTS.forEach((outKey, idx) => {
        const outEl = stage.querySelector(`[data-node="${outKey}"]`);
        if (!outEl) return;
        const r = elRectRelative(outEl, stageRect);

        const x1 = isVertical ? hubRect.cx + (idx - 1.5) * 26 : hubRect.right;
        const y1 = isVertical ? hubRect.bottom : hubRect.cy + (idx - 1.5) * 14;
        const x2 = isVertical ? r.cx : r.left;
        const y2 = isVertical ? r.top : r.cy;

        const d = makeCurvePath(x1, y1, x2, y2, isVertical);
        const link = activeOutMap.get(outKey);

        if (link && link.active) {
          appendPath(d, `rt-rail rt-rail-active-${link.tone}`);
          if (!REDUCED_MOTION) {
            const speedCls = idx % 2 === 0 ? 'rt-packet rt-packet-fast' : 'rt-packet rt-packet-alt';
            appendPath(d, speedCls, `rt-grad-${link.tone}`);
          }
        } else {
          appendPath(d, 'rt-rail');
        }
      });

      // 3. P1 Mix-Minus Blocked rose dashed arc in For Nerds mode (Discord Chat -> Virtual Mic B1)
      if (rt.showMixMinus) {
        const chatEl = stage.querySelector('[data-node="src-chat"]');
        const b1El = stage.querySelector('[data-node="out-b1"]');
        if (chatEl && b1El) {
          const cRect = elRectRelative(chatEl, stageRect);
          const bRect = elRectRelative(b1El, stageRect);

          if (!isVertical) {
            const x1 = cRect.right;
            const y1 = cRect.cy + 8;
            const x2 = bRect.left;
            const y2 = bRect.cy + 8;
            const dipY = Math.max(cRect.bottom, bRect.bottom) + 18;
            const midX = (x1 + x2) / 2;
            const d = `M ${x1.toFixed(1)} ${y1.toFixed(1)} Q ${midX.toFixed(1)} ${dipY.toFixed(1)}, ${x2.toFixed(1)} ${y2.toFixed(1)}`;
            appendPath(d, 'rt-rail-blocked');

            // Small rose X lock marker at the curve vertex
            const badgeY = (y1 + y2) * 0.25 + dipY * 0.5;
            const g = document.createElementNS(SVG_NS, 'g');
            const circle = document.createElementNS(SVG_NS, 'circle');
            circle.setAttribute('cx', midX.toFixed(1));
            circle.setAttribute('cy', badgeY.toFixed(1));
            circle.setAttribute('r', '9');
            circle.setAttribute('class', 'rt-block-badge-bg');
            g.appendChild(circle);

            const xPath = document.createElementNS(SVG_NS, 'path');
            xPath.setAttribute(
              'd',
              `M ${(midX - 3.2).toFixed(1)} ${(badgeY - 3.2).toFixed(1)} L ${(midX + 3.2).toFixed(1)} ${(badgeY + 3.2).toFixed(1)} M ${(midX + 3.2).toFixed(1)} ${(badgeY - 3.2).toFixed(1)} L ${(midX - 3.2).toFixed(1)} ${(badgeY + 3.2).toFixed(1)}`,
            );
            xPath.setAttribute('class', 'rt-block-badge-x');
            g.appendChild(xPath);
            pathsGroup.appendChild(g);
          }
        }
      }
    }

    updateRoutingMode = (modeKey) => {
      activeModeKey = SHOWCASE_MODES[modeKey] ? modeKey : 'outputs';
      renderDiagram();
    };

    renderDiagram();
    window.addEventListener('resize', renderDiagram, { passive: true });
    if (typeof ResizeObserver !== 'undefined') {
      const ro = new ResizeObserver(renderDiagram);
      ro.observe(stage);
    }
    if (document.fonts && document.fonts.ready) {
      document.fonts.ready.then(renderDiagram);
    }
    registerRefresh(renderDiagram);
  }

  // =========================================================================
  // INTERACTIVE 3D-TILTING SHOWCASE + RACE-FREE MODE SWITCHER + HOTSPOTS
  // =========================================================================
  function initShowcase() {
    const tabBar = document.querySelector('[data-showcase-tabs]');
    const indicator = tabBar ? tabBar.querySelector('[data-showcase-pill]') : null;
    const tabs = tabBar ? Array.from(tabBar.querySelectorAll('[data-mode]')) : [];
    const viewport = document.querySelector('[data-stage-viewport]');
    const shots = Array.from(document.querySelectorAll('[data-shot-mode]'));
    const beacons = Array.from(document.querySelectorAll('[data-hotspot-mode]'));

    const calloutIndexEl = document.querySelector('[data-callout-index]');
    const calloutTitleEl = document.querySelector('[data-callout-title]');
    const calloutTagEl = document.querySelector('[data-callout-tag]');
    const calloutDescEl = document.querySelector('[data-callout-desc]');
    const calloutButtons = Array.from(document.querySelectorAll('[data-callout-select]'));

    if (!tabBar || !tabs.length) return;

    let currentMode = 'outputs';
    let currentHotspotIndex = 0;
    let switchToken = 0;
    let pendingSwapTimer = null;

    const positionShowcasePill = createSlidingPillController(tabBar, indicator, () => {
      return tabs.find((t) => t.classList.contains('is-active')) || tabs[0];
    });

    function selectHotspot(modeKey, hsIndex, shouldPulse = false) {
      const cfg = SHOWCASE_MODES[modeKey];
      if (!cfg) return;
      const safeIndex = Math.max(0, Math.min(cfg.hotspots.length - 1, hsIndex));
      currentHotspotIndex = safeIndex;
      const item = cfg.hotspots[safeIndex];

      if (calloutIndexEl) calloutIndexEl.textContent = `0${safeIndex + 1}`;
      if (calloutTitleEl) calloutTitleEl.textContent = item.title;
      if (calloutTagEl) calloutTagEl.textContent = cfg.label;
      if (calloutDescEl) calloutDescEl.textContent = item.desc;

      beacons.forEach((btn) => {
        const sameMode = btn.getAttribute('data-hotspot-mode') === modeKey;
        const idx = Number(btn.getAttribute('data-hotspot-index'));
        const active = sameMode && idx === safeIndex;
        btn.classList.toggle('is-active', active);
        btn.setAttribute('aria-pressed', String(active));
      });

      calloutButtons.forEach((btn) => {
        const idx = Number(btn.getAttribute('data-callout-select'));
        const active = idx === safeIndex;
        btn.classList.toggle('is-active', active);
        btn.setAttribute('aria-pressed', String(active));
        const lbl = btn.querySelector(`[data-callout-pill-label="${idx}"]`);
        if (lbl && cfg.hotspots[idx]) {
          lbl.textContent = cfg.hotspots[idx].title;
        }
      });

      if (shouldPulse) {
        pulseShader(0.45);
      }
    }

    function selectMode(nextMode, shouldPulse = true) {
      // Cancel any pending timer BEFORE any early return to guarantee zero race conditions
      if (pendingSwapTimer) {
        clearTimeout(pendingSwapTimer);
        pendingSwapTimer = null;
      }
      if (!SHOWCASE_MODES[nextMode]) return;

      const token = ++switchToken;
      currentMode = nextMode;
      const cfg = SHOWCASE_MODES[nextMode];

      tabs.forEach((tab) => {
        const active = tab.getAttribute('data-mode') === nextMode;
        tab.classList.toggle('is-active', active);
        tab.setAttribute('aria-selected', String(active));
      });
      positionShowcasePill();

      if (viewport) {
        viewport.setAttribute('aria-labelledby', cfg.tabId);
      }

      // Stacked instant opacity crossfade guarantees rapid <130ms clicks never mismatch
      shots.forEach((img) => {
        const match = img.getAttribute('data-shot-mode') === nextMode;
        img.classList.toggle('is-active', match);
      });

      // Reveal only the 3 hotspots belonging to the active mode
      beacons.forEach((btn) => {
        const match = btn.getAttribute('data-hotspot-mode') === nextMode;
        if (match) {
          btn.hidden = false;
        } else {
          btn.classList.remove('is-visible', 'is-active');
          btn.setAttribute('aria-pressed', 'false');
          btn.hidden = true;
        }
      });

      pendingSwapTimer = window.setTimeout(() => {
        if (token !== switchToken) return;
        beacons.forEach((btn) => {
          if (btn.getAttribute('data-hotspot-mode') === nextMode) {
            btn.classList.add('is-visible');
          }
        });
        pendingSwapTimer = null;
      }, 24);

      selectHotspot(nextMode, 0, false);
      updateRoutingMode(nextMode);

      if (window.BanixAudioBus) {
        window.BanixAudioBus.energy = cfg.shaderEnergy;
        window.BanixAudioBus.scenario = nextMode;
      }
      if (shouldPulse) {
        pulseShader(0.62);
      }
    }

    tabs.forEach((tab, idx) => {
      tab.addEventListener('click', () => {
        selectMode(tab.getAttribute('data-mode'), true);
      });
      tab.addEventListener('keydown', (ev) => {
        let nextIdx = -1;
        if (ev.key === 'ArrowRight') nextIdx = (idx + 1) % tabs.length;
        else if (ev.key === 'ArrowLeft') nextIdx = (idx - 1 + tabs.length) % tabs.length;
        if (nextIdx >= 0) {
          ev.preventDefault();
          tabs[nextIdx].focus();
          selectMode(tabs[nextIdx].getAttribute('data-mode'), true);
        }
      });
    });

    beacons.forEach((btn) => {
      const activate = () => {
        const mode = btn.getAttribute('data-hotspot-mode');
        const idx = Number(btn.getAttribute('data-hotspot-index'));
        if (mode === currentMode) {
          selectHotspot(mode, idx, true);
        }
      };
      btn.addEventListener('click', activate);
      btn.addEventListener('focus', () => {
        const mode = btn.getAttribute('data-hotspot-mode');
        const idx = Number(btn.getAttribute('data-hotspot-index'));
        if (mode === currentMode && idx !== currentHotspotIndex) {
          selectHotspot(mode, idx, false);
        }
      });
    });

    calloutButtons.forEach((btn) => {
      btn.addEventListener('click', () => {
        const idx = Number(btn.getAttribute('data-callout-select'));
        selectHotspot(currentMode, idx, true);
      });
    });

    // Initialize default view cleanly
    selectMode('outputs', false);
  }

  // =========================================================================
  // SMOOTH DAMPED SPRING 3D PERSPECTIVE TILT + SPECULAR SHEEN
  // =========================================================================
  function initStage3DTilt() {
    if (COARSE_POINTER || REDUCED_MOTION) return;
    const wrap = document.querySelector('[data-stage-3d-wrap]');
    const frame = document.querySelector('[data-stage-3d-frame]');
    if (!wrap || !frame) return;

    const MAX_TILT_DEG = 5.2;
    let targetRx = 0;
    let targetRy = 0;
    let currentRx = 0;
    let currentRy = 0;
    let rafId = 0;
    let hovering = false;

    function tickTilt() {
      currentRx += (targetRx - currentRx) * 0.11;
      currentRy += (targetRy - currentRy) * 0.11;

      const settled =
        !hovering && Math.abs(currentRx) < 0.015 && Math.abs(currentRy) < 0.015;

      if (settled) {
        currentRx = 0;
        currentRy = 0;
        frame.style.transform = '';
        rafId = 0;
        return;
      }

      frame.style.transform = `perspective(1400px) rotateX(${currentRx.toFixed(3)}deg) rotateY(${currentRy.toFixed(3)}deg)`;
      rafId = requestAnimationFrame(tickTilt);
    }

    function ensureTiltLoop() {
      if (!rafId) {
        rafId = requestAnimationFrame(tickTilt);
      }
    }

    wrap.addEventListener(
      'pointerenter',
      (ev) => {
        if (ev.pointerType === 'touch') return;
        hovering = true;
        frame.style.setProperty('--sheen-opacity', '1');
        pulseShader(0.32);
        ensureTiltLoop();
      },
      { passive: true },
    );

    wrap.addEventListener(
      'pointermove',
      (ev) => {
        if (ev.pointerType === 'touch') return;
        const rect = frame.getBoundingClientRect();
        if (rect.width === 0 || rect.height === 0) return;

        const nx = Math.max(-1, Math.min(1, ((ev.clientX - rect.left) / rect.width) * 2 - 1));
        const ny = Math.max(-1, Math.min(1, ((ev.clientY - rect.top) / rect.height) * 2 - 1));

        targetRy = nx * MAX_TILT_DEG;
        targetRx = -ny * MAX_TILT_DEG;

        const sheenX = ((ev.clientX - rect.left) / rect.width) * 100;
        const sheenY = ((ev.clientY - rect.top) / rect.height) * 100;
        frame.style.setProperty('--sheen-x', `${sheenX.toFixed(1)}%`);
        frame.style.setProperty('--sheen-y', `${sheenY.toFixed(1)}%`);
        frame.style.setProperty('--sheen-opacity', '1');

        ensureTiltLoop();
      },
      { passive: true },
    );

    wrap.addEventListener(
      'pointerleave',
      () => {
        hovering = false;
        targetRx = 0;
        targetRy = 0;
        frame.style.setProperty('--sheen-opacity', '0');
        ensureTiltLoop();
      },
      { passive: true },
    );
  }

  // =========================================================================
  // WINDOW-WIDE GLOWING CURSOR BORDERS, MAGNETIC BUTTONS & SCROLL REVEALS
  // =========================================================================
  function initGlowCards() {
    if (COARSE_POINTER || REDUCED_MOTION) return;
    const cards = Array.from(document.querySelectorAll('[data-glow-card]'));
    if (!cards.length) return;

    const PROXIMITY_PX = 160;
    let rafPending = false;
    let pointerX = -9999;
    let pointerY = -9999;
    let pointerInsideWindow = false;

    const clearAll = () => {
      cards.forEach((card) => {
        card.style.setProperty('--glow-opacity', '0');
      });
    };

    const updateCards = () => {
      rafPending = false;
      if (!pointerInsideWindow) {
        clearAll();
        return;
      }

      const vh = window.innerHeight || 900;
      cards.forEach((card) => {
        const rect = card.getBoundingClientRect();
        if (rect.width === 0 || rect.height === 0 || rect.bottom < -PROXIMITY_PX || rect.top > vh + PROXIMITY_PX) {
          card.style.setProperty('--glow-opacity', '0');
          return;
        }

        const dx = Math.max(rect.left - pointerX, 0, pointerX - rect.right);
        const dy = Math.max(rect.top - pointerY, 0, pointerY - rect.bottom);
        const dist = Math.hypot(dx, dy);

        if (dist <= PROXIMITY_PX) {
          const localX = pointerX - rect.left;
          const localY = pointerY - rect.top;
          const intensity = dist === 0 ? 1 : Math.max(0, (1 - dist / PROXIMITY_PX) * 0.85);
          card.style.setProperty('--glow-x', `${localX.toFixed(1)}px`);
          card.style.setProperty('--glow-y', `${localY.toFixed(1)}px`);
          card.style.setProperty('--glow-opacity', intensity.toFixed(3));
        } else {
          card.style.setProperty('--glow-opacity', '0');
        }
      });
    };

    window.addEventListener(
      'pointermove',
      (ev) => {
        if (ev.pointerType === 'touch') return;
        pointerX = ev.clientX;
        pointerY = ev.clientY;
        pointerInsideWindow = true;
        if (!rafPending) {
          rafPending = true;
          requestAnimationFrame(updateCards);
        }
      },
      { passive: true },
    );

    document.documentElement.addEventListener('pointerleave', () => {
      pointerInsideWindow = false;
      clearAll();
    });

    window.addEventListener('blur', () => {
      pointerInsideWindow = false;
      clearAll();
    });
  }

  function initMagneticButtons() {
    if (COARSE_POINTER || REDUCED_MOTION) return;
    document.querySelectorAll('[data-magnetic]').forEach((btn) => {
      btn.addEventListener('pointermove', (ev) => {
        const rect = btn.getBoundingClientRect();
        const relX = (ev.clientX - rect.left) / Math.max(1, rect.width) - 0.5;
        const relY = (ev.clientY - rect.top) / Math.max(1, rect.height) - 0.5;
        const tx = (relX * 8).toFixed(2);
        const ty = (relY * 6).toFixed(2);
        btn.style.transform = `translate3d(${tx}px, ${ty}px, 0)`;
      });

      btn.addEventListener('pointerleave', () => {
        btn.style.transform = '';
      });
    });
  }

  function initScrollReveals() {
    const items = Array.from(document.querySelectorAll('.reveal-item'));
    if (!items.length) return;

    if (REDUCED_MOTION || typeof IntersectionObserver === 'undefined') {
      items.forEach((el) => el.classList.add('is-visible'));
      return;
    }

    document.documentElement.classList.add('js-ready');

    const observer = new IntersectionObserver(
      (entries) => {
        entries.forEach((entry) => {
          if (entry.isIntersecting) {
            entry.target.classList.add('is-visible');
            observer.unobserve(entry.target);
          }
        });
      },
      { threshold: 0.12, rootMargin: '0px 0px -40px 0px' },
    );

    items.forEach((el) => observer.observe(el));
  }

  // =========================================================================
  // ONE CLEAN BOTTOM-RIGHT CORNER BOOKMARK WIDGET + SHARE COPY
  // =========================================================================
  function initShareCopy() {
    const buttons = Array.from(document.querySelectorAll('[data-copy-share]'));
    if (!buttons.length) return;

    buttons.forEach((btn) => {
      const label = btn.querySelector('[data-copy-share-label]');
      const defaultText = label ? label.textContent || 'Copy link' : '';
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
        if (label) label.textContent = 'Copied!';
        pulseShader(0.55);
        if (timer) clearTimeout(timer);
        timer = setTimeout(() => {
          btn.classList.remove('is-copied');
          if (label) label.textContent = defaultText;
        }, 2200);
      });
    });
  }

  function initCornerBookmark() {
    const saveBtn = document.querySelector('[data-save-bookmark]');
    const saveLabel = document.querySelector('[data-bookmark-label]');
    const toast = document.querySelector('[data-bookmark-toast]');
    const topBtn = document.querySelector('[data-scroll-top]');

    // Saved bookmark toggle persisted in localStorage + OS-aware Ctrl+D / Cmd+D tooltip
    if (saveBtn) {
      let saved = false;
      try {
        saved = window.localStorage.getItem(BOOKMARK_STORAGE_KEY) === '1';
      } catch {
        saved = false;
      }

      const isMac = typeof navigator !== 'undefined' && /Mac|iPhone|iPad|iPod/i.test(navigator.platform || navigator.userAgent || '');
      const shortcutHint = isMac ? 'Press \u2318D to bookmark' : 'Press Ctrl+D to bookmark';
      let toastTimer = null;

      const syncBookmarkUI = () => {
        saveBtn.classList.toggle('is-bookmarked', saved);
        saveBtn.setAttribute('aria-pressed', String(saved));
        if (saveLabel) {
          saveLabel.textContent = saved ? 'Bookmarked' : 'Bookmark';
        }
      };

      syncBookmarkUI();

      saveBtn.addEventListener('click', () => {
        saved = !saved;
        try {
          if (saved) window.localStorage.setItem(BOOKMARK_STORAGE_KEY, '1');
          else window.localStorage.removeItem(BOOKMARK_STORAGE_KEY);
        } catch {
          // Ignore storage restrictions in private browsing
        }
        syncBookmarkUI();
        pulseShader(0.5);

        if (toast) {
          toast.textContent = saved ? `Saved · ${shortcutHint}` : 'Bookmark cleared';
          toast.hidden = false;
          if (toastTimer) clearTimeout(toastTimer);
          toastTimer = setTimeout(() => {
            toast.hidden = true;
          }, 2800);
        }
      });
    }

    // Back-to-top button appears smoothly only once scrolled past 420px
    if (topBtn) {
      const syncTopVisibility = () => {
        topBtn.classList.toggle('is-visible', window.scrollY > 420);
      };
      syncTopVisibility();
      window.addEventListener('scroll', syncTopVisibility, { passive: true });
      topBtn.addEventListener('click', () => {
        window.scrollTo({ top: 0, behavior: REDUCED_MOTION ? 'auto' : 'smooth' });
      });
    }
  }

  // =========================================================================
  // GITHUB RELEASES HYDRATION (STRICT HTTPS + GITHUB HOST PINNING)
  // =========================================================================
  function formatBytes(bytes) {
    if (!bytes || typeof bytes !== 'number') return '';
    return `${(bytes / (1024 * 1024)).toFixed(1)} MB`;
  }

  function isAllowedReleaseUrl(rawUrl) {
    if (typeof rawUrl !== 'string' || !rawUrl) return false;
    try {
      const u = new URL(rawUrl);
      if (u.protocol !== 'https:') return false;
      if (u.hostname === 'github.com') {
        return u.pathname.startsWith('/Banisher2005/Banix/');
      }
      return (
        u.hostname === 'objects.githubusercontent.com' ||
        u.hostname === 'release-assets.githubusercontent.com'
      );
    } catch {
      return false;
    }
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

      const portable =
        assets.find((a) => /portable.*\.zip$/i.test(a.name || '')) ||
        assets.find((a) => /\.zip$/i.test(a.name || ''));
      const sums = assets.find((a) => /sha256sums/i.test(a.name || ''));

      document.querySelectorAll('[data-release-tag]').forEach((el) => {
        el.textContent = tag;
      });

      const ctaLabel = document.querySelector('[data-portable-cta-label]');
      if (ctaLabel) ctaLabel.textContent = `Download Banix ${tag}`;

      const cornerDl = document.querySelector('.corner-btn-download');
      if (cornerDl) {
        cornerDl.setAttribute('aria-label', `Download Banix ${tag}`);
        cornerDl.setAttribute('title', `Download Banix ${tag}`);
      }

      if (portable && isAllowedReleaseUrl(portable.browser_download_url)) {
        document.querySelectorAll('[data-portable-link]').forEach((el) => {
          el.setAttribute('href', portable.browser_download_url);
        });
        const pLabel = document.querySelector('[data-portable-label]');
        if (pLabel) pLabel.textContent = `Download Portable ZIP (${tag})`;
        const sz = formatBytes(portable.size);
        const pMeta = document.querySelector('[data-portable-meta]');
        if (pMeta) {
          pMeta.textContent = `${portable.name}${sz ? ` · ${sz}` : ''} · Windows 10/11 64-bit · portable build`;
        }
      }

      if (sums && isAllowedReleaseUrl(sums.browser_download_url)) {
        document.querySelectorAll('[data-sums-link]').forEach((el) => {
          el.setAttribute('href', sums.browser_download_url);
        });
      }

      if (isAllowedReleaseUrl(release.html_url)) {
        document.querySelectorAll('[data-release-notes-link]').forEach((el) => {
          el.setAttribute('href', release.html_url);
        });
      }
    } catch {
      // Keep static fallback links pointing to GitHub Releases /latest
    }
  }

  document.addEventListener('DOMContentLoaded', () => {
    preloadShowcaseImages();
    initNavbar();
    initRoutingBeams();
    initShowcase();
    initStage3DTilt();
    initGlowCards();
    initMagneticButtons();
    initScrollReveals();
    initShareCopy();
    initCornerBookmark();
    void hydrateLatestRelease();
  });

  window.addEventListener('banix:revealed', () => {
    runAllRefreshes();
  });
})();
