"""BT-35: creates /Game/Materials/M_TA_RoomTile.

One shared material for every floor-plan room tile (3D overlay slabs). The colour comes from
custom primitive data, so no per-tile MaterialInstanceDynamic is ever created:
  CPD 0..3 = RoomColor RGBA (vector parameter, RGB -> BaseColor, A -> Opacity)
  CPD 4    = Hovered (0/1) -> adds a faint accent emissive

Run (editor closed):
  UnrealEditor-Cmd.exe <uproject> -run=pythonscript -script="<abs path>/Tools/CreateRoomTileMaterial.py" -unattended -nullrhi
"""
import unreal

MAT_DIR = "/Game/Materials"
MAT_NAME = "M_TA_RoomTile"


def create_room_tile_material():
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

    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", False)
    mel.delete_all_material_expressions(mat)

    # RoomColor: CPD 0..3 (RGBA).
    room = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -500, -100)
    room.set_editor_property("parameter_name", "RoomColor")
    room.set_editor_property("default_value", unreal.LinearColor(0.6, 0.6, 0.6, 0.85))
    room.set_editor_property("use_custom_primitive_data", True)
    room.set_editor_property("primitive_data_index", 0)
    mel.connect_material_property(room, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(room, "A", unreal.MaterialProperty.MP_OPACITY)

    roughness = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -500, 120)
    roughness.set_editor_property("r", 0.6)
    mel.connect_material_property(roughness, "", unreal.MaterialProperty.MP_ROUGHNESS)

    # Hovered: CPD 4 -> Hovered * 0.35 * accent amber.
    hovered = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -500, 260)
    hovered.set_editor_property("parameter_name", "Hovered")
    hovered.set_editor_property("default_value", 0.0)
    hovered.set_editor_property("use_custom_primitive_data", True)
    hovered.set_editor_property("primitive_data_index", 4)

    accent = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -500, 380)
    accent.set_editor_property("constant", unreal.LinearColor(0.96 * 0.35, 0.62 * 0.35, 0.04 * 0.35, 1.0))

    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -250, 300)
    mel.connect_material_expressions(hovered, "", mul, "A")
    mel.connect_material_expressions(accent, "", mul, "B")
    mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    mel.recompile_material(mat)
    eal.save_asset(mat_path, only_if_is_dirty=False)
    unreal.log(f"BT-35: saved {mat_path}")


create_room_tile_material()
