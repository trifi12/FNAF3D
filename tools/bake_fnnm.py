#!/usr/bin/env python3
import os
import posixpath
import struct
import sys

def dir_of(path):
    d = os.path.dirname(path)
    return d if d else "."

def parse_mtl(mtl_path, obj_dir):
    mats = {}
    if not os.path.exists(mtl_path):
        return mats
    cur_mat = None
    with open(mtl_path, "r", encoding="utf-8", errors="ignore") as f:
        for line in f:
            t = line.lstrip(" \t\r\n")
            if not t or t.startswith("#"):
                continue
            parts = t.split()
            tag = parts[0]
            if tag == "newmtl" and len(parts) >= 2:
                cur_mat = parts[1]
                mats.setdefault(cur_mat, [200, 200, 200, False, ""])
            elif tag == "Kd" and cur_mat and len(parts) >= 4:
                r = max(0, min(255, int(float(parts[1]) * 255.0)))
                g = max(0, min(255, int(float(parts[2]) * 255.0)))
                b = max(0, min(255, int(float(parts[3]) * 255.0)))
                mats[cur_mat][0] = r
                mats[cur_mat][1] = g
                mats[cur_mat][2] = b
            elif tag == "map_Kd" and cur_mat:
                tex_rel = t[6:].strip()
                mats[cur_mat][3] = True
                mats[cur_mat][4] = posixpath.normpath(f"{obj_dir}/{tex_rel}")
    return mats

def bake_obj(obj_path):
    obj_dir = dir_of(obj_path)
    pos = []
    uvs = []
    norms = []
    materials = {}
    batches = {}
    batch_order = []
    tri_count = 0
    min_y, max_y = 1e9, -1e9
    min_head_y, max_head_y = 1e9, -1e9
    max_arm_y = -1e9
    max_leg_y = -1e9
    arm_l_min_x, arm_l_max_x, arm_l_min_y, arm_l_max_y = 1e9, -1e9, 1e9, -1e9
    arm_r_min_x, arm_r_max_x, arm_r_min_y, arm_r_max_y = 1e9, -1e9, 1e9, -1e9
    core_min_x, core_max_x = 1e9, -1e9

    cur_part = "torso"
    cur_mat = "body"

    with open(obj_path, "r", encoding="utf-8", errors="ignore") as f:
        for line in f:
            p = line.lstrip(" \t")
            if not p or p.startswith("#"):
                continue
            if p.startswith("v "):
                _, xs, ys, zs = p.split()[:4]
                x, y, z = float(xs), float(ys), float(zs)
                pos.append((x, y, z))
                if y < min_y: min_y = y
                if y > max_y: max_y = y
            elif p.startswith("vt "):
                parts = p.split()
                uvs.append((float(parts[1]), float(parts[2])))
            elif p.startswith("vn "):
                parts = p.split()
                norms.append((float(parts[1]), float(parts[2]), float(parts[3])))
            elif p.startswith("f "):
                key = (cur_part, cur_mat)
                if key not in batches:
                    batches[key] = []
                    batch_order.append(key)
                b = batches[key]
                tokens = p[2:].split()[:3]
                for tok in tokens:
                    comps = tok.split("/")
                    vi = int(comps[0]) if comps[0] else 0
                    ti = int(comps[1]) if len(comps) > 1 and comps[1] else 1
                    ni = int(comps[2]) if len(comps) > 2 and comps[2] else 1
                    vp = pos[vi - 1] if 0 < vi <= len(pos) else (0.0, 0.0, 0.0)
                    uv = uvs[ti - 1] if 0 < ti <= len(uvs) else (0.0, 0.0)
                    n = norms[ni - 1] if 0 < ni <= len(norms) else (0.0, 1.0, 0.0)
                    b.append((vp[0], vp[1], vp[2], uv[0], uv[1], n[0], n[1], n[2]))
                    vx, vy, vz = vp
                    if cur_part == "head":
                        if vy < min_head_y: min_head_y = vy
                        if vy > max_head_y: max_head_y = vy
                        if vx < core_min_x: core_min_x = vx
                        if vx > core_max_x: core_max_x = vx
                    elif cur_part == "arm_l":
                        if vy > max_arm_y: max_arm_y = vy
                        if vx < arm_l_min_x: arm_l_min_x = vx
                        if vx > arm_l_max_x: arm_l_max_x = vx
                        if vy < arm_l_min_y: arm_l_min_y = vy
                        if vy > arm_l_max_y: arm_l_max_y = vy
                    elif cur_part == "arm_r":
                        if vy > max_arm_y: max_arm_y = vy
                        if vx < arm_r_min_x: arm_r_min_x = vx
                        if vx > arm_r_max_x: arm_r_max_x = vx
                        if vy < arm_r_min_y: arm_r_min_y = vy
                        if vy > arm_r_max_y: arm_r_max_y = vy
                    else:
                        if cur_part in ("leg_l", "leg_r") and vy > max_leg_y:
                            max_leg_y = vy
                        if vx < core_min_x: core_min_x = vx
                        if vx > core_max_x: core_max_x = vx
                tri_count += 1
            elif p.startswith("g "):
                parts = p.split()
                if len(parts) >= 2:
                    cur_part = parts[1]
            elif line.startswith("usemtl "):
                parts = line[7:].split()
                if parts:
                    cur_mat = parts[0]
            elif line.startswith("mtllib "):
                mtl_name = line[7:].strip()
                materials.update(parse_mtl(f"{obj_dir}/{mtl_name}", obj_dir))

    height = (max_y - min_y) if max_y > min_y else 2.15
    leg_pivot_y = (max_leg_y - height * 0.045) if max_leg_y > 0.0 else (height * 0.44)
    arm_pivot_y = (max_arm_y - height * 0.055) if max_arm_y > 0.0 else (height * 0.72)
    head_pivot_y = (min_head_y + height * 0.035) if max_head_y > min_head_y else (height * 0.80)

    arm_l_span_x = (arm_l_max_x - arm_l_min_x) if arm_l_max_x > arm_l_min_x else 0.0
    arm_l_span_y = (arm_l_max_y - arm_l_min_y) if arm_l_max_y > arm_l_min_y else 0.0
    arm_l_tpose = (arm_l_span_x > arm_l_span_y * 1.05) and (arm_l_max_x > 0.35)
    arm_l_socket_offset_x = 0.0
    arm_l_pivot_z = 0.0
    if arm_l_max_x > arm_l_min_x:
        sum_y, sum_z, cnt = 0.0, 0.0, 0
        for (part, mat) in batch_order:
            if part != "arm_l": continue
            for v in batches[(part, mat)]:
                if v[0] <= arm_l_min_x + 0.14 and v[1] >= arm_l_max_y - 0.18:
                    sum_y += v[1]
                    sum_z += v[2]
                    cnt += 1
        arm_l_pivot_x = arm_l_min_x + min(0.055, arm_l_span_x * 0.06)
        arm_l_pivot_y = (sum_y / cnt) if cnt > 0 else ((arm_l_max_y - 0.10) if arm_l_tpose else (arm_l_max_y - height * 0.05))
        arm_l_pivot_z = (sum_z / cnt) if cnt > 0 else 0.0
        if arm_l_tpose and core_max_x > core_min_x:
            arm_l_socket_offset_x = min(0.0, (core_max_x - 0.022) - arm_l_pivot_x)
    else:
        arm_l_pivot_x = 0.25
        arm_l_pivot_y = arm_pivot_y

    arm_r_span_x = (arm_r_max_x - arm_r_min_x) if arm_r_max_x > arm_r_min_x else 0.0
    arm_r_span_y = (arm_r_max_y - arm_r_min_y) if arm_r_max_y > arm_r_min_y else 0.0
    arm_r_tpose = (arm_r_span_x > arm_r_span_y * 1.05) and (arm_r_min_x < -0.35)
    arm_r_socket_offset_x = 0.0
    arm_r_pivot_z = 0.0
    if arm_r_max_x > arm_r_min_x:
        sum_y, sum_z, cnt = 0.0, 0.0, 0
        for (part, mat) in batch_order:
            if part != "arm_r": continue
            for v in batches[(part, mat)]:
                if v[0] >= arm_r_max_x - 0.14 and v[1] >= arm_r_max_y - 0.18:
                    sum_y += v[1]
                    sum_z += v[2]
                    cnt += 1
        arm_r_pivot_x = arm_r_max_x - min(0.055, arm_r_span_x * 0.06)
        arm_r_pivot_y = (sum_y / cnt) if cnt > 0 else ((arm_r_max_y - 0.10) if arm_r_tpose else (arm_r_max_y - height * 0.05))
        arm_r_pivot_z = (sum_z / cnt) if cnt > 0 else 0.0
        if arm_r_tpose and core_max_x > core_min_x:
            arm_r_socket_offset_x = max(0.0, (core_min_x + 0.022) - arm_r_pivot_x)
    else:
        arm_r_pivot_x = -0.25
        arm_r_pivot_y = arm_pivot_y

    core_w = (core_max_x - core_min_x) if core_max_x > core_min_x else 0.72
    standing_width = max(0.75, core_w + 0.24)

    out_path = obj_path[:-4] + ".fnnm"
    with open(out_path, "wb") as out:
        out.write(b"FNNM")
        out.write(struct.pack("<IQ", 1, tri_count))
        out.write(struct.pack("<ffffffffffffBBf",
            height, standing_width, leg_pivot_y, arm_pivot_y,
            arm_l_pivot_x, arm_l_pivot_y, arm_l_pivot_z, arm_l_socket_offset_x,
            arm_r_pivot_x, arm_r_pivot_y, arm_r_pivot_z, arm_r_socket_offset_x,
            1 if arm_l_tpose else 0, 1 if arm_r_tpose else 0, head_pivot_y))
        out.write(struct.pack("<II", len(materials), len(batch_order)))
        for mname, (r, g, b, has_tex, tex_path) in materials.items():
            mb = mname.encode("utf-8")
            tb = tex_path.encode("utf-8")
            out.write(struct.pack("<I", len(mb)))
            out.write(mb)
            out.write(struct.pack("<BBBB", r, g, b, 1 if has_tex else 0))
            out.write(struct.pack("<I", len(tb)))
            out.write(tb)
        for key in batch_order:
            part, mat = key
            verts = batches[key]
            pb = part.encode("utf-8")
            mb = mat.encode("utf-8")
            out.write(struct.pack("<I", len(pb))); out.write(pb)
            out.write(struct.pack("<I", len(mb))); out.write(mb)
            out.write(struct.pack("<I", len(verts)))
            for v in verts:
                out.write(struct.pack("<8f", *v))
    print(f"Baked {out_path} ({tri_count} tris, {len(batch_order)} batches)")

if __name__ == "__main__":
    model_dir = sys.argv[1] if len(sys.argv) > 1 else "assets/models"
    for name in sorted(os.listdir(model_dir)):
        if name.endswith(".obj"):
            bake_obj(os.path.join(model_dir, name))
