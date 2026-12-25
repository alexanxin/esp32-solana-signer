# Sigly Mini case concept around the ESP32-C3 SuperMini (board about 18 x 22.5 mm). Run: Blender -b -P make_mini.py
# Same language as the Sigly: two matte shells with a seam, USB-C at the bottom, plus a keyring hole.
import bpy, math, os
here = os.path.dirname(os.path.abspath(__file__))
src = open(os.path.join(here, "make_device.py")).read()
exec(src[:src.index("W, H = 56")])          # shared helpers: materials, rounded_slab, cut (and an empty scene)
OUT = os.path.join(here, "..", "..", "site", "assets", "3d", "mini.glb")

W, H = 24, 34
ring_m = mat("ring", (0.20, 0.45, 0.02), 0.35)
front = rounded_slab("front", W, H, 0.5, 4.5, 7.0, 1.4, shell_m)
back = rounded_slab("back", W, H, -4.5, 0.15, 7.0, 1.4, shell_m)
rounded_slab("seam", W - 0.9, H - 0.9, -0.2, 1.0, 6.6, 0, dark_m)

# keyring hole through the top end
for t in (front, back):
    k = rounded_slab("keycut", 8, 3.2, -8, 8, 1.6, 0, dark_m); k.location.y = (H/2 - 3.6)*U
    cut(t, k)

# USB-C opening through the bottom edge
for t in (front, back):
    u = rounded_slab("usbcut", 9.6, 6, -1.7, 1.7, 1.5, 0, dark_m); u.location.y = (-H/2)*U
    cut(t, u)
usb = rounded_slab("usb", 9.4, 1.6, -1.6, 1.6, 0.7, 0, dark_m); usb.location.y = (-H/2 + 3.4)*U

# One central key. BOOT sits off-centre on the board, so inside the case the key reaches it with a small lever,
# and a short light guide brings the blue LED's light out on the left, above the buttons.
ring = rounded_slab("ring", 10.4, 10.4, 4.35, 4.62, 5.19, 0, ring_m); ring.location.y = -3.5*U
hole = rounded_slab("ringhole", 9.0, 9.0, 3, 8, 4.49, 0, ring_m); hole.location.y = -3.5*U
cut(ring, hole)
key = rounded_slab("key", 8.2, 8.2, 3.8, 5.6, 4.09, 0.7, shell_m); key.location.y = -3.5*U

led = rounded_slab("led", 2.6, 2.6, 4.2, 4.65, 1.29, 0.1, led_m); led.location = (-6*U, 4.5*U, 0)

for o in (front, back):
    bpy.context.view_layer.objects.active = o
    md = o.modifiers.new("wn", "WEIGHTED_NORMAL"); md.weight = 100; md.mode = 'FACE_AREA'; md.keep_sharp = True
    bpy.ops.object.modifier_apply(modifier="wn")

bpy.ops.export_scene.gltf(filepath=OUT, export_format='GLB', export_apply=True,
    export_draco_mesh_compression_enable=False,
    export_yup=True, export_materials='EXPORT', export_cameras=False, export_lights=False)
print("WROTE", OUT, os.path.getsize(OUT))
