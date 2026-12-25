# Hero light as separate layers from one camera. Each is rendered on pure black and stacked in the
# browser with mix-blend-mode: screen, so light needs no transparency.
import bpy, math, os, random
from mathutils import Vector

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "site", "assets")
os.makedirs(OUT, exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True)
sc = bpy.context.scene
sc.render.engine = "CYCLES"
sc.cycles.samples, sc.cycles.use_denoising = 160, True
try:
    prefs = bpy.context.preferences.addons["cycles"].preferences
    prefs.compute_device_type = "METAL"; prefs.get_devices()
    for d in prefs.devices: d.use = True
    sc.cycles.device = "GPU"
except Exception as e:
    print("CPU render:", e)
sc.render.resolution_x, sc.render.resolution_y = 1600, 900
sc.view_settings.view_transform = "Standard"   # black stays 0, or screen blending would grey the page
sc.render.image_settings.file_format = "WEBP"
sc.render.image_settings.quality = 82
world = bpy.data.worlds.new("black"); sc.world = world
world.use_nodes = True
world.node_tree.nodes["Background"].inputs["Color"].default_value = (0, 0, 0, 1)

def link(o): sc.collection.objects.link(o); return o
def aim(o, at): o.rotation_euler = (Vector(at) - o.location).to_track_quat("-Z", "Y").to_euler()

cam = link(bpy.data.objects.new("cam", bpy.data.cameras.new("cam")))
cam.location = (0, -10, 0); aim(cam, (0, 0, 0)); cam.data.lens = 35; sc.camera = cam

def spot(name, at, to, watts, deg, color, radius=0.15):
    l = bpy.data.lights.new(name, "SPOT")
    l.energy, l.spot_size, l.spot_blend, l.color, l.shadow_soft_size = watts, math.radians(deg), 0.85, color, radius
    o = link(bpy.data.objects.new(name, l)); o.location = at; aim(o, to); return o

# thin haze that the beams show up in
bpy.ops.mesh.primitive_cube_add(size=1); haze = bpy.context.object; haze.scale = (22, 5, 13)
m = bpy.data.materials.new("haze"); m.use_nodes = True; n = m.node_tree.nodes; n.remove(n["Principled BSDF"])
v = n.new("ShaderNodeVolumePrincipled"); v.inputs["Density"].default_value = 0.05
m.node_tree.links.new(v.outputs["Volume"], n["Material Output"].inputs["Volume"]); haze.data.materials.append(m)

beam = spot("beam", (6.6, 0.3, 4.6), (1.2, 0.3, -2.6), 3900, 17, (0.62, 0.75, 1.0))
lime = spot("lime", (6.2, 0.8, -3.6), (2.6, 0.8, -1.4), 420, 52, (0.35, 0.8, 0.04), 0.5)

# dust caught in the beam, with a few motes near the lens going soft
random.seed(7)
em = bpy.data.materials.new("mote"); em.use_nodes = True; n = em.node_tree.nodes; n.remove(n["Principled BSDF"])
e = n.new("ShaderNodeEmission"); e.inputs["Color"].default_value = (0.7, 0.8, 1.0, 1); e.inputs["Strength"].default_value = 0.42
em.node_tree.links.new(e.outputs["Emission"], n["Material Output"].inputs["Surface"])
bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=1, radius=1); proto = bpy.context.object
proto.data.materials.append(em); mesh = proto.data; bpy.data.objects.remove(proto)
a, b = Vector((6.6, 0, 4.6)), Vector((0.6, 0, -3.4))
motes = []
for i in range(260):
    p = a.lerp(b, random.random()) + Vector((random.gauss(0, 0.75), random.uniform(-5, 1.5), random.gauss(0, 0.55)))
    o = link(bpy.data.objects.new("m%d" % i, mesh)); o.location = p; o.scale = (random.uniform(0.004, 0.013),) * 3; motes.append(o)
cam.data.dof.use_dof, cam.data.dof.focus_distance, cam.data.dof.aperture_fstop = True, 10, 0.35

def render(name, show):
    for o in [haze, beam, lime] + motes: o.hide_render = True
    for o in show: o.hide_render = False
    sc.render.filepath = os.path.join(OUT, name + ".webp")
    bpy.ops.render.render(write_still=True)

render("beam", [haze, beam])
render("lime", [haze, lime])
render("dust", motes)
