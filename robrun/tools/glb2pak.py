"""Convert a rigged .glb character into a robrun custom-model .pak (MKPK container + RRM1 mesh).

Usage:
    py glb2pak.py model.glb [out.pak] [--ref "Rick Sanchez.pak"] [--yaw DEG] [--atlas 2048]

The game skins the model with its own 53-bone character rig (M_spine_1_jnt, L_arm_1_jnt, ...) in an A-pose,
so the converter maps the .glb's bones onto that rig, re-poses the mesh into the rig's A-pose and scales it to
the game's height. The game rig (names, rest positions, bone records) is read from a working reference .pak.
Only the Python standard library is used. Textures must be PNG (JPEG textures become a grey area).
"""
import argparse
import json
import math
import os
import re
import struct
import zlib

DEFAULT_REF = os.path.join(os.path.expanduser("~"), "Desktop", "templates", "models", "Rick Sanchez.pak")

# ----------------------------------------------------------------------------------------------- small math
def mat_mul(a, b):  # 4x4 column-major
    r = [0.0] * 16
    for c in range(4):
        for row in range(4):
            r[c * 4 + row] = sum(a[k * 4 + row] * b[c * 4 + k] for k in range(4))
    return r

def mat_from_trs(t, q, s):
    x, y, z, w = q
    sx, sy, sz = s
    return [
        (1 - 2 * (y * y + z * z)) * sx, (2 * (x * y + z * w)) * sx, (2 * (x * z - y * w)) * sx, 0.0,
        (2 * (x * y - z * w)) * sy, (1 - 2 * (x * x + z * z)) * sy, (2 * (y * z + x * w)) * sy, 0.0,
        (2 * (x * z + y * w)) * sz, (2 * (y * z - x * w)) * sz, (1 - 2 * (x * x + y * y)) * sz, 0.0,
        t[0], t[1], t[2], 1.0,
    ]

def xform_point(m, p):
    x, y, z = p
    return (m[0] * x + m[4] * y + m[8] * z + m[12], m[1] * x + m[5] * y + m[9] * z + m[13], m[2] * x + m[6] * y + m[10] * z + m[14])

def xform_dir(m, d):
    x, y, z = d
    return (m[0] * x + m[4] * y + m[8] * z, m[1] * x + m[5] * y + m[9] * z, m[2] * x + m[6] * y + m[10] * z)

def sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def add(a, b): return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
def scl(a, s): return (a[0] * s, a[1] * s, a[2] * s)
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def length(a): return math.sqrt(dot(a, a))
def norm(a):
    l = length(a)
    return (a[0] / l, a[1] / l, a[2] / l) if l > 1e-12 else (0.0, 1.0, 0.0)

def quat_between(a, b):
    """Shortest-arc rotation taking direction a to direction b."""
    a, b = norm(a), norm(b)
    d = dot(a, b)
    if d > 0.999999:
        return (0.0, 0.0, 0.0, 1.0)
    if d < -0.999999:
        axis = cross((1.0, 0.0, 0.0), a)
        if length(axis) < 1e-6:
            axis = cross((0.0, 1.0, 0.0), a)
        axis = norm(axis)
        return (axis[0], axis[1], axis[2], 0.0)
    c = cross(a, b)
    q = (c[0], c[1], c[2], 1.0 + d)
    l = math.sqrt(sum(x * x for x in q))
    return tuple(x / l for x in q)

def quat_rotate(q, v):
    x, y, z, w = q
    u = (x, y, z)
    t = scl(cross(u, v), 2.0)
    return add(add(v, scl(t, w)), cross(u, t))

# ----------------------------------------------------------------------------------------------- PNG codec
def png_decode(data):
    """Returns (width, height, rgba bytearray) or None for unsupported PNGs."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        return None
    pos, idat, plte, trns = 8, bytearray(), None, None
    w = h = depth = ctype = interlace = 0
    while pos < len(data):
        ln, typ = struct.unpack_from(">I4s", data, pos)
        body = data[pos + 8: pos + 8 + ln]
        pos += 12 + ln
        if typ == b"IHDR":
            w, h, depth, ctype, _, _, interlace = struct.unpack(">IIBBBBB", body)
        elif typ == b"PLTE":
            plte = body
        elif typ == b"tRNS":
            trns = body
        elif typ == b"IDAT":
            idat += body
        elif typ == b"IEND":
            break
    if interlace or ctype not in (0, 2, 3, 4, 6):
        return None
    if depth not in (8, 16) and not ( depth in (1, 2, 4) and ctype in (0, 3) ):
        return None
    ch = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
    bpp = max(1, ch * depth // 8)  # filter unit; 1 for sub-byte samples
    stride = (w * ch * depth + 7) // 8
    raw = zlib.decompress(bytes(idat))
    out = bytearray(stride * h)
    prev = bytearray(stride)
    p = 0
    for y in range(h):
        f = raw[p]
        line = bytearray(raw[p + 1: p + 1 + stride])
        p += 1 + stride
        if f == 1:
            for i in range(bpp, stride):
                line[i] = (line[i] + line[i - bpp]) & 255
        elif f == 2:
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 255
        elif f == 3:
            for i in range(stride):
                left = line[i - bpp] if i >= bpp else 0
                line[i] = (line[i] + ((left + prev[i]) >> 1)) & 255
        elif f == 4:
            for i in range(stride):
                a = line[i - bpp] if i >= bpp else 0
                b = prev[i]
                c = prev[i - bpp] if i >= bpp else 0
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 255
        out[y * stride:(y + 1) * stride] = line
        prev = line
    if depth == 16:  # keep the high byte of each sample
        out = out[0::2]
    elif depth < 8:  # unpack 1/2/4-bit grey or palette samples to one byte each
        per_byte, mask = 8 // depth, (1 << depth) - 1
        gain = 255 // mask if ctype == 0 else 1
        expanded = bytearray(w * h)
        for y in range(h):
            row = out[y * stride:(y + 1) * stride]
            for x in range(w):
                byte = row[x // per_byte]
                shift = 8 - depth * (x % per_byte + 1)
                expanded[y * w + x] = ((byte >> shift) & mask) * gain
        out = expanded
    rgba = bytearray(w * h * 4)
    n = w * h
    if ctype == 6:
        rgba[:] = out
    elif ctype == 2:
        rgba[0::4], rgba[1::4], rgba[2::4] = out[0::3], out[1::3], out[2::3]
        rgba[3::4] = b"\xff" * n
    elif ctype == 0:
        rgba[0::4] = rgba[1::4] = rgba[2::4] = out
        rgba[3::4] = b"\xff" * n
    elif ctype == 4:
        rgba[0::4] = rgba[1::4] = rgba[2::4] = out[0::2]
        rgba[3::4] = out[1::2]
    elif ctype == 3:
        pal = [tuple(plte[i * 3:i * 3 + 3]) + ((trns[i] if trns and i < len(trns) else 255),) for i in range(len(plte) // 3)]
        for i, idx in enumerate(out[:n]):
            rgba[i * 4:i * 4 + 4] = bytes(pal[idx] if idx < len(pal) else (0, 0, 0, 255))
    return w, h, rgba

def png_encode(w, h, rgba):
    raw = bytearray()
    row = w * 4
    for y in range(h):
        raw.append(0)
        raw += rgba[y * row:(y + 1) * row]
    def chunk(t, b):
        return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + chunk(b"IEND", b""))

def resample(src_w, src_h, src, dst_w, dst_h):
    """Nearest-neighbour RGBA resize."""
    out = bytearray(dst_w * dst_h * 4)
    xs = [min(src_w - 1, (x * src_w) // dst_w) * 4 for x in range(dst_w)]
    for y in range(dst_h):
        sy = min(src_h - 1, (y * src_h) // dst_h) * src_w * 4
        o = y * dst_w * 4
        for x, sx in enumerate(xs):
            out[o:o + 4] = src[sy + sx:sy + sx + 4]
            o += 4
    return out

# ----------------------------------------------------------------------------------------------- glTF reading
COMP = {5120: ("b", 1, 127.0), 5121: ("B", 1, 255.0), 5122: ("h", 2, 32767.0), 5123: ("H", 2, 65535.0),
        5125: ("I", 4, None), 5126: ("f", 4, None)}
NCOMP = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}

class Glb:
    def __init__(self, path):
        data = open(path, "rb").read()
        if data[:4] != b"glTF":
            raise SystemExit("not a .glb file (expected binary glTF)")
        pos, self.json, self.bin = 12, None, b""
        while pos < len(data):
            ln, typ = struct.unpack_from("<I4s", data, pos)
            body = data[pos + 8: pos + 8 + ln]
            if typ == b"JSON":
                self.json = json.loads(body)
            elif typ == b"BIN\0":
                self.bin = body
            pos += 8 + ln
        g = self.json
        self.nodes = g.get("nodes", [])
        self.parent = {}
        for i, n in enumerate(self.nodes):
            for c in n.get("children", []):
                self.parent[c] = i
        self.world = [None] * len(self.nodes)
        for i in range(len(self.nodes)):
            self._world(i)

    def _local(self, n):
        if "matrix" in n:
            return list(map(float, n["matrix"]))
        return mat_from_trs(n.get("translation", [0, 0, 0]), n.get("rotation", [0, 0, 0, 1]), n.get("scale", [1, 1, 1]))

    def _world(self, i):
        if self.world[i] is None:
            loc = self._local(self.nodes[i])
            p = self.parent.get(i)
            self.world[i] = mat_mul(self._world(p), loc) if p is not None else loc
        return self.world[i]

    def buffer_view(self, idx):
        bv = self.json["bufferViews"][idx]
        off = bv.get("byteOffset", 0)
        return self.bin[off: off + bv["byteLength"]], bv.get("byteStride")

    def accessor(self, idx):
        acc = self.json["accessors"][idx]
        fmt, size, normdiv = COMP[acc["componentType"]]
        nc = NCOMP[acc["type"]]
        count = acc["count"]
        if "bufferView" not in acc:
            return [tuple([0] * nc) for _ in range(count)]
        raw, stride = self.buffer_view(acc["bufferView"])
        base = acc.get("byteOffset", 0)
        stride = stride or size * nc
        st = struct.Struct("<" + fmt * nc)
        out = [st.unpack_from(raw, base + i * stride) for i in range(count)]
        if acc.get("normalized") and normdiv:
            out = [tuple(max(-1.0, x / normdiv) for x in v) for v in out]
        return out

    def image_bytes(self, tex_index):
        tex = self.json["textures"][tex_index]
        img = self.json["images"][tex.get("source", 0)]
        if "bufferView" in img:
            return self.buffer_view(img["bufferView"])[0], img.get("mimeType", "")
        return None, img.get("uri", "")

# ----------------------------------------------------------------------------------------------- reference rig
def load_reference(path):
    data = open(path, "rb").read()
    if data[:4] != b"MKPK":
        raise SystemExit(f"reference is not a .pak: {path}")
    cnt = struct.unpack_from("<I", data, 8)[0]
    for i in range(cnt):
        e = data[16 + i * 64: 16 + (i + 1) * 64]
        if e[:56].split(b"\0")[0] == b"model.rrm":
            off, sz = struct.unpack_from("<II", e, 56)
            rrm = data[off: off + sz]
            break
    else:
        raise SystemExit("reference .pak has no model.rrm")
    _, vc, ic, bc = struct.unpack_from("<4sIII", rrm, 0)
    base = 16 + vc * 64 + ic * 4
    bones = []
    for b in range(bc):
        rec = rrm[base + b * 288: base + (b + 1) * 288]
        bones.append((rec[:48].split(b"\0")[0].decode(), struct.unpack_from("<3f", rec, 48), rec))
    if not bones:
        raise SystemExit("reference .pak has no bones")
    return bones

# Game rig structure: bone -> bone it points at (for re-posing); bones without one inherit their parent's rotation.
def rig_tables(names):
    aim, parent = {}, {}
    def link(a, b):
        if a in names and b in names:
            aim[a] = b
    chain = ["M_spine_1_jnt", "M_spine_2_jnt", "M_spine_3_jnt", "M_neck_jnt", "M_head_1_jnt"]
    for a, b in zip(chain, chain[1:]):
        link(a, b)
        parent[b] = a
    for s in "LR":
        arm = [f"{s}_arm_0_jnt", f"{s}_arm_1_jnt", f"{s}_arm_2_jnt", f"{s}_arm_3_jnt"]
        for a, b in zip(arm, arm[1:]):
            link(a, b)
            parent[b] = a
        parent[arm[0]] = "M_spine_3_jnt"
        parent[f"{s}_armTwist_jnt"] = arm[1]
        link(arm[3], f"{s}_middle_1_jnt")
        for f in ("thumb", "index", "middle", "ring", "pinky"):
            seg = [f"{s}_{f}_{i}_jnt" for i in (1, 2, 3)]
            parent[seg[0]] = arm[3]
            for a, b in zip(seg, seg[1:]):
                link(a, b)
                parent[b] = a
        leg = [f"{s}_leg_1_jnt", f"{s}_leg_2_jnt", f"{s}_leg_3_jnt", f"{s}_foot_1_jnt"]
        parent[leg[0]] = "M_spine_1_jnt"
        for a, b in zip(leg, leg[1:]):
            link(a, b)
            parent[b] = a
    return aim, parent

# ----------------------------------------------------------------------------------------------- bone mapping
FINGERS = ("thumb", "index", "middle", "ring", "pinky")

def classify(raw_name):
    """Maps a source bone name to (game bone name or role, side). Returns (None, None) when unknown."""
    n = raw_name.lower()
    for pre in ("mixamorig:", "mixamorig_", "mixamorig", "valvebiped.", "bip01_", "bip01 ", "bip01", "j_bip_", "j_sec_",
                "def-", "def_", "orig-", "armature|", "armature_"):
        n = n.replace(pre, "")
    n = re.sub(r"[ .:\-|]+", "_", n)
    n = re.sub(r"_\d+$", "", n)          # sketchfab-style unique suffix
    n = n.strip("_")
    side = None
    if "left" in n:
        side, n = "L", n.replace("left", "_")
    elif "right" in n:
        side, n = "R", n.replace("right", "_")
    else:
        m = re.search(r"(^|_)(l|r)(_|$)", n)
        if m:
            side = m.group(2).upper()
            n = n[:m.start()] + "_" + n[m.end():]
    core = re.sub(r"_+", "_", n).strip("_")
    core = re.sub(r"^c_", "", core)  # VRM centre marker (J_Bip_C_Hips)
    flat = core.replace("_", "")
    if any(k in flat for k in ("twist", "roll", "bend", "end", "nub", "tip", "attachment", "forward", "ik", "pole", "target")):
        if not any(f in flat for f in FINGERS + ("finger",)):
            if "twist" not in flat and "roll" not in flat:
                return None, side  # helper bones: inherit their parent's mapping
    # fingers
    m = re.match(r".*finger(\d)(\d)?", flat)   # ValveBiped: Finger0..4 = thumb..pinky, second digit = segment
    if m and side:
        f = FINGERS[min(int(m.group(1)), 4)]
        seg = 1 + (int(m.group(2)) if m.group(2) else 0)
        return f"{side}_{f}_{min(seg, 3)}_jnt", side
    for f, keys in (("thumb", ("thumb",)), ("index", ("index",)), ("middle", ("middle",)), ("ring", ("ring",)), ("pinky", ("pinky", "little"))):
        if any(k in flat for k in keys) and side:
            seg = 1
            if "proximal" in flat:
                seg = 1
            elif "intermediate" in flat:
                seg = 2
            elif "distal" in flat:
                seg = 3
            else:
                d = re.findall(r"(\d)", flat)
                if d:
                    seg = int(d[-1])
                    if f == "thumb" and "metacarpal" in flat:
                        seg = 1
            return f"{side}_{f}_{max(1, min(seg, 3))}_jnt", side
    if side:
        if "hand" in flat or "wrist" in flat:
            return f"{side}_arm_3_jnt", side
        if any(k in flat for k in ("forearm", "lowerarm", "elbow")):
            return f"{side}_arm_2_jnt", side
        if any(k in flat for k in ("upperarm", "uparm")) or flat == "arm":
            return f"{side}_arm_1_jnt", side
        if any(k in flat for k in ("clavicle", "shoulder", "collar")):
            return f"{side}_arm_0_jnt", side
        if "toe" in flat:
            return f"{side}_foot_1_jnt", side
        if "foot" in flat or "ankle" in flat:
            return f"{side}_leg_3_jnt", side
        if any(k in flat for k in ("thigh", "upleg", "upperleg")):
            return f"{side}_leg_1_jnt", side
        if any(k in flat for k in ("calf", "lowerleg", "shin", "knee")) or flat == "leg":
            return f"{side}_leg_2_jnt", side
        return None, side
    if flat in ("hips", "hip", "pelvis", "root_hips"):
        return "M_spine_1_jnt", None
    if "spine" in flat or "chest" in flat:
        return "SPINE_CHAIN", None
    if "neck" in flat:
        return "M_neck_jnt", None
    if "head" in flat and "top" not in flat:
        return "M_head_1_jnt", None
    return None, None

def build_mapping(glb, joint_nodes, joint_pos, ref_names):
    """joint node index -> game bone name (every joint resolved; unknown ones inherit an ancestor's bone)."""
    direct, spine = {}, []
    for j in joint_nodes:
        name = glb.nodes[j].get("name", f"node{j}")
        bone, _ = classify(name)
        if bone == "SPINE_CHAIN":
            spine.append(j)
        elif bone in ref_names:
            direct[j] = bone
    # Spine chain: spread over spine_1..3 by height between hips and neck.
    hips = next((j for j, b in direct.items() if b == "M_spine_1_jnt"), None)
    neck = next((j for j, b in direct.items() if b == "M_neck_jnt"), None)
    spine.sort(key=lambda j: joint_pos[j][1])
    if spine:
        if hips is None:
            hips = spine.pop(0)
            direct[hips] = "M_spine_1_jnt"
        lo = joint_pos[hips][1]
        hi = joint_pos[neck][1] if neck is not None else (joint_pos[spine[-1]][1] + 0.1)
        for j in spine:
            t = (joint_pos[j][1] - lo) / max(1e-6, hi - lo)
            direct[j] = "M_spine_2_jnt" if t < 0.4 else "M_spine_3_jnt"
    mapping = {}
    for j in joint_nodes:
        k = j
        while k is not None and k not in direct:
            k = glb.parent.get(k)
        if k is not None:
            mapping[j] = direct[k]
    # Joints with no mapped ancestor (e.g. a root above the hips): nearest mapped joint by position.
    mapped = [j for j in joint_nodes if j in direct]
    for j in joint_nodes:
        if j not in mapping and mapped:
            nearest = min(mapped, key=lambda m: length(sub(joint_pos[m], joint_pos[j])))
            mapping[j] = direct[nearest]
    return mapping, direct

# ----------------------------------------------------------------------------------------------- conversion
def convert(args):
    ref = load_reference(args.ref)
    ref_names = [b[0] for b in ref]
    ref_index = {n: i for i, n in enumerate(ref_names)}
    ref_rest = {n: p for n, p, _ in ref}
    aim, rig_parent = rig_tables(set(ref_names))

    glb = Glb(args.input)
    g = glb.json
    to_unity = lambda p: (-p[0], p[1], p[2])  # glTF is right-handed, Unity left-handed: mirror X

    # Collect every triangle primitive in the scene with its bind-pose vertices (world space, Unity axes).
    verts, normals, uvs, joints, weights, tris, prim_mat = [], [], [], [], [], [], []
    joint_nodes = set()
    for node_i, node in enumerate(glb.nodes):
        if "mesh" not in node:
            continue
        skin = g["skins"][node["skin"]] if "skin" in node else None
        if skin:
            ibms = glb.accessor(skin["inverseBindMatrices"]) if "inverseBindMatrices" in skin else [mat_from_trs([0, 0, 0], [0, 0, 0, 1], [1, 1, 1])] * len(skin["joints"])
            skin_mats = [mat_mul(glb.world[j], list(ibms[k])) for k, j in enumerate(skin["joints"])]
            joint_nodes.update(skin["joints"])
        for prim in g["meshes"][node["mesh"]]["primitives"]:
            if prim.get("mode", 4) != 4 or "POSITION" not in prim["attributes"]:
                continue
            a = prim["attributes"]
            pos = glb.accessor(a["POSITION"])
            nrm = glb.accessor(a["NORMAL"]) if "NORMAL" in a else [(0.0, 1.0, 0.0)] * len(pos)
            uv = glb.accessor(a["TEXCOORD_0"]) if "TEXCOORD_0" in a else [(0.0, 0.0)] * len(pos)
            jnt = glb.accessor(a["JOINTS_0"]) if skin and "JOINTS_0" in a else None
            wgt = glb.accessor(a["WEIGHTS_0"]) if skin and "WEIGHTS_0" in a else None
            idx = [i[0] for i in glb.accessor(prim["indices"])] if "indices" in prim else list(range(len(pos)))
            base = len(verts)
            for i, p in enumerate(pos):
                if jnt:
                    m = [0.0] * 16
                    total = 0.0
                    infl = []
                    for k in range(4):
                        w = wgt[i][k]
                        if w > 0:
                            sm = skin_mats[jnt[i][k]]
                            m = [m[e] + sm[e] * w for e in range(16)]
                            total += w
                            infl.append((skin["joints"][jnt[i][k]], w))
                    if total <= 0:
                        m = glb.world[node_i]
                        infl = []
                    else:
                        m = [e / total for e in m]
                    wp, wn = xform_point(m, p), xform_dir(m, nrm[i])
                else:
                    wp, wn = xform_point(glb.world[node_i], p), xform_dir(glb.world[node_i], nrm[i])
                    infl = []
                verts.append(to_unity(wp))
                normals.append(norm(to_unity(wn)))
                uvs.append(uv[i])
                joints.append(infl)
            for t in range(0, len(idx) - 2, 3):
                tris.append((base + idx[t], base + idx[t + 2], base + idx[t + 1]))  # mirrored: flip winding
            prim_mat.append((base, len(verts), prim.get("material")))
    if not verts:
        raise SystemExit("no triangle meshes found in the .glb")
    if not joint_nodes:
        raise SystemExit("the .glb has no skeleton (skin); only rigged character models can be converted")
    print(f"mesh: {len(verts)} vertices, {len(tris)} triangles, {len(joint_nodes)} skin joints")
    if len(verts) > 65535:
        print("warning: more than 65535 vertices; the model may not display (16-bit index buffers)")

    joint_nodes = sorted(joint_nodes)
    joint_pos = {j: to_unity(xform_point(glb.world[j], (0.0, 0.0, 0.0))) for j in joint_nodes}
    mapping, direct = build_mapping(glb, joint_nodes, joint_pos, set(ref_names))
    mapped_bones = sorted(set(direct.values()), key=lambda n: ref_index[n])
    print(f"mapped {len(mapped_bones)}/{len(ref_names)} game bones:", ", ".join(mapped_bones))
    for must in ("M_spine_1_jnt", "M_head_1_jnt", "L_arm_1_jnt", "R_arm_1_jnt", "L_leg_1_jnt", "R_leg_1_jnt"):
        if must not in direct.values():
            print(f"warning: no source bone found for {must}; that body part will not animate correctly")

    # Primary source joint per game bone (the one highest in the hierarchy).
    def depth(j):
        d = 0
        while j in glb.parent:
            j, d = glb.parent[j], d + 1
        return d
    primary = {}
    for j, b in direct.items():
        if b not in primary or depth(j) < depth(primary[b]):
            primary[b] = j

    # Some exports (e.g. Sketchfab) leave the skeleton shifted away from the mesh. The centre-line bones should sit
    # inside the vertices they move: measure that horizontal offset and move the skeleton onto the mesh.
    diffs = []
    for b in ("M_spine_1_jnt", "M_spine_2_jnt", "M_spine_3_jnt", "M_neck_jnt", "M_head_1_jnt"):
        if b not in primary:
            continue
        sx = sz = sw = 0.0
        for i, v in enumerate(verts):
            w = sum(wt for j, wt in joints[i] if mapping.get(j) == b)
            if w > 0.5:
                sx, sz, sw = sx + v[0] * w, sz + v[2] * w, sw + w
        if sw > 0:
            p = joint_pos[primary[b]]
            diffs.append((sx / sw - p[0], sz / sw - p[2]))
    if diffs:
        dx = sorted(d[0] for d in diffs)[len(diffs) // 2]
        dz = sorted(d[1] for d in diffs)[len(diffs) // 2]
        if math.hypot(dx, dz) > 0.05:
            print(f"skeleton is offset from the mesh by ({-dx:.3f}, {-dz:.3f}); aligning it")
            joint_pos = {j: (p[0] + dx, p[1], p[2] + dz) for j, p in joint_pos.items()}

    # Face +Z with the character's left at -X: turn the model about Y so its left->right axis becomes +X.
    pairs = [("L_arm_1_jnt", "R_arm_1_jnt"), ("L_leg_1_jnt", "R_leg_1_jnt"), ("L_arm_0_jnt", "R_arm_0_jnt")]
    yaw = 0.0
    for lb, rb in pairs:
        if lb in primary and rb in primary:
            lr = sub(joint_pos[primary[rb]], joint_pos[primary[lb]])
            yaw = -math.atan2(-lr[2], lr[0])
            break
    if args.yaw is not None:
        yaw = math.radians(args.yaw)
    cy, sy = math.cos(yaw), math.sin(yaw)
    rot_y = lambda p: (p[0] * cy + p[2] * sy, p[1], -p[0] * sy + p[2] * cy)
    if abs(yaw) > 1e-4:
        print(f"turning model by {math.degrees(yaw):.1f} degrees to face forward")
    verts = [rot_y(v) for v in verts]
    normals = [rot_y(n) for n in normals]
    joint_pos = {j: rot_y(p) for j, p in joint_pos.items()}

    # Scale: game head-to-ankle height over the source's.
    def bone_pos(b):
        return joint_pos[primary[b]] if b in primary else None
    src_head = bone_pos("M_head_1_jnt")
    ankles = [p for p in (bone_pos("L_leg_3_jnt"), bone_pos("R_leg_3_jnt")) if p]
    ref_h = ref_rest["M_head_1_jnt"][1] - (ref_rest["L_leg_3_jnt"][1] + ref_rest["R_leg_3_jnt"][1]) * 0.5
    if src_head and ankles:
        src_h = src_head[1] - sum(p[1] for p in ankles) / len(ankles)
    else:
        ys = [v[1] for v in verts]
        src_h = (max(ys) - min(ys)) * (ref_h / 1.99)
    scale = args.scale if args.scale else ref_h / max(1e-6, src_h)
    print(f"scale x{scale:.4f}")
    verts = [scl(v, scale) for v in verts]
    joint_pos = {j: scl(p, scale) for j, p in joint_pos.items()}

    # Per game bone: rigid transform taking the source bone into the game's A-pose (rotation about the bone's pivot,
    # then the pivot moved onto the game's rest position).
    rot = {}
    order = sorted(ref_names, key=lambda n: (n.count("_"), ref_index[n]))
    for b in ref_names:
        if b not in primary:
            continue
        target = aim.get(b)
        while target and target not in primary:
            target = aim.get(target)
        if target:
            src_dir = sub(joint_pos[primary[target]], joint_pos[primary[b]])
            dst_dir = sub(ref_rest[target], ref_rest[b])
            if length(src_dir) > 1e-6 and length(dst_dir) > 1e-6:
                rot[b] = quat_between(src_dir, dst_dir)
    def bone_rot(b):
        seen = 0
        while b and b not in rot and seen < 16:
            b, seen = rig_parent.get(b), seen + 1
        return rot.get(b, (0.0, 0.0, 0.0, 1.0))
    xf = {}
    for b in primary:
        xf[b] = (bone_rot(b), joint_pos[primary[b]], ref_rest[b])

    # Skin weights onto game bones (merge duplicates, keep the 4 largest, renormalize) and re-pose every vertex.
    out_v, out_n, out_w = [], [], []
    fallback_bone = "M_spine_1_jnt" if "M_spine_1_jnt" in xf else next(iter(xf))
    for i, v in enumerate(verts):
        acc = {}
        for j, w in joints[i]:
            b = mapping.get(j)
            if b in xf:
                acc[b] = acc.get(b, 0.0) + w
        if not acc:  # unskinned part: attach rigidly to the nearest mapped joint
            nearest = min(xf, key=lambda b: length(sub(xf[b][1], v)))
            acc = {nearest: 1.0}
        top = sorted(acc.items(), key=lambda kv: -kv[1])[:4]
        total = sum(w for _, w in top) or 1.0
        top = [(b, w / total) for b, w in top]
        p, n = (0.0, 0.0, 0.0), (0.0, 0.0, 0.0)
        for b, w in top:
            q, src_pivot, dst_pivot = xf.get(b, xf[fallback_bone])
            p = add(p, scl(add(dst_pivot, quat_rotate(q, sub(v, src_pivot))), w))
            n = add(n, scl(quat_rotate(q, normals[i]), w))
        out_v.append(p)
        out_n.append(norm(n))
        out_w.append(top)

    # Texture atlas: one cell per material (the loader takes a single texture).
    mats = g.get("materials", [])
    used = sorted({m for _, _, m in prim_mat if m is not None})
    cells = {}
    if not used:
        used = [None]
    cols = max(1, math.ceil(math.sqrt(len(used))))
    rows = max(1, math.ceil(len(used) / cols))
    cell = max(64, min(2048 // max(cols, rows), args.atlas // max(cols, rows)))
    aw, ah = cell * cols, cell * rows
    atlas = bytearray(aw * ah * 4)
    for k, m in enumerate(used):
        cx, cyy = k % cols, k // cols
        cells[m] = (cx, cyy)
        img = None
        color = (200, 200, 200, 255)
        if m is not None and m < len(mats):
            pbr = mats[m].get("pbrMetallicRoughness", {})
            f = pbr.get("baseColorFactor", [1, 1, 1, 1])
            color = tuple(int(max(0, min(1, c)) * 255) for c in f)
            if "baseColorTexture" in pbr:
                data, mime = glb.image_bytes(pbr["baseColorTexture"]["index"])
                if data:
                    img = png_decode(data)
                    if img is None:
                        print(f"warning: material {mats[m].get('name')!r}: texture is not a plain PNG ({mime}); using its colour")
        if img:
            print(f"  texture for material {mats[m].get('name')!r}: {img[0]}x{img[1]} -> cell {cell}x{cell}")
            px = resample(img[0], img[1], img[2], cell, cell)
        else:
            px = bytes(color) * (cell * cell)
        for y in range(cell):
            o = ((cyy * cell + y) * aw + cx * cell) * 4
            atlas[o:o + cell * 4] = px[y * cell * 4:(y + 1) * cell * 4]
    out_uv = list(uvs)
    for start, end, m in prim_mat:
        cx, cyy = cells.get(m, (0, 0))
        for i in range(start, end):
            u, v = uvs[i]
            u = u - math.floor(u) if not 0.0 <= u <= 1.0 else u
            v = v - math.floor(v) if not 0.0 <= v <= 1.0 else v
            # glTF UVs start top-left; Unity's start bottom-left (texture rows are stored top first).
            out_uv[i] = ((cx + u) / cols, 1.0 - (cyy + v) / rows)
    model_png = png_encode(aw, ah, atlas)

    # RRM1: header, [pos nrm uv] * V, [idx4 w4] * V, int32 indices, 288-byte bone records (reference rig).
    rrm = bytearray(struct.pack("<4sIII", b"RRM1", len(out_v), len(tris) * 3, len(ref)))
    for p, n, uv in zip(out_v, out_n, out_uv):
        rrm += struct.pack("<8f", *p, *n, *uv)
    for top in out_w:
        ids = [ref_index[b] for b, _ in top] + [0] * (4 - len(top))
        ws = [w for _, w in top] + [0.0] * (4 - len(top))
        rrm += struct.pack("<4i4f", *ids, *ws)
    for t in tris:
        rrm += struct.pack("<3i", *t)
    for _, _, rec in ref:
        rrm += rec

    icon = struct.pack("<II", 128, 128) + bytes(resample(aw, ah, atlas, 128, 128))
    entries = [(b"icon.rgba", icon), (b"model.rrm", bytes(rrm)), (b"model.png", model_png)]
    header = struct.pack("<4sIII", b"MKPK", 1, len(entries), 0)
    offset = 16 + 64 * len(entries)
    table, blobs = bytearray(), bytearray()
    for name, blob in entries:
        table += name.ljust(56, b"\0") + struct.pack("<II", offset + len(blobs), len(blob))
        blobs += blob
    out = args.output or os.path.splitext(args.input)[0] + ".pak"
    with open(out, "wb") as f:
        f.write(header + table + blobs)
    ys = [v[1] for v in out_v]
    print(f"wrote {out} ({os.path.getsize(out) // 1024} KB), height {min(ys):.2f}..{max(ys):.2f} m")

def main():
    ap = argparse.ArgumentParser(description="Convert a rigged .glb character to a robrun custom-model .pak")
    ap.add_argument("input", help="input .glb (binary glTF, rigged, PNG textures)")
    ap.add_argument("output", nargs="?", help="output .pak (default: next to the input)")
    ap.add_argument("--ref", default=DEFAULT_REF, help="a working .pak to take the game skeleton from")
    ap.add_argument("--yaw", type=float, help="override the facing fix, in degrees about the vertical axis")
    ap.add_argument("--scale", type=float, help="override the automatic size scale")
    ap.add_argument("--atlas", type=int, default=2048, help="texture atlas size (default 2048)")
    args = ap.parse_args()
    if not os.path.isfile(args.ref):
        raise SystemExit(f"reference .pak not found: {args.ref} (pass one with --ref)")
    convert(args)

if __name__ == "__main__":
    main()
