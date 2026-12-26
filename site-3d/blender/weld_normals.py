# Run after shrink_glb.py. The back shell's textured surface comes out with a separate vertex for almost every face corner,
# because neighbouring faces differ by a few degrees. Normals closer than LIMIT degrees at the same point are merged,
# which cuts the file by more than a third with no visible change. No extra packages.
import json, math, os, struct
PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../site/assets/3d/sigly.glb")
LIMIT = math.cos(math.radians(15))
data = open(PATH, "rb").read()
jlen = struct.unpack_from("<I", data, 12)[0]
gltf = json.loads(data[20:20 + jlen]); blob = data[28 + jlen:]
views, accs = gltf["bufferViews"], gltf["accessors"]
def raw(a):                                    # the accessor's elements as byte strings, one per element
    a = accs[a]; v = views[a["bufferView"]]
    size = {5126: 4, 5125: 4, 5123: 2, 5122: 2, 5120: 1}[a["componentType"]] * {"SCALAR": 1, "VEC3": 3}[a["type"]]
    step = v.get("byteStride", size); at = v.get("byteOffset", 0) + a.get("byteOffset", 0)
    return [blob[at + k * step:at + k * step + size] for k in range(a["count"])]
new = {}                                       # accessor index -> replacement bytes, count, component type
node = next(n for n in gltf["nodes"] if n["name"] == "back")
prim = gltf["meshes"][node["mesh"]]["primitives"][0]
P, N, I = prim["attributes"]["POSITION"], prim["attributes"]["NORMAL"], prim["indices"]
pos, nrm = raw(P), raw(N)
seen, keep, remap = {}, [], []
for p, n in zip(pos, nrm):
    v = struct.unpack("<3b", n); l = math.hypot(*v) or 1; u = [c / l for c in v]
    group = seen.setdefault(p, [])
    for w, i in group:
        if sum(a * b for a, b in zip(u, w)) > LIMIT:
            remap.append(i); break
    else:
        group.append((u, len(keep))); remap.append(len(keep)); keep.append((p, n))
code = accs[I]["componentType"]; fmt = {5125: "I", 5123: "H"}[code]
idx = [remap[struct.unpack("<" + fmt, i)[0]] for i in raw(I)]
wide = len(keep) > 65535
new[P] = (b"".join(p + b"\0\0" for p, _ in keep), len(keep), accs[P]["componentType"])
new[N] = (b"".join(n + b"\0" for _, n in keep), len(keep), accs[N]["componentType"])
new[I] = (struct.pack("<%d%s" % (len(idx), "I" if wide else "H"), *idx), len(idx), 5125 if wide else 5123)
out = bytearray(); newviews = []
for k, v in enumerate(views):                  # shrink_glb.py writes one view per accessor, in order
    assert accs[k]["bufferView"] == k
    b = new[k][0] if k in new else blob[v["byteOffset"]:v["byteOffset"] + v["byteLength"]]
    if k in new: accs[k]["count"], accs[k]["componentType"] = new[k][1], new[k][2]
    while len(out) % 4: out.append(0)
    newviews.append({**v, "byteOffset": len(out), "byteLength": len(b)}); out.extend(b)
while len(out) % 4: out.append(0)
gltf.update(bufferViews=newviews, buffers=[{"byteLength": len(out)}])
js = json.dumps(gltf, separators=(",", ":")).encode(); js += b" " * (-len(js) % 4)
with open(PATH, "wb") as f:
    f.write(struct.pack("<4sII", b"glTF", 2, 28 + len(js) + len(out)) + struct.pack("<I4s", len(js), b"JSON") + js
            + struct.pack("<I4s", len(out), b"BIN\0") + out)
print("sigly.glb", len(data), "->", os.path.getsize(PATH), "back vertices", len(pos), "->", len(keep))
