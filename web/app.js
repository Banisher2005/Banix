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
  // SHOWCASE MODE & CALLOUT DEFINITIONS (LIVE INTERACTIVE BANIX CONSOLE)
  // =========================================================================
  const SHOWCASE_MODES = {
    outputs: {
      label: 'Multi-Output',
      tabId: 'mode-tab-outputs',
      view: 'outputs',
      theme: 'dark',
      shaderEnergy: 0.24,
      hotspots: [
        {
          title: '14 Simultaneous Outputs',
          desc: 'Toggle Bluetooth earbuds, USB headsets, desk speakers, and HDMI outputs at once with independent level sliders and master linking.',
          spotlight: 'outputs-grid',
        },
        {
          title: '0-500 ms Bluetooth Sync',
          desc: 'Delay wired speakers to match Bluetooth latency so earbuds and room speakers stay phase-locked with zero echo.',
          spotlight: 'sync-delay',
        },
        {
          title: 'Windows Volume Boost',
          desc: 'Detects muted or 2% Windows speaker endpoints automatically and restores usable volume in a single click.',
          spotlight: 'win-boost',
        },
      ],
      routing: {
        badge: 'Multi-Output · 3 synced buses',
        caption:
          'Windows Audio mirrors simultaneously to A1 Bluetooth Earbuds, A2 Desk Speakers (+160 ms sync delay), and A3 USB Headset with zero echo.',
        showMixMinus: false,
      },
    },
    'mic-apps': {
      label: 'App → Mic',
      tabId: 'mode-tab-mic-apps',
      view: 'mic-apps',
      theme: 'dark',
      shaderEnergy: 0.34,
      hotspots: [
        {
          title: '48 kHz Crystal Clock',
          desc: 'Locks Virtual Mic B1 to crystal master timing so Spotify and browser music sound full-bandwidth and smooth in Discord or Valorant.',
          spotlight: 'mic-clock',
        },
        {
          title: 'One-Click App to Mic',
          desc: 'Per-process WASAPI loopback isolation sends only Spotify, YouTube, or Soundpad to your mic without leaking desktop audio.',
          spotlight: 'apps-grid',
        },
        {
          title: 'Auto-Duck + RNNoise',
          desc: 'Lowers music by -8 to -14 dB automatically the moment you talk, paired with real-time RNNoise voice clarity.',
          spotlight: 'auto-duck',
        },
      ],
      routing: {
        badge: 'App → Mic · 48 kHz Crystal Clock',
        caption:
          'Spotify / YouTube and RNNoise-cleaned Voice merge into Virtual Mic B1 with automatic -8 to -14 dB ducking whenever you speak.',
        showMixMinus: false,
      },
    },
    studio: {
      label: 'For Nerds',
      tabId: 'mode-tab-studio',
      view: 'studio',
      theme: 'dark',
      shaderEnergy: 0.3,
      hotspots: [
        {
          title: 'P1 Mix-Minus Echo Lock',
          desc: 'Hardware-blocks Discord and team chat from feeding back into Virtual Mic B1 so teammates never hear themselves echo.',
          spotlight: 'mix-minus-lock',
        },
        {
          title: '6-Channel Fader Deck',
          desc: 'Independent calibrated dB faders, Solo, Mute, and per-bus routing matrix across Mic, System, Game, Chat, Media, and Aux.',
          spotlight: 'studio-strips',
        },
        {
          title: 'Unlimited Physical Rack',
          desc: 'Add A1-A14 physical outputs in the right rack with individual delay sync, gain sliders, and master volume linking.',
          spotlight: 'studio-rack',
        },
      ],
      routing: {
        badge: 'For Nerds · 6×5 Matrix + Mix-Minus',
        caption:
          'Full studio bus routing across A1-A3 and B1 while P1 Mix-Minus hardware-blocks Discord Chat from looping into Virtual Mic B1.',
        showMixMinus: true,
      },
    },
    light: {
      label: 'Light Mode',
      tabId: 'mode-tab-light',
      view: 'outputs',
      theme: 'light',
      shaderEnergy: 0.22,
      hotspots: [
        {
          title: 'Daylight WCAG AA Theme',
          desc: 'Full frosted light surface calibrated for bright rooms with crisp WCAG AA contrast across meters, sliders, and toggles.',
          spotlight: 'light-theme',
        },
        {
          title: 'Linked Master Volume',
          desc: 'Scales every linked speaker, USB headset, and Bluetooth output together from the top-right master slider.',
          spotlight: 'master-bar',
        },
        {
          title: 'One-Click Mic Copy',
          desc: 'Copies the exact VB-Cable virtual microphone name from the bottom dock so you can pick it immediately in Discord or Valorant.',
          spotlight: 'mic-dock',
        },
      ],
      routing: {
        badge: 'Daylight Theme · Master Linked',
        caption:
          'Linked Master Volume scales A1 Bluetooth Earbuds, A2 Desk Speakers (+160 ms), and A3 USB Headset together in one daylight console.',
        showMixMinus: false,
      },
    },
  };

  // =========================================================================
  // LIVE INTERACTIVE BANIX APP STATE (SHARED WITH SIGNAL GRAPH & METERS)
  // =========================================================================
  const BANIX_STATE = {
    view: 'outputs',
    theme: 'dark',
    standby: false,
    masterDb: 0,
    muteAll: false,
    devices: {
      'dev-bt': {
        name: 'OnePlus Nord Buds 3 (Bluetooth)',
        enabled: true,
        vol: 85,
        volMode: 'pct',
        muted: false,
        linked: true,
        delay: 0,
      },
      'dev-usb': {
        name: 'HyperX Cloud III Wireless (USB)',
        enabled: true,
        vol: 85,
        volMode: 'db',
        muted: false,
        linked: true,
        delay: 0,
      },
      'dev-speakers': {
        name: 'Realtek Desk Speakers (3.5mm)',
        enabled: true,
        vol: 85,
        volMode: 'db',
        muted: false,
        linked: true,
        delay: 160,
      },
      'dev-hdmi': {
        name: 'LG UltraGear HDMI Audio',
        enabled: false,
        vol: 80,
        volMode: 'db',
        muted: false,
        linked: true,
        delay: 0,
      },
    },
    mic: {
      clarity: true,
      hearMyself: false,
      muted: false,
      autoDuck: true,
      duckDb: -10,
      balance: 50,
    },
    apps: {
      spotify: { name: 'Spotify', live: true, db: -6 },
      youtube: { name: 'YouTube - Brave', live: true, db: 0 },
      soundpad: { name: 'Soundpad', live: false, db: -2 },
    },
    strips: {
      mic: { gain: 0, solo: false, muted: false, buses: { a1: false, a2: false, a3: false, b1: true } },
      system: { gain: 0, solo: false, muted: false, buses: { a1: true, a2: true, a3: true, b1: false } },
      game: { gain: -2, solo: false, muted: false, buses: { a1: true, a2: true, a3: false, b1: false } },
      chat: { gain: 0, solo: false, muted: false, buses: { a1: true, a2: false, a3: false, b1: false } },
      media: { gain: -6, solo: false, muted: false, buses: { a1: true, a2: false, a3: false, b1: true } },
    },
    graphExtras: {
      apps: false,
      mic: false,
      chat: false,
      b1: false,
      windowsInMicMode: false,
      speakersInMicMode: false,
      usbInMicMode: false,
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

  let syncAppToOuterMode = () => {};
  let syncOuterTabsFromApp = () => {};
  let refreshAppFromGraph = () => {};
  let notifyAppToast = () => {};
  let flashMixMinusBeam = () => {};
  let spotlightAppFeature = () => {};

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
  // LIVE ANIMATED AUDIO-ROUTING BEAM DIAGRAM (SYNCED WITH INTERACTIVE APP)
  // =========================================================================
  let updateRoutingMode = () => {};

  function buildLiveRoutingState(modeKey) {
    const cfg = SHOWCASE_MODES[modeKey] || SHOWCASE_MODES.outputs;
    const standby = BANIX_STATE.standby;
    const dBt = BANIX_STATE.devices['dev-bt'];
    const dSpk = BANIX_STATE.devices['dev-speakers'];
    const dUsb = BANIX_STATE.devices['dev-usb'];
    const dHdmi = BANIX_STATE.devices['dev-hdmi'];

    const btLive = !standby && !BANIX_STATE.muteAll && dBt.enabled && !dBt.muted;
    const spkLive = !standby && !BANIX_STATE.muteAll && dSpk.enabled && !dSpk.muted;
    const usbLive = !standby && !BANIX_STATE.muteAll && dUsb.enabled && !dUsb.muted;
    const hdmiLive = !standby && !BANIX_STATE.muteAll && dHdmi.enabled && !dHdmi.muted;
    const enabledCount =
      (dBt.enabled ? 1 : 0) +
      (dUsb.enabled ? 1 : 0) +
      (dSpk.enabled ? 1 : 0) +
      (dHdmi.enabled ? 1 : 0);

    const nodes = {};
    const inLinks = [];
    const outLinks = [];
    let badge = cfg.routing.badge;
    let caption = cfg.routing.caption;
    let showMixMinus = Boolean(cfg.routing.showMixMinus);

    const liveApps = Object.values(BANIX_STATE.apps).filter((a) => a.live);
    const gx = BANIX_STATE.graphExtras;

    if (modeKey === 'outputs' || modeKey === 'light') {
      const primaryTone = modeKey === 'light' ? 'cyan' : 'indigo';
      const activeCls = modeKey === 'light' ? 'is-active-cyan' : 'is-active';
      const anyOut = btLive || spkLive || usbLive || hdmiLive;

      if (anyOut) {
        nodes['src-windows'] = activeCls;
        inLinks.push({ from: 'src-windows', tone: primaryTone, active: true });
      }
      if (!standby && gx.apps && liveApps.length > 0) {
        nodes['src-apps'] = 'is-active-cyan';
        inLinks.push({ from: 'src-apps', tone: 'cyan', active: true });
      }
      if (!standby && gx.mic && !BANIX_STATE.mic.muted) {
        nodes['src-mic'] = 'is-active-emerald';
        inLinks.push({ from: 'src-mic', tone: 'emerald', active: true });
      }
      if (!standby && gx.chat) {
        nodes['src-chat'] = 'is-blocked-rose';
        inLinks.push({ from: 'src-chat', tone: 'indigo', active: true });
        showMixMinus = true;
      }

      if (btLive) {
        nodes['out-bt'] = activeCls;
        outLinks.push({ to: 'out-bt', tone: primaryTone, active: true });
      }
      if (spkLive) {
        nodes['out-speakers'] = 'is-active-cyan';
        outLinks.push({ to: 'out-speakers', tone: 'cyan', active: true });
      }
      if (usbLive) {
        nodes['out-usb'] = activeCls;
        outLinks.push({ to: 'out-usb', tone: primaryTone, active: true });
      }
      if (!standby && (gx.b1 || (gx.apps && liveApps.length > 0) || (gx.mic && !BANIX_STATE.mic.muted))) {
        nodes['out-b1'] = 'is-active-emerald';
        outLinks.push({ to: 'out-b1', tone: 'emerald', active: true });
      }

      if (standby) {
        badge = 'Standby · Windows audio direct';
        caption = 'Banix engine is paused in Standby. Click the center Banix Engine hub to resume routing.';
      } else if (BANIX_STATE.muteAll) {
        badge = 'Muted · All outputs silenced';
        caption = 'Master Mute All is engaged. Click Windows Audio or Unmute All above to restore playback.';
      } else {
        const activeOutCount = (btLive ? 1 : 0) + (spkLive ? 1 : 0) + (usbLive ? 1 : 0) + (hdmiLive ? 1 : 0);
        const hasB1 = Boolean(nodes['out-b1']);
        badge =
          modeKey === 'light'
            ? `Daylight Theme · ${activeOutCount} active bus${activeOutCount === 1 ? '' : 'es'}${hasB1 ? ' + B1' : ''}`
            : `Multi-Output · ${activeOutCount} active bus${activeOutCount === 1 ? '' : 'es'}${hasB1 ? ' + B1' : ''}`;
        caption = `Windows Audio mirrors across ${activeOutCount} active output${activeOutCount === 1 ? '' : 's'} with Desk Speakers synced at +${dSpk.delay} ms${hasB1 ? ', plus Virtual Mic B1 live' : ''}.`;
      }
    } else if (modeKey === 'mic-apps') {
      const appsLive = !standby && liveApps.length > 0;
      const micLive = !standby && !BANIX_STATE.mic.muted;

      if (!standby && gx.windowsInMicMode && !BANIX_STATE.muteAll) {
        nodes['src-windows'] = 'is-active';
        inLinks.push({ from: 'src-windows', tone: 'indigo', active: true });
      }
      if (appsLive) {
        nodes['src-apps'] = 'is-active-cyan';
        inLinks.push({ from: 'src-apps', tone: 'cyan', active: true });
      }
      if (micLive) {
        nodes['src-mic'] = 'is-active-emerald';
        inLinks.push({ from: 'src-mic', tone: 'emerald', active: true });
      }
      if (!standby && gx.chat) {
        nodes['src-chat'] = 'is-blocked-rose';
        inLinks.push({ from: 'src-chat', tone: 'indigo', active: true });
        showMixMinus = true;
      }
      if (appsLive || micLive) {
        nodes['out-b1'] = 'is-active-emerald';
        outLinks.push({ to: 'out-b1', tone: 'emerald', active: true });
      }
      if (btLive) {
        nodes['out-bt'] = 'is-active';
        outLinks.push({ to: 'out-bt', tone: 'indigo', active: true });
      }
      if (spkLive && gx.speakersInMicMode) {
        nodes['out-speakers'] = 'is-active-cyan';
        outLinks.push({ to: 'out-speakers', tone: 'cyan', active: true });
      }
      if (usbLive && gx.usbInMicMode) {
        nodes['out-usb'] = 'is-active';
        outLinks.push({ to: 'out-usb', tone: 'indigo', active: true });
      }

      if (standby) {
        badge = 'Standby · Virtual mic bypassed';
        caption = 'Banix engine is paused in Standby. Click the center Banix Engine hub to resume App to Mic routing.';
      } else {
        const duckLabel = BANIX_STATE.mic.autoDuck ? `Auto-Duck ${BANIX_STATE.mic.duckDb} dB` : 'Auto-Duck off';
        badge = `App → Mic · ${liveApps.length} live · ${BANIX_STATE.mic.muted ? 'Mic muted' : '48 kHz Crystal Clock'}`;
        caption = `${liveApps.length > 0 ? liveApps.map((a) => a.name).join(' + ') : 'No apps'} ${
          micLive ? '+ RNNoise Voice' : '(Mic muted)'
        } routed into Virtual Mic B1 (${duckLabel}).`;
      }
    } else {
      // Studio / For Nerds
      const strips = BANIX_STATE.strips;
      const anySolo = Object.values(strips).some((s) => s.solo);
      const isStripAudible = (s) => !standby && !s.muted && (!anySolo || s.solo);

      const sysAud = isStripAudible(strips.system) || isStripAudible(strips.game);
      const medAud = isStripAudible(strips.media);
      const micAud = isStripAudible(strips.mic);
      const chatAud = isStripAudible(strips.chat);

      const busHasSignal = (busKey) =>
        Object.values(strips).some((s) => isStripAudible(s) && s.buses[busKey]);

      if (sysAud) {
        nodes['src-windows'] = 'is-active';
        inLinks.push({ from: 'src-windows', tone: 'indigo', active: true });
      }
      if (medAud) {
        nodes['src-apps'] = 'is-active-cyan';
        inLinks.push({ from: 'src-apps', tone: 'cyan', active: true });
      }
      if (micAud) {
        nodes['src-mic'] = 'is-active-emerald';
        inLinks.push({ from: 'src-mic', tone: 'emerald', active: true });
      }
      nodes['src-chat'] = chatAud ? 'is-blocked-rose' : '';
      if (chatAud) {
        inLinks.push({ from: 'src-chat', tone: 'indigo', active: true });
      }

      if (btLive && busHasSignal('a1')) {
        nodes['out-bt'] = 'is-active';
        outLinks.push({ to: 'out-bt', tone: 'indigo', active: true });
      }
      if (usbLive && busHasSignal('a2')) {
        nodes['out-usb'] = 'is-active';
        outLinks.push({ to: 'out-usb', tone: 'indigo', active: true });
      }
      if (spkLive && busHasSignal('a3')) {
        nodes['out-speakers'] = 'is-active-cyan';
        outLinks.push({ to: 'out-speakers', tone: 'cyan', active: true });
      }
      if (!standby && busHasSignal('b1')) {
        nodes['out-b1'] = 'is-active-emerald';
        outLinks.push({ to: 'out-b1', tone: 'emerald', active: true });
      }

      showMixMinus = true;
      badge = standby
        ? 'Standby · Matrix bypassed'
        : anySolo
          ? 'For Nerds · Solo Active + Mix-Minus'
          : 'For Nerds · 6×5 Matrix + Mix-Minus';
    }

    return { badge, caption, showMixMinus, nodes, inLinks, outLinks };
  }

  function initRoutingBeams() {
    const card = document.getElementById('routing-beam');
    const stage = card ? card.querySelector('[data-routing-stage]') : null;
    const svg = card ? card.querySelector('[data-routing-svg]') : null;
    const pathsGroup = card ? card.querySelector('[data-routing-paths]') : null;
    const modeLabel = card ? card.querySelector('[data-beam-mode-label]') : null;
    const beamLed = card ? card.querySelector('[data-beam-led]') : null;
    const mixMinusBadge = card ? card.querySelector('[data-beam-mixminus]') : null;
    const captionEl = card ? card.querySelector('[data-beam-caption]') : null;
    const speakerNodeName = card ? card.querySelector('[data-node="out-speakers"] .node-name') : null;
    const hubMetaEl = card ? card.querySelector('[data-hub-meta]') : null;

    if (!card || !stage || !svg || !pathsGroup) return;

    const SVG_NS = 'http://www.w3.org/2000/svg';
    let activeModeKey = 'outputs';
    let mixMinusFlashTimer = null;
    let hoveredNodeKey = null;
    let customCaption = '';
    let customCaptionTimer = null;

    function setTemporaryCaption(text) {
      customCaption = text;
      if (captionEl) captionEl.textContent = text;
      if (customCaptionTimer) clearTimeout(customCaptionTimer);
      customCaptionTimer = setTimeout(() => {
        customCaption = '';
        renderDiagram(false);
      }, 3200);
    }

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

    function renderDiagram(forceMixMinus = false) {
      const rt = buildLiveRoutingState(activeModeKey);
      const showMixMinus = rt.showMixMinus || forceMixMinus;

      if (speakerNodeName) {
        const delayMs = BANIX_STATE.devices['dev-speakers'].delay;
        speakerNodeName.textContent = `Desk Speakers +${delayMs}ms (A2)`;
      }

      card.setAttribute('data-routing-mode', activeModeKey);
      if (modeLabel) modeLabel.textContent = rt.badge;
      if (beamLed) {
        beamLed.classList.toggle('led-emerald', !BANIX_STATE.standby);
        beamLed.classList.toggle('led-amber', BANIX_STATE.standby);
      }
      if (mixMinusBadge) mixMinusBadge.hidden = !showMixMinus;
      if (captionEl) captionEl.textContent = customCaption || rt.caption;

      const hubEl = stage.querySelector('[data-node="hub-banix"]');
      if (hubEl) {
        hubEl.classList.toggle('is-standby', BANIX_STATE.standby);
        hubEl.setAttribute('aria-pressed', String(!BANIX_STATE.standby));
      }
      if (hubMetaEl) {
        hubMetaEl.textContent = BANIX_STATE.standby
          ? 'Standby · Click to resume'
          : '48.0 kHz · 0 RT allocs';
      }

      stage.querySelectorAll('[data-node]').forEach((nodeEl) => {
        const key = nodeEl.getAttribute('data-node');
        if (key === 'hub-banix') return;
        nodeEl.classList.remove('is-active', 'is-active-cyan', 'is-active-emerald', 'is-blocked-rose');
        const cls = rt.nodes[key];
        const isOn = Boolean(cls);
        if (cls) nodeEl.classList.add(cls);
        nodeEl.setAttribute('aria-pressed', String(isOn));
        const pill = nodeEl.querySelector('[data-node-state]');
        if (pill) {
          if (cls === 'is-blocked-rose') pill.textContent = 'GUARD';
          else if (isOn) pill.textContent = key.startsWith('src-') ? 'LIVE' : 'ON';
          else pill.textContent = key === 'src-chat' ? 'SAFE' : 'OFF';
        }
      });

      const stageRect = stage.getBoundingClientRect();
      if (stageRect.width < 10 || stageRect.height < 10) return;

      svg.setAttribute('viewBox', `0 0 ${stageRect.width.toFixed(1)} ${stageRect.height.toFixed(1)}`);
      pathsGroup.textContent = '';

      if (!hubEl) return;
      const hubRect = elRectRelative(hubEl, stageRect);
      const isVertical = window.innerWidth <= 760;

      const activeInMap = new Map(rt.inLinks.map((l) => [l.from, l]));
      const activeOutMap = new Map(rt.outLinks.map((l) => [l.to, l]));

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
        const isHoverFocus = hoveredNodeKey === srcKey || hoveredNodeKey === 'hub-banix';
        const isHoverDim = Boolean(hoveredNodeKey) && !isHoverFocus;

        if (link && link.active) {
          appendPath(
            d,
            `rt-rail rt-rail-active-${link.tone}${isHoverFocus ? ' is-highlighted' : ''}${isHoverDim ? ' is-dimmed' : ''}`,
          );
          if (!REDUCED_MOTION) {
            const speedCls = idx % 2 === 0 ? 'rt-packet' : 'rt-packet rt-packet-alt';
            appendPath(
              d,
              `${speedCls}${isHoverFocus ? ' is-highlighted' : ''}${isHoverDim ? ' is-dimmed' : ''}`,
              `rt-grad-${link.tone}`,
            );
          }
        } else {
          appendPath(d, `rt-rail${isHoverFocus ? ' is-highlighted' : ''}${isHoverDim ? ' is-dimmed' : ''}`);
        }
      });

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
        const isHoverFocus = hoveredNodeKey === outKey || hoveredNodeKey === 'hub-banix';
        const isHoverDim = Boolean(hoveredNodeKey) && !isHoverFocus;

        if (link && link.active) {
          appendPath(
            d,
            `rt-rail rt-rail-active-${link.tone}${isHoverFocus ? ' is-highlighted' : ''}${isHoverDim ? ' is-dimmed' : ''}`,
          );
          if (!REDUCED_MOTION) {
            const speedCls = idx % 2 === 0 ? 'rt-packet rt-packet-fast' : 'rt-packet rt-packet-alt';
            appendPath(
              d,
              `${speedCls}${isHoverFocus ? ' is-highlighted' : ''}${isHoverDim ? ' is-dimmed' : ''}`,
              `rt-grad-${link.tone}`,
            );
          }
        } else {
          appendPath(d, `rt-rail${isHoverFocus ? ' is-highlighted' : ''}${isHoverDim ? ' is-dimmed' : ''}`);
        }
      });

      if (showMixMinus) {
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

    function handleGraphNodeClick(nodeKey) {
      const gx = BANIX_STATE.graphExtras;

      if (nodeKey === 'hub-banix') {
        BANIX_STATE.standby = !BANIX_STATE.standby;
        refreshAppFromGraph();
        const msg = BANIX_STATE.standby
          ? 'Banix engine paused in Standby - Windows audio direct'
          : 'Banix C++20 Engine active - 48.0 kHz routing live';
        setTemporaryCaption(msg);
        notifyAppToast(msg, BANIX_STATE.standby ? 'amber' : 'emerald');
        pulseShader(0.58);
        return;
      }

      // Clicking any source/output while in Standby wakes the engine automatically
      if (BANIX_STATE.standby) {
        BANIX_STATE.standby = false;
      }

      if (nodeKey === 'src-windows') {
        if (activeModeKey === 'studio') {
          BANIX_STATE.strips.system.muted = !BANIX_STATE.strips.system.muted;
          BANIX_STATE.strips.game.muted = BANIX_STATE.strips.system.muted;
          const off = BANIX_STATE.strips.system.muted;
          setTemporaryCaption(off ? 'Windows System & Game strips muted.' : 'Windows System & Game strips live.');
          notifyAppToast(off ? 'Muted Windows System audio' : 'Unmuted Windows System audio', off ? 'amber' : 'emerald');
        } else if (activeModeKey === 'mic-apps') {
          gx.windowsInMicMode = !gx.windowsInMicMode;
          setTemporaryCaption(
            gx.windowsInMicMode
              ? 'Windows Audio loopback active alongside Virtual Mic B1.'
              : 'Windows Audio loopback hidden from Mic & Apps focus.',
          );
        } else {
          BANIX_STATE.muteAll = !BANIX_STATE.muteAll;
          setTemporaryCaption(
            BANIX_STATE.muteAll
              ? 'Windows Audio muted across all physical outputs.'
              : 'Windows Audio mirroring live across enabled outputs.',
          );
          notifyAppToast(BANIX_STATE.muteAll ? 'Muted all physical outputs' : 'Unmuted all outputs', BANIX_STATE.muteAll ? 'amber' : 'emerald');
        }
        refreshAppFromGraph();
        pulseShader(0.45);
        return;
      }

      if (nodeKey === 'src-apps') {
        if (activeModeKey === 'studio') {
          BANIX_STATE.strips.media.muted = !BANIX_STATE.strips.media.muted;
          const live = !BANIX_STATE.strips.media.muted;
          setTemporaryCaption(live ? 'Media strip (Spotify / YouTube) unmuted.' : 'Media strip muted.');
          notifyAppToast(live ? 'Spotify / YouTube unmuted' : 'Spotify / YouTube muted', live ? 'emerald' : 'amber');
        } else if (activeModeKey === 'mic-apps') {
          const anyLive = Object.values(BANIX_STATE.apps).some((a) => a.live);
          BANIX_STATE.apps.spotify.live = !anyLive;
          BANIX_STATE.apps.youtube.live = !anyLive;
          if (anyLive) BANIX_STATE.apps.soundpad.live = false;
          setTemporaryCaption(
            !anyLive
              ? 'Spotify and YouTube routed straight into Virtual Mic B1.'
              : 'Stopped app-to-mic capture for Spotify and YouTube.',
          );
          notifyAppToast(!anyLive ? 'Spotify & YouTube live on mic' : 'Stopped all apps on virtual mic', !anyLive ? 'emerald' : 'rose');
        } else {
          gx.apps = !gx.apps;
          if (gx.apps) {
            BANIX_STATE.apps.spotify.live = true;
            gx.b1 = true;
          }
          setTemporaryCaption(
            gx.apps
              ? 'Spotify / YouTube isolated via Per-Process PID and routed to Virtual Mic B1.'
              : 'Disconnected Spotify / YouTube per-process mic send.',
          );
          notifyAppToast(gx.apps ? 'Spotify / YouTube routed to B1' : 'App-to-Mic send turned off', gx.apps ? 'emerald' : 'amber');
        }
        refreshAppFromGraph();
        pulseShader(0.52);
        return;
      }

      if (nodeKey === 'src-mic') {
        if (activeModeKey === 'studio') {
          BANIX_STATE.strips.mic.muted = !BANIX_STATE.strips.mic.muted;
          BANIX_STATE.mic.muted = BANIX_STATE.strips.mic.muted;
        } else if (activeModeKey === 'mic-apps') {
          BANIX_STATE.mic.muted = !BANIX_STATE.mic.muted;
          BANIX_STATE.strips.mic.muted = BANIX_STATE.mic.muted;
        } else {
          gx.mic = !gx.mic;
          BANIX_STATE.mic.muted = !gx.mic;
          if (gx.mic) gx.b1 = true;
        }
        const live = !BANIX_STATE.mic.muted && (activeModeKey !== 'outputs' && activeModeKey !== 'light' ? true : gx.mic);
        setTemporaryCaption(
          live
            ? 'Your Mic (RNNoise + Gate + Limiter) live into Virtual Mic B1.'
            : 'Microphone muted on Virtual Mic B1.',
        );
        notifyAppToast(live ? 'Microphone unmuted (RNNoise active)' : 'Microphone muted', live ? 'emerald' : 'amber');
        refreshAppFromGraph();
        pulseShader(0.45);
        return;
      }

      if (nodeKey === 'src-chat') {
        if (activeModeKey === 'studio') {
          BANIX_STATE.strips.chat.muted = !BANIX_STATE.strips.chat.muted;
        } else {
          gx.chat = !gx.chat;
        }
        refreshAppFromGraph();
        flashMixMinusBeam();
        setTemporaryCaption('P1 Mix-Minus keeps Discord Chat in your headphones while hardware-blocking Chat -> Virtual Mic B1.');
        notifyAppToast('P1 Mix-Minus blocks Chat -> B1 to stop teammate echo', 'rose');
        pulseShader(0.55);
        return;
      }

      if (nodeKey === 'out-bt' || nodeKey === 'out-speakers' || nodeKey === 'out-usb') {
        const devKey = nodeKey === 'out-bt' ? 'dev-bt' : nodeKey === 'out-speakers' ? 'dev-speakers' : 'dev-usb';
        const dev = BANIX_STATE.devices[devKey];
        if (activeModeKey === 'mic-apps' && nodeKey === 'out-speakers') {
          gx.speakersInMicMode = !gx.speakersInMicMode;
          dev.enabled = gx.speakersInMicMode;
        } else if (activeModeKey === 'mic-apps' && nodeKey === 'out-usb') {
          gx.usbInMicMode = !gx.usbInMicMode;
          dev.enabled = gx.usbInMicMode;
        } else {
          dev.enabled = !dev.enabled;
          if (dev.enabled) dev.muted = false;
          if (BANIX_STATE.muteAll && dev.enabled) BANIX_STATE.muteAll = false;
        }
        refreshAppFromGraph();
        setTemporaryCaption(
          dev.enabled
            ? `${dev.name} enabled (${devKey === 'dev-speakers' ? `+${dev.delay} ms sync` : '48.0 kHz live'}).`
            : `${dev.name} disconnected from multi-output bus.`,
        );
        notifyAppToast(`${dev.enabled ? 'Enabled' : 'Disabled'} ${dev.name}`, dev.enabled ? 'emerald' : 'amber');
        pulseShader(0.48);
        return;
      }

      if (nodeKey === 'out-b1') {
        if (activeModeKey === 'studio') {
          const anyToB1 = BANIX_STATE.strips.mic.buses.b1 || BANIX_STATE.strips.media.buses.b1;
          BANIX_STATE.strips.mic.buses.b1 = !anyToB1;
          BANIX_STATE.strips.media.buses.b1 = !anyToB1;
          setTemporaryCaption(
            !anyToB1
              ? 'Virtual Mic B1 live (Mic + Media routed, Chat Mix-Minus locked).'
              : 'Virtual Mic B1 sends cleared.',
          );
          notifyAppToast(!anyToB1 ? 'Virtual Mic B1 active' : 'Virtual Mic B1 silenced', !anyToB1 ? 'emerald' : 'amber');
        } else if (activeModeKey === 'mic-apps') {
          const anyB1 = !BANIX_STATE.mic.muted || Object.values(BANIX_STATE.apps).some((a) => a.live);
          if (anyB1) {
            BANIX_STATE.mic.muted = true;
            Object.values(BANIX_STATE.apps).forEach((a) => {
              a.live = false;
            });
            setTemporaryCaption('Virtual Mic B1 silenced (Mic muted and all apps stopped).');
            notifyAppToast('Virtual Mic B1 silenced', 'rose');
          } else {
            BANIX_STATE.mic.muted = false;
            BANIX_STATE.apps.spotify.live = true;
            setTemporaryCaption('Virtual Mic B1 live with RNNoise Voice + Spotify.');
            notifyAppToast('Virtual Mic B1 live (48 kHz Crystal Clock)', 'emerald');
          }
        } else {
          const nextOn = !(gx.b1 || gx.apps || gx.mic);
          gx.b1 = nextOn;
          gx.apps = nextOn;
          gx.mic = nextOn;
          BANIX_STATE.mic.muted = !nextOn;
          BANIX_STATE.apps.spotify.live = nextOn;
          setTemporaryCaption(
            nextOn
              ? 'Virtual Mic B1 activated with Spotify + RNNoise Voice on Crystal Direct Clock.'
              : 'Virtual Mic B1 broadcast paused.',
          );
          notifyAppToast(nextOn ? 'Virtual Mic B1 live' : 'Virtual Mic B1 paused', nextOn ? 'emerald' : 'amber');
        }
        refreshAppFromGraph();
        pulseShader(0.55);
      }
    }

    stage.querySelectorAll('[data-node]').forEach((nodeEl) => {
      const key = nodeEl.getAttribute('data-node');
      if (!key) return;
      nodeEl.addEventListener('click', () => handleGraphNodeClick(key));
      nodeEl.addEventListener('pointerenter', () => {
        if (COARSE_POINTER) return;
        hoveredNodeKey = key;
        renderDiagram(false);
      });
      nodeEl.addEventListener('pointerleave', () => {
        if (hoveredNodeKey === key) {
          hoveredNodeKey = null;
          renderDiagram(false);
        }
      });
    });

    updateRoutingMode = (modeKey) => {
      if (modeKey && SHOWCASE_MODES[modeKey]) {
        if (modeKey !== activeModeKey) {
          BANIX_STATE.graphExtras.apps = false;
          BANIX_STATE.graphExtras.mic = false;
          BANIX_STATE.graphExtras.chat = false;
          BANIX_STATE.graphExtras.b1 = false;
          BANIX_STATE.graphExtras.windowsInMicMode = false;
          BANIX_STATE.graphExtras.speakersInMicMode = false;
          BANIX_STATE.graphExtras.usbInMicMode = false;
          customCaption = '';
        }
        activeModeKey = modeKey;
      }
      renderDiagram(false);
    };

    flashMixMinusBeam = () => {
      renderDiagram(true);
      if (mixMinusBadge) {
        mixMinusBadge.classList.remove('is-mixminus-flash');
        void mixMinusBadge.offsetWidth;
        mixMinusBadge.classList.add('is-mixminus-flash');
      }
      if (mixMinusFlashTimer) clearTimeout(mixMinusFlashTimer);
      mixMinusFlashTimer = setTimeout(() => {
        if (mixMinusBadge) mixMinusBadge.classList.remove('is-mixminus-flash');
        renderDiagram(false);
      }, 2200);
    };

    renderDiagram(false);
    window.addEventListener('resize', () => renderDiagram(false), { passive: true });
    if (typeof ResizeObserver !== 'undefined') {
      const ro = new ResizeObserver(() => renderDiagram(false));
      ro.observe(stage);
    }
    if (document.fonts && document.fonts.ready) {
      document.fonts.ready.then(() => renderDiagram(false));
    }
    registerRefresh(() => renderDiagram(false));
  }

  // =========================================================================
  // INTERACTIVE BANIX v1.0.0 DESKTOP CONSOLE CONTROLLER + 30 FPS METER LOOP
  // =========================================================================
  function initBanixInteractiveApp() {
    const shell = document.querySelector('[data-bapp-shell]');
    const showcaseSection = document.getElementById('showcase');
    if (!shell) return;

    const views = Array.from(shell.querySelectorAll('[data-bapp-view]'));
    const innerTabs = Array.from(shell.querySelectorAll('[data-bapp-tab]'));
    const outputsBadge = shell.querySelector('[data-bapp-outputs-badge]');
    const liveBadge = shell.querySelector('[data-bapp-live-badge]');
    const daemonPill = shell.querySelector('[data-bapp-daemon-pill]');
    const daemonText = shell.querySelector('[data-bapp-daemon-text]');
    const standbyBtn = shell.querySelector('[data-bapp-standby-btn]');
    const standbyLabel = shell.querySelector('[data-bapp-standby-label]');
    const standbyBanner = shell.querySelector('[data-bapp-standby-banner]');
    const resumeBtn = shell.querySelector('[data-bapp-resume-btn]');
    const themeToggle = shell.querySelector('[data-bapp-theme-toggle]');

    const toastEl = shell.querySelector('[data-bapp-toast]');
    const toastTextEl = shell.querySelector('[data-bapp-toast-text]');
    let toastTimer = null;

    function showToast(message, tone = 'emerald') {
      if (!toastEl || !toastTextEl) return;
      toastTextEl.textContent = message;
      toastEl.classList.remove('is-amber', 'is-rose');
      if (tone === 'amber') toastEl.classList.add('is-amber');
      else if (tone === 'rose') toastEl.classList.add('is-rose');
      toastEl.hidden = false;
      if (toastTimer) clearTimeout(toastTimer);
      toastTimer = setTimeout(() => {
        toastEl.hidden = true;
      }, 2200);
    }

    function updateRangeFill(input) {
      if (!input) return;
      const min = Number(input.min || 0);
      const max = Number(input.max || 100);
      const val = Number(input.value || 0);
      const pct = max > min ? ((val - min) / (max - min)) * 100 : 0;
      input.style.setProperty('--pct', `${Math.max(0, Math.min(100, pct)).toFixed(1)}%`);
    }

    shell.querySelectorAll('.bapp-range').forEach(updateRangeFill);

    function formatDb(val) {
      const n = Number(val);
      return `${n > 0 ? '+' : ''}${n.toFixed(1)} dB`;
    }

    function volToDbString(vol) {
      if (vol <= 0) return '-inf dB';
      const db = ((vol - 85) / 85) * 24;
      const clamped = Math.max(-36, Math.min(6, db));
      return `${clamped > 0.05 ? '+' : ''}${Math.abs(clamped) < 0.05 ? '0.0' : clamped.toFixed(1)} dB`;
    }

    // Build all segmented horizontal & vertical LED meters + 24-bar VoiceMeterBar
    const ledMeters = new Map();
    shell.querySelectorAll('[data-led-meter]').forEach((bar) => {
      const key = bar.getAttribute('data-led-meter');
      const count = Number(bar.getAttribute('data-led-count')) || 20;
      const segs = [];
      for (let i = 0; i < count; i++) {
        const seg = document.createElement('span');
        const ratio = (i + 1) / count;
        seg.className = `bapp-led-seg ${ratio > 0.88 ? 'is-red' : ratio > 0.72 ? 'is-amber' : 'is-green'}`;
        bar.appendChild(seg);
        segs.push(seg);
      }
      ledMeters.set(key, segs);
    });

    const vMeters = new Map();
    shell.querySelectorAll('[data-vmeter]').forEach((bar) => {
      const key = bar.getAttribute('data-vmeter');
      const count = Number(bar.getAttribute('data-led-count')) || 16;
      const segs = [];
      for (let i = 0; i < count; i++) {
        const seg = document.createElement('span');
        const ratio = (i + 1) / count;
        seg.className = `bapp-led-seg ${ratio > 0.86 ? 'is-red' : ratio > 0.7 ? 'is-amber' : 'is-green'}`;
        bar.appendChild(seg);
        segs.push(seg);
      }
      vMeters.set(key, segs);
    });

    const voiceMeterWrap = shell.querySelector('[data-voice-meter]');
    const voiceRailFill = shell.querySelector('[data-voice-rail]');
    const voiceBars = [];
    if (voiceMeterWrap) {
      for (let i = 0; i < 24; i++) {
        const bar = document.createElement('span');
        bar.className = 'bapp-voice-bar vl-1';
        voiceMeterWrap.appendChild(bar);
        voiceBars.push(bar);
      }
    }

    // Spotlight target ring triggered by docked Feature Callout pills
    let spotlightTimer = null;
    spotlightAppFeature = (key) => {
      shell.querySelectorAll('.is-spotlight-target').forEach((el) => {
        el.classList.remove('is-spotlight-target');
      });
      if (!key) return;
      const target = shell.querySelector(`[data-spotlight="${key}"]`);
      if (!target) return;
      void target.offsetWidth;
      target.classList.add('is-spotlight-target');
      if (spotlightTimer) clearTimeout(spotlightTimer);
      spotlightTimer = setTimeout(() => {
        target.classList.remove('is-spotlight-target');
      }, 1750);
    };

    // Sync full UI from BANIX_STATE
    function renderAppUI() {
      shell.setAttribute('data-bapp-theme', BANIX_STATE.theme);
      shell.classList.toggle('is-standby', BANIX_STATE.standby);

      if (themeToggle) {
        const isLight = BANIX_STATE.theme === 'light';
        themeToggle.setAttribute('aria-pressed', String(isLight));
        themeToggle.setAttribute(
          'aria-label',
          isLight ? 'Switch to Dark Obsidian Mode' : 'Switch to Daylight Light Mode',
        );
      }

      if (daemonPill && daemonText) {
        daemonPill.classList.toggle('bapp-pill-emerald', !BANIX_STATE.standby);
        daemonPill.classList.toggle('bapp-pill-amber', BANIX_STATE.standby);
        daemonText.textContent = BANIX_STATE.standby ? 'standby' : 'banixd online';
      }
      if (standbyBtn && standbyLabel) {
        standbyBtn.classList.toggle('is-standby', BANIX_STATE.standby);
        standbyBtn.setAttribute('aria-pressed', String(BANIX_STATE.standby));
        standbyLabel.textContent = BANIX_STATE.standby ? 'Standby' : 'Back to normal';
      }
      if (standbyBanner) {
        standbyBanner.hidden = !BANIX_STATE.standby;
      }

      // Views & inner topbar tabs
      views.forEach((v) => {
        const match = v.getAttribute('data-bapp-view') === BANIX_STATE.view;
        v.hidden = !match;
        v.classList.toggle('is-active', match);
      });
      innerTabs.forEach((t) => {
        const match = t.getAttribute('data-bapp-tab') === BANIX_STATE.view;
        t.classList.toggle('is-active', match);
        t.setAttribute('aria-selected', String(match));
      });

      // Outputs counts & Master bar
      const enabledCount = Object.values(BANIX_STATE.devices).filter((d) => d.enabled).length;
      if (outputsBadge) outputsBadge.textContent = String(enabledCount);

      const activeCountEl = shell.querySelector('[data-bapp-active-count]');
      const activeSubEl = shell.querySelector('[data-bapp-active-sub]');
      if (activeCountEl) activeCountEl.textContent = `${enabledCount} active`;
      if (activeSubEl) {
        activeSubEl.textContent =
          enabledCount === 0
            ? 'No active outputs selected'
            : `Streaming simultaneously to ${enabledCount} output${enabledCount === 1 ? '' : 's'}`;
      }

      const masterReadout = shell.querySelector('[data-bapp-master-readout]');
      const masterSlider = shell.querySelector('[data-bapp-master-slider]');
      if (masterReadout) {
        masterReadout.textContent = BANIX_STATE.muteAll ? 'Muted' : formatDb(BANIX_STATE.masterDb);
      }
      if (masterSlider) {
        masterSlider.value = String(BANIX_STATE.masterDb);
        updateRangeFill(masterSlider);
      }

      const muteAllBtn = shell.querySelector('[data-bapp-mute-all]');
      const muteAllLbl = shell.querySelector('[data-bapp-mute-all-label]');
      if (muteAllBtn) {
        muteAllBtn.classList.toggle('is-muted', BANIX_STATE.muteAll);
        muteAllBtn.setAttribute('aria-pressed', String(BANIX_STATE.muteAll));
      }
      if (muteAllLbl) {
        muteAllLbl.textContent = BANIX_STATE.muteAll ? 'Unmute All' : 'Mute All';
      }

      // Sync each output device card + matching studio rack item
      Object.entries(BANIX_STATE.devices).forEach(([id, dev]) => {
        const card = shell.querySelector(`[data-device-card="${id}"]`);
        const toggle = shell.querySelector(`[data-device-toggle="${id}"]`);
        const body = shell.querySelector(`[data-device-body="${id}"]`);
        const offNote = shell.querySelector(`[data-device-off="${id}"]`);
        const volInput = shell.querySelector(`[data-device-vol="${id}"]`);
        const volReadout = shell.querySelector(`[data-device-vol-readout="${id}"]`);
        const muteBtn = shell.querySelector(`[data-device-mute="${id}"]`);
        const linkBtn = shell.querySelector(`[data-device-link="${id}"]`);
        const delayInput = shell.querySelector(`[data-device-delay="${id}"]`);
        const delayReadout = shell.querySelector(`[data-device-delay-readout="${id}"]`);

        if (card) card.classList.toggle('is-enabled', dev.enabled);
        if (toggle) {
          toggle.classList.toggle('is-on', dev.enabled);
          toggle.setAttribute('aria-checked', String(dev.enabled));
        }
        if (body) body.hidden = !dev.enabled;
        if (offNote) offNote.hidden = dev.enabled;

        const gainLabel = dev.volMode === 'pct' ? `${dev.vol}%` : volToDbString(dev.vol);
        if (volInput) {
          volInput.value = String(dev.vol);
          updateRangeFill(volInput);
        }
        if (volReadout) volReadout.textContent = dev.muted ? 'Muted' : gainLabel;
        if (muteBtn) {
          muteBtn.classList.toggle('is-muted', dev.muted);
          muteBtn.setAttribute('aria-pressed', String(dev.muted));
        }
        if (linkBtn) {
          linkBtn.classList.toggle('is-linked', dev.linked);
          linkBtn.setAttribute('aria-pressed', String(dev.linked));
        }
        if (delayInput) {
          delayInput.value = String(dev.delay);
          updateRangeFill(delayInput);
        }
        if (delayReadout) delayReadout.textContent = `${dev.delay} ms`;

        shell.querySelectorAll(`[data-delay-preset^="${id}:"]`).forEach((chip) => {
          const ms = Number(chip.getAttribute('data-delay-preset').split(':')[1]);
          chip.classList.toggle('is-selected', ms === dev.delay);
        });

        // Studio Rack sync
        const rackItem = shell.querySelector(`[data-rack-item="${id}"]`);
        const rackLink = shell.querySelector(`[data-rack-link="${id}"]`);
        const rackMute = shell.querySelector(`[data-rack-mute="${id}"]`);
        const rackGain = shell.querySelector(`[data-rack-gain="${id}"]`);
        const rackDelay = shell.querySelector(`[data-rack-delay="${id}"]`);

        if (rackItem) rackItem.classList.toggle('is-disabled', !dev.enabled || dev.muted || BANIX_STATE.muteAll);
        if (rackLink) {
          rackLink.classList.toggle('is-linked', dev.linked);
          rackLink.setAttribute('aria-pressed', String(dev.linked));
        }
        if (rackMute) {
          rackMute.classList.toggle('is-muted', dev.muted);
          rackMute.setAttribute('aria-pressed', String(dev.muted));
        }
        if (rackGain) rackGain.textContent = dev.muted ? 'Muted' : gainLabel;
        if (rackDelay) rackDelay.textContent = `${dev.delay} ms`;
      });

      // Mic & Apps state
      const liveAppsCount = Object.values(BANIX_STATE.apps).filter((a) => a.live).length;
      if (liveBadge) liveBadge.textContent = `${liveAppsCount} live`;

      const appsLiveText = shell.querySelector('[data-bapp-apps-live-text]');
      if (appsLiveText) {
        appsLiveText.textContent = `${liveAppsCount} app${liveAppsCount === 1 ? '' : 's'} live on mic`;
      }

      const speakingPill = shell.querySelector('[data-bapp-speaking-pill]');
      const speakingText = shell.querySelector('[data-bapp-speaking-text]');
      if (speakingPill && speakingText) {
        speakingPill.classList.toggle('bapp-pill-emerald', !BANIX_STATE.mic.muted);
        speakingPill.classList.toggle('bapp-pill-rose', BANIX_STATE.mic.muted);
        speakingText.textContent = BANIX_STATE.mic.muted ? 'Muted' : 'Speaking';
      }

      const vcSwitch = shell.querySelector('[data-bapp-voice-clarity]');
      if (vcSwitch) {
        vcSwitch.classList.toggle('is-on', BANIX_STATE.mic.clarity);
        vcSwitch.setAttribute('aria-checked', String(BANIX_STATE.mic.clarity));
      }
      const hmSwitch = shell.querySelector('[data-bapp-hear-myself]');
      if (hmSwitch) {
        hmSwitch.classList.toggle('is-on', BANIX_STATE.mic.hearMyself);
        hmSwitch.setAttribute('aria-checked', String(BANIX_STATE.mic.hearMyself));
      }
      const muteMicBtn = shell.querySelector('[data-bapp-mute-mic]');
      const muteMicLbl = shell.querySelector('[data-bapp-mute-mic-label]');
      if (muteMicBtn) {
        muteMicBtn.classList.toggle('is-muted', BANIX_STATE.mic.muted);
        muteMicBtn.setAttribute('aria-pressed', String(BANIX_STATE.mic.muted));
      }
      if (muteMicLbl) muteMicLbl.textContent = BANIX_STATE.mic.muted ? 'Unmute Mic' : 'Mute Mic';

      const duckSwitch = shell.querySelector('[data-bapp-autoduck]');
      const duckBadge = shell.querySelector('[data-bapp-ducking-badge]');
      if (duckSwitch) {
        duckSwitch.classList.toggle('is-on', BANIX_STATE.mic.autoDuck);
        duckSwitch.setAttribute('aria-checked', String(BANIX_STATE.mic.autoDuck));
      }
      if (duckBadge) {
        duckBadge.textContent = BANIX_STATE.mic.autoDuck ? 'Ducking active' : 'Ducking off';
      }
      shell.querySelectorAll('[data-duck-preset]').forEach((chip) => {
        const db = Number(chip.getAttribute('data-duck-preset'));
        chip.classList.toggle('is-selected', db === BANIX_STATE.mic.duckDb);
      });

      const balSlider = shell.querySelector('[data-bapp-balance-slider]');
      const balReadout = shell.querySelector('[data-bapp-balance-readout]');
      if (balSlider) {
        balSlider.value = String(BANIX_STATE.mic.balance);
        updateRangeFill(balSlider);
      }
      if (balReadout) {
        const b = BANIX_STATE.mic.balance;
        balReadout.textContent = b < 42 ? 'Voice priority' : b > 58 ? 'Apps priority' : 'Balanced';
      }

      Object.entries(BANIX_STATE.apps).forEach(([id, app]) => {
        const card = shell.querySelector(`[data-app-card="${id}"]`);
        const btn = shell.querySelector(`[data-app-toggle="${id}"]`);
        const lbl = shell.querySelector(`[data-app-toggle-label="${id}"]`);
        const controls = shell.querySelector(`[data-app-controls="${id}"]`);
        const volInput = shell.querySelector(`[data-app-vol="${id}"]`);
        const volReadout = shell.querySelector(`[data-app-vol-readout="${id}"]`);

        if (card) card.classList.toggle('is-live', app.live);
        if (btn) {
          btn.classList.toggle('is-live', app.live);
          btn.setAttribute('aria-pressed', String(app.live));
        }
        if (lbl) lbl.textContent = app.live ? 'Live on Mic' : 'Send to Mic';
        if (controls) controls.hidden = !app.live;
        if (volInput) {
          volInput.value = String(app.db);
          updateRangeFill(volInput);
        }
        if (volReadout) volReadout.textContent = formatDb(app.db);
      });

      // Studio Channel Strips
      const anySolo = Object.values(BANIX_STATE.strips).some((s) => s.solo);
      Object.entries(BANIX_STATE.strips).forEach(([id, strip]) => {
        const el = shell.querySelector(`[data-strip="${id}"]`);
        const dbEl = shell.querySelector(`[data-strip-db="${id}"]`);
        const gainInput = shell.querySelector(`[data-strip-gain="${id}"]`);
        const soloBtn = shell.querySelector(`[data-strip-solo="${id}"]`);
        const muteBtn = shell.querySelector(`[data-strip-mute="${id}"]`);

        if (el) {
          el.classList.toggle('is-solo', strip.solo);
          el.classList.toggle('is-dimmed', strip.muted || (anySolo && !strip.solo));
        }
        if (dbEl) dbEl.textContent = strip.muted ? 'Muted' : formatDb(strip.gain);
        if (gainInput) {
          gainInput.value = String(strip.gain);
          updateRangeFill(gainInput);
        }
        if (soloBtn) {
          soloBtn.classList.toggle('is-solo', strip.solo);
          soloBtn.setAttribute('aria-pressed', String(strip.solo));
        }
        if (muteBtn) {
          muteBtn.classList.toggle('is-muted', strip.muted);
          muteBtn.setAttribute('aria-pressed', String(strip.muted));
        }

        ['a1', 'a2', 'a3', 'b1'].forEach((bus) => {
          if (id === 'chat' && bus === 'b1') return;
          const btn = shell.querySelector(`[data-strip-bus="${id}:${bus}"]`);
          if (btn) {
            const on = Boolean(strip.buses[bus]);
            btn.classList.toggle('is-on', on);
            btn.setAttribute('aria-pressed', String(on));
          }
        });
      });

      updateRoutingMode();
    }

    // Hook called by outer showcase mode switcher
    syncAppToOuterMode = (modeKey) => {
      const cfg = SHOWCASE_MODES[modeKey];
      if (!cfg) return;
      BANIX_STATE.view = cfg.view;
      BANIX_STATE.theme = cfg.theme;
      renderAppUI();
    };

    refreshAppFromGraph = () => {
      renderAppUI();
    };

    notifyAppToast = (msg, tone = 'emerald') => {
      showToast(msg, tone);
    };

    // Inner topbar tab switcher
    innerTabs.forEach((btn) => {
      btn.addEventListener('click', () => {
        const nextView = btn.getAttribute('data-bapp-tab');
        if (!nextView) return;
        BANIX_STATE.view = nextView;
        const outerMode =
          nextView === 'outputs' ? (BANIX_STATE.theme === 'light' ? 'light' : 'outputs') : nextView;
        syncOuterTabsFromApp(outerMode);
        renderAppUI();
        pulseShader(0.45);
      });
    });

    // Theme toggle inside app
    if (themeToggle) {
      themeToggle.addEventListener('click', () => {
        BANIX_STATE.theme = BANIX_STATE.theme === 'dark' ? 'light' : 'dark';
        if (BANIX_STATE.view === 'outputs') {
          syncOuterTabsFromApp(BANIX_STATE.theme === 'light' ? 'light' : 'outputs');
        }
        renderAppUI();
        showToast(
          BANIX_STATE.theme === 'light' ? 'Switched to Daylight Light Mode' : 'Switched to Dark Obsidian Glass',
        );
        pulseShader(0.4);
      });
    }

    // Standby / Back to normal
    if (standbyBtn) {
      standbyBtn.addEventListener('click', () => {
        BANIX_STATE.standby = !BANIX_STATE.standby;
        renderAppUI();
        showToast(
          BANIX_STATE.standby ? 'Banix paused - Windows audio restored' : 'Banix audio engine active',
          BANIX_STATE.standby ? 'amber' : 'emerald',
        );
      });
    }
    if (resumeBtn) {
      resumeBtn.addEventListener('click', () => {
        BANIX_STATE.standby = false;
        renderAppUI();
        showToast('Banix audio engine active');
        pulseShader(0.5);
      });
    }

    // Master volume & Mute All
    const masterSlider = shell.querySelector('[data-bapp-master-slider]');
    if (masterSlider) {
      masterSlider.addEventListener('input', () => {
        BANIX_STATE.masterDb = Number(masterSlider.value);
        if (BANIX_STATE.muteAll && BANIX_STATE.masterDb > -36) {
          BANIX_STATE.muteAll = false;
        }
        renderAppUI();
      });
    }

    const muteAllBtn = shell.querySelector('[data-bapp-mute-all]');
    if (muteAllBtn) {
      muteAllBtn.addEventListener('click', () => {
        BANIX_STATE.muteAll = !BANIX_STATE.muteAll;
        renderAppUI();
        showToast(BANIX_STATE.muteAll ? 'Muted all physical outputs' : 'Unmuted all outputs', BANIX_STATE.muteAll ? 'amber' : 'emerald');
      });
    }

    // Output Device cards (toggle, volume, mute, link, delay slider + presets)
    Object.keys(BANIX_STATE.devices).forEach((id) => {
      const toggle = shell.querySelector(`[data-device-toggle="${id}"]`);
      if (toggle) {
        toggle.addEventListener('click', () => {
          const dev = BANIX_STATE.devices[id];
          dev.enabled = !dev.enabled;
          renderAppUI();
          showToast(
            `${dev.enabled ? 'Enabled' : 'Disabled'} ${dev.name}`,
            dev.enabled ? 'emerald' : 'amber',
          );
          pulseShader(0.42);
        });
      }

      const vol = shell.querySelector(`[data-device-vol="${id}"]`);
      if (vol) {
        vol.addEventListener('input', () => {
          const dev = BANIX_STATE.devices[id];
          dev.vol = Number(vol.value);
          if (dev.muted && dev.vol > 0) dev.muted = false;
          renderAppUI();
        });
      }

      const mute = shell.querySelector(`[data-device-mute="${id}"]`);
      if (mute) {
        mute.addEventListener('click', () => {
          const dev = BANIX_STATE.devices[id];
          dev.muted = !dev.muted;
          renderAppUI();
          showToast(`${dev.muted ? 'Muted' : 'Unmuted'} ${dev.name}`, dev.muted ? 'amber' : 'emerald');
        });
      }

      const link = shell.querySelector(`[data-device-link="${id}"]`);
      if (link) {
        link.addEventListener('click', () => {
          const dev = BANIX_STATE.devices[id];
          dev.linked = !dev.linked;
          renderAppUI();
          showToast(`${dev.linked ? 'Linked' : 'Unlinked'} ${dev.name} to Master`);
        });
      }

      const delay = shell.querySelector(`[data-device-delay="${id}"]`);
      if (delay) {
        delay.addEventListener('input', () => {
          BANIX_STATE.devices[id].delay = Number(delay.value);
          renderAppUI();
        });
      }

      shell.querySelectorAll(`[data-delay-preset^="${id}:"]`).forEach((chip) => {
        chip.addEventListener('click', () => {
          const ms = Number(chip.getAttribute('data-delay-preset').split(':')[1]);
          BANIX_STATE.devices[id].delay = ms;
          renderAppUI();
          showToast(`Sync delay set to ${ms} ms on ${BANIX_STATE.devices[id].name}`);
        });
      });

      // Studio Rack mirror buttons
      const rackLink = shell.querySelector(`[data-rack-link="${id}"]`);
      if (rackLink) {
        rackLink.addEventListener('click', () => {
          const dev = BANIX_STATE.devices[id];
          dev.linked = !dev.linked;
          renderAppUI();
          showToast(`${dev.linked ? 'Linked' : 'Unlinked'} ${dev.name} to Master`);
        });
      }

      const rackMute = shell.querySelector(`[data-rack-mute="${id}"]`);
      if (rackMute) {
        rackMute.addEventListener('click', () => {
          const dev = BANIX_STATE.devices[id];
          dev.muted = !dev.muted;
          renderAppUI();
          showToast(`${dev.muted ? 'Muted' : 'Unmuted'} ${dev.name}`, dev.muted ? 'amber' : 'emerald');
        });
      }
    });

    // Copy virtual mic name buttons
    shell.querySelectorAll('[data-bapp-copy-mic]').forEach((btn) => {
      btn.addEventListener('click', async () => {
        const micName = 'CABLE Output (VB-Audio Virtual Cable)';
        try {
          if (navigator.clipboard && navigator.clipboard.writeText) {
            await navigator.clipboard.writeText(micName);
          }
        } catch {
          // Clipboard may be unavailable in restricted contexts
        }
        showToast(`Copied "${micName}"`);
        pulseShader(0.4);
      });
    });

    // Mic & Apps controls
    const vcBtn = shell.querySelector('[data-bapp-voice-clarity]');
    if (vcBtn) {
      vcBtn.addEventListener('click', () => {
        BANIX_STATE.mic.clarity = !BANIX_STATE.mic.clarity;
        renderAppUI();
        showToast(BANIX_STATE.mic.clarity ? 'Voice Clarity RNNoise enabled' : 'Voice Clarity bypassed');
      });
    }

    const hmBtn = shell.querySelector('[data-bapp-hear-myself]');
    if (hmBtn) {
      hmBtn.addEventListener('click', () => {
        BANIX_STATE.mic.hearMyself = !BANIX_STATE.mic.hearMyself;
        renderAppUI();
        showToast(
          BANIX_STATE.mic.hearMyself ? 'Mic monitoring enabled (BT ~0.2s delay)' : 'Mic monitoring off',
          BANIX_STATE.mic.hearMyself ? 'amber' : 'emerald',
        );
      });
    }

    const muteMicBtn = shell.querySelector('[data-bapp-mute-mic]');
    if (muteMicBtn) {
      muteMicBtn.addEventListener('click', () => {
        BANIX_STATE.mic.muted = !BANIX_STATE.mic.muted;
        renderAppUI();
        showToast(BANIX_STATE.mic.muted ? 'Microphone muted' : 'Microphone live', BANIX_STATE.mic.muted ? 'rose' : 'emerald');
      });
    }

    const killAllBtn = shell.querySelector('[data-bapp-kill-all]');
    if (killAllBtn) {
      killAllBtn.addEventListener('click', () => {
        Object.values(BANIX_STATE.apps).forEach((a) => {
          a.live = false;
        });
        renderAppUI();
        showToast('Stopped all apps on virtual mic', 'rose');
        pulseShader(0.55);
      });
    }

    const duckSwitch = shell.querySelector('[data-bapp-autoduck]');
    if (duckSwitch) {
      duckSwitch.addEventListener('click', () => {
        BANIX_STATE.mic.autoDuck = !BANIX_STATE.mic.autoDuck;
        renderAppUI();
        showToast(
          BANIX_STATE.mic.autoDuck
            ? `Auto-Duck enabled (${BANIX_STATE.mic.duckDb} dB)`
            : 'Auto-Duck paused',
          'amber',
        );
      });
    }

    shell.querySelectorAll('[data-duck-preset]').forEach((chip) => {
      chip.addEventListener('click', () => {
        BANIX_STATE.mic.duckDb = Number(chip.getAttribute('data-duck-preset'));
        BANIX_STATE.mic.autoDuck = true;
        renderAppUI();
        showToast(`Auto-Duck attenuation set to ${BANIX_STATE.mic.duckDb} dB`, 'amber');
      });
    });

    const balSlider = shell.querySelector('[data-bapp-balance-slider]');
    if (balSlider) {
      balSlider.addEventListener('input', () => {
        BANIX_STATE.mic.balance = Number(balSlider.value);
        renderAppUI();
      });
    }

    // Per-app toggles & Discord echo guard
    shell.querySelectorAll('[data-app-toggle]').forEach((btn) => {
      btn.addEventListener('click', () => {
        const id = btn.getAttribute('data-app-toggle');
        if (id === 'discord') {
          showToast('P1 Mix-Minus blocked Discord -> Mic to prevent teammate echo', 'rose');
          flashMixMinusBeam();
          pulseShader(0.5);
          return;
        }
        const app = BANIX_STATE.apps[id];
        if (!app) return;
        app.live = !app.live;
        renderAppUI();
        showToast(
          app.live ? `${app.name} is now live on your mic` : `Removed ${app.name} from virtual mic`,
          app.live ? 'emerald' : 'amber',
        );
        pulseShader(0.45);
      });
    });

    shell.querySelectorAll('[data-app-vol]').forEach((slider) => {
      slider.addEventListener('input', () => {
        const id = slider.getAttribute('data-app-vol');
        if (BANIX_STATE.apps[id]) {
          BANIX_STATE.apps[id].db = Number(slider.value);
          renderAppUI();
        }
      });
    });

    // Studio strips (gain, solo, mute, bus routing, Chat B1 Mix-Minus lock)
    Object.keys(BANIX_STATE.strips).forEach((id) => {
      const gain = shell.querySelector(`[data-strip-gain="${id}"]`);
      if (gain) {
        gain.addEventListener('input', () => {
          BANIX_STATE.strips[id].gain = Number(gain.value);
          renderAppUI();
        });
      }

      const solo = shell.querySelector(`[data-strip-solo="${id}"]`);
      if (solo) {
        solo.addEventListener('click', () => {
          const s = BANIX_STATE.strips[id];
          s.solo = !s.solo;
          renderAppUI();
          showToast(s.solo ? `Soloed ${id.toUpperCase()} channel` : `Cleared Solo on ${id.toUpperCase()}`, 'amber');
        });
      }

      const mute = shell.querySelector(`[data-strip-mute="${id}"]`);
      if (mute) {
        mute.addEventListener('click', () => {
          const s = BANIX_STATE.strips[id];
          s.muted = !s.muted;
          renderAppUI();
          showToast(s.muted ? `Muted ${id.toUpperCase()} channel` : `Unmuted ${id.toUpperCase()} channel`, s.muted ? 'rose' : 'emerald');
        });
      }
    });

    shell.querySelectorAll('[data-strip-bus]').forEach((btn) => {
      btn.addEventListener('click', () => {
        const [stripId, bus] = (btn.getAttribute('data-strip-bus') || '').split(':');
        if (stripId === 'chat' && bus === 'b1') {
          showToast('P1 Mix-Minus blocks Chat -> B1 to stop teammate echo', 'rose');
          flashMixMinusBeam();
          pulseShader(0.55);
          return;
        }
        const strip = BANIX_STATE.strips[stripId];
        if (!strip) return;
        strip.buses[bus] = !strip.buses[bus];
        renderAppUI();
        showToast(
          `${stripId.toUpperCase()} -> ${bus.toUpperCase()} ${strip.buses[bus] ? 'enabled' : 'disabled'}`,
        );
      });
    });

    // =====================================================================
    // SINGLE 30 FPS VISIBILITY-GATED LED METER LOOP (STATIC IF REDUCED MOTION)
    // =====================================================================
    function setBarLevel(segs, level01) {
      if (!segs || !segs.length) return;
      const lit = Math.round(Math.max(0, Math.min(1, level01)) * segs.length);
      for (let i = 0; i < segs.length; i++) {
        segs[i].classList.toggle('is-lit', i < lit);
      }
    }

    function paintMeters(tSec) {
      const masterScale = BANIX_STATE.standby || BANIX_STATE.muteAll ? 0 : Math.max(0, (BANIX_STATE.masterDb + 36) / 36);
      const baseWave = 0.54 + 0.16 * Math.sin(tSec * 2.9) + 0.11 * Math.sin(tSec * 6.3 + 0.8);

      // Outputs + Rack meters
      Object.entries(BANIX_STATE.devices).forEach(([id, dev], idx) => {
        const devScale =
          BANIX_STATE.standby || !dev.enabled || dev.muted || BANIX_STATE.muteAll
            ? 0
            : (dev.vol / 100) * (dev.linked ? masterScale : 1);
        const ripple = 0.08 * Math.sin(tSec * (4.1 + idx * 0.7) + idx * 1.4);
        const level = devScale > 0 ? Math.min(0.96, Math.max(0.06, (baseWave + ripple) * devScale)) : 0;
        setBarLevel(ledMeters.get(id), level);

        const rackKey = id.replace('dev-', 'rack-');
        if (ledMeters.has(rackKey)) {
          setBarLevel(ledMeters.get(rackKey), level);
        }
      });

      // Voice Meter & Dock B1 meter
      const micActive = !BANIX_STATE.standby && !BANIX_STATE.mic.muted;
      const speechPulse = micActive
        ? 0.45 + 0.28 * Math.max(0, Math.sin(tSec * 3.4)) + 0.16 * Math.sin(tSec * 9.2)
        : 0;

      if (voiceBars.length) {
        for (let i = 0; i < voiceBars.length; i++) {
          let lvlIdx = 0;
          if (micActive) {
            const env = Math.sin(((i + 0.5) / voiceBars.length) * Math.PI);
            const jitter = 0.5 + 0.5 * Math.sin(tSec * 7.8 + i * 0.65);
            const v = env * (0.28 + 0.72 * speechPulse * jitter);
            lvlIdx = Math.max(1, Math.min(7, Math.round(v * 7)));
          }
          voiceBars[i].className = `bapp-voice-bar vl-${lvlIdx}`;
        }
      }
      if (voiceRailFill) {
        voiceRailFill.style.transform = `scaleX(${micActive ? Math.min(0.95, Math.max(0.12, speechPulse)).toFixed(3) : '0.04'})`;
      }

      // Apps on Mic meters
      let appEnergyMax = 0;
      const duckFactor = BANIX_STATE.mic.autoDuck && micActive ? 0.76 : 1;
      Object.entries(BANIX_STATE.apps).forEach(([id, app], idx) => {
        const gainScale = Math.max(0, (app.db + 24) / 30);
        const lvl =
          !BANIX_STATE.standby && app.live
            ? Math.min(0.92, (0.58 + 0.18 * Math.sin(tSec * (4.4 + idx) + idx)) * gainScale * duckFactor)
            : 0;
        appEnergyMax = Math.max(appEnergyMax, lvl);
        setBarLevel(ledMeters.get(`app-${id}`), lvl);
      });

      // Bottom Dock B1 mini meter
      const b1Level = BANIX_STATE.standby ? 0 : Math.max(speechPulse * 0.88, appEnergyMax);
      setBarLevel(ledMeters.get('dock-b1'), b1Level);

      // Studio Channel Strip vertical meters
      const anySolo = Object.values(BANIX_STATE.strips).some((s) => s.solo);
      Object.entries(BANIX_STATE.strips).forEach(([id, strip], idx) => {
        const audible = !BANIX_STATE.standby && !strip.muted && (!anySolo || strip.solo);
        const gainScale = Math.max(0, (strip.gain + 36) / 48);
        const lvl = audible
          ? Math.min(0.94, (0.52 + 0.22 * Math.sin(tSec * (3.7 + idx * 0.6) + idx * 1.1)) * gainScale)
          : 0;
        setBarLevel(vMeters.get(`strip-${id}`), lvl);
      });
    }

    renderAppUI();

    if (REDUCED_MOTION) {
      paintMeters(1.2);
      return;
    }

    let meterRaf = 0;
    let lastTick = 0;
    let isShowcaseVisible = true;
    const FRAME_MS = 1000 / 30 - 2; // 30 FPS target (2ms guard prevents 60Hz rAF boundary skip)

    function tickMeters(now) {
      meterRaf = 0;
      if (document.hidden || !isShowcaseVisible) return;
      if (now - lastTick >= FRAME_MS) {
        lastTick = now;
        paintMeters(now * 0.001);
      }
      meterRaf = requestAnimationFrame(tickMeters);
    }

    function syncMeterLoop() {
      if (!document.hidden && isShowcaseVisible) {
        if (!meterRaf) meterRaf = requestAnimationFrame(tickMeters);
      } else if (meterRaf) {
        cancelAnimationFrame(meterRaf);
        meterRaf = 0;
      }
    }

    document.addEventListener('visibilitychange', syncMeterLoop);
    if (showcaseSection && typeof IntersectionObserver !== 'undefined') {
      const io = new IntersectionObserver(
        (entries) => {
          isShowcaseVisible = entries.some((e) => e.isIntersecting);
          syncMeterLoop();
        },
        { threshold: 0.02 },
      );
      io.observe(showcaseSection);
    }
    paintMeters(0.8);
    syncMeterLoop();
  }

  // =========================================================================
  // INTERACTIVE 3D-TILTING SHOWCASE + MODE SWITCHER + CALLOUT SPOTLIGHT
  // =========================================================================
  function initShowcase() {
    const tabBar = document.querySelector('[data-showcase-tabs]');
    const indicator = tabBar ? tabBar.querySelector('[data-showcase-pill]') : null;
    const tabs = tabBar ? Array.from(tabBar.querySelectorAll('[data-mode]')) : [];
    const viewport = document.querySelector('[data-stage-viewport]');

    const calloutIndexEl = document.querySelector('[data-callout-index]');
    const calloutTitleEl = document.querySelector('[data-callout-title]');
    const calloutTagEl = document.querySelector('[data-callout-tag]');
    const calloutDescEl = document.querySelector('[data-callout-desc]');
    const calloutButtons = Array.from(document.querySelectorAll('[data-callout-select]'));

    if (!tabBar || !tabs.length) return;

    let currentMode = 'outputs';

    const positionShowcasePill = createSlidingPillController(tabBar, indicator, () => {
      return tabs.find((t) => t.classList.contains('is-active')) || tabs[0];
    });

    function selectCallout(modeKey, hsIndex, shouldPulse = false) {
      const cfg = SHOWCASE_MODES[modeKey];
      if (!cfg) return;
      const safeIndex = Math.max(0, Math.min(cfg.hotspots.length - 1, hsIndex));
      const item = cfg.hotspots[safeIndex];

      if (calloutIndexEl) calloutIndexEl.textContent = `0${safeIndex + 1}`;
      if (calloutTitleEl) calloutTitleEl.textContent = item.title;
      if (calloutTagEl) calloutTagEl.textContent = cfg.label;
      if (calloutDescEl) calloutDescEl.textContent = item.desc;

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
        spotlightAppFeature(item.spotlight);
        pulseShader(0.45);
      }
    }

    function applyOuterTabUI(nextMode) {
      const cfg = SHOWCASE_MODES[nextMode];
      if (!cfg) return;
      currentMode = nextMode;

      tabs.forEach((tab) => {
        const active = tab.getAttribute('data-mode') === nextMode;
        tab.classList.toggle('is-active', active);
        tab.setAttribute('aria-selected', String(active));
      });
      positionShowcasePill();

      if (viewport) {
        viewport.setAttribute('aria-labelledby', cfg.tabId);
      }

      selectCallout(nextMode, 0, false);
      updateRoutingMode(nextMode);

      if (window.BanixAudioBus) {
        window.BanixAudioBus.energy = cfg.shaderEnergy;
        window.BanixAudioBus.scenario = nextMode;
      }
    }

    function selectMode(nextMode, shouldPulse = true) {
      if (!SHOWCASE_MODES[nextMode]) return;
      applyOuterTabUI(nextMode);
      syncAppToOuterMode(nextMode);
      if (shouldPulse) {
        pulseShader(0.62);
      }
    }

    syncOuterTabsFromApp = (nextMode) => {
      if (SHOWCASE_MODES[nextMode]) {
        applyOuterTabUI(nextMode);
      }
    };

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

    calloutButtons.forEach((btn) => {
      btn.addEventListener('click', () => {
        const idx = Number(btn.getAttribute('data-callout-select'));
        selectCallout(currentMode, idx, true);
      });
    });

    selectMode('outputs', false);
  }

  // =========================================================================
  // SMOOTH DAMPED SPRING 3D PERSPECTIVE TILT + SLIDER DRAG FLATTENING
  // =========================================================================
  function initStage3DTilt() {
    if (COARSE_POINTER || REDUCED_MOTION) return;
    const wrap = document.querySelector('[data-stage-3d-wrap]');
    const frame = document.querySelector('[data-stage-3d-frame]');
    if (!wrap || !frame) return;

    const MAX_TILT_DEG = 4.2;
    let targetRx = 0;
    let targetRy = 0;
    let currentRx = 0;
    let currentRy = 0;
    let rafId = 0;
    let hovering = false;
    let draggingSlider = false;

    function tickTilt() {
      currentRx += (targetRx - currentRx) * 0.12;
      currentRy += (targetRy - currentRy) * 0.12;

      const settled =
        (!hovering || draggingSlider) &&
        Math.abs(currentRx) < 0.015 &&
        Math.abs(currentRy) < 0.015;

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

    frame.addEventListener('pointerdown', (ev) => {
      if (ev.target && ev.target.matches && ev.target.matches('input[type="range"]')) {
        draggingSlider = true;
        targetRx = 0;
        targetRy = 0;
        ensureTiltLoop();
      }
    });

    const releaseSliderDrag = () => {
      if (!draggingSlider) return;
      draggingSlider = false;
      ensureTiltLoop();
    };
    window.addEventListener('pointerup', releaseSliderDrag, { passive: true });
    window.addEventListener('pointercancel', releaseSliderDrag, { passive: true });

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
        if (ev.pointerType === 'touch' || draggingSlider) return;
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

  function initScrollTiedUI() {
    const progressBar = document.querySelector('[data-scroll-progress]');
    const showcase = document.getElementById('showcase');
    const stageWrap = document.querySelector('[data-stage-3d-wrap]');
    if (!progressBar && !showcase && !stageWrap) return;

    let rafPending = false;

    const applyScrollState = () => {
      rafPending = false;
      const vh = window.innerHeight || 900;
      const maxScroll = Math.max(1, document.documentElement.scrollHeight - vh);
      const scrollNorm = Math.max(0, Math.min(1, (window.scrollY || 0) / maxScroll));

      if (progressBar) {
        progressBar.style.transform = `scaleX(${scrollNorm.toFixed(4)})`;
      }

      if (showcase || stageWrap) {
        let p = 1;
        if (!REDUCED_MOTION && showcase) {
          const rect = showcase.getBoundingClientRect();
          const raw = (vh * 0.96 - rect.top) / Math.max(1, vh * 0.42);
          const clamped = Math.max(0, Math.min(1, raw));
          p = clamped * clamped * (3 - 2 * clamped);
        }
        const pStr = p.toFixed(4);
        if (showcase) showcase.style.setProperty('--scroll-p', pStr);
        if (stageWrap) stageWrap.style.setProperty('--scroll-p', pStr);
      }
    };

    const scheduleUpdate = () => {
      if (!rafPending) {
        rafPending = true;
        requestAnimationFrame(applyScrollState);
      }
    };

    applyScrollState();
    window.addEventListener('scroll', scheduleUpdate, { passive: true });
    window.addEventListener('resize', scheduleUpdate, { passive: true });
    registerRefresh(applyScrollState);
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
    initNavbar();
    initRoutingBeams();
    initBanixInteractiveApp();
    initShowcase();
    initStage3DTilt();
    initGlowCards();
    initMagneticButtons();
    initScrollTiedUI();
    initScrollReveals();
    initShareCopy();
    initCornerBookmark();
    void hydrateLatestRelease();
  });

  window.addEventListener('banix:revealed', () => {
    runAllRefreshes();
  });
})();
