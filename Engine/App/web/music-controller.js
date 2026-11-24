// Native viewer music: a user gesture starts playback; polling never starts it
// until then, and phase changes never undo a user's pause or manual selection.
(() => {
  const box = document.getElementById('music-control');
  const select = document.getElementById('music-track');
  const mode = document.getElementById('music-mode');
  const toggle = document.getElementById('music-toggle');
  const status = document.getElementById('music-status');
  const audio = new Audio();
  audio.preload = 'none';
  window.kimiaMusic = audio;
  let tracks = [], groups = [], phase = 'menu', index = -1, wanted = false, playVersion = 0;
  function candidates() {
    const matches = tracks.map((_, i) => i).filter(i => groups[i] === phase);
    return matches.length ? matches : tracks.map((_, i) => i);
  }
  function play() {
    const version = ++playVersion;
    audio.play().then(() => {
      if (version === playVersion) status.textContent = '';
    }).catch(() => {
      if (version === playVersion) {
        wanted = false; toggle.textContent = 'پخش / Play'; status.textContent = 'پخش صدا ممکن نشد';
      }
    });
  }
  function choose(i) {
    if (i < 0 || i >= tracks.length || i === index) return;
    index = i;
    select.value = String(i);
    audio.src = '/music/' + i;
    if (wanted) play();
  }
  function reconcile() {
    if (mode.value !== 'auto') return;
    const pool = candidates();
    if (!pool.includes(index)) choose(pool[0]);
  }
  select.addEventListener('change', () => { mode.value = 'manual'; choose(Number(select.value)); });
  mode.addEventListener('change', reconcile);
  toggle.addEventListener('click', () => {
    if (wanted) {
      wanted = false; ++playVersion; audio.pause(); toggle.textContent = 'پخش / Play';
    } else if (index >= 0) {
      wanted = true; toggle.textContent = 'مکث / Pause'; play();
    }
  });
  audio.addEventListener('error', () => {
    wanted = false; ++playVersion; toggle.textContent = 'پخش / Play';
    status.textContent = 'فایل موسیقی قابل پخش نیست';
  });
  audio.addEventListener('ended', () => {
    if (!wanted || !tracks.length) return;
    const pool = mode.value === 'auto' ? candidates() : tracks.map((_, i) => i);
    const next = pool[(pool.indexOf(index) + 1) % pool.length];
    if (next === index) { audio.currentTime = 0; play(); } else choose(next);
  });
  async function poll() {
    try {
      const response = await fetch('/music/state', {cache: 'no-store'});
      if (response.ok) {
        const state = await response.json();
        if (typeof state.phase === 'string' && Array.isArray(state.groups)) {
          phase = state.phase; groups = state.groups; reconcile();
        }
      }
    } catch (_) { /* keep the current selection on a transient network failure */ }
    reconcile();
    setTimeout(poll, 1000);
  }
  fetch('/music/list', {cache: 'no-store'}).then(r => r.ok ? r.json() : []).then(list => {
    if (!Array.isArray(list) || !list.length) return;
    tracks = list;
    tracks.forEach((name, i) => {
      const option = document.createElement('option');
      option.value = String(i); option.textContent = name; select.appendChild(option);
    });
    box.hidden = false;
    // Wait for the initial phase before choosing a track; no autoplay.
    poll();
  }).catch(() => {});
})();
