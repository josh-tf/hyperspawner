"""Run inside the CSS Unreal Editor: imports the four models into /Hyperspawner/Models and their build-menu icons into /Hyperspawner/Icons.

assets/PROVENANCE.md says where the meshes come from. Their material slots bind to the game's own factory and decal materials,
and to a lamp of ours: green on the spawners, red on the sinks.
"""
import json
from pathlib import Path

import unreal

root = Path(__file__).resolve().parents[1] / "assets" / "models"
tools = unreal.AssetToolsHelpers.get_asset_tools()
models = ("Item", "Fluid", "ItemSink", "FluidSink")


def native(path):
    asset = unreal.EditorAssetLibrary.load_asset(path)
    if asset is None:
        raise RuntimeError("Missing game asset: " + path)
    return asset


factory = native("/Game/FactoryGame/-Shared/Material/MI_Factory_Base_01.MI_Factory_Base_01")
materials = {
    "factory": factory,
    "decal": native("/Game/FactoryGame/Buildable/-Shared/Material/DecalColor_Masked.DecalColor_Masked"),
    "panel": native("/Game/FactoryGame/Buildable/-Shared/Material/Decal_Normal.Decal_Normal"),
}

L = unreal.MaterialEditingLibrary


def lamp(name, colour):
    """The game's Dimensional Depot material with flat textures and a colour of ours, as Hyperstorage's lights. Every inherited
    parameter is set on the instance itself: the build gun's materialise effect copies only an instance's own."""
    parent = native("/Game/FactoryGame/Buildable/Factory/CentralStorage/Material/MI_CentralStorage_01")
    material = tools.create_asset("MI_HyperspawnerLight" + name, "/Hyperspawner/Models", unreal.MaterialInstanceConstant,
                                  unreal.MaterialInstanceConstantFactoryNew())
    if material is None:
        raise RuntimeError("Could not create the lamp " + name)
    L.set_material_instance_parent(material, parent)
    for kind in ("texture", "scalar", "vector"):
        get = getattr(L, "get_material_instance_%s_parameter_value" % kind)
        put = getattr(L, "set_material_instance_%s_parameter_value" % kind)
        for parameter in getattr(L, "get_%s_parameter_names" % kind)(parent):
            put(material, parameter, get(material, parameter))
    for parameter, file, compression in (("Albedo", name + "_BC", None), ("ReflectionMap", "_Refl", unreal.TextureCompressionSettings.TC_MASKS),
                                         ("AOMasks", "_AOMasks", unreal.TextureCompressionSettings.TC_MASKS),
                                         ("Normal", "_N", unreal.TextureCompressionSettings.TC_NORMALMAP)):
        path = "/Hyperspawner/Models/T_HyperspawnerLight" + file
        if not unreal.EditorAssetLibrary.does_asset_exist(path):
            task = unreal.AssetImportTask()
            task.filename, task.destination_path = str(root.parent / f"T_HyperspawnerLight{file}.png"), "/Hyperspawner/Models"
            task.automated = task.replace_existing = True
            tools.import_asset_tasks([task])
        texture = native(path)
        if compression:
            texture.set_editor_property("srgb", False)
            texture.set_editor_property("compression_settings", compression)
        unreal.EditorAssetLibrary.save_loaded_asset(texture, False)
        L.set_material_instance_texture_parameter_value(material, parameter, texture)
        if L.get_material_instance_texture_parameter_value(material, parameter) != texture:
            raise RuntimeError(f"The lamp {name} did not take its {parameter}")
    glow = unreal.LinearColor(*[(channel / 255) ** 2.2 for channel in colour], 1.0)  # at or below 1: brighter washes out
    L.set_material_instance_vector_parameter_value(material, "Emissive Color", glow)
    kept = L.get_material_instance_vector_parameter_value(material, "Emissive Color")
    if max(abs(kept.r - glow.r), abs(kept.g - glow.g), abs(kept.b - glow.b)) > .01:
        raise RuntimeError(f"The lamp {name} did not take its colour")
    L.update_material_instance(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    return material


lamps = {"Spawn": lamp("Spawn", (70, 255, 90)), "Sink": lamp("Sink", (255, 60, 45))}

tasks = []
for name in models:
    task = unreal.AssetImportTask()
    task.filename = str(root / f"SM_Hyperspawner{name}.obj")
    task.destination_path = "/Hyperspawner/Models"
    task.destination_name = f"SM_Hyperspawner{name}"
    task.automated = True
    task.replace_existing = True
    task.save = True
    options = unreal.FbxImportUI()
    options.import_mesh = True
    options.import_as_skeletal = False
    options.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
    options.import_materials = False
    options.import_textures = False
    options.static_mesh_import_data.combine_meshes = True
    options.static_mesh_import_data.auto_generate_collision = False
    options.static_mesh_import_data.generate_lightmap_u_vs = False
    options.static_mesh_import_data.normal_import_method = unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS
    options.static_mesh_import_data.import_mesh_lods = False
    task.options = options
    task.factory = unreal.FbxFactory()
    tasks.append(task)
tools.import_asset_tasks(tasks)

collision = json.loads((root / "collision.json").read_text())
editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem) or unreal.new_object(unreal.StaticMeshEditorSubsystem)
for name in models:
    path = f"/Hyperspawner/Models/SM_Hyperspawner{name}"
    mesh = unreal.EditorAssetLibrary.load_asset(path)
    if not isinstance(mesh, unreal.StaticMesh):
        raise RuntimeError("Import failed: " + path)
    bounds = mesh.get_bounding_box()
    for got, wanted in zip((bounds.min, bounds.max), collision[name]["bounds"]):
        if max(abs(a - b) for a, b in zip((got.x, got.y, got.z), wanted)) > 2:
            raise RuntimeError(f"{path} was imported with the wrong size or axes: {bounds}")
    materials["light"] = lamps["Sink" if name.endswith("Sink") else "Spawn"]
    slots = mesh.get_editor_property("static_materials")
    for index, slot in enumerate(slots):
        slot_name = str(slot.get_editor_property("material_slot_name"))
        if slot_name not in materials:
            raise RuntimeError(f"Unexpected material slot {slot_name} on {path}")
        mesh.set_material(index, materials[slot_name])
    # Collision boxes, so you can walk around it and the build gun hits it.
    editor.remove_collisions(mesh)
    body = mesh.get_editor_property("body_setup")
    geometry = unreal.KAggregateGeom()
    boxes = []
    for spec in collision[name]["boxes"]:
        box = unreal.KBoxElem()
        box.set_editor_property("center", unreal.Vector(*spec["center"]))
        for axis, size in zip(("x", "y", "z"), spec["size"]):
            box.set_editor_property(axis, size)
        box.set_editor_property("rotation", unreal.Rotator(roll=0, pitch=-spec["turn"], yaw=spec["yaw"]))
        boxes.append(box)
    geometry.set_editor_property("box_elems", boxes)
    body.set_editor_property("agg_geom", geometry)
    if editor.get_simple_collision_count(mesh) != len(boxes):
        raise RuntimeError(path + " did not keep its collision boxes")
    for level in (1, 2):
        source = str(root / "lods" / f"SM_Hyperspawner{name}_LOD{level}.obj")
        if editor.import_lod(mesh, level, source) != level:
            raise RuntimeError("LOD import failed: " + source)
    editor.set_lod_screen_sizes(mesh, [1.0, .25, .08])
    if not unreal.EditorAssetLibrary.save_loaded_asset(mesh):
        raise RuntimeError("Could not save " + path)
# Build-menu icons (their 256 px by make-art.py), as Hyperbelt imports its icons.
icons = Path(__file__).resolve().parents[1] / "assets" / "icons"
icon_tasks = []
for name in models:
    for size in (256, 512):
        task = unreal.AssetImportTask()
        task.filename = str(icons / f"T_Hyperspawner{name}_{size}.png")
        task.destination_path = "/Hyperspawner/Icons"
        task.automated = True
        task.replace_existing = True
        task.save = True
        icon_tasks.append(task)
icon_tasks.append(unreal.AssetImportTask())  # the shared Hyper build menu tab (make-art.py)
icon_tasks[-1].filename = str(icons / "T_HyperCategory_128.png")
icon_tasks[-1].destination_path = "/Hyperspawner/Icons"
icon_tasks[-1].automated = icon_tasks[-1].replace_existing = icon_tasks[-1].save = True
tools.import_asset_tasks(icon_tasks)
for task in icon_tasks:
    icon = unreal.EditorAssetLibrary.load_asset("/Hyperspawner/Icons/" + Path(task.filename).stem)
    if icon is None:
        raise RuntimeError("Icon import failed: " + task.filename)
    icon.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    icon.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
    # Mips, as the game's own icons have: the build menu draws them at about 85 px, and without mips they look jagged.
    icon.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    icon.set_editor_property("never_stream", True)
    unreal.EditorAssetLibrary.save_loaded_asset(icon)

unreal.log_warning("Hyperspawner: imported " + ", ".join(models) + ", with icons")
