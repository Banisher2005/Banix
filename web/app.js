const SHOTS = {
  simple: {
    src: '/assets/ui-simple.png',
    alt: 'Banix Simple Mode interface with voice visualizer, voice clarity toggle, and music-into-mic controls',
    caption: 'Clean default view with voice orb, clarity toggle, and app mix',
  },
  wizard: {
    src: '/assets/ui-wizard.png',
    alt: 'Banix 7-step interactive setup guide checking VB-Cable and audio format',
    caption: 'Guided 7-step setup with live VB-Cable, format, and mic checks',
  },
  studio: {
    src: '/assets/ui-studio.png',
    alt: 'Banix For nerds studio console with calibrated faders, segmented meters, outputs, and routing matrix',
    caption: 'Studio mixer with calibrated dB faders, matrix, delay sync, and app routing',
  },
  light: {
    src: '/assets/ui-light.png',
    alt: 'Banix studio console in high-contrast light theme',
    caption: 'WCAG AA light theme option with segmented peak-hold meters',
  },
};

const tabs = document.querySelectorAll('[data-shot]');
const shotImg = document.querySelector('[data-shot-img]');
const shotCaption = document.querySelector('[data-shot-caption]');

tabs.forEach((btn) => {
  btn.addEventListener('click', () => {
    const key = btn.getAttribute('data-shot');
    const item = key ? SHOTS[key] : null;
    if (!item || !shotImg || !shotCaption) return;
    tabs.forEach((b) => {
      const on = b === btn;
      b.classList.toggle('active', on);
      b.setAttribute('aria-selected', on ? 'true' : 'false');
    });
    shotImg.setAttribute('src', item.src);
    shotImg.setAttribute('alt', item.alt);
    shotCaption.textContent = item.caption;
  });
});

async function hydrateLatestRelease() {
  try {
    const res = await fetch('https://api.github.com/repos/Banisher2005/Banix/releases/latest', {
      headers: { Accept: 'application/vnd.github+json' },
    });
    if (!res.ok) return;
    const rel = await res.json();
    const tag = typeof rel.tag_name === 'string' ? rel.tag_name : '';
    const assets = Array.isArray(rel.assets) ? rel.assets : [];
    const exe = assets.find((a) => /Banix-Setup-.*\.exe$/i.test(a.name || ''));
    const zip = assets.find((a) => /Banix-.*-portable\.zip$/i.test(a.name || ''));
    const sums = assets.find((a) => /SHA256SUMS\.txt$/i.test(a.name || ''));

    if (tag) {
      document.querySelectorAll('[data-release-tag]').forEach((el) => {
        el.textContent = tag;
      });
      const ver = tag.replace(/^v/, '');
      document.querySelectorAll('[data-installer-label]').forEach((el) => {
        el.textContent = `Download installer (${ver})`;
      });
    }
    if (exe?.browser_download_url) {
      document.querySelectorAll('[data-installer-link]').forEach((el) => {
        el.setAttribute('href', exe.browser_download_url);
      });
    }
    if (zip?.browser_download_url) {
      document.querySelectorAll('[data-portable-link]').forEach((el) => {
        el.setAttribute('href', zip.browser_download_url);
      });
    }
    if (sums?.browser_download_url) {
      document.querySelectorAll('[data-sums-link]').forEach((el) => {
        el.setAttribute('href', sums.browser_download_url);
      });
    }
  } catch {
    // Offline fallback links already point to releases/latest
  }
}

void hydrateLatestRelease();
