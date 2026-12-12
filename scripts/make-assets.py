"""Run inside the CSS Unreal Editor: imports the four models into /Hyperspawner/Models and their build-menu icons into /Hyperspawner/Icons.

The meshes come from scripts/generate-models-blender.py (assets/PROVENANCE.md). Their material slots bind to the game's
own factory and decal materials; TL's screen and lettering slots take the plain factory material, so nothing of
TL's branding shows.
"""
from pathlib import Path
import json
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
    "signal": factory,
    "screen": factory,
    "decal_custom": factory,
    "decal_color": native("/Game/FactoryGame/Buildable/-Shared/Material/DecalColor_Masked.DecalColor_Masked"),
    "decal_normal": native("/Game/FactoryGame/Buildable/-Shared/Material/Decal_Normal.Decal_Normal"),
}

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
    slots = mesh.get_editor_property("static_materials")
    for index, slot in enumerate(slots):
        slot_name = str(slot.get_editor_property("material_slot_name"))
        if slot_name not in materials:
            raise RuntimeError(f"Unexpected material slot {slot_name} on {path}")
        mesh.set_material(index, materials[slot_name])
    # TL's hand-placed collision boxes, so you can walk around it and the build gun hits it.
    editor.remove_collisions(mesh)
    body = mesh.get_editor_property("body_setup")
    geometry = unreal.KAggregateGeom()
    boxes = []
    for spec in collision[name]:
        box = unreal.KBoxElem()
        box.set_editor_property("center", unreal.Vector(*spec["center"]))
        for axis, size in zip(("x", "y", "z"), spec["size"]):
            box.set_editor_property(axis, size)
        boxes.append(box)
    geometry.set_editor_property("box_elems", boxes)
    body.set_editor_property("agg_geom", geometry)
    for level in (1, 2):
        source = str(root / "lods" / f"SM_Hyperspawner{name}_LOD{level}.obj")
        if editor.import_lod(mesh, level, source) != level:
            raise RuntimeError("LOD import failed: " + source)
    editor.set_lod_screen_sizes(mesh, [1.0, .10, .035])
    if not unreal.EditorAssetLibrary.save_loaded_asset(mesh):
        raise RuntimeError("Could not save " + path)
# Build-menu icons (scripts/render-icons-blender.py, then make-art.py), as Hyperbelt imports its icons.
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
