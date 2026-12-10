import bpy, math, sys
from pathlib import Path
root = Path.home() / "development/satisfactory/hyperspawner"
def mat(name):
    m = bpy.data.materials.new(name); m.use_nodes = True
    n = m.node_tree.nodes; bsdf = n["Principled BSDF"]
    if name in ("factory",):
        t = n.new("ShaderNodeTexImage"); t.image = bpy.data.images.load(str(root / "assets/vendor/Satisfactory_ModelingTools/Factory_Base_UVSheet.png"), check_existing=True)
        m.node_tree.links.new(t.outputs["Color"], bsdf.inputs["Base Color"])
        bsdf.inputs["Metallic"].default_value = .4; bsdf.inputs["Roughness"].default_value = .45
    elif name == "signal":
        bsdf.inputs["Base Color"].default_value = (1, .35, .05, 1)
        bsdf.inputs["Emission Color"].default_value = (1, .35, .05, 1); bsdf.inputs["Emission Strength"].default_value = 3
    else:
        bsdf.inputs["Base Color"].default_value = (.05, .05, .06, 1)
    return m
for name in ("Item", "Fluid", "ItemSink", "FluidSink"):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.wm.obj_import(filepath=str(root / f"assets/models/SM_Hyperspawner{name}.obj"), forward_axis="Y", up_axis="Z")
    obj = [o for o in bpy.context.scene.objects if o.type == "MESH"][0]
    for slot in obj.material_slots:
        slot.material = mat(slot.material.name.split(".")[0])
    bpy.ops.mesh.primitive_plane_add(size=3000); floor = bpy.context.object
    fm = bpy.data.materials.new("floor"); fm.use_nodes = True; fm.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (.35, .35, .36, 1)
    floor.data.materials.append(fm)
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"; sc.cycles.samples = 64; sc.cycles.device = "CPU"; sc.cycles.use_denoising = False
    sc.render.resolution_x, sc.render.resolution_y = 900, 700
    world = bpy.data.worlds.new("w"); sc.world = world; world.use_nodes = True
    world.node_tree.nodes["Background"].inputs["Strength"].default_value = .7
    bpy.ops.object.light_add(type="SUN", rotation=(math.radians(50), 0, math.radians(30))); bpy.context.object.data.energy = 4
    for view, (az, el) in {"front": (35, 22), }.items():
        cam_data = bpy.data.cameras.new("c"); cam = bpy.data.objects.new("c", cam_data); sc.collection.objects.link(cam)
        r = 950; a, e = math.radians(az), math.radians(el)
        cam.location = (r * math.cos(a) * math.cos(e), r * math.sin(a) * math.cos(e), 180 + r * math.sin(e))
        target = bpy.data.objects.new("t", None); target.location = (0, 0, 170); sc.collection.objects.link(target)
        con = cam.constraints.new("TRACK_TO"); con.target = target; con.track_axis = "TRACK_NEGATIVE_Z"; con.up_axis = "UP_Y"
        cam_data.lens = 40; cam_data.clip_end = 10000
        sc.camera = cam
        sc.render.filepath = str(root / f"assets/previews/{name}-{view}.png")
        bpy.ops.render.render(write_still=True)
