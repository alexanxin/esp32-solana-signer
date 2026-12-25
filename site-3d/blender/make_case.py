# The Sigly case model -> site/assets/3d/sigly.glb, with the part names device3d.js expects.
# Run: blender -b -P make_case.py -- path/to/sigly-case-A.glb   then: python3 shrink_glb.py
# Source (the CAD export of the case) is in metres, screen facing -Z, USB at +Y. Target: Blender +Y = up, +Z = front, height 4.6 units.
import bpy, math, os, sys, mathutils
HERE = os.path.dirname(os.path.abspath(__file__))
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=sys.argv[sys.argv.index("--") + 1])
def mat(name, rgb, rough, metal=0.0):
    m = bpy.data.materials.new(name); m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*rgb, 1); b.inputs["Roughness"].default_value = rough; b.inputs["Metallic"].default_value = metal
    return m
shell_m = mat("shell", (0.032, 0.035, 0.042), 0.40); dark_m = mat("dark", (0.004, 0.004, 0.005), 0.8)
glass_m = mat("panel", (0.003, 0.003, 0.004), 0.12); led_m = mat("led", (0.3, 0.2, 0.1), 0.2); metal_m = mat("metal", (0.18, 0.18, 0.19), 0.45, 0.9)
keep = {"A_Front": ("front", shell_m), "A_Back": ("back", shell_m), "A_LightPlug": ("led", led_m), "A_BootButton": ("button", shell_m),
        "Display": ("panel", glass_m), "PCB": ("pcb", dark_m), "USB_C": ("usb", metal_m), "MicroSD": ("sd", metal_m), "PowerSwitch": ("switch", dark_m)}
meshes = [o for o in bpy.data.objects if o.type == "MESH" and o.name in keep]
src = {o.name: o.matrix_world.copy() for o in meshes}
for o in meshes: o.parent = None; o.matrix_world = src[o.name]
for o in list(bpy.data.objects):
    if o not in meshes: bpy.data.objects.remove(o)
S = 4.6 / 0.079
T = mathutils.Matrix.Scale(S, 4) @ mathutils.Matrix.Rotation(math.pi, 4, "X") @ mathutils.Matrix.Translation((-0.02145, -0.0372, -0.00175))
for o in meshes:
    o.data = o.data.copy(); o.data.transform(T @ o.matrix_world); o.matrix_world = mathutils.Matrix()
    name, m = keep[o.name]; o.name = name; o.data.name = name
    o.data.materials.clear(); o.data.materials.append(m)
    for p in o.data.polygons: p.material_index = 0
    # keep the CAD normals: re-smoothing the long triangles around the lettering and pinholes smears the shading
    o.select_set(False)
    print("PART", name, len(o.data.polygons))
front = bpy.data.objects["front"]
# measure the window: rays through the front shell from in front of it
def open_at(x, y): return not front.ray_cast((x, y, 3), (0, 0, -1))[0]
disp = [v.co for v in bpy.data.objects["panel"].data.vertices]
cx = (min(v.x for v in disp) + max(v.x for v in disp)) / 2; cy = (min(v.y for v in disp) + max(v.y for v in disp)) / 2
top_z = max(v.z for v in disp)
def edge(dx, dy):
    d = 0
    while open_at(cx + dx * (d + 0.005), cy + dy * (d + 0.005)) and d < 3: d += 0.005
    return d
l, r, u, dn = edge(-1, 0), edge(1, 0), edge(0, 1), edge(0, -1)
wx, wy, ww, wh = cx + (r - l) / 2, cy + (u - dn) / 2, l + r, u + dn
h = wh - 0.02; w = h * 500 / 680
if w > ww - 0.02: w = ww - 0.02; h = w * 680 / 500
print("WINDOW", round(ww, 3), round(wh, 3), "at", round(wx, 3), round(wy, 3), "screen", round(w, 3), round(h, 3), "glass z", round(top_z, 3))
bpy.ops.mesh.primitive_plane_add(size=1)
scr = bpy.context.active_object; scr.name = "screen"; scr.data.name = "screen"
scr.data.transform(mathutils.Matrix.Translation((wx, wy, top_z + 0.01)) @ mathutils.Matrix.Diagonal((w, h, 1, 1)))
scr.data.materials.append(mat("screen", (0, 0, 0), 0.1))
for o in bpy.data.objects:
    if o.type == "MESH": print("BB", o.name, [round(min(v.co[i] for v in o.data.vertices), 2) for i in range(3)], [round(max(v.co[i] for v in o.data.vertices), 2) for i in range(3)])
OUT = os.path.join(HERE, "../../site/assets/3d/sigly.glb")
bpy.ops.export_scene.gltf(filepath=OUT, export_format="GLB", export_apply=True, export_yup=True, export_materials="EXPORT", export_cameras=False, export_lights=False, export_texcoords=False)
print("WROTE", os.path.getsize(OUT))
