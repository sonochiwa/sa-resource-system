# The "Show as in game" view of the GTA SA sidebar: shows an asset as the
# game draws it by default, intact and close up. It hides what the game does
# not draw (empties, data nodes, damaged and low-detail meshes, moving rotors
# and propellers), puts the main wheel on every wheel the engine copies it
# to, and tints paint with the first colour combination. What it changed
# is kept on the window manager, never on what the glTF exporter writes, and
# the add-on's import and export turn the view off while they run.

import json
import math
import os
import re

import bpy
from mathutils import Matrix

from . import gtasa_data

COPIES = "GTA SA game view"
TINT_NODE = "GTA SA game view tint"
DATA_KEYS = ("collision", "corona", "effect")
PAINT_SLOTS = ("primary", "secondary", "tertiary", "quaternary")

# Classes built on CAutomobile, whose wheel table (format.md 7.2) gives
# each wheel side its frame ID; rf (2) is the main wheel.
CAR_CLASSES = ("automobile", "monsterTruck", "quad", "heli", "plane", "trailer")
CAR_WHEELS = {("rf", 0): 2, ("rm", 0): 3, ("rr", 0): 4, ("lf", 0): 5, ("lm", 0): 6,
              ("lr", 0): 7}
TRAIN_WHEELS = {(side, index): first + index - 1
                for side, first in (("rf", 3), ("rr", 6), ("lf", 9), ("lr", 12))
                for index in (1, 2, 3)}
CAR_MAIN_WHEEL = 2
TRAIN_MAIN_WHEEL = 3
# CVehicleModelInfo::PreprocessHierarchy (0x4C8E60) gives every wheel but
# CAR_WHEEL_RF and CAR_WHEEL_LF a second copy when the handling sets
# doubleRwheels, on a child frame at fRearDoubleWheelOffsetFactor (0x8A7784,
# 1.15) times -0.25 along x.
SINGLE_WHEEL_IDS = (2, 5)
DOUBLE_WHEEL_OFFSET = 1.15 * -0.25

_palettes = {}


def _ordered_children(obj):
    """Children in the order the exporter writes them, which is node order
    for the loader."""
    return sorted(obj.children, key=lambda child: child.name)


def _is_data(data):
    return any(key in data for key in DATA_KEYS) or data.get("role") == "breakable"


def _part_key(data):
    return (data.get("role"), data.get("side"), data.get("index", 0), data.get("motion"))


def _vehicle_nodes(root):
    """The vehicle's nodes below the root in node order as the loader reads
    them (vehicle_tree.cpp): each with the role node that owns it and its
    state and lod, which a role-less node takes from its parent below the
    root. Data nodes end their branch."""
    nodes = []

    def visit(obj, parent):
        data = gtasa_data.read(obj) or {}
        if _is_data(data):
            nodes.extend({"obj": o, "hidden": True} for o in [obj] + obj.children_recursive)
            return
        entry = {"obj": obj, "data": data, "state": data.get("state"), "lod": data.get("lod"),
                 "hidden": False}
        entry["owner"] = entry if data.get("role") else parent and parent["owner"]
        if not data.get("role") and parent is not None:
            entry["state"] = entry["state"] or parent["state"]
            entry["lod"] = entry["lod"] or parent["lod"]
        nodes.append(entry)
        for child in _ordered_children(obj):
            visit(child, entry)

    for child in _ordered_children(root):
        visit(child, None)
    return nodes


def _vehicle_hidden(entry):
    """Whether the game leaves a vehicle node undrawn while the vehicle is
    intact, close and at rest: no mesh; damaged (format.md 7.1); low detail;
    on a dummy or upgrade mount; or a moving rotor or propeller, which
    CHeli::Render (0x6C4400), CPlane::PreRender (0x6C94A0) and
    CBoat::PreRender (0x6F1180) draw transparent at rest."""
    if entry["hidden"]:
        return True
    owner = entry["owner"]
    owner_data = owner["data"] if owner else {}
    return (entry["obj"].type != "MESH" or entry["state"] == "damaged"
            or entry["lod"] is not None
            or owner_data.get("role") in ("dummy", "upgradeMount")
            or owner_data.get("motion") == "moving")


def _object_hidden(root):
    """The objects below the root of any other asset that are not drawn:
    no mesh, data nodes and what is below them, low detail, and damaged as
    the nearest node that sets state decides (object_tree.cpp)."""
    hidden = []

    def visit(obj, damaged):
        data = gtasa_data.read(obj) or {}
        if obj is not root and _is_data(data):
            hidden.extend([obj] + obj.children_recursive)
            return
        state = data.get("state")
        damaged = state == "damaged" if state in ("ok", "damaged") else damaged
        if obj.type != "MESH" or damaged or data.get("lod") is not None:
            hidden.append(obj)
        for child in obj.children:
            visit(child, damaged)

    visit(root, False)
    return hidden


def _pivots(nodes):
    """Each part's pivot (format.md 7.1): its role node without state and
    lod, else the ok one, else the first."""
    candidates = {}
    for entry in nodes:
        if entry["hidden"] or not entry["data"].get("role"):
            continue
        candidates.setdefault(_part_key(entry["data"]), []).append(entry)
    pivots = {}
    for key, entries in candidates.items():
        plain = [e for e in entries if "state" not in e["data"] and "lod" not in e["data"]]
        ok = [e for e in entries if e["data"].get("state") == "ok"]
        pivots[key] = (plain or ok or entries)[0]["obj"]
    return pivots


def _first_mesh(nodes, key):
    """The first mesh of a part in node order: the main wheel's template,
    which the loader puts where PreprocessHierarchy finds it."""
    for entry in nodes:
        owner = entry.get("owner")
        if owner and _part_key(owner["data"]) == key and entry["obj"].type == "MESH":
            return entry["obj"]
    return None


def _first_object(obj):
    """The mesh PreprocessHierarchy finds below a frame by descending
    through first children."""
    while obj is not None and obj.type != "MESH":
        children = _ordered_children(obj)
        obj = children[0] if children else None
    return obj


def _wheel_copies(root, data, nodes):
    """(template, world matrix) of each wheel copy the engine adds: the main
    wheel's template on every other wheel of the class table
    (PreprocessHierarchy, 0x4C8E60), and on trains the front bogie's mesh on
    the rear bogie. Classes built on CAutomobile set the wheel's rotation
    every frame (CAutomobile::UpdateWheelMatrix, 0x6AA290) and turn the left
    wheels half a turn about the vertical axis; trains keep the frame's."""
    vehicle_class = data.get("vehicleType")
    if vehicle_class in CAR_CLASSES:
        table, main_id = CAR_WHEELS, CAR_MAIN_WHEEL
    elif vehicle_class == "train":
        table, main_id = TRAIN_WHEELS, TRAIN_MAIN_WHEEL
    else:
        return []
    pivots = _pivots(nodes)
    root_matrix = root.matrix_world
    to_root = root_matrix.inverted()
    copies = []
    main_side = next(side for side, wheel_id in table.items() if wheel_id == main_id)
    main_key = ("wheel",) + main_side + (None,)
    main_pivot = pivots.get(main_key)
    template = _first_mesh(nodes, main_key) if main_pivot else None
    if template is not None:
        geometry = (to_root @ main_pivot.matrix_world).inverted() @ to_root @ template.matrix_world
        flags = (data.get("handling") or {}).get("modelFlags") or []
        double = "doubleRwheels" in flags
        for side, wheel_id in table.items():
            pivot = pivots.get(("wheel",) + side + (None,))
            if pivot is None or wheel_id == main_id:
                continue
            placed = to_root @ pivot.matrix_world
            if vehicle_class == "train":
                frame = root_matrix @ placed
            else:
                turn = math.pi if side[0].startswith("l") else 0.0
                frame = (root_matrix @ Matrix.Translation(placed.translation) @
                         Matrix.Rotation(turn, 4, "Z"))
            copies.append((template, frame @ geometry))
            if double and wheel_id not in SINGLE_WHEEL_IDS:
                offset = Matrix.Translation((DOUBLE_WHEEL_OFFSET, 0.0, 0.0))
                copies.append((template, frame @ offset @ geometry))
    front = pivots.get(("bogie", "front", 0, None))
    rear = pivots.get(("bogie", "rear", 0, None))
    bogie = _first_object(front) if vehicle_class == "train" and front and rear else None
    if bogie is not None:
        scale = Matrix.Diagonal(bogie.matrix_world.to_scale()).to_4x4()
        copies.append((bogie, root_matrix @ to_root @ rear.matrix_world @ scale))
    return copies


def _scan_ints(text, count):
    """The integers sscanf("%d %d %d") reads from the start of text."""
    values = []
    position = 0
    for _ in range(count):
        match = re.match(r"\s*([+-]?\d+)", text[position:])
        if match is None:
            break
        values.append(int(match.group(1)) & 0xFF)
        position += match.end()
    return values


def read_palette(path):
    """The col table of a carcols.dat as CVehicleModelInfo::LoadVehicleColours
    (0x5B6890) reads it: commas count as spaces, a line starting with # is a
    comment, and a colour line with fewer than three numbers keeps the
    previous line's values for the rest, as the game's locals do (vanilla
    colour 98, "77.93,96")."""
    with open(path, "rb") as f:
        lines = f.read().decode("latin-1").split("\n")
    palette = []
    section = None
    rgb = [0, 0, 0]
    for raw in lines:
        start = 0
        while start < 10 and start < len(raw) and raw[start] <= " ":
            start += 1
        line = raw[start:].replace(",", " ").replace("\r", " ")
        if not line or line[0] == "#":
            continue
        if section is None:
            section = "col" if line.startswith("col") else "car" if line.startswith("car") \
                else None
            continue
        if line.startswith("end"):
            section = None
            continue
        if section == "col":
            values = _scan_ints(line, 3)
            rgb[:len(values)] = values
            palette.append(tuple(rgb))
    return palette


def palette_path(context):
    prefs = context.preferences.addons[__package__].preferences
    folder = bpy.path.abspath(prefs.game_directory) if prefs.game_directory else ""
    path = os.path.join(folder, "content", "data", "carcols.dat") if folder else ""
    return path if path and os.path.isfile(path) else None


def palette(context):
    """The game folder's palette, read again when the file changes; None
    without a game directory or carcols.dat."""
    path = palette_path(context)
    if path is None:
        return None
    stamp = os.path.getmtime(path)
    cached = _palettes.get(path)
    if cached is None or cached[0] != stamp:
        cached = (stamp, read_palette(path))
        _palettes[path] = cached
    return cached[1]


def _linear(byte):
    value = byte / 255.0
    return value / 12.92 if value <= 0.04045 else ((value + 0.055) / 1.055) ** 2.4


def _principled(material):
    if material.node_tree is None:
        return None
    for node in material.node_tree.nodes:
        if node.bl_idname == "ShaderNodeBsdfPrincipled":
            return node
    return None


def _socket(sockets, identifier):
    return next(s for s in sockets if s.identifier == identifier)


def _tint(material, rgb):
    """Multiplies the paint material's base colour by the slot colour, as
    the engine sets the material colour that RenderWare multiplies the
    texture by. Returns what it replaced."""
    colour = [_linear(c) for c in rgb] + [1.0]
    record = {"diffuse": list(material.diffuse_color)}
    material.diffuse_color = colour
    bsdf = _principled(material)
    if bsdf is not None:
        tree = material.node_tree
        base = bsdf.inputs["Base Color"]
        if base.is_linked:
            source = base.links[0].from_socket
            record["linked"] = [source.node.name, source.identifier]
            mix = tree.nodes.new("ShaderNodeMix")
            mix.name = TINT_NODE
            mix.label = "Paint (game view)"
            mix.data_type = "RGBA"
            mix.blend_type = "MULTIPLY"
            _socket(mix.inputs, "Factor_Float").default_value = 1.0
            _socket(mix.inputs, "B_Color").default_value = colour
            mix.location = (bsdf.location.x - 200, bsdf.location.y)
            tree.links.new(source, _socket(mix.inputs, "A_Color"))
            tree.links.new(_socket(mix.outputs, "Result_Color"), base)
        else:
            record["value"] = list(base.default_value)
            base.default_value = colour
    return record


def _untint(material, record):
    material.diffuse_color = record["diffuse"]
    bsdf = _principled(material)
    if bsdf is None:
        return
    tree = material.node_tree
    mix = tree.nodes.get(TINT_NODE)
    if "linked" in record and mix is not None:
        node_name, identifier = record["linked"]
        source = tree.nodes.get(node_name)
        if source is not None:
            tree.links.new(_socket(source.outputs, identifier), bsdf.inputs["Base Color"])
        tree.nodes.remove(mix)
    elif "value" in record:
        bsdf.inputs["Base Color"].default_value = record["value"]


def _paint(context, data, objects):
    """Tints the asset's paint materials with its first colour combination
    from the game folder's palette; returns {material name: what it
    replaced}."""
    colours = data.get("colors") or []
    table = palette(context) if colours else None
    if table is None:
        return {}
    combination = colours[0]
    materials = {slot.material for obj in objects if obj.type == "MESH"
                 for slot in obj.material_slots if slot.material is not None}
    tints = {}
    for material in materials:
        slot = gtasa_data.get(material, ("paint",))
        if slot not in PAINT_SLOTS:
            continue
        position = PAINT_SLOTS.index(slot)
        if position < len(combination) and combination[position] < len(table):
            tints[material.name] = _tint(material, table[combination[position]])
    return tints


def _add_copy(collection, template, matrix):
    copy = bpy.data.objects.new(template.name + " (game view)", template.data)
    for index, slot in enumerate(template.material_slots):
        if slot.link == "OBJECT":
            copy.material_slots[index].link = "OBJECT"
            copy.material_slots[index].material = slot.material
    copy.matrix_world = matrix
    copy.hide_select = True
    collection.objects.link(copy)
    return copy.name


def state(context=None):
    """What the view changed, kept on the window manager, which the glTF
    exporter never reads (it writes every property a scene, object or
    material holds): the scene and view layer, the objects it hid, its
    copies and their collection, and each tinted material's old values.
    Empty while the view is off."""
    context = context or bpy.context
    text = context.window_manager.gtasa_game_view_state
    return json.loads(text) if text else {}


def copies(context=None):
    return set(state(context).get("copies", ()))


def apply(context):
    """Turns the view on for the scene's asset."""
    from . import clothing_view
    clothing_view.restore(context)
    scene = context.scene
    view_layer = context.view_layer
    record = {"scene": scene.name, "viewLayer": view_layer.name, "hidden": [], "copies": [],
              "tints": {}}
    root = gtasa_data.root_object(context)
    if root is not None:
        data = gtasa_data.read(root) or {}
        vehicle = gtasa_data.asset_type(context) == "vehicle"
        if vehicle:
            nodes = _vehicle_nodes(root)
            hidden = [root] + [e["obj"] for e in nodes if _vehicle_hidden(e)]
        else:
            hidden = _object_hidden(root)
        visible_layer = set(view_layer.objects)
        for obj in hidden:
            if obj in visible_layer and not obj.hide_get(view_layer=view_layer):
                obj.hide_set(True, view_layer=view_layer)
                record["hidden"].append(obj.name)
        wheels = _wheel_copies(root, data, nodes) if vehicle else []
        if wheels:
            collection = bpy.data.collections.new(COPIES)
            scene.collection.children.link(collection)
            record["collection"] = collection.name
            record["copies"] = [_add_copy(collection, template, matrix)
                                for template, matrix in wheels]
        if vehicle:
            record["tints"] = _paint(context, data, [root] + root.children_recursive)
    context.window_manager.gtasa_game_view_state = json.dumps(record)


def restore(context):
    """Turns the view off: shows what it hid, removes its copies and puts
    the paint materials back."""
    record = state(context)
    if not record:
        return
    for name in record["copies"]:
        obj = bpy.data.objects.get(name)
        if obj is not None:
            bpy.data.objects.remove(obj)
    collection = bpy.data.collections.get(record.get("collection", ""))
    if collection is not None:
        bpy.data.collections.remove(collection)
    scene = bpy.data.scenes.get(record["scene"])
    view_layer = scene.view_layers.get(record["viewLayer"]) if scene else None
    if view_layer is not None:
        visible_layer = set(view_layer.objects)
        for name in record["hidden"]:
            obj = bpy.data.objects.get(name)
            if obj is not None and obj in visible_layer:
                obj.hide_set(False, view_layer=view_layer)
    for name, tint in record["tints"].items():
        material = bpy.data.materials.get(name)
        if material is not None:
            _untint(material, tint)
    context.window_manager.gtasa_game_view_state = ""


def suspend(context):
    """Turns the view off for an import or export; returns whether it was
    on, for resume."""
    shown = bool(state(context))
    restore(context)
    return shown


def resume(context, shown):
    if shown:
        apply(context)


def notes(context):
    """What the view does not show as the game does, for the panel."""
    lines = []
    root = gtasa_data.root_object(context)
    if root is None or gtasa_data.asset_type(context) != "vehicle":
        return lines
    data = gtasa_data.read(root) or {}
    if data.get("colors") and palette(context) is None:
        lines.append("Paint untinted: set the Game directory (content/data/carcols.dat)")
    if any(gtasa_data.get(o, ("role",)) == "extra" for o in root.children_recursive):
        lines.append("Extras stay visible; the game picks them by extraRules")
    if data.get("vehicleType") in CAR_CLASSES:
        lines.append("Wheels at modelled size; the game scales them at run time")
    return lines


def _shown(self):
    return state().get("scene") == bpy.context.scene.name


def _show(self, value):
    restore(bpy.context)
    if value:
        apply(bpy.context)


def register():
    from . import game_view_storage
    # The toggle stores nothing: it is on for the scene the state names.
    bpy.types.WindowManager.gtasa_game_view = bpy.props.BoolProperty(
        name="Show as in game", get=_shown, set=_show,
        description="Show the asset as the game draws it intact and close up: hide empties, "
                    "data nodes, damaged and low-detail meshes, put the main wheel on every "
                    "wheel and tint paint. Never exported")
    bpy.types.WindowManager.gtasa_game_view_state = bpy.props.StringProperty(
        options={"HIDDEN"})
    game_view_storage.register()


def unregister():
    from . import game_view_storage
    game_view_storage.unregister()
    del bpy.types.WindowManager.gtasa_game_view_state
    del bpy.types.WindowManager.gtasa_game_view
