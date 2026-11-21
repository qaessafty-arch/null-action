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
  3. Imports the terrain photos and builds M_NA_Terrain (grass / rock / snow blend with
     slope-based cliffs), the material the generated world uses.
Running it again re-imports and overwrites, so it is safe to repeat.
"""
import os
import unreal

ROOT = "/Game/NullAction/Real"
PACK = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "RealAssets")

# Collision per model: None = no collision (the game handles it), else a simple shape.
NDOP = "NDOP26"
COLLISION = {
    "SM_Boulder_01": NDOP, "SM_Boulder_02": NDOP, "SM_Boulder_03": NDOP,
    "SM_MossRock_A": NDOP, "SM_MossRock_B": NDOP, "SM_MossRock_C": NDOP,
    "SM_Stump": NDOP, "SM_DeadTrunk": NDOP, "SM_FirePit": NDOP, "SM_Crate": "BOX",
}
NO_NANITE = {"SM_Pistol", "SM_Rifle"}  # Small held items: regular meshes are fine.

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


def import_models():
    model_dir = os.path.join(PACK, "Models")
    if not os.path.isdir(model_dir):
        unreal.log_error("[NULL-ACTION import] Missing folder: " + model_dir + "  (extract the RealAssets pack next to the .uproject)")
        return 0
    count = 0
    files = sorted(f for f in os.listdir(model_dir) if f.lower().endswith(".glb"))
    with unreal.ScopedSlowTask(len(files), "Importing NULL-ACTION real models") as progress:
        progress.make_dialog(True)
        for name_ext in files:
            if progress.should_cancel():
                break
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
            if name not in NO_NANITE:
                settings = mesh.get_editor_property("nanite_settings")
                settings.set_editor_property("enabled", True)
                mesh.set_editor_property("nanite_settings", settings)
            shape = COLLISION.get(name)
            mesh_subsystem.remove_collisions(mesh)
            if shape:
                mesh_subsystem.add_simple_collisions(mesh, getattr(unreal.ScriptCollisionShapeType, shape))
            assets.save_asset(target, only_if_is_dirty=False)
            log("Imported " + target)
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
        unreal.log_error("[NULL-ACTION import] Texture not found: " + stem)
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

    g_col = texture(folder, "aerial_grass_rock_diff_2k", "color")
    g_nor = texture(folder, "aerial_grass_rock_nor_dx_2k", "normal")
    g_rgh = texture(folder, "aerial_grass_rock_rough_2k", "mask")
    r_col = texture(folder, "aerial_rocks_02_diff_2k", "color")
    r_nor = texture(folder, "aerial_rocks_02_nor_dx_2k", "normal")
    r_rgh = texture(folder, "aerial_rocks_02_rough_2k", "mask")
    if not all([g_col, g_nor, g_rgh, r_col, r_nor, r_rgh]):
        unreal.log_error("[NULL-ACTION import] Terrain textures did not import; material skipped.")
        return False

    path = folder + "/M_NA_Terrain"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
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

    # UVs from the generated ground are world / 4 m. Grass tiles every ~2.7 m, rock every ~5.3 m,
    # and a large-scale copy of the grass breaks up visible repetition.
    coords = node(unreal.MaterialExpressionTextureCoordinate, -1600, 0)
    uv_grass = node(unreal.MaterialExpressionMultiply, -1400, -300, const_b=1.5)
    uv_rock = node(unreal.MaterialExpressionMultiply, -1400, 300, const_b=0.75)
    uv_macro = node(unreal.MaterialExpressionMultiply, -1400, 0, const_b=0.09)
    for uv in (uv_grass, uv_rock, uv_macro):
        link(coords, "", uv, "A")

    gc = sample(g_col, uv_grass, "color", -1100, -600)
    gn = sample(g_nor, uv_grass, "normal", -1100, -350)
    gr = sample(g_rgh, uv_grass, "mask", -1100, -100)
    rc = sample(r_col, uv_rock, "color", -1100, 200)
    rn = sample(r_nor, uv_rock, "normal", -1100, 450)
    rr = sample(r_rgh, uv_rock, "mask", -1100, 700)
    macro = sample(g_col, uv_macro, "color", -1100, 950)

    rock_amount = node(unreal.MaterialExpressionScalarParameter, -1100, 1200, parameter_name="RockAmount", default_value=0.0)
    snow_amount = node(unreal.MaterialExpressionScalarParameter, -400, 1200, parameter_name="SnowAmount", default_value=0.0)
    tint = node(unreal.MaterialExpressionVectorParameter, -200, -800, parameter_name="Tint", default_value=unreal.LinearColor(1, 1, 1, 1))

    # Steep ground shows rock whatever the surface type: (0.9 - normal.z) * 8, clamped.
    normal_ws = node(unreal.MaterialExpressionVertexNormalWS, -1100, 1450)
    up = node(unreal.MaterialExpressionComponentMask, -900, 1450, r=False, g=False, b=True, a=False)
    link(normal_ws, "", up, "")
    flat = node(unreal.MaterialExpressionOneMinus, -750, 1450)
    link(up, "", flat, "")
    slope_shift = node(unreal.MaterialExpressionSubtract, -600, 1450, const_b=0.1)
    link(flat, "", slope_shift, "A")
    slope_scale = node(unreal.MaterialExpressionMultiply, -450, 1450, const_b=8.0)
    link(slope_shift, "", slope_scale, "A")
    slope = node(unreal.MaterialExpressionSaturate, -300, 1450)
    link(slope_scale, "", slope, "")
    rock_mask = node(unreal.MaterialExpressionMax, -150, 1300)
    link(rock_amount, "", rock_mask, "A")
    link(slope, "", rock_mask, "B")

    # Base colour: grass/rock blend, large-scale brightness variation, snow, then the surface tint.
    ground = lerp(gc, "RGB", rc, "RGB", rock_mask, -500, -500)
    vary = node(unreal.MaterialExpressionLinearInterpolate, -700, 950, const_a=0.75, const_b=1.2)
    link(macro, "G", vary, "Alpha")
    varied = node(unreal.MaterialExpressionMultiply, -300, -500)
    link(ground, "", varied, "A")
    link(vary, "", varied, "B")
    snow_col = node(unreal.MaterialExpressionConstant3Vector, -300, -250, constant=unreal.LinearColor(0.82, 0.85, 0.9, 1))
    snowy = lerp(varied, "", snow_col, "", snow_amount, -100, -450)
    tinted = node(unreal.MaterialExpressionMultiply, 100, -500)
    link(snowy, "", tinted, "A")
    link(tint, "", tinted, "B")
    mel.connect_material_property(tinted, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Normal: blend the two maps, flatten under snow.
    normals = lerp(gn, "RGB", rn, "RGB", rock_mask, -500, 300)
    up_vec = node(unreal.MaterialExpressionConstant3Vector, -300, 450, constant=unreal.LinearColor(0, 0, 1, 1))
    snow_soft = node(unreal.MaterialExpressionMultiply, -300, 600, const_b=0.7)
    link(snow_amount, "", snow_soft, "A")
    normal_out = lerp(normals, "", up_vec, "", snow_soft, -100, 350)
    mel.connect_material_property(normal_out, "", unreal.MaterialProperty.MP_NORMAL)

    # Roughness from the scans; snow a little smoother.
    rough = lerp(gr, "R", rr, "R", rock_mask, -500, 0)
    rough_snow = node(unreal.MaterialExpressionLinearInterpolate, -100, 50, const_b=0.55)
    link(rough, "", rough_snow, "A")
    link(snow_amount, "", rough_snow, "Alpha")
    mel.connect_material_property(rough_snow, "", unreal.MaterialProperty.MP_ROUGHNESS)

    mel.layout_material_expressions(mat)
    mel.recompile_material(mat)
    assets.save_asset(path, only_if_is_dirty=False)
    log("Built " + path)
    return True


def main():
    log("Pack folder: " + PACK)
    models = import_models()
    terrain = build_terrain_material()
    message = "Imported %d models%s.\nRestart the editor (or press Play) to see them in the world." % (
        models, " and the terrain material" if terrain else " (terrain material FAILED - see Output Log)")
    try:  # Keep needles and grass blades from vanishing at a distance (see FixFoliage.py).
        import importlib.util, os as _os
        spec = importlib.util.spec_from_file_location("na_fix_foliage", _os.path.join(_os.path.dirname(__file__), "FixFoliage.py"))
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        module.fix_foliage()
    except Exception as error:
        unreal.log_warning("[NULL-ACTION import] Foliage fix skipped: " + str(error))
    log(message)
    unreal.EditorDialog.show_message("NULL-ACTION real assets", message, unreal.AppMsgType.OK)


main()
