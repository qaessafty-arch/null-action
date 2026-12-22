"""
NULL-ACTION: import the free CC0 real-asset pack (Poly Haven) into the project.

Run it inside the Unreal Editor:  Tools -> Execute Python Script... -> pick this file.
(Needs the "Python Editor Script Plugin" and "Editor Scripting Utilities" plugins; the
.uproject already enables both.)

It expects the pack extracted next to the .uproject:
    <Project>/RealAssets/Models/*.glb
    <Project>/RealAssets/Terrain/*.jpg

What it does:
  1. Imports every model into /Game/NullAction/Real/<Name>/ and renames the mesh to <Name>,
     so it matches the paths already filled in Config/DefaultGame.ini.
  2. Turns on Nanite (needed for the high-detail trees and rocks) and adds simple collision
     to rocks, stumps, trunks, the crate and the fire pit.
  3. Imports the terrain photos and builds M_NA_Terrain (grass / forest / rock / sand / snow
     blend with slope-based cliffs), the material the generated world uses.
Running it again re-imports and overwrites, so it is safe to repeat.
"""
import os
import unreal

ROOT = "/Game/NullAction/Real"
PACK = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "RealAssets")

# Collision per model: None = no collision (the game handles it), else a simple shape.


def load_pack():
    """RealAssets/pack.json (written by Tools/AssetPack/build_pack.py) says what each mesh is for."""
    import json
    path = os.path.join(PACK, "pack.json")
    if not os.path.isfile(path):
        return {}
    return {entry["mesh"]: entry["use"] for entry in json.load(open(path))["meshes"]}


def collision_for(name, uses):
    """Simple collision: rocks and logs get a 26-sided hull, the crate a box; plants and trees none
    (the game adds a hidden trunk collider for trees)."""
    roles = {use.split(":")[1] for use in uses}
    if "crate" in roles:
        return "BOX"
    if roles & {"rocks", "details", "campfire"}:
        return "NDOP26"
    return None


def wants_nanite(uses):
    return not any(use.startswith("weapon:") for use in uses)  # Small held items: regular meshes are fine.

assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
mesh_subsystem = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
mel = unreal.MaterialEditingLibrary


def log(text):
    unreal.log("[NULL-ACTION import] " + text)


def run_import(files, destination):
    tasks = []
    for path in files:
        task = unreal.AssetImportTask()
        task.filename = path
        task.destination_path = destination
        task.automated = True
        task.replace_existing = True
        task.save = True
        tasks.append(task)
    tools.import_asset_tasks(tasks)
    imported = []
    for task in tasks:
        imported += list(task.get_editor_property("imported_object_paths") or [])
    return imported


def static_meshes_in(folder):
    found = []
    for path in assets.list_assets(folder, recursive=True, include_folder=False):
        data = assets.find_asset_data(path)
        if data and str(data.asset_class_path.asset_name) == "StaticMesh":
            found.append(path.split(".")[0])
    return found


PACK_USES = {}


def import_models():
    PACK_USES.update(load_pack())
    model_dir = os.path.join(PACK, "Models")
    if not os.path.isdir(model_dir):
        unreal.log_error("[NULL-ACTION import] Missing folder: " + model_dir + "  (extract the RealAssets pack next to the .uproject)")
        return 0
    count = 0
    files = sorted(f for f in os.listdir(model_dir) if f.lower().endswith(".glb"))
    log("Found %d models in %s" % (len(files), model_dir))
    # Not cancellable: a cancelled dialog used to end the loop silently after a few files.
    with unreal.ScopedSlowTask(len(files), "Importing NULL-ACTION real models") as progress:
        progress.make_dialog(False)
        for name_ext in files:
            name = os.path.splitext(name_ext)[0]
            progress.enter_progress_frame(1, "Importing " + name)
            folder = ROOT + "/" + name
            run_import([os.path.join(model_dir, name_ext)], folder)
            meshes = static_meshes_in(folder)
            if not meshes:
                unreal.log_error("[NULL-ACTION import] No mesh came out of " + name_ext + ". Is the glTF importer (Interchange) enabled?")
                continue
            target = folder + "/" + name
            source = target if target in meshes else meshes[0]
            if source != target:
                if assets.does_asset_exist(target):
                    assets.delete_asset(target)
                assets.rename_asset(source, target)
            mesh = assets.load_asset(target)
            uses = PACK_USES.get(name, [])
            if wants_nanite(uses):
                settings = mesh.get_editor_property("nanite_settings")
                settings.set_editor_property("enabled", True)
                mesh.set_editor_property("nanite_settings", settings)
            shape = collision_for(name, uses)
            mesh_subsystem.remove_collisions(mesh)
            if shape:
                mesh_subsystem.add_simple_collisions(mesh, getattr(unreal.ScriptCollisionShapeType, shape))
            assets.save_asset(target, only_if_is_dirty=False)
            log("Imported " + target)
            count += 1
    return count


def assets_of_class(folder, class_name):
    found = []
    for path in assets.list_assets(folder, recursive=True, include_folder=False):
        data = assets.find_asset_data(path)
        if data and str(data.asset_class_path.asset_name) == class_name:
            found.append(path.split(".")[0])
    return found


def import_animals():
    """Rigged, animated animals (RealAssets/Animals/*.glb): skeletal mesh + skeleton + one clip per animation.
    The mesh is renamed to the file name so Config/DefaultGame.ini finds it; the game picks the idle/walk/run/
    attack/death clips from the same folder by name."""
    animal_dir = os.path.join(PACK, "Animals")
    if not os.path.isdir(animal_dir):
        return 0
    count = 0
    files = sorted(f for f in os.listdir(animal_dir) if f.lower().endswith(".glb"))
    log("Found %d animals in %s" % (len(files), animal_dir))
    with unreal.ScopedSlowTask(len(files), "Importing NULL-ACTION animals") as progress:
        progress.make_dialog(False)
        for name_ext in files:
            name = os.path.splitext(name_ext)[0]
            progress.enter_progress_frame(1, "Importing " + name)
            folder = ROOT + "/Animals/" + name
            run_import([os.path.join(animal_dir, name_ext)], folder)
            meshes = assets_of_class(folder, "SkeletalMesh")
            if not meshes:
                unreal.log_error("[NULL-ACTION import] No skeletal mesh came out of " + name_ext + ".")
                continue
            target = folder + "/" + name
            source = target if target in meshes else meshes[0]
            if source != target:
                if assets.does_asset_exist(target):
                    assets.delete_asset(target)
                assets.rename_asset(source, target)
            assets.save_asset(target, only_if_is_dirty=False)
            clips = assets_of_class(folder, "AnimSequence")
            log("Imported animal %s with %d animation clips" % (target, len(clips)))
            count += 1
    return count


# ----- Terrain material ----------------------------------------------------------------------------

def texture(folder, stem, kind):
    # Find the imported texture whatever prefix the importer gave it (e.g. "T_").
    path = None
    for candidate in assets.list_assets(folder, recursive=True, include_folder=False):
        package = candidate.split(".")[0]
        if package.rsplit("/", 1)[-1].lower().endswith(stem.lower()):
            path = package
            break
    tex = assets.load_asset(path) if path else None
    if not isinstance(tex, unreal.Texture2D):
        seen = [c.split(".")[0].rsplit("/", 1)[-1] for c in assets.list_assets(folder, recursive=True, include_folder=False)]
        unreal.log_error("[NULL-ACTION import] Texture not found: %s (assets in %s: %s)" % (stem, folder, ", ".join(seen) or "none"))
        return None
    if kind == "normal":
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        tex.set_editor_property("srgb", False)
    elif kind == "mask":
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
        tex.set_editor_property("srgb", False)
    assets.save_asset(path, only_if_is_dirty=False)
    return tex


def build_terrain_material():
    tex_dir = os.path.join(PACK, "Terrain")
    if not os.path.isdir(tex_dir):
        unreal.log_error("[NULL-ACTION import] Missing folder: " + tex_dir)
        return False
    folder = ROOT + "/Terrain"
    run_import([os.path.join(tex_dir, f) for f in sorted(os.listdir(tex_dir)) if f.lower().endswith((".jpg", ".png"))], folder)

    layers = {}
    # Five ground layers, three textures each = 15 samplers. The engine allows 16 per material, so the
    # large-scale brightness sample was dropped to make room for sand and snow.
    # (key, stem, colour suffix)
    for key, stem, colour_suffix in [("grass", "aerial_grass_rock", "_diff_2k"), ("rock", "aerial_rocks_02", "_diff_2k"),
                                     ("forest", "forrest_ground_01", "_diff_2k"), ("sand", "aerial_sand", "_diff_2k"),
                                     ("snow", "snow_field_aerial", "_col_2k")]:
        layers[key] = (texture(folder, stem + colour_suffix, "color"), texture(folder, stem + "_nor_dx_2k", "normal"), texture(folder, stem + "_rough_2k", "mask"))
    if not all(all(layer) for layer in layers.values()):
        missing = [key for key, layer in layers.items() if not all(layer)]
        unreal.log_error("[NULL-ACTION import] Terrain textures did not import (layers: %s); material skipped." % ", ".join(missing))
        return False

    path = folder + "/M_NA_Terrain"
    mat = None
    if assets.does_asset_exist(path):
        # Reuse the existing material and clear its graph: deleting and recreating it would break every
        # reference to the old asset.
        existing = assets.load_asset(path)
        if existing and hasattr(mel, "delete_all_material_expressions"):
            mel.delete_all_material_expressions(existing)
            mat = existing
        else:
            assets.delete_asset(path)
    if mat is None:
        mat = tools.create_asset("M_NA_Terrain", folder, unreal.Material, unreal.MaterialFactoryNew())

    def node(cls, x, y, **props):
        expr = mel.create_material_expression(mat, cls, x, y)
        for key, value in props.items():
            expr.set_editor_property(key, value)
        return expr

    def link(a, a_out, b, b_in):
        mel.connect_material_expressions(a, a_out, b, b_in)

    def sample(tex, uv, kind, x, y):
        sampler = {"color": unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
                   "normal": unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL,
                   "mask": unreal.MaterialSamplerType.SAMPLERTYPE_MASKS}[kind]
        expr = node(unreal.MaterialExpressionTextureSample, x, y, texture=tex, sampler_type=sampler)
        link(uv, "", expr, "UVs")
        return expr

    def lerp(a, a_out, b, b_out, alpha, x, y):
        expr = node(unreal.MaterialExpressionLinearInterpolate, x, y)
        link(a, a_out, expr, "A")
        link(b, b_out, expr, "B")
        link(alpha, "", expr, "Alpha")
        return expr

    # UVs from the generated ground are world / 4 m. Each layer gets its own tiling.
    coords = node(unreal.MaterialExpressionTextureCoordinate, -2200, 0)
    tiling = {"grass": 1.5, "rock": 0.75, "forest": 2.0, "sand": 1.0, "snow": 1.0}
    samples = {}
    y = -1400
    for key in ["grass", "forest", "rock", "sand", "snow"]:
        uv = node(unreal.MaterialExpressionMultiply, -1900, y, const_b=tiling[key])
        link(coords, "", uv, "A")
        col, nor, rgh = layers[key]
        samples[key] = (sample(col, uv, "color", -1600, y), sample(nor, uv, "normal", -1600, y + 220), sample(rgh, uv, "mask", -1600, y + 440))
        y += 700

    def param(name, x, y):
        return node(unreal.MaterialExpressionScalarParameter, x, y, parameter_name=name, default_value=0.0)
    forest_amount = param("ForestAmount", -1300, y + 300)
    rock_amount = param("RockAmount", -1300, y + 500)
    sand_amount = param("SandAmount", -1300, y + 700)
    snow_amount = param("SnowAmount", -1300, y + 900)
    tint = node(unreal.MaterialExpressionVectorParameter, -200, -1600, parameter_name="Tint", default_value=unreal.LinearColor(1, 1, 1, 1))

    # Steep ground shows rock whatever the surface type: (0.9 - normal.z) * 8, clamped.
    normal_ws = node(unreal.MaterialExpressionVertexNormalWS, -1300, y + 1100)
    up = node(unreal.MaterialExpressionComponentMask, -1100, y + 1100, r=False, g=False, b=True, a=False)
    link(normal_ws, "", up, "")
    flat = node(unreal.MaterialExpressionOneMinus, -950, y + 1100)
    link(up, "", flat, "")
    slope_shift = node(unreal.MaterialExpressionSubtract, -800, y + 1100, const_b=0.1)
    link(flat, "", slope_shift, "A")
    slope_scale = node(unreal.MaterialExpressionMultiply, -650, y + 1100, const_b=8.0)
    link(slope_shift, "", slope_scale, "A")
    slope = node(unreal.MaterialExpressionSaturate, -500, y + 1100)
    link(slope_scale, "", slope, "")
    rock_mask = node(unreal.MaterialExpressionMax, -350, y + 600)
    link(rock_amount, "", rock_mask, "A")
    link(slope, "", rock_mask, "B")

    # Stack the layers in order: grass -> forest floor -> rock -> sand -> snow (snow on top).
    order = [("forest", forest_amount), ("rock", rock_mask), ("sand", sand_amount), ("snow", snow_amount)]
    outs = ["RGB", "RGB", "R"]
    results = []
    for channel in range(3):
        current, current_out = samples["grass"][channel], outs[channel]
        x = -1100
        for key, amount in order:
            current = lerp(current, current_out, samples[key][channel], outs[channel], amount, x, -1200 + channel * 900)
            current_out = ""
            x += 200
        results.append(current)

    # Surface tint, then wetness: wet ground is darker and glossier (the game sets Wetness from the weather).
    tinted = node(unreal.MaterialExpressionMultiply, 100, -1300)
    link(results[0], "", tinted, "A")
    link(tint, "", tinted, "B")
    wetness = param("Wetness", 100, -1100)
    wet_dark = node(unreal.MaterialExpressionLinearInterpolate, 300, -1200, const_a=1.0, const_b=0.55)
    link(wetness, "", wet_dark, "Alpha")
    wet_color = node(unreal.MaterialExpressionMultiply, 500, -1300)
    link(tinted, "", wet_color, "A")
    link(wet_dark, "", wet_color, "B")
    mel.connect_material_property(wet_color, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(results[1], "", unreal.MaterialProperty.MP_NORMAL)
    wet_rough = node(unreal.MaterialExpressionLinearInterpolate, 300, -300, const_b=0.12)
    link(results[2], "", wet_rough, "A")
    link(wetness, "", wet_rough, "Alpha")
    mel.connect_material_property(wet_rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    mel.layout_material_expressions(mat)
    mel.recompile_material(mat)
    assets.save_asset(path, only_if_is_dirty=False)
    log("Built " + path)
    return True


def build_effect_materials():
    """M_NA_Fire (glowing additive flames) and M_NA_Smoke (soft translucent smoke) for the wildfire system."""
    folder = ROOT + "/Effects"
    made = 0
    for name, additive, colour, strength, opacity in [("M_NA_Fire", True, (1.0, 0.36, 0.05), 9.0, None),
                                                    ("M_NA_Smoke", False, (0.07, 0.07, 0.07), 1.0, 0.32)]:
        path = folder + "/" + name
        mat = None
        if assets.does_asset_exist(path):
            # Reuse in place: deleting first leaves references broken, and create_asset can then return None.
            existing = assets.load_asset(path)
            if existing and hasattr(mel, "delete_all_material_expressions"):
                mel.delete_all_material_expressions(existing)
                mat = existing
            else:
                assets.delete_asset(path)
        if mat is None:
            mat = tools.create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
        if mat is None:
            unreal.log_error("[NULL-ACTION import] Could not create " + path + "; skipped.")
            continue
        mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE if additive else unreal.BlendMode.BLEND_TRANSLUCENT)
        mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
        mat.set_editor_property("two_sided", True)
        # The wildfire system draws these as instances. (The used_with_* properties are read-only from Python.)
        mel.set_material_usage(mat, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
        colour_node = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -600, 0)
        colour_node.set_editor_property("constant", unreal.LinearColor(colour[0], colour[1], colour[2], 1))
        boost = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -400, 0)
        boost.set_editor_property("const_b", strength)
        mel.connect_material_expressions(colour_node, "", boost, "A")
        # Soft edges: fade where the surface turns away from the camera.
        fresnel = mel.create_material_expression(mat, unreal.MaterialExpressionFresnel, -600, 250)
        soft = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -400, 250)
        mel.connect_material_expressions(fresnel, "", soft, "")
        emissive = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -200, 0)
        mel.connect_material_expressions(boost, "", emissive, "A")
        mel.connect_material_expressions(soft, "", emissive, "B")
        mel.connect_material_property(emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        if opacity is not None:
            fade = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -200, 250)
            fade.set_editor_property("const_b", opacity)
            mel.connect_material_expressions(soft, "", fade, "A")
            mel.connect_material_property(fade, "", unreal.MaterialProperty.MP_OPACITY)
        mel.recompile_material(mat)
        assets.save_asset(path, only_if_is_dirty=False)
        log("Built " + path)
        made += 1
    return made


def main():
    log("Pack folder: " + PACK)
    models = import_models()
    animals = import_animals()
    try:
        build_effect_materials()
    except Exception as error:
        unreal.log_warning("[NULL-ACTION import] Fire/smoke materials skipped: " + str(error))
    terrain = build_terrain_material()
    message = "Imported %d models, %d animated animals%s.\nRestart the editor (or press Play) to see them in the world." % (
        models, animals, " and the terrain material" if terrain else " (terrain material FAILED - see Output Log)")
    # Project-owned materials first (FixMaterials.py), then keep needles and grass blades from vanishing at a
    # distance (FixFoliage.py).
    for script, function in [("FixMaterials", "fix_materials"), ("FixFoliage", "fix_foliage")]:
        try:
            import importlib.util
            path = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Scripts", script + ".py")
            spec = importlib.util.spec_from_file_location("na_" + script.lower(), path)
            module = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(module)
            getattr(module, function)()
        except Exception as error:
            unreal.log_warning("[NULL-ACTION import] %s skipped: %s" % (script, error))
    log(message)
    log("Pack folder used: " + PACK)
    unreal.EditorDialog.show_message("NULL-ACTION real assets", message, unreal.AppMsgType.OK)


main()
