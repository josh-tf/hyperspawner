"""Generate Hyperspawner's two models with Blender 4.3 (headless):

    blender -b --factory-startup --python scripts/generate-models-blender.py

Writes assets/models/SM_Hyperspawner{Item,Fluid}.obj, their LODs and collision.json; scripts/make-assets.py imports
them during the build. The helpers (shapes, factory-atlas UVs, stock connectors, LOD export) are Teleport Logistics'
generator's (assets/PROVENANCE.md); the two bodies are new. Unreal centimetres, connector on local +X.
Both spawners share a hopper on top: the family mark.
"""

from pathlib import Path
import json
import math
import os

import bpy
import bmesh
from mathutils import Vector


ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "assets" / "models"
VENDOR = ROOT / "assets" / "vendor" / "Satisfactory_ModelingTools"
OUTPUT.mkdir(parents=True, exist_ok=True)

# Blender preview values only. Unreal binds native materials by slot name.
PALETTE = {
    "paint_primary": ((0.95, 0.35, 0.025), 0.12, 0.34),
    "paint_secondary": ((0.15, 0.17, 0.19), 0.18, 0.39),
    "shell": ((0.72, 0.72, 0.72), 0.82, 0.26),
    "steel": ((0.22, 0.24, 0.25), 0.80, 0.28),
    "frame": ((0.035, 0.040, 0.045), 0.58, 0.40),
    "rubber": ((0.008, 0.010, 0.012), 0.0, 0.78),
    "warning": ((1.0, 0.64, 0.02), 0.05, 0.40),
    "input": ((0.02, 0.90, 0.67), 0.05, 0.24),
    "output": ((1.0, 0.31, 0.035), 0.05, 0.24),
    "glow": ((0.05, 0.78, 1.0), 0.0, 0.18),
    "screen": ((0.006, 0.055, 0.070), 0.02, 0.20),
    "factory": ((0.58, 0.59, 0.60), 0.48, 0.36),
    "signal": ((0.04, 0.82, 0.67), 0.02, 0.20),
    "decal_custom": ((0.3, 0.3, 0.3), 0.0, 0.65),
    "decal_color": ((0.04, 0.05, 0.06), 0.05, 0.40),
    "decal_normal": ((0.50, 0.50, 0.50), 0.0, 0.45),
}

# UV origin is bottom-left. Regions match the vendored Factory_Base_UVSheet.png,
# whose cells the upstream kit labels as follows; our key names predate reading it,
# so the documented name is given for each:
#   Primary Metal   Composite Color   Dark Rubber/Plastic
#   Secondary Metal Grey Rough Metal  Plastic
#   Chrome          Dark Steel        Lights / Pure Unlit Black
# Composite Color is a painted composite, not a metal, which is why body panels
# mapped to it read as flat grey next to the stock machines.
# A small inset prevents mip bleeding across atlas cells.
ATLAS_RECTS = {
    "paint_primary": (0.012, 0.678, 0.322, 0.988),      # Primary Metal
    "paint_secondary": (0.012, 0.345, 0.322, 0.655),    # Secondary Metal
    # The body panels read as flat grey in game: that cell is painted metal, not
    # bare. Point them at the same cell the plate bezels use, which is the one
    # that reads as metal in the stock assets. Kept as its own key so the two
    # can diverge again without touching 41 call sites.
    # Body panels: Chrome is the bright trim cell and tiles visibly across a large
    # panel when you stand back. Grey Rough Metal is the cell meant for bodies.
    "shell": (0.345, 0.345, 0.655, 0.655),              # Grey Rough Metal
    "steel": (0.012, 0.012, 0.322, 0.322),              # Chrome
    "frame": (0.345, 0.012, 0.655, 0.322),              # Dark Steel
    "rubber": (0.678, 0.678, 0.988, 0.988),             # Dark Rubber/Plastic
    "warning": (0.678, 0.012, 0.822, 0.155),
    "glow": (0.678, 0.178, 0.822, 0.322),
    # The atlas preview's teal and orange cells are input and output.
    "input": (0.927, 0.178, 0.988, 0.322),
    "output": (0.844, 0.178, 0.905, 0.322),
}

SIGNAL_SURFACES = {"input", "output", "glow"}
MODEL_OBJECTS = []


def clear_scene():
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    MODEL_OBJECTS.clear()


def material(name):
    value = bpy.data.materials.get(name)
    if value is None:
        colour, metallic, roughness = PALETTE[name]
        value = bpy.data.materials.new(name)
        value.diffuse_color = (*colour, 1.0)
        value.use_nodes = True
        shader = value.node_tree.nodes.get("Principled BSDF")
        shader.inputs["Base Color"].default_value = (*colour, 1.0)
        shader.inputs["Metallic"].default_value = metallic
        shader.inputs["Roughness"].default_value = roughness
        if name in SIGNAL_SURFACES or name == "signal":
            shader.inputs["Emission Color"].default_value = (*colour, 1.0)
            shader.inputs["Emission Strength"].default_value = 1.6
    return value


def register(obj, surface, smooth=False):
    obj.data.materials.append(material(surface))
    obj["hyperspawner_surface"] = surface
    if smooth:
        for polygon in obj.data.polygons:
            polygon.use_smooth = True
    MODEL_OBJECTS.append(obj)
    return obj


def apply_bevel(obj, amount, segments=2):
    if amount <= 0:
        return
    bpy.context.view_layer.objects.active = obj
    modifier = obj.modifiers.new("Edge radii", "BEVEL")
    modifier.width = amount
    modifier.segments = min(segments, 2)
    modifier.limit_method = "ANGLE"
    modifier.angle_limit = math.radians(25)
    bpy.ops.object.modifier_apply(modifier=modifier.name)


def box(name, location, dimensions, surface="shell", bevel=2.0, rotation=(0, 0, 0)):
    bpy.ops.mesh.primitive_cube_add(location=location, rotation=rotation)
    obj = bpy.context.object
    obj.name = name
    obj.dimensions = dimensions
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    apply_bevel(obj, min(bevel, min(dimensions) * 0.20))
    return register(obj, surface)


def cylinder(name, location, radius, depth, surface="steel", axis="z", vertices=20, bevel=1.0):
    rotation = (0, 0, 0)
    if axis == "x":
        rotation = (0, math.pi / 2, 0)
    elif axis == "y":
        rotation = (math.pi / 2, 0, 0)
    bpy.ops.mesh.primitive_cylinder_add(vertices=vertices, radius=radius, depth=depth,
                                       location=location, rotation=rotation)
    obj = bpy.context.object
    obj.name = name
    apply_bevel(obj, bevel)
    return register(obj, surface, smooth=True)


def sphere(name, location, scale, surface="shell", segments=20, rings=10):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=segments, ring_count=rings, location=location)
    obj = bpy.context.object
    obj.name = name
    obj.scale = scale
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return register(obj, surface, smooth=True)


def reducer(name, start_x, end_x, start_radius, end_radius, z, surface="shell"):
    """Closed pressure-housing transition, along +X toward the native socket."""
    bpy.ops.mesh.primitive_cone_add(vertices=48, radius1=start_radius, radius2=end_radius,
                                    depth=end_x-start_x, end_fill_type="NGON",
                                    location=((start_x+end_x)/2, 0, z),
                                    rotation=(0, math.pi/2, 0))
    obj = bpy.context.object
    obj.name = name
    apply_bevel(obj, 1.2)
    return register(obj, surface, smooth=True)


def torus(name, location, major, minor, surface="frame", axis="z",
          major_segments=28, minor_segments=8):
    rotation = (0, 0, 0)
    if axis == "x":
        rotation = (0, math.pi / 2, 0)
    elif axis == "y":
        rotation = (math.pi / 2, 0, 0)
    bpy.ops.mesh.primitive_torus_add(major_radius=major, minor_radius=minor,
                                    major_segments=major_segments,
                                    minor_segments=minor_segments,
                                    location=location, rotation=rotation)
    obj = bpy.context.object
    obj.name = name
    return register(obj, surface, smooth=True)


def strut(name, start, end, width, surface="frame", bevel=1.0):
    start_v, end_v = Vector(start), Vector(end)
    direction = end_v - start_v
    obj = box(name, (start_v + end_v) * 0.5, (width, width, direction.length), surface, bevel)
    obj.rotation_euler = direction.to_track_quat("Z", "Y").to_euler()
    return obj


def hose(name, points, radius=2.4, surface="rubber"):
    curve = bpy.data.curves.new(name, "CURVE")
    curve.dimensions = "3D"
    curve.resolution_u = 2
    curve.bevel_depth = radius
    curve.bevel_resolution = 2
    spline = curve.splines.new("BEZIER")
    spline.bezier_points.add(len(points) - 1)
    for point, coordinate in zip(spline.bezier_points, points):
        point.co = coordinate
        point.handle_left_type = "AUTO"
        point.handle_right_type = "AUTO"
    obj = bpy.data.objects.new(name, curve)
    bpy.context.collection.objects.link(obj)
    curve.materials.append(material(surface))
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.convert(target="MESH")
    obj["hyperspawner_surface"] = surface
    MODEL_OBJECTS.append(obj)
    return obj


def extruded_polygon(name, points, z, depth, surface, bevel=0.8):
    count = len(points)
    vertices = [(x, y, z) for x, y in points] + [(x, y, z + depth) for x, y in points]
    faces = [tuple(range(count - 1, -1, -1)), tuple(range(count, count * 2))]
    faces += [(i, (i + 1) % count, count + (i + 1) % count, count + i)
              for i in range(count)]
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(vertices, [], faces)
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    apply_bevel(obj, bevel)
    return register(obj, surface)


def arrow(name, centre, output, surface):
    x, y, z = centre
    direction = 1 if output else -1
    shape = [(-31, -10), (1, -10), (1, -22), (31, 0), (1, 22), (1, 10), (-31, 10)]
    points = [(x + px * direction, y + py) for px, py in shape]
    if direction < 0:
        points.reverse()
    return extruded_polygon(name, points, z, 0.08, surface, 0)


def stencil_decal(name, body, location, size=10, surface="shell"):
    """Surface-applied glyph mesh: no thickness, no bevel, no emissive lettering.

    A 0.08 cm offset from its host plate avoids coplanar flicker. Using the
    existing factory atlas keeps the decal in the same material section and
    avoids an extra masked draw call or a separate texture mip chain.
    """
    bpy.ops.object.text_add(location=location, rotation=(math.pi / 2, 0, 0))
    obj = bpy.context.object
    obj.name = name
    obj.data.body = body
    obj.data.font = bpy.data.fonts.load(str(ROOT / "assets/vendor/OpenSans/OpenSans-Bold.ttf"),
                                      check_existing=True)
    obj.data.align_x = "CENTER"
    obj.data.align_y = "CENTER"
    obj.data.size = size
    obj.data.extrude = 0
    obj.data.bevel_depth = 0
    # Small printed glyphs need fewer subdivisions than the structural curves.
    obj.data.resolution_u = 3
    obj.data.materials.append(material(surface))
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.convert(target="MESH")
    obj["hyperspawner_surface"] = surface
    MODEL_OBJECTS.append(obj)
    # All glyph vertices must lie in the host plate plane, not protrude like
    # cast letters. The object transform supplies only the surface offset.
    assert all(abs(vertex.co.z) < 1e-6 for vertex in obj.data.vertices)
    return obj


def detail_plane(name, centre, width, height, tile, rotation=(math.pi / 2, 0, 0)):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([(-width/2,-height/2,0),(width/2,-height/2,0),
                     (width/2,height/2,0),(-width/2,height/2,0)], [], [(0,1,2,3)])
    obj=bpy.data.objects.new(name,mesh)
    bpy.context.collection.objects.link(obj)
    obj.location=centre
    obj.rotation_euler=rotation
    uv=mesh.uv_layers.new(name="UVMap")
    col,row=tile%4,tile//4
    coords=((col/4,1-(row+1)/2),((col+1)/4,1-(row+1)/2),
            ((col+1)/4,1-row/2),(col/4,1-row/2))
    for loop,coord in zip(uv.data,coords): loop.uv=coord
    obj["hyperspawner_authored_uv"]=True
    register(obj,"decal_custom")
    return obj


def identification_plate(prefix, centre, width, body, size=8):
    """Two-triangle label in a shared masked atlas, 0.8mm off its plate."""
    x,y,z=centre
    # Offset and facing follow the side, as screen_panel does. A hardcoded -Y offset
    # puts the far plate's label inboard, behind its own backing box, so it reads
    # blank; and a bare -pi/2 would carry its up axis to -Z and print upside down.
    outward = -1 if y < 0 else 1
    box(prefix+"_plate",centre,(width,1.4,22),"shell",.6)
    tile=7 if body=="PERSONNEL TELEPORTER" else 4 if body=="TELEPORTER HUB" else (2 if 'FLUID' in body else 0)+(1 if 'Output' in body else 0)
    # Sample only the band the atlas draws into. It matches the plate's own 4.5:1
    # aspect, so the mark and lettering are not squashed; keep these two in step
    # with BAND_TOP and BAND_HEIGHT in generate-detail-atlas.py.
    obj=detail_plane(prefix+"_label",(x,y+outward*.78,z),width-6,18,tile,
                     (math.pi/2,0,0) if outward < 0 else (math.pi/2,0,math.pi))
    row=tile//4
    band_top,band_height=176/512,114/512
    for loop in obj.data.uv_layers.active.data:
        local=(1-row/2-loop.uv.y)*2
        loop.uv.y=1-(row+(band_top+local*band_height))/2


def vendor_part(source_name, object_name, location, rotation=(0, 0, 0)):
    """Place a correctly scaled, UV-authored connector without altering its UVs."""
    path = VENDOR / f"{source_name}.obj"
    if not path.is_file():
        raise RuntimeError(f"Missing vendored connector source: {path}")
    before = set(bpy.context.scene.objects)
    bpy.ops.wm.obj_import(filepath=str(path), forward_axis="Y", up_axis="Z")
    imported = [obj for obj in bpy.context.scene.objects if obj not in before and obj.type == "MESH"]
    if len(imported) != 1:
        raise RuntimeError(f"Expected one mesh in {path}, found {len(imported)}")
    obj = imported[0]
    obj.name = object_name
    obj.location = location
    obj.rotation_euler = rotation
    for slot in obj.material_slots:
        source = slot.material.name.split(".")[0] if slot.material else ""
        target = {
            "MI_MyNewMachine": "factory",
            "Decal_Color_Masked": "decal_color",
            "Decal_Normal": "decal_normal",
        }.get(source)
        if target is None:
            raise RuntimeError(f"Unexpected material {source!r} on {source_name}")
        slot.material = material(target)
    # Native connector arrows share the factory atlas with painted metal. Route
    # only its emissive UV island through the switchable lamp slot; preserve UVs.
    signal_index = len(obj.data.materials)
    obj.data.materials.append(material("signal"))
    uv_data = obj.data.uv_layers.active.data
    for face in obj.data.polygons:
        if obj.data.materials[face.material_index].name != "factory":
            continue
        if all(uv_data[i].uv.x >= 2 / 3 - .001 and
               1 / 6 - .001 <= uv_data[i].uv.y <= 1 / 3 + .001
               for i in face.loop_indices):
            face.material_index = signal_index
    MODEL_OBJECTS.append(obj)
    return obj


def screen_face(name, location, width, height, tile, rotation=(math.pi / 2, 0, 0), spin=0):
    """One authored face: square icon tile, upright, with no tiled bevel UVs.

    The quad is squared off the smaller side. The atlas cells are square, so a
    rectangular quad stretched every glyph on it by the face's aspect ratio; the
    housing and bezel keep their authored rectangle, so no silhouette changes."""
    side = min(width, height)
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([(-side/2, -side/2, 0), (side/2, -side/2, 0),
                     (side/2, side/2, 0), (-side/2, side/2, 0)], [], [(0, 1, 2, 3)])
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.location = location
    obj.rotation_euler = rotation
    uv = mesh.uv_layers.new(name="UVMap")
    col, row = tile % 4, tile // 4
    u0, u1 = (col + .015) / 4, (col + .985) / 4
    v0, v1 = 1 - (row + .985) / 2, 1 - (row + .015) / 2
    corners = [(u0, v0), (u1, v0), (u1, v1), (u0, v1)]
    # A sloped desk cannot carry the glyph's up axis to world +Z by face rotation
    # alone, so the art turns a quarter on the quad instead.
    if spin:
        corners = corners[-spin:] + corners[:-spin]
    for loop, point in zip(uv.data, corners):
        loop.uv = point
    obj["hyperspawner_authored_uv"] = True
    return register(obj, "screen")


def screen_panel(prefix, location, width=60, height=60, accent="input", tile=None):
    x, y, z = location
    outward = -1 if y < 0 else 1
    if tile is None:
        tile = (2 if prefix.startswith("Fluid") else 0) + (1 if accent == "output" else 0)
    box(prefix + "_housing", (x, y, z), (width + 12, 8, height + 12), "frame", 3)
    box(prefix + "_bezel", (x, y + outward * 4, z), (width+5, 2, height+5), "steel", 1)
    # A bare -pi/2 faces +Y but carries the quad's up axis to -Z, so the glyph reads
    # upside down. Rotate the -Y orientation about Z instead, which turns the normal
    # without touching up. Blender applies XYZ in order, so this is Rz * Rx.
    screen_face(prefix + "_glass", (x, y + outward * 5.2, z), width, height, tile,
                (math.pi/2, 0, 0) if outward < 0 else (math.pi/2, 0, math.pi))
    for dx in (-width/2-2, width/2+2):
        for dz in (-height/2-2, height/2+2):
            cylinder(prefix+f"_screw_{dx}_{dz}", (x+dx,y+outward*5.3,z+dz),
                     1.6, 1.2, "shell", axis="y", vertices=8, bevel=.15)


def beacon(prefix, x, y, base_z, height=65):
    cylinder(prefix+"_base", (x,y,base_z), 8, 8, "steel", vertices=16)
    cylinder(prefix+"_stem", (x,y,base_z+height*.37), 3.5, height*.72, "frame", vertices=12, bevel=.4)
    cylinder(prefix+"_lamp", (x,y,base_z+height*.8), 5.5, height*.34, "output", vertices=16, bevel=.5)
    for z in (base_z+height*.61, base_z+height*.99):
        cylinder(prefix+f"_rim_{z}", (x,y,z), 7, 3, "steel", vertices=16, bevel=.4)
    for dx,dy in ((5.5,0),(-5.5,0),(0,5.5),(0,-5.5)):
        cylinder(prefix+f"_guard_{dx}_{dy}", (x+dx,y+dy,base_z+height*.8), 1, height*.35,
                 "frame", vertices=8, bevel=.1)


def vents(prefix, origin, columns=5, rows=3):
    ox, oy, oz = origin
    for row in range(rows):
        for column in range(columns):
            box(f"{prefix}_{row}_{column}",
                (ox + (column - (columns - 1) / 2) * 10, oy,
                 oz + (row - (rows - 1) / 2) * 10),
                (6, 2.4, 2.5), "rubber", 0.5)


def common_base(prefix, length=340, width=280):
    box(prefix + "_skid", (-10, 0, 7), (length, width, 14), "frame", 5)
    box(prefix + "_deck", (-10, 0, 17), (length - 16, width - 16, 8), "steel", 3)
    box(prefix + "_inset", (-10, 0, 22), (length - 44, width - 44, 3), "rubber", 1)
    for side in (-1,1):
        y=side*(width/2-10)
        box(f"{prefix}_rail_{side}", (-10,y,23), (length-35,15,16), "shell", 2)
        box(f"{prefix}_rail_inset_{side}", (-10,y+side*7.7,23), (length-82,1,5), "steel", .2)
        for x in (-length*.3,0,length*.3):
            cylinder(f"{prefix}_rail_screw_{side}_{x}", (x,y,32),2.4,2,"steel",vertices=8,bevel=.2)
    for side in (-1,1):
        x=-10+side*(length/2-10)
        box(f"{prefix}_end_rail_{side}", (x,0,23), (15,width-24,16), "shell", 2)
        for y in (-width*.27,width*.27):
            box(f"{prefix}_end_flash_{side}_{y}", (x,y,32), (15,26,2), "paint_primary", .4)
    for xi,x in enumerate((-10-length/2+22,-10+length/2-22)):
        for yi,y in enumerate((-width/2+22,width/2-22)):
            box(f"{prefix}_foot_{xi}_{yi}", (x,y,25), (35,35,28), "frame", 4)
            box(f"{prefix}_foot_cap_{xi}_{yi}", (x,y,38), (27,27,5), "shell", 2)
            cylinder(f"{prefix}_pad_{xi}_{yi}", (x,y,42), 10, 4,"rubber",vertices=16)
            cylinder(f"{prefix}_bolt_{xi}_{yi}", (x,y,45), 4.5, 4,"steel",vertices=6,bevel=.4)


def sign_mount(prefix, x, y, z, width=120, height=48, anchor_x=None):
    """Flat rear-facing pad for vanilla wall signs, with seated supports."""
    if anchor_x is not None:
        for side in (-1,1):
            box(prefix+f"_sign_support_{side}",((anchor_x+x)/2,y+side*(width/2-10),z),
                (abs(anchor_x-x),8,12),"steel",.8)
    box(prefix+"_sign_mount",(x,y,z),(4,width,height),"steel",1)
    box(prefix+"_sign_face",(x-2.2,y,z),(.4,width-12,height-10),"frame",0)
    for side in (-1,1):
        for level in (-1,1):
            cylinder(prefix+f"_sign_bolt_{side}_{level}",(x-2.6,y+side*(width/2-5),z+level*(height/2-5)),
                     2,1,"shell",axis="x",vertices=6,bevel=.2)


def wedge(name, location, dimensions, surface="paint_primary", slope=0.30, bevel=2.5):
    sx, sy, sz = (value / 2 for value in dimensions)
    vertices = [
        (-sx, -sy, -sz), (sx, -sy, -sz), (sx, -sy, sz * slope), (-sx, -sy, sz),
        (-sx, sy, -sz), (sx, sy, -sz), (sx, sy, sz * slope), (-sx, sy, sz),
    ]
    faces = [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (3, 7, 6, 2),
             (0, 4, 7, 3), (1, 2, 6, 5)]
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(vertices, [], faces)
    mesh.update()
    # The winding above is hand-authored and several faces, the sloped top among
    # them, come out pointing inward. Those are backface culled in game, so the
    # delivery rails read as open channels from above. Settle it rather than
    # reordering six tuples by hand.
    fix = bmesh.new()
    fix.from_mesh(mesh)
    bmesh.ops.recalc_face_normals(fix, faces=fix.faces)
    fix.to_mesh(mesh)
    fix.free()
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.location = location
    apply_bevel(obj, bevel)
    return register(obj, surface)


def project_surface_uv(obj, surface):
    """Cube-project one procedural object, then move it into its atlas cell."""
    if obj.get("hyperspawner_authored_uv"):
        return
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.cube_project(cube_size=68.0, correct_aspect=True, clip_to_bounds=False)
    bpy.ops.object.mode_set(mode="OBJECT")
    if surface in ATLAS_RECTS:
        u0, v0, u1, v1 = ATLAS_RECTS[surface]
        # Preserve continuous projected spans. Fractional wrapping per vertex
        # folds faces at integer boundaries and stretches the surface detail.
        coords=[loop.uv.copy() for loop in obj.data.uv_layers.active.data]
        low_u=min(v.x for v in coords); low_v=min(v.y for v in coords)
        span=max(max(v.x for v in coords)-low_u,max(v.y for v in coords)-low_v,1e-6)
        for loop,uv in zip(obj.data.uv_layers.active.data,coords):
            loop.uv.x=u0+(uv.x-low_u)/span*(u1-u0)
            loop.uv.y=v0+(uv.y-low_v)/span*(v1-v0)
        target = "signal" if surface in SIGNAL_SURFACES else "factory"
        for slot in obj.material_slots:
            slot.material = material(target)
    elif surface == "screen":
        for loop in obj.data.uv_layers.active.data:
            loop.uv.x -= math.floor(loop.uv.x)
            loop.uv.y -= math.floor(loop.uv.y)


def finish(filename):
    live = [obj for obj in MODEL_OBJECTS if obj and obj.name in bpy.context.scene.objects]
    if not live:
        raise RuntimeError(f"No geometry generated for {filename}")
    for obj in live:
        surface = obj.get("hyperspawner_surface")
        if surface:
            project_surface_uv(obj, surface)

    bpy.ops.object.select_all(action="DESELECT")
    for obj in live:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = live[0]
    bpy.ops.object.join()
    joined = bpy.context.object
    joined.name = filename
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)

    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.mesh.quads_convert_to_tris(quad_method="BEAUTY", ngon_method="BEAUTY")
    bpy.ops.mesh.dissolve_degenerate(threshold=0.005)
    bpy.ops.object.mode_set(mode="OBJECT")
    cleanup = bmesh.new()
    cleanup.from_mesh(joined.data)
    zero_faces = [face for face in cleanup.faces if face.calc_area() <= 1.0e-4]
    if zero_faces:
        bmesh.ops.delete(cleanup, geom=zero_faces, context="FACES")
    cleanup.to_mesh(joined.data)
    cleanup.free()
    joined.data.update()

    path = OUTPUT / f"{filename}.obj"
    bpy.ops.wm.obj_export(
        filepath=str(path), check_existing=False, export_selected_objects=True,
        export_uv=True, export_normals=True, export_materials=True,
        export_triangulated_mesh=True, apply_modifiers=True,
        forward_axis="Y", up_axis="Z", global_scale=1.0,
    )
    slots = [slot.material.name for slot in joined.material_slots if slot.material]
    print(f"Generated {filename}: {len(joined.data.vertices):,} vertices, "
          f"{len(joined.data.polygons):,} triangles, slots={slots}")
    for level, ratio in ((1,.55),(2,.24)):
        bpy.ops.object.select_all(action="DESELECT")
        lod=joined.copy();lod.data=joined.data.copy()
        bpy.context.collection.objects.link(lod)
        lod.select_set(True);bpy.context.view_layer.objects.active=lod
        bm=bmesh.new();bm.from_mesh(lod.data)
        remove=[f for f in bm.faces if lod.data.materials[f.material_index].name.startswith("decal_")]
        bmesh.ops.delete(bm,geom=remove,context="FACES")
        bm.to_mesh(lod.data);bm.free()
        dec=lod.modifiers.new("Distance simplification","DECIMATE");dec.ratio=ratio
        bpy.ops.object.modifier_apply(modifier=dec.name)
        lod_dir=OUTPUT/"lods";lod_dir.mkdir(exist_ok=True)
        bpy.ops.wm.obj_export(filepath=str(lod_dir/f"{filename}_LOD{level}.obj"),
            export_selected_objects=True,export_uv=True,export_normals=True,
            export_materials=True,export_triangulated_mesh=True,apply_modifiers=True,
            forward_axis="Y",up_axis="Z",global_scale=1.0)
        bpy.data.objects.remove(lod,do_unlink=True)
    return path




def cone(name, location, bottom_radius, top_radius, depth, surface="paint_primary", vertices=8, bevel=1.5):
    bpy.ops.mesh.primitive_cone_add(vertices=vertices, radius1=bottom_radius, radius2=top_radius, depth=depth,
                                    end_fill_type="NGON", location=location)
    obj = bpy.context.object
    obj.name = name
    apply_bevel(obj, bevel)
    return register(obj, surface)


def hollow_cone(name, location, bottom_radius, top_radius, depth, wall, surface, vertices=8):
    """An open-topped shell: the cone's sides only, thickened inwards, so it reads as a funnel and not a lid."""
    bpy.ops.mesh.primitive_cone_add(vertices=vertices, radius1=bottom_radius, radius2=top_radius, depth=depth,
                                    end_fill_type="NOTHING", location=location)
    obj = bpy.context.object
    obj.name = name
    bpy.context.view_layer.objects.active = obj
    modifier = obj.modifiers.new("Wall", "SOLIDIFY")
    modifier.thickness = wall
    modifier.offset = -1
    modifier.use_even_offset = True
    bpy.ops.object.modifier_apply(modifier=modifier.name)
    apply_bevel(obj, 1.2)
    return register(obj, surface)


def hopper(prefix, x, base_z):
    """The spawners' mark: an open octagonal hopper with a lit floor, on a neck, held by gussets against its wall."""
    bottom, top, low, high = 44, 86, 22, 90  # radii and heights (above base_z) of the hopper's outer wall
    cylinder(prefix + "_hopper_neck", (x, 0, base_z + 11), 40, 22, "steel", vertices=24)
    torus(prefix + "_hopper_neck_rib", (x, 0, base_z + 21), 42, 3.5, "frame", major_segments=24)
    hollow_cone(prefix + "_hopper", (x, 0, base_z + (low + high) / 2), bottom, top, high - low, 5, "paint_primary")
    # Floor a little way down, with a glow ring: what it spawns comes up from here.
    cylinder(prefix + "_hopper_floor", (x, 0, base_z + low + 6), 44, 6, "rubber", vertices=8, bevel=0)
    torus(prefix + "_hopper_floor_glow", (x, 0, base_z + low + 9.5), 30, 2.2, "output", major_segments=32)
    torus(prefix + "_hopper_rim", (x, 0, base_z + high), top, 4.5, "frame", major_segments=8, minor_segments=6)
    band = high - 8
    torus(prefix + "_hopper_glow", (x, 0, base_z + band), bottom + (top - bottom) * (band - low) / (high - low) + 0.5, 2.2,
          "output", major_segments=8, minor_segments=6)
    # Four ribs lying along the outer wall, from the neck to just under the glow band.
    for index in range(4):
        angle = math.pi / 4 + index * math.pi / 2
        c, s_ = math.cos(angle), math.sin(angle)
        rib_low, rib_high = low + 2, band - 6
        r_low = bottom + (top - bottom) * (rib_low - low) / (high - low) + 2.5
        r_high = bottom + (top - bottom) * (rib_high - low) / (high - low) + 2.5
        strut(prefix + f"_hopper_rib_{index}", (x + c * r_low, s_ * r_low, base_z + rib_low),
              (x + c * r_high, s_ * r_high, base_z + rib_high), 6, "frame", 1)


def drain(prefix, x, base_z):
    """The sinks' mark, in place of the hopper: a low octagonal drain with a grate and a teal (input) ring."""
    cylinder(prefix + "_drain_neck", (x, 0, base_z + 9), 46, 18, "steel", vertices=24)
    torus(prefix + "_drain_neck_rib", (x, 0, base_z + 16), 48, 3.5, "frame", major_segments=24)
    base_z += 16
    cylinder(prefix + "_drain_collar", (x, 0, base_z + 14), 96, 28, "paint_secondary", vertices=8, bevel=2)
    torus(prefix + "_drain_rim", (x, 0, base_z + 28), 96, 5, "frame", major_segments=8, minor_segments=6)
    cylinder(prefix + "_drain_well", (x, 0, base_z + 24), 80, 12, "rubber", vertices=32, bevel=0)
    torus(prefix + "_drain_glow", (x, 0, base_z + 29), 84, 2.4, "input", major_segments=32)
    for index in range(-3, 4):
        box(prefix + f"_drain_bar_{index}", (x + index * 20, 0, base_z + 30), (6, 150 - abs(index) * 14, 4), "steel", 0.8)


def mark(prefix, x, base_z, sink):
    if sink:
        drain(prefix, x, base_z)
    else:
        hopper(prefix, x, base_z)


def porthole(prefix, x, y, z, radius):
    side = 1 if y > 0 else -1
    torus(prefix + "_ring", (x, y, z), radius, 6, "frame", axis="y", major_segments=32)
    cylinder(prefix + "_glass", (x, y - side * 2, z), radius - 4, 3, "glow", axis="y", vertices=32, bevel=0)


def item_spawner(sink=False):
    clear_scene()
    prefix = "ItemSink" if sink else "ItemSpawner"
    accent = "input" if sink else "output"
    common_base(prefix)
    vendor_part("FactoryBelt_In" if sink else "FactoryBelt_Out", prefix + "_NativeConnector", (160, 0, 100))
    # Fabricator block, and a bridge out to the stock belt collar (its liner starts at x=120).
    box(prefix + "_body", (-30, 0, 140), (220, 236, 230), "shell", 4)
    box(prefix + "_bridge", (102, 0, 150), (46, 240, 250), "shell", 3)
    box(prefix + "_roof", (-20, 0, 262), (250, 246, 14), "frame", 3)
    for side in (-1, 1):
        y = side * 118
        box(f"{prefix}_side_panel_{side}", (-30, y + side * 3, 150), (180, 4, 190), "paint_primary", 2)
        porthole(f"{prefix}_port_{side}", -30, y + side * 7, 160, 52)
        for z in (60, 245):
            box(f"{prefix}_side_rib_{side}_{z}", (-30, y + side * 4, z), (226, 8, 10), "frame", 1.5)
        vents(f"{prefix}_vent_{side}", (60, y + side * 6, 205), 3, 3)
        box(f"{prefix}_corner_{side}_rear", (-140, y, 140), (16, 16, 236), "frame", 2)
        box(f"{prefix}_corner_{side}_front", (80, y, 140), (16, 16, 236), "frame", 2)
    # Rear service hatch: a painted panel with two grab handles, not a bare slab.
    box(prefix + "_rear_hatch_frame", (-141, 0, 140), (4, 162, 182), "frame", 2)
    box(prefix + "_rear_hatch", (-143, 0, 140), (4, 146, 166), "paint_secondary", 2)
    for y in (-46, 46):
        box(f"{prefix}_rear_handle_{y}", (-149, y, 150), (5, 8, 64), "steel", 1.5)
        for z in (122, 178):
            box(f"{prefix}_rear_handle_{y}_{z}", (-146.5, y, z), (6, 8, 6), "steel", 1)
    box(prefix + "_rear_plate", (-145.5, 0, 214), (2, 90, 16), "warning", 1)
    arrow(prefix + "_direction", (40, 0, 269.1), not sink, accent)
    mark(prefix, -40, 269, sink)
    beacon(prefix + "_status", 70, 100, 269, 55)
    return finish("SM_HyperspawnerItemSink" if sink else "SM_HyperspawnerItem")


def fluid_spawner(sink=False):
    clear_scene()
    prefix = "FluidSink" if sink else "FluidSpawner"
    accent = "input" if sink else "output"
    common_base(prefix)
    vendor_part("FactoryPipe_In" if sink else "FactoryPipe_Out", prefix + "_NativeConnector", (160, 0, 175))
    # Pipe collar, neck and reducer as Teleport Logistics' fluid terminal seats the stock connector.
    cylinder(prefix + "_collar_boss", (135, 0, 175), 112, 50, "shell", axis="x", vertices=36, bevel=2)
    torus(prefix + "_collar_rib", (158, 0, 175), 114, 5, "frame", major_segments=36, axis="x")
    cylinder(prefix + "_process_neck", (70, 0, 175), 43, 76, "frame", axis="x", vertices=32, bevel=1.5)
    reducer(prefix + "_reducer", 48, 112, 43, 96, 175, "shell")
    cylinder(prefix + "_flange", (109, 0, 175), 98, 10, "frame", axis="x", vertices=48, bevel=1.2)
    torus(prefix + "_neck_glow", (46, 0, 175), 44, 3, accent, axis="x", major_segments=32)
    # Spherical tank on four legs.
    sphere(prefix + "_tank", (-45, 0, 175), (100, 100, 100), "shell", 40, 20)
    torus(prefix + "_equator", (-45, 0, 175), 101, 8, "frame", major_segments=40)
    torus(prefix + "_band_upper", (-45, 0, 230), 84, 4, "paint_primary", major_segments=40)
    torus(prefix + "_band_lower", (-45, 0, 120), 84, 4, "paint_primary", major_segments=40)
    for index in range(4):
        angle = math.pi / 4 + index * math.pi / 2
        foot = (-45 + math.cos(angle) * 105, math.sin(angle) * 105, 30)
        top = (-45 + math.cos(angle) * 96, math.sin(angle) * 96, 175)
        strut(prefix + f"_leg_{index}", foot, top, 14, "frame", 2)
        cylinder(prefix + f"_leg_foot_{index}", (foot[0], foot[1], 30), 16, 8, "steel", vertices=12)
    mark(prefix, -45, 272, sink)
    beacon(prefix + "_status", 60, 100, 31, 60)
    return finish("SM_HyperspawnerFluidSink" if sink else "SM_HyperspawnerFluid")


# Collision: the base slab, the body, and the stock connector collars (Teleport Logistics' boxes for the same parts,
# which leave the belt and pipe mouths open).
COLLISION = {
    "Item": [
        {"center": [-10, 0, 16], "size": [340, 280, 32]},
        {"center": [-30, 0, 147], "size": [236, 246, 244]},
        {"center": [102, 0, 150], "size": [46, 240, 250]},
        {"center": [-40, 0, 320], "size": [210, 210, 100]},
        {"center": [194, 0, 46], "size": [118, 292, 28]},
        {"center": [194, 0, 213], "size": [118, 292, 136]},
        {"center": [194, -100, 102.5], "size": [118, 92, 85]},
        {"center": [194, 100, 102.5], "size": [118, 92, 85]},
    ],
    "Fluid": [
        {"center": [-10, 0, 16], "size": [340, 280, 32]},
        {"center": [-45, 0, 175], "size": [210, 210, 210]},
        {"center": [-45, 0, 330], "size": [210, 210, 100]},
        {"center": [80, 0, 175], "size": [70, 90, 90]},
        {"center": [142.5, 0, 83.5], "size": [211, 280, 103]},
        {"center": [142.5, 0, 277], "size": [211, 280, 114]},
        {"center": [142.5, -97.5, 177.5], "size": [211, 85, 85]},
        {"center": [142.5, 97.5, 177.5], "size": [211, 85, 85]},
    ],
}

item_spawner()
fluid_spawner()
item_spawner(sink=True)
fluid_spawner(sink=True)
COLLISION["ItemSink"] = COLLISION["Item"][:3] + [{"center": [-40, 0, 292], "size": [200, 200, 48]}] + COLLISION["Item"][4:]
COLLISION["FluidSink"] = COLLISION["Fluid"][:2] + [{"center": [-45, 0, 295], "size": [200, 200, 48]}] + COLLISION["Fluid"][3:]
(OUTPUT / "collision.json").write_text(json.dumps(COLLISION, indent=1))
print("Hyperspawner model generation completed successfully.")
