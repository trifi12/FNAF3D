// Binary .fnnm loader for Three.js (matches tools/bake_fnnm.py v1 format)
window.FNNMLoader = (function () {
  const texCache = new Map();
  const texLoader = new THREE.TextureLoader();

  function loadTex(url) {
    if (!url) return null;
    if (texCache.has(url)) return texCache.get(url);
    const tex = texLoader.load(url);
    tex.colorSpace = THREE.SRGBColorSpace;
    tex.flipY = false;
    texCache.set(url, tex);
    return tex;
  }

  async function load(url, fallbackFurTexUrl = null) {
    const resp = await fetch(url);
    if (!resp.ok) throw new Error('Failed to load model: ' + url);
    const buf = await resp.arrayBuffer();
    const dv = new DataView(buf);
    let off = 0;

    const magic = String.fromCharCode(dv.getUint8(0), dv.getUint8(1), dv.getUint8(2), dv.getUint8(3));
    if (magic !== 'FNNM') throw new Error('Invalid FNNM magic: ' + url);
    off += 4;

    const u32 = () => { const v = dv.getUint32(off, true); off += 4; return v; };
    const u64 = () => { const lo = dv.getUint32(off, true); const hi = dv.getUint32(off + 4, true); off += 8; return hi * 4294967296 + lo; };
    const f32 = () => { const v = dv.getFloat32(off, true); off += 4; return v; };
    const u8 = () => { const v = dv.getUint8(off); off += 1; return v; };
    const str = () => {
      const len = u32();
      const bytes = new Uint8Array(buf, off, len);
      off += len;
      return new TextDecoder().decode(bytes);
    };

    const version = u32();
    if (version !== 1) throw new Error('Unsupported FNNM version');
    const triCount = u64();
    const height = f32();
    const standingWidth = f32();
    const legPivotY = f32();
    const armPivotY = f32();
    const armLPivotX = f32(), armLPivotY = f32(), armLPivotZ = f32(), armLSocketOffsetX = f32();
    const armRPivotX = f32(), armRPivotY = f32(), armRPivotZ = f32(), armRSocketOffsetX = f32();
    const armLTpose = u8() !== 0;
    const armRTpose = u8() !== 0;
    const headPivotY = f32();

    const matCount = u32();
    const batchCount = u32();

    const materials = new Map();
    for (let i = 0; i < matCount; i++) {
      const mname = str();
      const r = u8(), g = u8(), b = u8(), hasTex = u8() !== 0;
      const texPath = str();
      let mat;
      if (hasTex && texPath) {
        const tex = loadTex(texPath);
        mat = new THREE.MeshLambertMaterial({ map: tex, color: 0xffffff });
      } else {
        const isRedEye = (mname === 'mat_eye' || mname === 'mat_6' || (r > 200 && g < 45 && b < 45));
        mat = new THREE.MeshLambertMaterial({
          color: new THREE.Color(r / 255, g / 255, b / 255),
          emissive: isRedEye ? new THREE.Color(0.95, 0.08, 0.08) : new THREE.Color(0, 0, 0)
        });
      }
      materials.set(mname, mat);
    }

    const root = new THREE.Group();
    const parts = {
      torso: new THREE.Group(),
      head: new THREE.Group(),
      arm_l: new THREE.Group(),
      arm_r: new THREE.Group(),
      leg_l: new THREE.Group(),
      leg_r: new THREE.Group()
    };

    parts.head.position.set(0, headPivotY, 0);
    parts.leg_l.position.set(0, legPivotY, 0);
    parts.leg_r.position.set(0, legPivotY, 0);
    parts.arm_l.position.set(armLPivotX + armLSocketOffsetX, armLPivotY, armLPivotZ);
    parts.arm_r.position.set(armRPivotX + armRSocketOffsetX, armRPivotY, armRPivotZ);
    if (armLTpose) parts.arm_l.rotation.z = -74 * Math.PI / 180;
    if (armRTpose) parts.arm_r.rotation.z = 74 * Math.PI / 180;

    root.add(parts.torso, parts.head, parts.arm_l, parts.arm_r, parts.leg_l, parts.leg_r);

    const furTex = fallbackFurTexUrl ? loadTex(fallbackFurTexUrl) : null;

    for (let b = 0; b < batchCount; b++) {
      const partName = str();
      const matName = str();
      const vcnt = u32();
      const posArr = new Float32Array(vcnt * 3);
      const uvArr = new Float32Array(vcnt * 2);
      const normArr = new Float32Array(vcnt * 3);

      let px = 0, py = 0, pz = 0;
      if (partName === 'head') { py = headPivotY; }
      else if (partName === 'leg_l' || partName === 'leg_r') { py = legPivotY; }
      else if (partName === 'arm_l') { px = armLPivotX; py = armLPivotY; pz = armLPivotZ; }
      else if (partName === 'arm_r') { px = armRPivotX; py = armRPivotY; pz = armRPivotZ; }

      for (let i = 0; i < vcnt; i++) {
        posArr[i * 3 + 0] = f32() - px;
        posArr[i * 3 + 1] = f32() - py;
        posArr[i * 3 + 2] = f32() - pz;
        uvArr[i * 2 + 0] = f32();
        uvArr[i * 2 + 1] = 1.0 - f32();
        normArr[i * 3 + 0] = f32();
        normArr[i * 3 + 1] = f32();
        normArr[i * 3 + 2] = f32();
      }

      const geo = new THREE.BufferGeometry();
      geo.setAttribute('position', new THREE.BufferAttribute(posArr, 3));
      geo.setAttribute('uv', new THREE.BufferAttribute(uvArr, 2));
      geo.setAttribute('normal', new THREE.BufferAttribute(normArr, 3));

      let mat = materials.get(matName);
      if (!mat) {
        mat = furTex
          ? new THREE.MeshLambertMaterial({ map: furTex, color: 0xffffff })
          : new THREE.MeshLambertMaterial({ color: 0x6b4b38 });
      }
      const mesh = new THREE.Mesh(geo, mat);
      const targetGroup = parts[partName] || parts.torso;
      targetGroup.add(mesh);
    }

    return {
      root,
      parts,
      meta: { height, standingWidth, triCount, armLTpose, armRTpose }
    };
  }

  return { load };
})();
