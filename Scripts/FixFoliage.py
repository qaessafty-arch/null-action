"""
NULL-ACTION: make the imported trees, grass and bushes keep their needles/leaves at a distance.

Nanite simplifies far-away meshes. Thin foliage cards (needles, grass blades) can simplify away,
leaving bare trunks. "Preserve Area" stops that. Run once after ImportRealAssets.py:
    Tools -> Execute Python Script... -> Scripts/FixFoliage.py
"""
import unreal

ROOT = "/Game/NullAction/Real"


def foliage_meshes():
    """Trees, plants and bushes listed in RealAssets/pack.json."""
    import json
    import os
    path = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "RealAssets", "pack.json")
    if not os.path.isfile(path):
        return []
    roles = ("trees", "plants", "bushes")
    return [m["mesh"] for m in json.load(open(path))["meshes"] if any(u.split(":")[1] in roles for u in m["use"])]


assets = unreal.EditorAssetLibrary


def preserve_area(settings):
    """Turn on area preservation, whichever name this engine version uses."""
    shape_enum = getattr(unreal, "NaniteShapePreservation", None)
    if shape_enum is not None and hasattr(shape_enum, "PRESERVE_AREA"):
        try:
            settings.set_editor_property("shape_preservation", shape_enum.PRESERVE_AREA)
            return True
        except Exception:
            pass
    try:
        settings.set_editor_property("preserve_area", True)
        return True
    except Exception:
        return False


def fix_foliage():
    fixed = 0
    for name in foliage_meshes():
        path = ROOT + "/" + name + "/" + name
        if not assets.does_asset_exist(path):
            continue
        mesh = assets.load_asset(path)
        settings = mesh.get_editor_property("nanite_settings")
        settings.set_editor_property("enabled", True)
        if not preserve_area(settings):
            unreal.log_warning("[NULL-ACTION] Could not set Preserve Area on " + name)
        mesh.set_editor_property("nanite_settings", settings)
        # Leaves and needles are seen from both sides.
        for index in range(len(mesh.get_editor_property("static_materials"))):
            material = mesh.get_material(index)
            base = material.get_base_material() if material else None
            # Only this project's own materials: never edit and save the engine's.
            if base and base.get_path_name().startswith("/Game/") and base.get_editor_property("blend_mode") == unreal.BlendMode.BLEND_MASKED:
                base.set_editor_property("two_sided", True)
                assets.save_asset(base.get_path_name().split(".")[0], only_if_is_dirty=False)
        assets.save_asset(path, only_if_is_dirty=False)
        unreal.log("[NULL-ACTION] Foliage fixed: " + name)
        fixed += 1
    return fixed


if __name__ == "__main__":
    count = fix_foliage()
    unreal.EditorDialog.show_message("NULL-ACTION foliage", "Fixed %d tree/grass/bush meshes.\nPress Play again to check the forest." % count, unreal.AppMsgType.OK)
