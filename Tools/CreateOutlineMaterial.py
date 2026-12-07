"""BT-126: creates /Game/Materials/M_TA_Outline, a post-process material that draws an outline around everything
rendered into the custom depth stencil (stencil 1 = hover, stencil 2 = selected; see Components/TAOutline.h).

Edge detect: the custom stencil is sampled in the centre and 4 neighbours (about 2 px at 1080p); where it differs the pixel
is an outline pixel and is blended towards the accent colour. Colour parameters: HoverColor, SelectedColor.

Run (editor closed):
  UnrealEditor-Cmd.exe <uproject> -run=pythonscript -script="<abs path>/Tools/CreateOutlineMaterial.py" -unattended -nullrhi
"""
import unreal

MAT_DIR = "/Game/Materials"
MAT_NAME = "M_TA_Outline"
OFFSET = 0.0012  # screen UV offset of the neighbour samples


def build():
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    mel = unreal.MaterialEditingLibrary
    eal = unreal.EditorAssetLibrary
    if not eal.does_directory_exist(MAT_DIR):
        eal.make_directory(MAT_DIR)
    path = f"{MAT_DIR}/{MAT_NAME}"
    mat = eal.load_asset(path) if eal.does_asset_exist(path) else asset_tools.create_asset(MAT_NAME, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
    # The enum value name differs between engine builds (BL_AFTER_TONEMAPPING / AFTER_TONEMAPPING): find it by name.
    loc = next((getattr(unreal.BlendableLocation, n) for n in dir(unreal.BlendableLocation) if "AFTER" in n and "TONEMAPPING" in n), None)
    if loc is None:
        raise RuntimeError("no after-tonemapping blendable location in this engine build")
    mat.set_editor_property("blendable_location", loc)
    mel.delete_all_material_expressions(mat)

    # The scene textures must be sampled with VIEWPORT UVs (the ScreenPosition node), not the plain texture coordinate: with an upscaler (TSR, DLSS)
    # or a buffer larger than the view the plain coordinate also reads the unused part of the buffer, which drew a stone-like frame around the picture.
    uv = mel.create_material_expression(mat, unreal.MaterialExpressionScreenPosition, -1400, 0)
    UV_OUT = "ViewportUV"  # the node's first output

    def stencil_at(du, dv, y):
        off = mel.create_material_expression(mat, unreal.MaterialExpressionConstant2Vector, -1400, y)
        off.set_editor_property("r", du)
        off.set_editor_property("g", dv)
        add = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -1200, y)
        mel.connect_material_expressions(uv, UV_OUT, add, "A")
        mel.connect_material_expressions(off, "", add, "B")
        st = mel.create_material_expression(mat, unreal.MaterialExpressionSceneTexture, -1000, y)
        st.set_editor_property("scene_texture_id", unreal.SceneTextureId.PPI_CUSTOM_STENCIL)
        mel.connect_material_expressions(add, "", st, "UVs")
        mask = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -800, y)
        mask.set_editor_property("r", True)
        mask.set_editor_property("g", False)
        mask.set_editor_property("b", False)
        mask.set_editor_property("a", False)
        mel.connect_material_expressions(st, "Color", mask, "")
        return mask

    centre = stencil_at(0.0, 0.0, 0)
    sides = [stencil_at(OFFSET, 0.0, 200), stencil_at(-OFFSET, 0.0, 400), stencil_at(0.0, OFFSET, 600), stencil_at(0.0, -OFFSET, 800)]

    # Highest stencil around the pixel (max of the 5 samples) - the centre = edge where they differ.
    top = centre
    for i, s in enumerate(sides):
        mx = mel.create_material_expression(mat, unreal.MaterialExpressionMax, -600, 100 * i)
        mel.connect_material_expressions(top, "", mx, "A")
        mel.connect_material_expressions(s, "", mx, "B")
        top = mx
    diff = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -400, 0)
    mel.connect_material_expressions(top, "", diff, "A")
    mel.connect_material_expressions(centre, "", diff, "B")
    edge = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -250, 0)
    mel.connect_material_expressions(diff, "", edge, "")

    # Colour: stencil 1 = hover, 2 or more = selected.
    hover = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -400, -300)
    hover.set_editor_property("parameter_name", "HoverColor")
    hover.set_editor_property("default_value", unreal.LinearColor(0.75, 0.85, 1.0, 1.0))
    selected = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -400, -150)
    selected.set_editor_property("parameter_name", "SelectedColor")
    selected.set_editor_property("default_value", unreal.LinearColor(1.0, 0.72, 0.1, 1.0))
    is_sel = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -250, -200)
    sub = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -330, -200)
    one = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -450, -60)
    one.set_editor_property("r", 1.0)
    mel.connect_material_expressions(top, "", sub, "A")
    mel.connect_material_expressions(one, "", sub, "B")
    mel.connect_material_expressions(sub, "", is_sel, "")
    pick = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -100, -200)
    mel.connect_material_expressions(hover, "", pick, "A")
    mel.connect_material_expressions(selected, "", pick, "B")
    mel.connect_material_expressions(is_sel, "", pick, "Alpha")

    scene = mel.create_material_expression(mat, unreal.MaterialExpressionSceneTexture, -300, 300)
    scene.set_editor_property("scene_texture_id", unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    mel.connect_material_expressions(uv, UV_OUT, scene, "UVs")
    final = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 100, 0)
    mel.connect_material_expressions(scene, "Color", final, "A")
    mel.connect_material_expressions(pick, "", final, "B")
    mel.connect_material_expressions(edge, "", final, "Alpha")
    mel.connect_material_property(final, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    mel.recompile_material(mat)
    eal.save_asset(path, only_if_is_dirty=False)
    unreal.log(f"BT-126: saved {path}")


build()
