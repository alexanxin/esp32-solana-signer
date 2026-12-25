# Sigly case concept for the website: two shells (front and back) around an 86 x 50 mm CYD outline.
# It is a look, not a fit: the firmware targets the 2.4" ESP32-2432S024R. The touch is resistive, so
# there is no cover glass and the screen sits in an open recessed window.
# Run: Blender -b -P make_device.py   Units: 1 Blender unit = 20 mm. Device front is +Z, height along Y.
import bpy, bmesh, math, os
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "site", "assets", "3d", "sigly.glb")
U = 1/20.0
bpy.ops.wm.read_factory_settings(use_empty=True)

def mat(name, rgb, rough, metal=0.0):
    m = bpy.data.materials.new(name); m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*rgb, 1)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    return m

shell_m = mat("shell", (0.032, 0.035, 0.042), 0.40)     # matte graphite polymer, printable or moulded
dark_m  = mat("dark", (0.004, 0.004, 0.005), 0.8)       # seam shadow, panel border, openings
screen_m = mat("screen", (0, 0, 0), 0.1)
led_m = mat("led", (0.3, 0.2, 0.1), 0.2)

def rounded_slab(name, w, h, z0, z1, radius, edge, material):
    """Extruded rounded rectangle from z0 to z1 (mm), with a small chamfer-round on the front/back rims."""
    bm = bmesh.new(); pts = []
    for cx, cy, a0 in ((w/2-radius, h/2-radius, 0), (-w/2+radius, h/2-radius, 90),
                       (-w/2+radius, -h/2+radius, 180), (w/2-radius, -h/2+radius, 270)):
        for i in range(13):
            a = math.radians(a0 + i*90/12)
            pts.append(((cx + radius*math.cos(a))*U, (cy + radius*math.sin(a))*U))
    face = bm.faces.new([bm.verts.new((x, y, z0*U)) for x, y in pts])
    top = bmesh.ops.extrude_face_region(bm, geom=[face])
    bmesh.ops.translate(bm, verts=[v for v in top["geom"] if isinstance(v, bmesh.types.BMVert)], vec=(0, 0, (z1-z0)*U))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    o = bpy.data.objects.new(name, me); bpy.context.collection.objects.link(o)
    o.data.materials.append(material)
    bpy.context.view_layer.objects.active = o; o.select_set(True)
    if edge:
        md = o.modifiers.new("bevel", "BEVEL"); md.width = edge*U; md.segments = 5
        md.limit_method = 'ANGLE'; md.angle_limit = math.radians(40)
        bpy.ops.object.modifier_apply(modifier="bevel")
    bpy.ops.object.shade_smooth_by_angle(angle=math.radians(40))
    o.select_set(False)
    return o

def cut(target, cutter):
    md = target.modifiers.new("cut", "BOOLEAN"); md.operation = 'DIFFERENCE'; md.object = cutter; md.solver = 'EXACT'
    bpy.context.view_layer.objects.active = target
    bpy.ops.object.modifier_apply(modifier="cut")
    bpy.data.objects.remove(cutter)

W, H = 56, 92                      # board + 3 mm wall each side
SW, SH, TOP = 45, 61, 12           # screen window; TOP = frame above it (the RGB LED lives there)
cy = H/2 - TOP - SH/2
FRONT = 7.5                        # total depth 15 mm: PCB + screen + ESP32 module + two walls

front = rounded_slab("front", W, H, 1.9, FRONT, 6.0, 1.3, shell_m)
# recessed window, with a 0.6 mm lead-in chamfer so the edge catches light
win = rounded_slab("wincut", SW + 1.2, SH + 1.2, 6.2, 12, 1.8, 0.6, shell_m); win.location.y = cy*U
cut(front, win)
back = rounded_slab("back", W, H, -FRONT, 1.5, 6.0, 1.6, shell_m)
# the parting line: a slightly smaller dark core shows through the 0.4 mm gap between the shells
rounded_slab("seam", W - 1.0, H - 1.0, 0.8, 2.6, 5.5, 0, dark_m)

# USB-C opening through the bottom edge (both shells)
for t in (front, back):
    u = rounded_slab("usbcut", 9.6, 8, -2.6, 0.9, 1.2, 0, dark_m); u.location.y = (-H/2)*U
    cut(t, u)
usb = rounded_slab("usb", 9.4, 2.0, -2.5, 0.8, 0.9, 0, dark_m); usb.location.y = (-H/2 + 4.2)*U

# the panel: black border of the resistive screen, then the live 240x320 area (UVs are built in three.js)
panel = rounded_slab("panel", SW + 1.2, SH + 1.2, 5.6, 6.25, 1.8, 0, dark_m); panel.location.y = cy*U
bpy.ops.mesh.primitive_plane_add(size=1)
scr = bpy.context.active_object; scr.name = "screen"
scr.scale = ((SW-0.6)*U, (SH-0.6)*U, 1); bpy.ops.object.transform_apply(scale=True)
scr.location = (0, cy*U, 6.4*U); scr.data.materials.append(screen_m)

# light pipe over the board's own RGB LED, top left, nearly flush
led = rounded_slab("led", 4.2, 4.2, FRONT - 0.4, FRONT + 0.25, 2.05, 0.2, led_m)
led.location = (-17*U, (H/2 - 6.2)*U, 0)

# flat faces must stay flat after bevel and boolean, or the frame shades like a pillow
for o in (front, back):
    bpy.context.view_layer.objects.active = o
    md = o.modifiers.new("wn", "WEIGHTED_NORMAL"); md.weight = 100; md.mode = 'FACE_AREA'; md.keep_sharp = True
    bpy.ops.object.modifier_apply(modifier="wn")

bpy.ops.export_scene.gltf(filepath=OUT, export_format='GLB', export_apply=True,
    export_draco_mesh_compression_enable=False,
    export_yup=True, export_materials='EXPORT', export_cameras=False, export_lights=False)
print("WROTE", OUT, os.path.getsize(OUT))
