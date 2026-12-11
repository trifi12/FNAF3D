(function () {
  const $ = (id) => document.getElementById(id);

  // Screens
  const screens = {
    boot: $('screen-boot'),
    menu: $('screen-menu'),
    prenight: $('screen-prenight'),
    intro: $('screen-intro'),
    custom: $('screen-custom'),
    tut: $('screen-tut'),
    set: $('screen-set'),
    hud: $('screen-hud'),
    pause: $('screen-pause'),
    end: $('screen-end')
  };

  function showOnly(name) {
    Object.values(screens).forEach((el) => el.classList.remove('active'));
    if (name && screens[name]) screens[name].classList.add('active');
    const playing = name === 'hud';
    $('touch-layer').classList.toggle('active', playing);
    $('crosshair').style.display = playing && !camOpen ? 'block' : 'none';
    $('hud-bottom').style.display = playing ? 'block' : 'none';
    if (!playing) {
      $('cam-overlay').classList.remove('active');
      $('interact-pill').style.display = 'none';
    }
  }

  // Save state
  let save = { highestNight: 1, n5: false, n6: false, custom20: false, reserves: 0 };
  try {
    const s = JSON.parse(localStorage.getItem('fnn3d_save') || 'null');
    if (s) Object.assign(save, s);
  } catch (_) {}
  function writeSave() {
    try { localStorage.setItem('fnn3d_save', JSON.stringify(save)); } catch (_) {}
  }

  // Three.js Setup
  const canvas = $('gl-canvas');
  const renderer = new THREE.WebGLRenderer({ canvas, antialias: false, powerPreference: 'high-performance' });
  renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 1.5));
  renderer.setSize(window.innerWidth, window.innerHeight);
  renderer.outputColorSpace = THREE.SRGBColorSpace;

  const scene = new THREE.Scene();
  scene.background = new THREE.Color(0x030306);
  scene.fog = new THREE.FogExp2(0x030307, 0.105);

  const camera = new THREE.PerspectiveCamera(70, window.innerWidth / window.innerHeight, 0.1, 52);
  window.addEventListener('resize', () => {
    camera.aspect = window.innerWidth / window.innerHeight;
    camera.updateProjectionMatrix();
    renderer.setSize(window.innerWidth, window.innerHeight);
  });

  // Lights
  const ambLight = new THREE.AmbientLight(0x161822, 1.1);
  scene.add(ambLight);
  const officeLight = new THREE.PointLight(0x3a4052, 0.9, 14);
  officeLight.position.set(15.0, 3.6, 28.0);
  scene.add(officeLight);

  const spotLight = new THREE.SpotLight(0xfff4de, 4.2, 22, Math.PI / 5.8, 0.45, 1.2);
  spotLight.position.set(0, 0, 0);
  const spotTarget = new THREE.Object3D();
  spotTarget.position.set(0, 0, -1);
  camera.add(spotLight);
  camera.add(spotTarget);
  spotLight.target = spotTarget;
  scene.add(camera);

  // World data
  let worldBoxes = [];
  let doors = [];
  let doorMeshes = [];
  let doorLedMats = [];
  let curtainLeft = null, curtainRight = null;
  let flashlightGroup = null;
  const models = {};

  // Cameras (15 nodes matching CameraSystem.cpp)
  const CAMS = [
    { code: 'CAM 1A', name: 'SHOW STAGE', pos: [16.0, 3.65, 6.6], target: [16.0, 1.3, 2.0], hasLight: true },
    { code: 'CAM 1B', name: 'DINING AREA', pos: [6.8, 3.75, 4.4], target: [16.5, 1.0, 10.5], hasLight: true },
    { code: 'CAM 1C', name: 'PIRATE COVE', pos: [7.4, 3.35, 12.9], target: [3.6, 1.4, 12.9], hasLight: true },
    { code: 'CAM 2A', name: 'WEST HALL', pos: [10.3, 3.55, 17.4], target: [10.3, 1.1, 25.0], hasLight: true },
    { code: 'CAM 2B', name: 'WEST HALL CORNER', pos: [10.3, 3.45, 31.8], target: [10.3, 1.2, 24.5], hasLight: false },
    { code: 'CAM 3',  name: 'SUPPLY CLOSET', pos: [7.8, 3.45, 25.2], target: [5.4, 1.0, 28.0], hasLight: false },
    { code: 'CAM 4A', name: 'EAST HALL', pos: [19.7, 3.55, 17.4], target: [19.7, 1.1, 25.0], hasLight: true },
    { code: 'CAM 4B', name: 'EAST HALL CORNER', pos: [19.7, 3.45, 31.8], target: [19.7, 1.2, 24.5], hasLight: false },
    { code: 'CAM 5',  name: 'BACKSTAGE', pos: [5.2, 3.25, 6.8], target: [2.9, 1.5, 5.8], hasLight: true },
    { code: 'CAM 6',  name: 'KITCHEN', pos: [28.8, 3.60, 17.5], target: [24.8, 1.2, 21.0], hasLight: true },
    { code: 'CAM 7',  name: 'RESTROOMS', pos: [27.2, 3.65, 16.5], target: [32.5, 1.1, 11.8], hasLight: true },
    { code: 'CAM 8',  name: 'ARCADE ROOM', pos: [27.2, 3.65, 7.8], target: [32.5, 1.2, 2.5], hasLight: true },
    { code: 'CAM 9',  name: 'PLAYROOM', pos: [5.5, 3.65, 24.0], target: [2.4, 1.0, 19.5], hasLight: true },
    { code: 'CAM 10', name: 'WAREHOUSE', pos: [30.5, 3.65, 26.8], target: [36.0, 1.2, 21.0], hasLight: true },
    { code: 'CAM 11', name: 'PARTY & MAINT.', pos: [22.2, 3.65, 31.8], target: [26.2, 1.1, 27.5], hasLight: true }
  ];

  // Build Cam Map UI
  const camMapEl = $('cam-map');
  CAMS.forEach((c, idx) => {
    const b = document.createElement('button');
    b.className = 'cam-btn' + (idx === 0 ? ' sel' : '');
    b.textContent = c.code;
    b.onclick = () => selectCam(idx);
    camMapEl.appendChild(b);
  });

  // Custom Night UI
  const customDiff = { freddy: 10, bonnie: 10, chica: 10, foxy: 10 };
  const cnRows = $('cn-rows');
  ['freddy', 'bonnie', 'chica', 'foxy'].forEach((who) => {
    const r = document.createElement('div');
    r.className = 'row';
    r.innerHTML = `<span style="width:140px;font-weight:700;">${who.toUpperCase()}</span>
      <button class="btn small" data-who="${who}" data-d="-1">-</button>
      <span id="cn-${who}" style="width:40px;text-align:center;font-weight:800;">10</span>
      <button class="btn small" data-who="${who}" data-d="1">+</button>`;
    cnRows.appendChild(r);
  });
  cnRows.addEventListener('click', (e) => {
    const d = e.target.getAttribute('data-d');
    const who = e.target.getAttribute('data-who');
    if (!d || !who) return;
    customDiff[who] = Math.max(0, Math.min(20, customDiff[who] + parseInt(d, 10)));
    $('cn-' + who).textContent = customDiff[who];
  });

  // Game State
  let gameState = 'boot'; // boot, menu, prenight, intro, playing, paused, jumpscare, end
  let currentNight = 1, pendingNight = 1, pendingCustom = false, isCustom = false;
  let player = { x: 15.0, z: 26.5, yaw: 0, pitch: 0, eyeY: 1.62, headBob: 0, walkBlend: 0 };
  let stamina = 100, battery = 100, flashlightBat = 100, flashlightOn = true;
  let musicBox = 100, revMusicBox = false, nightElapsed = 0, currentHour = 0;
  let camOpen = false, camIdx = 0, camLightOn = false, camBlackout = 0;
  let touchSprint = false, touchCrouch = false;
  let activePrompt = null, jumpscareTimer = 0, killerName = '', killerIdx = 0, introTimer = 0;

  // Animatronic AI state
  const ai = {
    freddy: { state: 'dormant', timer: 85, flash: 0, x: 16.0, z: 2.0, yaw: 0 },
    bonnie: { stage: 1, timer: 25, x: 14.5, z: 2.0, yaw: 0 },
    chica: { state: 'stage', timer: 18, x: 17.5, z: 2.0, yaw: 0, cam: 0, flashWarn: 0 },
    foxy: { stage: 1, timer: 28, x: 2.85, z: 12.9, yaw: 90, flash: 0, curtainOpen: 0 }
  };

  function setBootProgress(pct, txt) {
    $('boot-pct').textContent = `LOADING ${Math.round(pct)}%...`;
    $('boot-bar').style.width = `${Math.round(pct)}%`;
    $('boot-stage').textContent = txt;
  }

  async function buildWorld() {
    const texLoader = new THREE.TextureLoader();
    const loadRepTex = (url, rx, ry) => {
      const t = texLoader.load(url);
      t.colorSpace = THREE.SRGBColorSpace;
      t.wrapS = THREE.RepeatWrapping;
      t.wrapT = THREE.RepeatWrapping;
      t.repeat.set(rx, ry);
      return t;
    };

    const texPaths = [
      'assets/textures/wall_pizzeria.png',
      'assets/textures/curtain_purple.png',
      'assets/textures/stage_wood.png',
      'assets/textures/door_steel.png',
      'assets/textures/tablecloth.png',
      'assets/textures/poster_rules.png'
    ];
    const mats = texPaths.map((p, idx) => {
      const t = texLoader.load(p);
      t.colorSpace = THREE.SRGBColorSpace;
      t.wrapS = THREE.RepeatWrapping;
      t.wrapT = THREE.RepeatWrapping;
      return new THREE.MeshLambertMaterial({ map: t, color: idx === 3 ? 0xc8ccd4 : 0xffffff });
    });

    // Floor & Ceiling
    const floorMat = new THREE.MeshLambertMaterial({ map: loadRepTex('assets/textures/floor_checker.png', 21, 19.5) });
    const floor = new THREE.Mesh(new THREE.PlaneGeometry(42, 39), floorMat);
    floor.rotation.x = -Math.PI / 2;
    floor.position.set(21, 0, 19.5);
    scene.add(floor);

    const ceilMat = new THREE.MeshLambertMaterial({ map: loadRepTex('assets/textures/ceiling_tile.png', 42, 39) });
    const ceil = new THREE.Mesh(new THREE.PlaneGeometry(42, 39), ceilMat);
    ceil.rotation.x = Math.PI / 2;
    ceil.position.set(21, 4.2, 19.5);
    scene.add(ceil);

    const wResp = await fetch('assets/world.json');
    const wData = await wResp.json();
    worldBoxes = wData.boxes;
    doors = wData.doors.map((d) => ({ ...d, closed: false, anim: 0 }));

    for (const b of worldBoxes) {
      const geo = new THREE.BoxGeometry(b.sx, b.sy, b.sz);
      const m = new THREE.Mesh(geo, mats[b.tex] || mats[0]);
      m.position.set(b.x + b.sx * 0.5, b.y + b.sy * 0.5, b.z + b.sz * 0.5);
      scene.add(m);
    }

    // Pirate Cove curtains
    const cMat = mats[1];
    curtainLeft = new THREE.Mesh(new THREE.BoxGeometry(0.14, 3.9, 1.35), cMat);
    curtainLeft.position.set(5.85, 1.95, 12.225);
    curtainRight = new THREE.Mesh(new THREE.BoxGeometry(0.14, 3.9, 1.35), cMat);
    curtainRight.position.set(5.85, 1.95, 13.575);
    scene.add(curtainLeft, curtainRight);

    // Doors + glowing LED buttons
    doors.forEach((d) => {
      const isLeft = d.x < 15;
      const dMesh = new THREE.Mesh(new THREE.BoxGeometry(0.28, 3.9, d.width), mats[3]);
      dMesh.position.set(d.x, 3.9, d.z);
      dMesh.visible = false;
      scene.add(dMesh);
      doorMeshes.push(dMesh);

      const wallInnerX = isLeft ? 12.10 : 17.90;
      const panelZ = d.z + d.width * 0.5 + 0.26;
      const ledMat = new THREE.MeshBasicMaterial({ color: 0x1ae824 });
      const led = new THREE.Mesh(new THREE.BoxGeometry(0.05, 0.26, 0.20), ledMat);
      led.position.set(isLeft ? wallInnerX + 0.10 : wallInnerX - 0.10, 1.31, panelZ + 0.19);
      scene.add(led);
      doorLedMats.push(ledMat);
    });

    // Office photo
    const pTex = texLoader.load('assets/textures/office_photo.jpg');
    pTex.colorSpace = THREE.SRGBColorSpace;
    const photo = new THREE.Mesh(new THREE.PlaneGeometry(1.15, 1.15), new THREE.MeshLambertMaterial({ map: pTex }));
    photo.position.set(15.0, 2.0, 25.04);
    scene.add(photo);
  }

  async function boot() {
    setBootProgress(10, 'LOADING MAP GEOMETRY...');
    await buildWorld();

    setBootProgress(25, 'LOADING FLASHLIGHT...');
    const fl = await FNNMLoader.load('assets/models/flashlight.fnnm');
    flashlightGroup = fl.root;
    flashlightGroup.position.set(0.22, -0.18, -0.36);
    flashlightGroup.rotation.set(-0.1, Math.PI - 0.14, 0);
    camera.add(flashlightGroup);

    const charSpecs = [
      ['freddy', 'assets/models/freddy.fnnm', 'assets/textures/fur_freddy.png', 2.22, 42],
      ['bonnie', 'assets/models/withered_bonnie.fnnm', 'assets/textures/fur_bonnie.png', 2.18, 56],
      ['chica', 'assets/models/chica.fnnm', 'assets/textures/fur_chica.png', 2.08, 70],
      ['foxy', 'assets/models/foxy.fnnm', 'assets/textures/fur_foxy.png', 2.02, 82]
    ];
    for (const [key, url, fur, targetH, pct] of charSpecs) {
      setBootProgress(pct, `LOADING ${key.toUpperCase()}...`);
      const m = await FNNMLoader.load(url, fur);
      const s = targetH / Math.max(0.1, m.meta.height);
      m.root.scale.set(s, s, s);
      scene.add(m.root);
      models[key] = m;
    }

    setBootProgress(88, 'LOADING AUDIO...');
    await FNNAudio.preloadAll((p) => setBootProgress(88 + p * 12, 'LOADING AUDIO...'));

    setBootProgress(100, 'READY!');
    $('btn-tap-start').style.display = 'block';
  }

  $('btn-tap-start').onclick = () => {
    FNNAudio.unlock();
    FNNAudio.playTrack('menu', 0.75);
    refreshMenuUI();
    gameState = 'menu';
    showOnly('menu');
  };

  function refreshMenuUI() {
    $('m-cont').textContent = `CONTINUE (NIGHT ${save.highestNight})`;
  }

  // Menu buttons
  $('m-new').onclick = () => { pendingNight = 1; pendingCustom = false; gameState = 'prenight'; showOnly('prenight'); };
  $('m-cont').onclick = () => { pendingNight = save.highestNight; pendingCustom = false; gameState = 'prenight'; showOnly('prenight'); };
  $('m-custom').onclick = () => { gameState = 'custom'; showOnly('custom'); };
  $('m-tut').onclick = () => { gameState = 'tut'; showOnly('tut'); };
  $('m-set').onclick = () => { gameState = 'set'; showOnly('set'); };
  $('m-reset').onclick = () => {
    save = { highestNight: 1, n5: false, n6: false, custom20: false, reserves: 0 };
    writeSave();
    refreshMenuUI();
  };

  $('pn-back').onclick = () => { gameState = 'menu'; showOnly('menu'); };
  $('pn-go').onclick = () => beginNight(pendingNight, pendingCustom);
  $('cn-back').onclick = () => { gameState = 'menu'; showOnly('menu'); };
  $('cn-start').onclick = () => beginNight(6, true);
  $('tut-back').onclick = () => { gameState = 'menu'; showOnly('menu'); };
  $('set-back').onclick = () => { gameState = 'menu'; showOnly('menu'); };

  // Audio sliders
  ['master', 'ambience', 'music', 'sfx', 'animatronic', 'musicBox'].forEach((k) => {
    const sl = $('s-' + k);
    sl.value = FNNAudio.settings[k];
    $('sv-' + k).textContent = FNNAudio.settings[k] + '%';
    sl.oninput = () => {
      FNNAudio.settings[k] = parseInt(sl.value, 10);
      $('sv-' + k).textContent = sl.value + '%';
      FNNAudio.applyVolumes();
      FNNAudio.saveSettings();
    };
  });

  function beginNight(night, custom) {
    FNNAudio.unlock();
    FNNAudio.stopTrack('menu');
    pendingNight = night;
    pendingCustom = custom;
    introTimer = 2.6;
    $('intro-time').textContent = '12:00 AM';
    $('intro-night').textContent = custom ? 'CUSTOM NIGHT' : `NIGHT ${night}`;
    gameState = 'intro';
    showOnly('intro');
  }

  function startNight() {
    currentNight = pendingNight;
    isCustom = pendingCustom;
    player = { x: 15.0, z: 26.5, yaw: 0, pitch: 0, eyeY: 1.62, headBob: 0, walkBlend: 0 };
    stamina = 100; battery = 100; flashlightBat = 100; flashlightOn = true;
    musicBox = 100; revMusicBox = false; nightElapsed = 0; currentHour = 0;
    camOpen = false; camIdx = 0; camLightOn = false; camBlackout = 0;
    touchSprint = false; touchCrouch = false;

    doors.forEach((d, i) => { d.closed = false; d.anim = 0; doorMeshes[i].visible = false; doorLedMats[i].color.setHex(0x1ae824); });

    const diff = isCustom ? customDiff : {
      1: { freddy: 5, bonnie: 2, chica: 2, foxy: 2 },
      2: { freddy: 7, bonnie: 7, chica: 4, foxy: 4 },
      3: { freddy: 9, bonnie: 8, chica: 7, foxy: 9 },
      4: { freddy: 12, bonnie: 12, chica: 12, foxy: 12 },
      5: { freddy: 16, bonnie: 16, chica: 16, foxy: 16 },
      6: { freddy: 18, bonnie: 19, chica: 19, foxy: 19 }
    }[currentNight];

    ai.freddy = { state: 'dormant', timer: Math.max(45, 85 - diff.freddy * 1.5), flash: 0, x: 16.0, z: 2.0, yaw: 0 };
    ai.bonnie = { stage: 1, timer: Math.max(12, 32 - diff.bonnie * 1.0), x: 14.5, z: 2.0, yaw: 0 };
    ai.chica  = { state: 'stage', timer: Math.max(10, 26 - diff.chica * 0.8), x: 17.5, z: 2.0, yaw: 0, cam: 0, flashWarn: 0 };
    ai.foxy   = { stage: 1, timer: Math.max(12, 36 - diff.foxy * 1.2), x: 2.85, z: 12.9, yaw: 90, flash: 0, curtainOpen: 0 };

    FNNAudio.playTrack('ambient', 0.65);
    gameState = 'playing';
    showOnly('hud');
  }

  // Touch & Keyboard controls
  let joyId = null, joyOx = 95, joyOy = window.innerHeight - 72, joyDx = 0, joyDy = 0;
  let lookId = null, lookLx = 0, lookLy = 0;
  const keys = {};
  window.addEventListener('keydown', (e) => { keys[e.code] = true; });
  window.addEventListener('keyup', (e) => { keys[e.code] = false; });

  $('joy-zone').addEventListener('touchstart', (e) => {
    if (joyId !== null) return;
    const t = e.changedTouches[0];
    joyId = t.identifier;
    joyOx = t.clientX; joyOy = t.clientY;
    $('joy-ring').style.left = joyOx + 'px';
    $('joy-ring').style.top = joyOy + 'px';
    $('joy-ring').style.bottom = 'auto';
    $('joy-knob').style.left = joyOx + 'px';
    $('joy-knob').style.top = joyOy + 'px';
    $('joy-knob').style.bottom = 'auto';
  }, { passive: false });

  window.addEventListener('touchmove', (e) => {
    for (const t of e.changedTouches) {
      if (t.identifier === joyId) {
        let dx = t.clientX - joyOx, dy = t.clientY - joyOy;
        const dist = Math.hypot(dx, dy);
        if (dist > 58) { dx = (dx / dist) * 58; dy = (dy / dist) * 58; }
        joyDx = dx / 58; joyDy = dy / 58;
        $('joy-knob').style.left = (joyOx + dx) + 'px';
        $('joy-knob').style.top = (joyOy + dy) + 'px';
      } else if (t.identifier === lookId && !camOpen) {
        const dx = t.clientX - lookLx, dy = t.clientY - lookLy;
        lookLx = t.clientX; lookLy = t.clientY;
        player.yaw -= dx * 0.24;
        player.pitch = Math.max(-72, Math.min(72, player.pitch - dy * 0.20));
      }
    }
  }, { passive: true });

  window.addEventListener('touchend', (e) => {
    for (const t of e.changedTouches) {
      if (t.identifier === joyId) {
        joyId = null; joyDx = 0; joyDy = 0;
        $('joy-ring').style.left = '95px'; $('joy-ring').style.top = 'auto'; $('joy-ring').style.bottom = '72px';
        $('joy-knob').style.left = '95px'; $('joy-knob').style.top = 'auto'; $('joy-knob').style.bottom = '72px';
      }
      if (t.identifier === lookId) lookId = null;
    }
  });

  $('look-zone').addEventListener('touchstart', (e) => {
    if (lookId !== null || camOpen) return;
    const t = e.changedTouches[0];
    lookId = t.identifier;
    lookLx = t.clientX; lookLy = t.clientY;
  }, { passive: true });

  $('btn-pause').onclick = () => { if (gameState === 'playing') { gameState = 'paused'; showOnly('pause'); } };
  $('p-resume').onclick = () => { gameState = 'playing'; showOnly('hud'); };
  $('p-menu').onclick = () => { FNNAudio.stopAllGameplay(); FNNAudio.playTrack('menu', 0.75); gameState = 'menu'; showOnly('menu'); };

  $('btn-run').onclick = () => { touchSprint = !touchSprint; $('btn-run').classList.toggle('on', touchSprint); };
  $('btn-crouch').onclick = () => { touchCrouch = !touchCrouch; $('btn-crouch').classList.toggle('on', touchCrouch); };
  $('btn-light').onclick = () => {
    if (flashlightBat <= 0.1) return;
    flashlightOn = !flashlightOn;
    FNNAudio.play(flashlightOn ? 'flashlight_on' : 'flashlight_off', 'sfx', 0.75);
  };
  $('btn-use').onclick = () => { if (activePrompt) activePrompt.action(); };

  function toggleCameras() {
    if (camBlackout > 0) return;
    camOpen = !camOpen;
    camLightOn = false;
    FNNAudio.play(camOpen ? 'cam_open' : 'cam_close', 'sfx', 0.85);
    if (camOpen) {
      FNNAudio.playTrack('cam_ambience', 0.6);
      $('cam-overlay').classList.add('active');
      $('crosshair').style.display = 'none';
      selectCam(camIdx);
    } else {
      FNNAudio.stopTrack('cam_ambience');
      $('cam-overlay').classList.remove('active');
      $('crosshair').style.display = 'block';
    }
  }
  $('btn-cam').onclick = toggleCameras;
  $('cam-close').onclick = toggleCameras;

  function selectCam(idx) {
    camIdx = idx;
    FNNAudio.play('cam_switch', 'sfx', 0.8);
    Array.from(camMapEl.children).forEach((el, i) => el.classList.toggle('sel', i === idx));
    const c = CAMS[idx];
    $('cam-label').textContent = `${c.code} - ${c.name}`;
    $('cam-light').style.display = c.hasLight ? 'inline-block' : 'none';
    $('cam-shock').style.display = (idx === 8) ? 'inline-block' : 'none'; // CAM 5
    $('cam-wind').style.display = (idx === 9) ? 'inline-block' : 'none';  // CAM 6
    $('cam-rev').style.display = (idx === 9) ? 'inline-block' : 'none';
  }

  $('cam-light').onclick = () => { camLightOn = !camLightOn; };
  $('cam-shock').onclick = () => {
    if (ai.bonnie.stage === 4) {
      FNNAudio.play('shock', 'sfx', 0.95);
      ai.bonnie.stage = 1;
      ai.bonnie.timer = 26;
      camBlackout = 2.0;
      toggleCameras();
    } else {
      triggerJumpscare(1, 'WITHERED BONNIE');
    }
  };
  $('cam-wind').onclick = () => {
    musicBox = Math.min(100, musicBox + 22);
    FNNAudio.playTrack('music_box', 0.75);
  };
  $('cam-rev').onclick = () => {
    revMusicBox = !revMusicBox;
    if (revMusicBox) {
      FNNAudio.playTrack('music_box_rev', 0.8);
      if (ai.chica.state === 'kitchen' || ai.chica.state === 'roaming') {
        ai.chica.state = 'returning';
        ai.chica.timer = 6;
      }
    } else {
      FNNAudio.stopTrack('music_box_rev');
    }
  };

  $('end-primary').onclick = () => {
    if ($('end-primary').textContent === 'RETRY') beginNight(currentNight, isCustom);
    else beginNight(Math.min(6, currentNight + 1), false);
  };
  $('end-menu').onclick = () => {
    FNNAudio.stopAllGameplay();
    FNNAudio.playTrack('menu', 0.75);
    gameState = 'menu';
    showOnly('menu');
  };

  function resolveCollision(nx, nz, r = 0.34) {
    let x = nx, z = nz;
    for (const b of worldBoxes) {
      if (!b.solid || b.y > 1.75 || b.y + b.sy < 0.1) continue;
      const cx = Math.max(b.x, Math.min(x, b.x + b.sx));
      const cz = Math.max(b.z, Math.min(z, b.z + b.sz));
      const dx = x - cx, dz = z - cz;
      const d2 = dx * dx + dz * dz;
      if (d2 < r * r) {
        const d = Math.sqrt(d2) || 0.001;
        x += (dx / d) * (r - d);
        z += (dz / d) * (r - d);
      }
    }
    for (const d of doors) {
      if (d.anim < 0.35) continue;
      const minX = d.x - 0.16, maxX = d.x + 0.16, minZ = d.z - d.width * 0.5, maxZ = d.z + d.width * 0.5;
      const cx = Math.max(minX, Math.min(x, maxX));
      const cz = Math.max(minZ, Math.min(z, maxZ));
      const dx = x - cx, dz = z - cz;
      const d2 = dx * dx + dz * dz;
      if (d2 < r * r) {
        const dist = Math.sqrt(d2) || 0.001;
        x += (dx / dist) * (r - dist);
        z += (dz / dist) * (r - dist);
      }
    }
    return [x, z];
  }

  function triggerJumpscare(idx, name) {
    if (gameState === 'jumpscare' || gameState === 'end') return;
    killerIdx = idx;
    killerName = name;
    camOpen = false;
    $('cam-overlay').classList.remove('active');
    FNNAudio.stopAllGameplay();
    FNNAudio.play('jumpscare', 'sfx', 1.0);
    jumpscareTimer = 1.65;
    gameState = 'jumpscare';
    showOnly(null);
  }

  function triggerWin() {
    FNNAudio.stopAllGameplay();
    FNNAudio.play('win_chime', 'sfx', 0.9);
    if (!isCustom) {
      if (currentNight >= 5) save.n5 = true;
      if (currentNight >= 6) save.n6 = true;
      if (currentNight < 6 && save.highestNight <= currentNight) save.highestNight = currentNight + 1;
    } else {
      save.custom20 = true;
    }
    writeSave();
    $('end-title').textContent = '6:00 AM';
    $('end-title').style.color = '#7be675';
    $('end-sub').textContent = isCustom ? 'CUSTOM NIGHT CLEARED!' : `NIGHT ${currentNight} SURVIVED`;
    $('end-tip').textContent = 'YOU SURVIVED FIVE NIGHTS AT NIGHTMARES';
    $('end-primary').textContent = (!isCustom && currentNight < 6) ? `NIGHT ${currentNight + 1}` : 'RETRY';
    gameState = 'end';
    showOnly('end');
  }

  function updatePlaying(dt) {
    nightElapsed += dt;
    const hr = Math.min(6, Math.floor(nightElapsed / 60));
    if (hr > currentHour) {
      currentHour = hr;
      if (currentHour >= 6) { triggerWin(); return; }
    }
    if (camBlackout > 0) camBlackout = Math.max(0, camBlackout - dt);

    // Movement
    let ix = joyDx, iy = joyDy;
    if (keys['KeyW'] || keys['ArrowUp']) iy -= 1;
    if (keys['KeyS'] || keys['ArrowDown']) iy += 1;
    if (keys['KeyA']) ix -= 1;
    if (keys['KeyD']) ix += 1;
    if (keys['ArrowLeft']) player.yaw += 95 * dt;
    if (keys['ArrowRight']) player.yaw -= 95 * dt;

    const mag = Math.hypot(ix, iy);
    const autoSprint = joyId !== null && mag > 0.78 && !touchCrouch;
    const wantSprint = (touchSprint || autoSprint || keys['ShiftLeft']) && !touchCrouch && stamina > 2 && mag > 0.1;
    const speed = touchCrouch ? 1.85 : (wantSprint ? 5.1 : 3.2);

    if (wantSprint) stamina = Math.max(0, stamina - 16 * dt);
    else stamina = Math.min(100, stamina + 14 * dt);

    if (!camOpen && mag > 0.08) {
      const yr = player.yaw * Math.PI / 180;
      const fx = -Math.sin(yr), fz = -Math.cos(yr);
      const rx = Math.cos(yr), rz = -Math.sin(yr);
      const len = Math.max(1, mag);
      const vx = ((rx * ix - fx * iy) / len) * speed * dt;
      const vz = ((rz * ix - fz * iy) / len) * speed * dt;
      const [nx, nz] = resolveCollision(player.x + vx, player.z + vz);
      player.x = nx; player.z = nz;
      player.headBob += dt * (wantSprint ? 13 : 8);
      player.walkBlend = Math.min(1, player.walkBlend + dt * 8);
    } else {
      player.walkBlend = Math.max(0, player.walkBlend - dt * 8);
    }

    const targetEye = touchCrouch ? 1.05 : 1.62;
    player.eyeY += (targetEye - player.eyeY) * Math.min(1, dt * 10);

    // Battery & Doors
    let drain = 0.14;
    if (flashlightOn && !camOpen) {
      flashlightBat = Math.max(0, flashlightBat - 0.55 * dt);
      if (flashlightBat <= 0) flashlightOn = false;
    }
    if (camOpen) drain += 0.35 + (camLightOn ? 0.25 : 0);
    doors.forEach((d, i) => {
      if (d.closed) drain += 0.75;
      const target = d.closed ? 1 : 0;
      d.anim += (target - d.anim) * Math.min(1, dt * 10);
      doorMeshes[i].visible = d.anim > 0.02;
      doorMeshes[i].scale.y = Math.max(0.01, d.anim);
      doorMeshes[i].position.y = 3.9 - (3.9 * d.anim) * 0.5;
      doorLedMats[i].color.setHex(d.closed ? 0xf21a24 : 0x1ae824);
    });
    battery = Math.max(0, battery - drain * dt);

    // Interact prompt check
    activePrompt = null;
    if (!camOpen) {
      for (let i = 0; i < doors.length; i++) {
        const d = doors[i];
        const dist = Math.hypot(player.x - d.x, player.z - d.z);
        if (dist < 2.2) {
          activePrompt = {
            text: d.closed ? `OPEN ${d.label}` : `CLOSE ${d.label}`,
            action: () => {
              d.closed = !d.closed;
              FNNAudio.play(d.closed ? 'door_close' : 'door_open', 'sfx', 0.85);
            }
          };
          break;
        }
      }
    }
    const pill = $('interact-pill');
    if (activePrompt) {
      pill.textContent = '[TAP USE] ' + activePrompt.text;
      pill.style.display = 'block';
      $('btn-use').classList.add('warn');
    } else {
      pill.style.display = 'none';
      $('btn-use').classList.remove('warn');
    }

    // AI Updates
    updateAI(dt);

    // HUD
    $('hud-clock').textContent = currentHour === 0 ? '12 AM' : `${currentHour} AM`;
    $('hud-night').textContent = isCustom ? 'CUSTOM NIGHT' : `NIGHT ${currentNight}`;
    $('hud-bottom').textContent = `POWER: ${Math.ceil(battery)}%  |  STAMINA: ${Math.ceil(stamina)}%  |  FREDDY: ${ai.freddy.state === 'hunting' ? 'HUNTING' : Math.ceil(ai.freddy.timer) + 's'}`;
    const bars = flashlightBat <= 0.1 ? 0 : Math.ceil(flashlightBat / 25);
    Array.from($('bat-segs').children).forEach((el, i) => {
      el.className = 'bat-seg' + (i >= bars ? ' off' : (bars === 1 ? ' low' : ''));
    });

    if (camOpen) {
      $('cam-status').textContent = `BONNIE: STAGE ${ai.bonnie.stage}/4  |  CHICA: ${ai.chica.state.toUpperCase()}  |  MUSIC BOX: ${Math.ceil(musicBox)}%`;
    }
  }

  function updateAI(dt) {
    // Freddy 85s hunt
    if (ai.freddy.state === 'dormant') {
      ai.freddy.timer -= dt;
      if (ai.freddy.timer <= 0) {
        ai.freddy.state = 'hunting';
        ai.freddy.x = 15.0; ai.freddy.z = 21.0;
        FNNAudio.play('freddy_laugh', 'animatronic', 0.85);
      }
    } else {
      const dx = player.x - ai.freddy.x, dz = player.z - ai.freddy.z;
      const dist = Math.hypot(dx, dz) || 0.01;
      ai.freddy.yaw = Math.atan2(dx, dz);
      ai.freddy.x += (dx / dist) * 1.45 * dt;
      ai.freddy.z += (dz / dist) * 1.45 * dt;
      // Check if player shines light in Freddy's face
      const yr = player.yaw * Math.PI / 180;
      const fx = -Math.sin(yr), fz = -Math.cos(yr);
      const dot = ((-dx * fx) + (-dz * fz)) / dist;
      if (flashlightOn && !camOpen && dist < 8.5 && dot > 0.72) {
        ai.freddy.flash += dt;
        if (ai.freddy.flash >= 3.0) {
          ai.freddy.state = 'dormant';
          ai.freddy.timer = 85;
          ai.freddy.flash = 0;
          ai.freddy.x = 16.0; ai.freddy.z = 2.0;
          nightElapsed += 60; // +1 Hour reward!
        }
      } else if (dist < 1.15) {
        triggerJumpscare(0, 'NIGHTMARE FREDDY');
      }
    }

    // Bonnie 4-stage
    ai.bonnie.timer -= dt;
    if (ai.bonnie.timer <= 0) {
      if (ai.bonnie.stage < 4) {
        ai.bonnie.stage++;
        ai.bonnie.timer = 22;
        if (ai.bonnie.stage === 2) { ai.bonnie.x = 4.0; ai.bonnie.z = 6.2; }
        else if (ai.bonnie.stage === 3) { ai.bonnie.x = 10.3; ai.bonnie.z = 23.0; }
        else { ai.bonnie.x = 10.3; ai.bonnie.z = 27.8; }
      } else {
        if (!doors[0].closed) triggerJumpscare(1, 'WITHERED BONNIE');
        else { ai.bonnie.stage = 1; ai.bonnie.timer = 25; ai.bonnie.x = 14.5; ai.bonnie.z = 2.0; }
      }
    }

    // Chica
    ai.chica.timer -= dt;
    if (ai.chica.timer <= 0) {
      if (ai.chica.state === 'stage') { ai.chica.state = 'kitchen'; ai.chica.x = 25.5; ai.chica.z = 20.5; ai.chica.timer = 18; FNNAudio.play('clank_kitchen', 'animatronic', 0.7); }
      else if (ai.chica.state === 'kitchen') { ai.chica.state = 'roaming'; ai.chica.x = 19.7; ai.chica.z = 23.0; ai.chica.timer = 18; }
      else if (ai.chica.state === 'returning') { ai.chica.state = 'kitchen'; ai.chica.x = 25.5; ai.chica.z = 20.5; ai.chica.timer = 20; }
      else {
        if (!doors[1].closed) triggerJumpscare(2, 'CHICA');
        else { ai.chica.state = 'stage'; ai.chica.x = 17.5; ai.chica.z = 2.0; ai.chica.timer = 22; }
      }
    }

    // Foxy
    ai.foxy.timer -= dt;
    if (ai.foxy.timer <= 0) {
      if (ai.foxy.stage < 4) {
        ai.foxy.stage++;
        ai.foxy.timer = 20;
        ai.foxy.curtainOpen = (ai.foxy.stage - 1) / 3;
      } else {
        ai.foxy.x = 10.3; ai.foxy.z += 5.5 * dt;
        if (ai.foxy.z >= 28.0) {
          if (doors[0].closed) {
            FNNAudio.play('door_slam', 'sfx', 0.9);
            ai.foxy.stage = 1; ai.foxy.timer = 28; ai.foxy.x = 2.85; ai.foxy.z = 12.9; ai.foxy.curtainOpen = 0;
          } else {
            triggerJumpscare(3, 'NIGHTMARE FOXY');
          }
        }
      }
    }
    if (curtainLeft && curtainRight) {
      const w = Math.max(0.2, 1.35 * (1 - ai.foxy.curtainOpen));
      curtainLeft.scale.z = w / 1.35;
      curtainRight.scale.z = w / 1.35;
    }

    // Music box drain
    musicBox = Math.max(0, musicBox - 1.2 * dt);

    // Sync 3D model transforms
    if (models.freddy) { models.freddy.root.position.set(ai.freddy.x, 0, ai.freddy.z); models.freddy.root.rotation.y = ai.freddy.yaw; }
    if (models.bonnie) { models.bonnie.root.position.set(ai.bonnie.x, 0, ai.bonnie.z); }
    if (models.chica)  { models.chica.root.position.set(ai.chica.x, 0, ai.chica.z); }
    if (models.foxy)   { models.foxy.root.position.set(ai.foxy.x, 0, ai.foxy.z); }
  }

  let lastT = performance.now();
  function loop(now) {
    requestAnimationFrame(loop);
    const dt = Math.min(0.05, (now - lastT) / 1000);
    lastT = now;

    if (gameState === 'intro') {
      introTimer -= dt;
      if (introTimer <= 0) startNight();
    } else if (gameState === 'playing') {
      updatePlaying(dt);
    } else if (gameState === 'jumpscare') {
      jumpscareTimer -= dt;
      const keysArr = ['freddy', 'bonnie', 'chica', 'foxy'];
      const km = models[keysArr[killerIdx]];
      if (km) {
        const yr = player.yaw * Math.PI / 180;
        km.root.position.set(player.x - Math.sin(yr) * 1.15, 0.15 + Math.sin(now * 0.04) * 0.08, player.z - Math.cos(yr) * 1.15);
        km.root.rotation.y = yr;
      }
      if (jumpscareTimer <= 0) {
        const tips = [
          'TIP: Shine your flashlight directly onto Freddy\'s face for 3s to repel him (+1 Hour).',
          'TIP: Shock Bonnie on CAM 5 ONLY when he reaches Stage 4.',
          'TIP: Use REVERSE BOX on CAM 6 to recall Chica back to the Kitchen.',
          'TIP: Watch Pirate Cove (CAM 1C) and shut the Left Door before Foxy arrives.'
        ];
        $('end-title').textContent = 'GAME OVER';
        $('end-title').style.color = '#e03838';
        $('end-sub').textContent = `KILLED BY ${killerName} ON NIGHT ${currentNight}`;
        $('end-tip').textContent = tips[killerIdx];
        $('end-primary').textContent = 'RETRY';
        gameState = 'end';
        showOnly('end');
      }
    }

    // Camera & Lights
    if (gameState === 'playing' || gameState === 'paused' || gameState === 'jumpscare') {
      if (camOpen) {
        const c = CAMS[camIdx];
        camera.position.set(c.pos[0], c.pos[1], c.pos[2]);
        camera.lookAt(c.target[0], c.target[1], c.target[2]);
        spotLight.intensity = camLightOn ? 4.8 : 0.0;
        if (flashlightGroup) flashlightGroup.visible = false;
      } else {
        const bobY = Math.sin(player.headBob) * 0.03 * player.walkBlend;
        camera.position.set(player.x, player.eyeY + bobY, player.z);
        camera.rotation.order = 'YXZ';
        camera.rotation.y = player.yaw * Math.PI / 180;
        camera.rotation.x = player.pitch * Math.PI / 180;
        spotLight.intensity = flashlightOn ? 4.4 : 0.0;
        if (flashlightGroup) flashlightGroup.visible = true;
      }
      renderer.render(scene, camera);
    }
  }

  boot().catch((err) => {
    $('boot-stage').textContent = 'LOAD ERROR: ' + err.message;
  });
  requestAnimationFrame(loop);
})();
