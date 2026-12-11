#!/usr/bin/env python3
import json
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PWA_ASSETS = os.path.join(ROOT, "pwa", "assets")

def export_world_json(out_path):
    with open(os.path.join(ROOT, "src", "WorldMap.cpp"), "r", encoding="utf-8") as f:
        src = f.read()

    kCeilingH = 4.20
    kDoorH = 3.90
    boxes = []
    doors = []

    def add_box(x, y, z, sx, sy, sz, tex_kind, solid):
        boxes.append({
            "x": round(x, 4), "y": round(y, 4), "z": round(z, 4),
            "sx": round(sx, 4), "sy": round(sy, 4), "sz": round(sz, 4),
            "tex": tex_kind, "solid": bool(solid)
        })

    def add_wall_segment(x1, z1, x2, z2, tex_kind):
        min_x, max_x = min(x1, x2), max(x1, x2)
        min_z, max_z = min(z1, z2), max(z1, z2)
        add_box(min_x, 0.0, min_z, max_x - min_x, kCeilingH, max_z - min_z, tex_kind, True)

    def add_wall_poster(wx, wz, nx, nz, yb, w, h, tex_kind):
        thick = 0.04
        if nx != 0:
            x = wx + 0.01 if nx > 0 else wx - thick - 0.01
            add_box(x, yb, wz - w * 0.5, thick, h, w, tex_kind, False)
        else:
            z = wz + 0.01 if nz > 0 else wz - thick - 0.01
            add_box(wx - w * 0.5, yb, z, w, h, thick, tex_kind, False)

    def add_detailed_table(cx, cz):
        tw, td = 2.4, 1.2
        x, z = cx - tw * 0.5, cz - td * 0.5
        add_box(x, 0.76, z, tw, 0.09, td, 4, True)
        add_box(x + 0.1, 0.0, z + 0.1, 0.08, 0.76, 0.08, 3, False)
        add_box(x + tw - 0.18, 0.0, z + 0.1, 0.08, 0.76, 0.08, 3, False)
        add_box(x + 0.1, 0.0, z + td - 0.18, 0.08, 0.76, 0.08, 3, False)
        add_box(x + tw - 0.18, 0.0, z + td - 0.18, 0.08, 0.76, 0.08, 3, False)
        add_box(x + 0.38, 0.85, z + 0.25, 0.24, 0.03, 0.24, 5, False)
        add_box(x + 1.62, 0.85, z + 0.72, 0.24, 0.03, 0.24, 5, False)
        add_box(x + 1.06, 0.85, z + 0.48, 0.18, 0.24, 0.18, 1, False)
        for ox in (0.42, 1.56):
            for side in (0, 1):
                czp = (z - 0.52) if side == 0 else (z + td + 0.14)
                add_box(x + ox, 0.44, czp, 0.42, 0.06, 0.38, 2, True)
                add_box(x + ox + 0.02, 0.0, czp + 0.02, 0.06, 0.44, 0.06, 3, False)
                add_box(x + ox + 0.36, 0.0, czp + 0.02, 0.06, 0.44, 0.06, 3, False)
                add_box(x + ox + 0.02, 0.0, czp + 0.32, 0.06, 0.44, 0.06, 3, False)
                add_box(x + ox + 0.36, 0.0, czp + 0.32, 0.06, 0.44, 0.06, 3, False)
                bz = (czp - 0.04) if side == 0 else (czp + 0.38)
                add_box(x + ox, 0.50, bz, 0.44, 0.48, 0.06, 2, False)

    def add_arcade(x, z, facing_south):
        add_box(x, 0.0, z, 0.85, 1.95, 0.80, 3, True)
        sz = (z + 0.78) if facing_south else (z - 0.03)
        add_box(x + 0.12, 1.05, sz, 0.61, 0.48, 0.05, 5, False)
        add_box(x + 0.08, 1.65, sz, 0.69, 0.22, 0.05, 1, False)

    def add_stall(x, z, w, d, door_east):
        add_box(x, 0.0, z, w, 2.2, 0.08, 3, True)
        add_box(x, 0.0, z + d, w, 2.2, 0.08, 3, True)
        if door_east:
            add_box(x, 0.0, z, 0.08, 2.2, d, 3, True)
        else:
            add_box(x + w, 0.0, z, 0.08, 2.2, d, 3, True)
        add_box(x + w * 0.35, 0.0, z + d * 0.32, 0.46, 0.44, 0.54, 4, True)
        add_box(x + w * 0.35, 0.44, z + d * 0.20, 0.46, 0.42, 0.20, 4, False)

    m = re.search(r"void WorldMap::buildFNAF1Pizzeria\(\)\s*\{(.*?)\n\}", src, re.S)
    body = m.group(1)
    env = {"kCeilingH": kCeilingH, "kDoorH": kDoorH, "true": True, "false": False}
    for line in body.splitlines():
        line = line.split("//")[0].strip()
        if not line:
            continue
        def eval_args(arg_str):
            s = re.sub(r"(\d+\.\d*|\d+)f\b", r"\1", arg_str)
            return eval(f"[{s}]", {"__builtins__": {}}, env)
        if line.startswith("addWallSegment("):
            add_wall_segment(*eval_args(line[len("addWallSegment("):-2]))
        elif line.startswith("addBox("):
            add_box(*eval_args(line[len("addBox("):-2]))
        elif line.startswith("addWallPoster("):
            add_wall_poster(*eval_args(line[len("addWallPoster("):-2]))
        elif line.startswith("addDetailedTable("):
            add_detailed_table(*eval_args(line[len("addDetailedTable("):-2]))
        elif line.startswith("addArcadeCabinet("):
            add_arcade(*eval_args(line[len("addArcadeCabinet("):-2]))
        elif line.startswith("addBathroomStall("):
            add_stall(*eval_args(line[len("addBathroomStall("):-2]))
        elif line.startswith("doors_.push_back("):
            doors.append({"x": 11.95 if "LEFT" in line else 18.05, "z": 28.30, "width": 2.40, "label": "LEFT DOOR" if "LEFT" in line else "RIGHT DOOR"})

    with open(out_path, "w", encoding="utf-8") as f:
        json.dump({"boxes": boxes, "doors": doors}, f, separators=(",", ":"))
    print(f"Exported {out_path} ({len(boxes)} boxes, {len(doors)} doors)")

def prepare_assets():
    for sub in ("models", "textures", "audio"):
        os.makedirs(os.path.join(PWA_ASSETS, sub), exist_ok=True)

    export_world_json(os.path.join(PWA_ASSETS, "world.json"))

    # 1. Bake decimated .fnnm models
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import bake_fnnm
    src_models = os.path.join(ROOT, "assets", "models")
    dst_models = os.path.join(PWA_ASSETS, "models")
    for name in sorted(os.listdir(src_models)):
        if name.endswith(".obj"):
            obj_p = os.path.join(src_models, name)
            fnnm_p = obj_p[:-4] + ".fnnm"
            if not os.path.exists(fnnm_p):
                bake_fnnm.bake_obj(obj_p)
            shutil.copy2(fnnm_p, os.path.join(dst_models, name[:-4] + ".fnnm"))

    # 2. Optimize textures (max 512px for mobile WebGL)
    src_tex = os.path.join(ROOT, "assets", "textures")
    dst_tex = os.path.join(PWA_ASSETS, "textures")
    try:
        from PIL import Image
        has_pil = True
    except ImportError:
        has_pil = False

    for name in sorted(os.listdir(src_tex)):
        sp = os.path.join(src_tex, name)
        dp = os.path.join(dst_tex, name)
        if not os.path.isfile(sp):
            continue
        if has_pil and name.lower().endswith(".png") and os.path.getsize(sp) > 300_000 and name not in ("menu_bg.png", "static_noise.png"):
            with Image.open(sp) as im:
                if max(im.size) > 512:
                    im.thumbnail((512, 512), Image.Resampling.LANCZOS)
                im.save(dp, optimize=True)
        else:
            shutil.copy2(sp, dp)

    # 3. Copy .wav and convert .ogg -> .mp3 for iOS Safari compatibility
    src_aud = os.path.join(ROOT, "assets", "audio")
    dst_aud = os.path.join(PWA_ASSETS, "audio")
    for name in sorted(os.listdir(src_aud)):
        sp = os.path.join(src_aud, name)
        if not os.path.isfile(sp):
            continue
        if name.endswith(".ogg"):
            mp3_name = name[:-4] + ".mp3"
            dp = os.path.join(dst_aud, mp3_name)
            if shutil.which("ffmpeg"):
                subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", sp, "-q:a", "4", dp], check=True)
        else:
            shutil.copy2(sp, os.path.join(dst_aud, name))

if __name__ == "__main__":
    prepare_assets()
