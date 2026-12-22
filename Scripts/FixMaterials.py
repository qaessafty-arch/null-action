"""
NULL-ACTION: give the imported trees, plants, bushes and rocks materials that really show.

The materials the glTF importer makes can fall back to Unreal's grey checker material in the generated
world: solid grey leaf cards instead of cut-out leaves. This script builds two plain project-owned
materials (solid and cut-out) with everything the world needs switched on, takes the colour and normal
pictures straight out of RealAssets/Models/*.glb, and puts the result on each mesh.

    Tools -> Execute Python Script... -> Scripts/FixMaterials.py

It does not import the models again. Safe to repeat: pictures already imported are reused.
"""
import json
import os
import struct
import unreal

ROOT = "/Game/NullAction/Real"
SHARED = ROOT + "/Shared"
PROJECT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
PACK = os.path.join(PROJECT, "RealAssets")
TEMP = os.path.join(PROJECT, "Saved", "NullActionTextures")
WORLD_ROLES = {"trees", "plants", "bushes", "rocks", "details"}
UNTEXTURED = [0.22, 0.2, 0.17, 1.0]  # Stone grey-brown, for the few parts that have no picture or colour.

assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary


def log(text):
    unreal.log("[NULL-ACTION materials] " + text)


def warn(text):
    unreal.log_warning("[NULL-ACTION materials] " + text)


# ----- Reading the .glb files (plain Python, no Unreal) ----------------------------------------------

def read_glb(path):
    """The JSON part and the binary part of a .glb file."""
    with open(path, "rb") as handle:
        data = handle.read()
    if data[:4] != b"glTF":
        raise ValueError("not a .glb file")
    gltf, binary, offset = None, b"", 12
    while offset + 8 <= len(data):
        length, kind = struct.unpack_from("<I4s", data, offset)
        chunk = data[offset + 8:offset + 8 + length]
        if kind == b"JSON":
            gltf = json.loads(chunk)
        elif kind == b"BIN\0":
            binary = chunk
        offset += 8 + length
    return gltf, binary


def describe_materials(gltf):
    """One simple description per material: pictures (image index), colour, cut-out, texture placement."""
    def image_of(info):
        return gltf["textures"][info["index"]].get("source") if info else None

    result = []
    for index, mat in enumerate(gltf.get("materials", [])):
        pbr = mat.get("pbrMetallicRoughness", {})
        spec = mat.get("extensions", {}).get("KHR_materials_pbrSpecularGlossiness", {})
        base = pbr.get("baseColorTexture") or spec.get("diffuseTexture")
        factor = list(pbr.get("baseColorFactor") or spec.get("diffuseFactor") or ([1.0] * 4 if base else UNTEXTURED))
        glow = mat.get("emissiveTexture")
        if base and glow and glow["index"] == base["index"]:  # A scan lit by itself: fold it into the colour.
            factor = [min(1.0, f + e) for f, e in zip(factor, mat.get("emissiveFactor", [0, 0, 0]))] + factor[3:]
        normal = mat.get("normalTexture")
        if normal and normal.get("texCoord", 0) != 0:
            normal = None  # Laid out on a second UV set, which these simple materials don't read.
        place = ((base or {}).get("extensions") or {}).get("KHR_texture_transform", {})
        masked = mat.get("alphaMode") in ("MASK", "BLEND")
        result.append({
            "name": mat.get("name") or "material_%d" % index,
            "base": image_of(base),
            "normal": image_of(normal),
            "factor": factor,
            "masked": masked and base is not None,
            "cutoff": mat.get("alphaCutoff", 0.5) if mat.get("alphaMode") == "MASK" else 0.35,
            "scale": place.get("scale", [1, 1]),
            "offset": place.get("offset", [0, 0]),
        })
    return result


def save_images(gltf, binary, wanted, name, folder):
    """Writes the wanted embedded pictures to disk. Returns {image index: file path}."""
    files = {}
    if not os.path.isdir(folder):
        os.makedirs(folder)
    for index in sorted(wanted):
        image = gltf["images"][index]
        view = gltf["bufferViews"][image["bufferView"]]
        start = view.get("byteOffset", 0)
        ending = ".png" if image.get("mimeType") == "image/png" else ".jpg"
        path = os.path.join(folder, "NAT_%s_%d%s" % (name, index, ending))
        with open(path, "wb") as handle:
            handle.write(binary[start:start + view["byteLength"]])
        files[index] = path
    return files


def tidy(name):
    return "".join(c for c in str(name).lower() if c.isalnum())


def match_slots(slot_names, described, gltf):
    """Which description belongs to each mesh slot: by name first, then by the order used in the file."""
    by_name = {tidy(d["name"]): i for i, d in enumerate(described)}
    order = []
    for mesh in gltf["meshes"]:
        for part in mesh["primitives"]:
            index = part.get("material")
            if index is not None and index not in order:
                order.append(index)
    result = []
    for position, names in enumerate(slot_names):
        found = None
        for name in names:
            key = tidy(name)
            for candidate in (key, key[2:] if key.startswith("mi") else key, key[1:] if key.startswith("m") else key):
                if found is None and candidate in by_name:
                    found = by_name[candidate]
        if found is None and len(slot_names) == len(order):
            found = order[position]
        if found is None and len(described) == 1:
            found = 0
        result.append(found)
    return result


# ----- Unreal side -----------------------------------------------------------------------------------

def try_set(target, name, value):
    try:
        target.set_editor_property(name, value)
        return True
    except Exception:
        return False


def allow_world_use(material):
    """The generated world draws everything as Nanite instances; a material must say it supports that.
    (The used_with_* properties are read-only from Python; this is the call that sets them.)"""
    for name in ("MATUSAGE_INSTANCED_STATIC_MESHES", "MATUSAGE_NANITE", "MATUSAGE_STATIC_MESH"):
        usage = getattr(unreal.MaterialUsage, name, None)  # The last one only exists in newer engines.
        if usage is None:
            continue
        mel.set_material_usage(material, usage)
        if not mel.has_material_usage(material, usage):
            warn("%s: could not switch on %s" % (material.get_name(), name))


def build_master(name, masked):
    """A plain textured material: colour picture x tint, normal picture, and cut-out leaves if masked."""
    path = SHARED + "/" + name
    mat = assets.load_asset(path) if assets.does_asset_exist(path) else None
    if mat:
        mel.delete_all_material_expressions(mat)
    else:
        mat = tools.create_asset(name, SHARED, unreal.Material, unreal.MaterialFactoryNew())
    if not mat:
        raise RuntimeError("could not create " + path)
    allow_world_use(mat)
    mat.set_editor_property("two_sided", masked)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED if masked else unreal.BlendMode.BLEND_OPAQUE)
    if masked:
        mat.set_editor_property("opacity_mask_clip_value", 0.5)
        mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)

    def node(cls, x, y, **props):
        expr = mel.create_material_expression(mat, cls, x, y)
        for key, value in props.items():
            expr.set_editor_property(key, value)
        return expr

    def link(a, a_out, b, b_in):
        if not mel.connect_material_expressions(a, a_out, b, b_in):
            warn("%s: could not connect %s to %s" % (name, a.get_name(), b.get_name()))

    def output(expr, out, prop):
        if not mel.connect_material_property(expr, out, prop):
            warn("%s: could not connect %s" % (name, prop))

    # UV x (R, G) + (B, A) of the UVPlace parameter.
    coords = node(unreal.MaterialExpressionTextureCoordinate, -1500, 0)
    place = node(unreal.MaterialExpressionVectorParameter, -1500, 200, parameter_name="UVPlace", default_value=unreal.LinearColor(1, 1, 0, 0))
    scale = node(unreal.MaterialExpressionAppendVector, -1250, 150)
    link(place, "R", scale, "A")
    link(place, "G", scale, "B")
    shift = node(unreal.MaterialExpressionAppendVector, -1250, 300)
    link(place, "B", shift, "A")
    link(place, "A", shift, "B")
    scaled = node(unreal.MaterialExpressionMultiply, -1050, 0)
    link(coords, "", scaled, "A")
    link(scale, "", scaled, "B")
    uv = node(unreal.MaterialExpressionAdd, -900, 100)
    link(scaled, "", uv, "A")
    link(shift, "", uv, "B")

    base = node(unreal.MaterialExpressionTextureSampleParameter2D, -700, -200, parameter_name="BaseColorMap",
                texture=assets.load_asset("/Engine/EngineResources/WhiteSquareTexture"), sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    normal = node(unreal.MaterialExpressionTextureSampleParameter2D, -700, 250, parameter_name="NormalMap",
                  texture=assets.load_asset("/Engine/EngineMaterials/DefaultNormal"), sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    link(uv, "", base, "UVs")
    link(uv, "", normal, "UVs")
    tint = node(unreal.MaterialExpressionVectorParameter, -700, -450, parameter_name="Tint", default_value=unreal.LinearColor(1, 1, 1, 1))
    colour = node(unreal.MaterialExpressionMultiply, -400, -250)
    link(base, "RGB", colour, "A")
    link(tint, "", colour, "B")
    output(colour, "", unreal.MaterialProperty.MP_BASE_COLOR)
    output(normal, "RGB", unreal.MaterialProperty.MP_NORMAL)
    output(node(unreal.MaterialExpressionScalarParameter, -400, 50, parameter_name="Roughness", default_value=0.85), "", unreal.MaterialProperty.MP_ROUGHNESS)
    if masked:
        alpha_scale = node(unreal.MaterialExpressionScalarParameter, -700, 500, parameter_name="AlphaScale", default_value=1.0)
        alpha = node(unreal.MaterialExpressionMultiply, -400, 400)
        link(base, "A", alpha, "A")
        link(alpha_scale, "", alpha, "B")
        output(alpha, "", unreal.MaterialProperty.MP_OPACITY_MASK)
        # Some sunlight comes through leaves, so the shaded side is not black.
        through = node(unreal.MaterialExpressionMultiply, -200, 150, const_b=0.6)
        link(colour, "", through, "A")
        output(through, "", unreal.MaterialProperty.MP_SUBSURFACE_COLOR)

    mel.recompile_material(mat)
    assets.save_asset(path, only_if_is_dirty=False)
    log("Built " + path)
    return mat


def import_textures(files, normals, folder):
    """Imports the picture files (skipping those already there). Returns {image index: Texture2D}."""
    def path_of(index):
        return folder + "/" + os.path.splitext(os.path.basename(files[index]))[0]

    missing = [i for i in files if not assets.does_asset_exist(path_of(i))]
    tasks = {}
    for index in missing:
        task = unreal.AssetImportTask()
        task.filename = files[index]
        task.destination_path = folder
        task.automated = True
        task.replace_existing = True
        task.save = False
        tasks[index] = task
    if tasks:
        tools.import_asset_tasks(list(tasks.values()))
    result = {}
    for index in files:
        path = path_of(index)
        if not assets.does_asset_exist(path) and index in tasks:
            made = list(tasks[index].get_editor_property("imported_object_paths") or [])
            path = made[0].split(".")[0] if made else path
        tex = assets.load_asset(path) if assets.does_asset_exist(path) else None
        if not isinstance(tex, unreal.Texture2D):
            warn("Picture did not import: " + files[index])
            continue
        if index in missing:
            # Ordinary (not virtual) textures: a virtual one does not fit these materials' texture slots.
            try_set(tex, "virtual_texture_streaming", False)
            if index in normals:
                tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
                tex.set_editor_property("srgb", False)
                try_set(tex, "flip_green_channel", True)  # glTF normals point the other way up from Unreal's.
            assets.save_asset(path, only_if_is_dirty=False)
        result[index] = tex
    return result


def make_instance(name, folder, parent, info, textures):
    path = folder + "/" + name
    inst = assets.load_asset(path) if assets.does_asset_exist(path) else None
    if not inst:
        inst = tools.create_asset(name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    if not inst:
        return None
    mel.set_material_instance_parent(inst, parent)
    if info["base"] in textures:
        mel.set_material_instance_texture_parameter_value(inst, "BaseColorMap", textures[info["base"]])
    if info["normal"] in textures:
        mel.set_material_instance_texture_parameter_value(inst, "NormalMap", textures[info["normal"]])
    factor = info["factor"]
    mel.set_material_instance_vector_parameter_value(inst, "Tint", unreal.LinearColor(factor[0], factor[1], factor[2], 1))
    mel.set_material_instance_vector_parameter_value(
        inst, "UVPlace", unreal.LinearColor(info["scale"][0], info["scale"][1], info["offset"][0], info["offset"][1]))
    if info["masked"]:
        mel.set_material_instance_scalar_parameter_value(inst, "AlphaScale", factor[3] * 0.5 / max(0.01, info["cutoff"]))
    mel.update_material_instance(inst)
    assets.save_asset(path, only_if_is_dirty=False)
    return inst


def slot_names_of(mesh):
    names = []
    for slot in mesh.get_editor_property("static_materials"):
        pair = []
        for prop in ("imported_material_slot_name", "material_slot_name"):
            try:
                pair.append(str(slot.get_editor_property(prop)))
            except Exception:
                pass
        names.append(pair)
    return names


def fix_mesh(name, solid, cutout):
    """Returns (slots fixed, slots in total) for one mesh."""
    path = ROOT + "/" + name + "/" + name
    gltf, binary = read_glb(os.path.join(PACK, "Models", name + ".glb"))
    described = describe_materials(gltf)
    mesh = assets.load_asset(path)
    slots = match_slots(slot_names_of(mesh), described, gltf)
    used = [described[i] for i in set(slots) if i is not None]
    normals = {d["normal"] for d in used if d["normal"] is not None}
    wanted = normals | {d["base"] for d in used if d["base"] is not None}
    folder = ROOT + "/" + name + "/Fixed"
    files = save_images(gltf, binary, wanted, name, TEMP)
    textures = import_textures(files, normals, folder)
    for file in files.values():
        os.remove(file)
    instances, fixed = {}, 0
    for slot, index in enumerate(slots):
        if index is None:
            warn("%s: slot %d has no match in the .glb; left as it was" % (name, slot))
            continue
        info = described[index]
        if info["base"] is not None and info["base"] not in textures:
            continue  # Already reported; keep the old material rather than a blank one.
        if index not in instances:
            instances[index] = make_instance("NAM_%s_%d" % (name, index), folder, cutout if info["masked"] else solid, info, textures)
        if instances[index]:
            mesh.set_material(slot, instances[index])
            fixed += mesh.get_material(slot) == instances[index]
    assets.save_asset(path, only_if_is_dirty=False)
    return fixed, len(slots)


def fix_materials():
    """Fixes every world mesh. Returns (meshes fully fixed, meshes tried, list of problems)."""
    pack_file = os.path.join(PACK, "pack.json")
    if not os.path.isfile(pack_file):
        raise RuntimeError("RealAssets/pack.json not found in " + PROJECT)
    with open(pack_file) as handle:
        entries = json.load(handle)["meshes"]
    names = [e["mesh"] for e in entries if WORLD_ROLES & {use.split(":")[-1] for use in e["use"]}]
    solid = build_master("M_NA_Solid", False)
    cutout = build_master("M_NA_Cutout", True)
    good, tried, problems = 0, 0, []
    with unreal.ScopedSlowTask(len(names), "Fixing NULL-ACTION materials") as progress:
        progress.make_dialog(True)
        for name in names:
            if progress.should_cancel():
                problems.append("stopped by you")
                break
            progress.enter_progress_frame(1, "Fixing " + name)
            tried += 1
            if not assets.does_asset_exist(ROOT + "/" + name + "/" + name):
                problems.append(name + " (not imported)")
                continue
            try:
                fixed, total = fix_mesh(name, solid, cutout)
            except Exception as error:
                problems.append("%s (%s)" % (name, error))
                continue
            if fixed == total:
                good += 1
            else:
                problems.append("%s (%d of %d parts)" % (name, fixed, total))
            log("%s: %d of %d parts" % (name, fixed, total))
    for problem in problems:
        warn("Problem: " + problem)
    return good, tried, problems


if __name__ == "__main__":
    try:
        done, count, issues = fix_materials()
        text = "Fixed %d of %d trees, plants and rocks." % (done, count)
        if issues:
            text += "\n\nProblems:\n" + "\n".join(issues[:12])
        text += "\n\nWait until 'Compiling Shaders' at the bottom right is finished, then press Play."
    except Exception as failure:
        text = "Stopped: " + str(failure)
        unreal.log_error("[NULL-ACTION materials] " + text)
    unreal.EditorDialog.show_message("NULL-ACTION materials", text, unreal.AppMsgType.OK)
