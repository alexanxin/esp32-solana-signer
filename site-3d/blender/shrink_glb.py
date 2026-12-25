# Shrinks site/assets/3d/sigly.glb in place with KHR_mesh_quantization (three.js reads it natively):
# 16-bit positions, 8-bit normals, identical vertices merged. No extra packages.
# The screen and led meshes stay float, because device3d.js reads their coordinates.
import json, os, struct
PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../site/assets/3d/sigly.glb")
data = open(PATH, "rb").read()
jlen = struct.unpack_from("<I", data, 12)[0]
gltf = json.loads(data[20:20 + jlen]); blob = data[28 + jlen:]
assert "KHR_mesh_quantization" not in gltf.get("extensionsUsed", []), "already shrunk"
FMT = {5126: "f", 5123: "H", 5125: "I"}
def read(i):
    a = gltf["accessors"][i]; v = gltf["bufferViews"][a["bufferView"]]
    n = {"SCALAR": 1, "VEC3": 3}[a["type"]]; f = "<" + str(n) + FMT[a["componentType"]]
    step = v.get("byteStride", struct.calcsize(f)); at = v.get("byteOffset", 0) + a.get("byteOffset", 0)
    return [struct.unpack_from(f, blob, at + k * step) for k in range(a["count"])]
out = bytearray(); views = []; accs = []
def add(raw, count, ctype, kind, target, stride=None, **extra):
    while len(out) % 4: out.append(0)
    view = {"buffer": 0, "byteOffset": len(out), "byteLength": len(raw), "target": target}
    if stride: view["byteStride"] = stride
    out.extend(raw); views.append(view)
    accs.append({"bufferView": len(views) - 1, "componentType": ctype, "count": count, "type": kind, **extra})
    return len(accs) - 1
for node in gltf["nodes"]:
    mesh = gltf["meshes"][node["mesh"]]
    assert len(mesh["primitives"]) == 1 and not {"translation", "rotation", "scale"} & node.keys()
    prim = mesh["primitives"][0]
    pos = read(prim["attributes"]["POSITION"]); nrm = read(prim["attributes"]["NORMAL"]); idx = [i[0] for i in read(prim["indices"])]
    lo = [min(p[k] for p in pos) for k in range(3)]; hi = [max(p[k] for p in pos) for k in range(3)]
    if node["name"] in ("screen", "led"):
        P = add(b"".join(struct.pack("<3f", *p) for p in pos), len(pos), 5126, "VEC3", 34962, min=lo, max=hi)
        N = add(b"".join(struct.pack("<3f", *n) for n in nrm), len(nrm), 5126, "VEC3", 34962)
    else:
        mid = [(a + b) / 2 for a, b in zip(lo, hi)]; s = max(b - a for a, b in zip(lo, hi)) / 2   # one scale, so normals stay true
        seen = {}; verts = []; remap = []
        for p, n in zip(pos, nrm):
            key = (tuple(round((p[k] - mid[k]) / s * 32767) for k in range(3)), tuple(round(max(-1, min(1, c)) * 127) for c in n))
            if key not in seen: seen[key] = len(verts); verts.append(key)
            remap.append(seen[key])
        idx = [remap[i] for i in idx]
        P = add(b"".join(struct.pack("<3h2x", *q) for q, _ in verts), len(verts), 5122, "VEC3", 34962, 8, normalized=True,
                min=[min(q[k] for q, _ in verts) for k in range(3)], max=[max(q[k] for q, _ in verts) for k in range(3)])
        N = add(b"".join(struct.pack("<3bx", *n) for _, n in verts), len(verts), 5120, "VEC3", 34962, 4, normalized=True)
        node["translation"] = mid; node["scale"] = [s, s, s]
    wide = max(idx) > 65535
    I = add(struct.pack("<%d%s" % (len(idx), "I" if wide else "H"), *idx), len(idx), 5125 if wide else 5123, "SCALAR", 34963)
    prim["attributes"] = {"POSITION": P, "NORMAL": N}; prim["indices"] = I
while len(out) % 4: out.append(0)
gltf.update(accessors=accs, bufferViews=views, buffers=[{"byteLength": len(out)}],
            extensionsUsed=["KHR_mesh_quantization"], extensionsRequired=["KHR_mesh_quantization"])
js = json.dumps(gltf, separators=(",", ":")).encode(); js += b" " * (-len(js) % 4)
with open(PATH, "wb") as f:
    f.write(struct.pack("<4sII", b"glTF", 2, 28 + len(js) + len(out)) + struct.pack("<I4s", len(js), b"JSON") + js
            + struct.pack("<I4s", len(out), b"BIN\0") + out)
print("sigly.glb", len(data), "->", os.path.getsize(PATH))
