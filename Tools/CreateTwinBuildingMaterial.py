"""BT-68: creates /Game/Materials/M_TA_TwinBuilding.

One opaque material for the per-building twin layer: BaseColor comes from the mesh's vertex colour (set per triangle by
ATATwinBuildingsActor), so recolouring a building never needs a material instance.

Run (editor closed):
  UnrealEditor-Cmd.exe <uproject> -run=pythonscript -script="<abs path>/Tools/CreateTwinBuildingMaterial.py" -unattended -nullrhi
"""
import unreal

MAT_DIR = "/Game/Materials"
MAT_NAME = "M_TA_TwinBuilding"


def create_material():
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    mel = unreal.MaterialEditingLibrary
    eal = unreal.EditorAssetLibrary
    if not eal.does_directory_exist(MAT_DIR):
        eal.make_directory(MAT_DIR)
    mat_path = f"{MAT_DIR}/{MAT_NAME}"
    if eal.does_asset_exist(mat_path):
        mat = eal.load_asset(mat_path)
    else:
        mat = asset_tools.create_asset(MAT_NAME, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("two_sided", False)
    mel.delete_all_material_expressions(mat)
    vc = mel.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -400, 0)
    mel.connect_material_property(vc, "", unreal.MaterialProperty.MP_BASE_COLOR)
    rough = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -400, 200)
    rough.set_editor_property("r", 0.7)
    mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(mat)
    eal.save_asset(mat_path, only_if_is_dirty=False)
    unreal.log(f"BT-68: saved {mat_path}")


create_material()
