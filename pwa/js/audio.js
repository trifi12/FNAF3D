// iOS-safe Web Audio & Music manager for Five Nights at Nightmares PWA
window.FNNAudio = (function () {
  let ctx = null;
  const buffers = new Map();
  const musicTracks = new Map();
  const activeLoops = new Map();

  const settings = {
    master: 100,
    ambience: 85,
    music: 80,
    sfx: 90,
    animatronic: 95,
    musicBox: 85,
    muted: false
  };

  try {
    const saved = JSON.parse(localStorage.getItem('fnn3d_audio') || 'null');
    if (saved) Object.assign(settings, saved);
  } catch (_) {}

  function saveSettings() {
    try { localStorage.setItem('fnn3d_audio', JSON.stringify(settings)); } catch (_) {}
  }

  function unlock() {
    if (!ctx) {
      const AC = window.AudioContext || window.webkitAudioContext;
      if (AC) ctx = new AC();
    }
    if (ctx && ctx.state === 'suspended') {
      ctx.resume().catch(() => {});
    }
  }

  function effVol(bus, base = 1.0) {
    if (settings.muted) return 0;
    const m = settings.master / 100;
    const b = (settings[bus] !== undefined ? settings[bus] : 100) / 100;
    return Math.max(0, Math.min(1, m * b * base));
  }

  async function loadSfx(name, url) {
    try {
      const resp = await fetch(url);
      if (!resp.ok) return;
      const arr = await resp.arrayBuffer();
      if (!ctx) unlock();
      if (ctx) {
        const buf = await ctx.decodeAudioData(arr);
        buffers.set(name, buf);
      }
    } catch (_) {}
  }

  function registerTrack(name, url, bus = 'music', loop = true) {
    const el = new Audio(url);
    el.loop = loop;
    el.preload = 'auto';
    el.playsInline = true;
    musicTracks.set(name, { el, bus, base: 1.0 });
    applyVolumes();
  }

  function applyVolumes() {
    for (const [, t] of musicTracks) {
      t.el.volume = effVol(t.bus, t.base);
    }
    for (const [, lp] of activeLoops) {
      lp.gain.gain.value = effVol(lp.bus, lp.base);
    }
  }

  function play(name, bus = 'sfx', base = 0.85, pitch = 1.0) {
    if (settings.muted) return;
    unlock();
    const buf = buffers.get(name);
    if (!buf || !ctx) return;
    const src = ctx.createBufferSource();
    src.buffer = buf;
    src.playbackRate.value = pitch;
    const gain = ctx.createGain();
    gain.gain.value = effVol(bus, base);
    src.connect(gain);
    gain.connect(ctx.destination);
    src.start(0);
  }

  function startLoop(name, bus = 'sfx', base = 0.7, pitch = 1.0) {
    if (activeLoops.has(name)) {
      const lp = activeLoops.get(name);
      lp.gain.gain.value = effVol(bus, base);
      lp.src.playbackRate.value = pitch;
      return;
    }
    unlock();
    const buf = buffers.get(name);
    if (!buf || !ctx) return;
    const src = ctx.createBufferSource();
    src.buffer = buf;
    src.loop = true;
    src.playbackRate.value = pitch;
    const gain = ctx.createGain();
    gain.gain.value = effVol(bus, base);
    src.connect(gain);
    gain.connect(ctx.destination);
    src.start(0);
    activeLoops.set(name, { src, gain, bus, base });
  }

  function stopLoop(name) {
    const lp = activeLoops.get(name);
    if (!lp) return;
    try { lp.src.stop(); } catch (_) {}
    activeLoops.delete(name);
  }

  function playTrack(name, base = 0.8) {
    const t = musicTracks.get(name);
    if (!t) return;
    t.base = base;
    t.el.volume = effVol(t.bus, base);
    if (t.el.paused) {
      t.el.play().catch(() => {});
    }
  }

  function stopTrack(name) {
    const t = musicTracks.get(name);
    if (!t) return;
    t.el.pause();
    t.el.currentTime = 0;
  }

  function stopAllGameplay() {
    for (const k of Array.from(activeLoops.keys())) stopLoop(k);
    stopTrack('ambient');
    stopTrack('music_box');
    stopTrack('music_box_rev');
    stopTrack('cam_ambience');
  }

  async function preloadAll(onProgress) {
    const sfxList = [
      'cam_switch', 'cam_open', 'cam_close', 'shock',
      'door_slam', 'door_close', 'door_open', 'light_buzz',
      'footsteps', 'clank_kitchen', 'power_down', 'jumpscare',
      'win_chime', 'freddy_laugh', 'foxy_stun', 'freddles',
      'power_outage', 'foxy_running', 'flashlight_on', 'flashlight_off',
      'player_footsteps', 'heavy_walking', 'voice_freddy', 'voice_chica', 'voice_bonnie'
    ];
    registerTrack('menu', 'assets/audio/menu_music.mp3', 'music', true);
    registerTrack('ambient', 'assets/audio/ambient_fnaf4.mp3', 'ambience', true);
    registerTrack('music_box', 'assets/audio/music_box.mp3', 'musicBox', true);
    registerTrack('music_box_rev', 'assets/audio/music_box_reverse.wav', 'musicBox', true);
    registerTrack('cam_ambience', 'assets/audio/cam_ambience.wav', 'ambience', true);

    let done = 0;
    await Promise.all(sfxList.map(async (id) => {
      await loadSfx(id, 'assets/audio/' + id + '.wav');
      done++;
      if (onProgress) onProgress(done / sfxList.length);
    }));
  }

  return {
    settings, saveSettings, unlock, applyVolumes,
    play, startLoop, stopLoop,
    playTrack, stopTrack, stopAllGameplay, preloadAll
  };
})();
