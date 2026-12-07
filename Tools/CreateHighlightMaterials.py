"""Creates the materials of the building highlight (Twin/TABuildingHighlightActor):

  /Game/Materials/M_TA_Highlight       translucent, UNLIT, emissive shell: fresnel rim + rising scan bands (mode 0) or a light beam fading with height (mode 1)
  /Game/Materials/M_TA_HighlightXray   the same with the depth test off: the colour shows through whatever stands in front
  /Game/Materials/M_TA_Sparks          additive unlit sparks: instanced spheres that rise and sway, all animated in the vertex shader (no CPU per particle)

Custom primitive data (set from C++): 0..3 = Tint RGBA, 5 = Mode (0 shell, 1 beam), 6 = BeamHeight / RiseHeight in metres.

Run (editor closed):
  UnrealEditor-Cmd.exe <uproject> -run=pythonscript -script="<abs path>/Tools/CreateHighlightMaterials.py" -unattended -nullrhi
"""
import unreal

MAT_DIR = "/Game/Materials"
mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary


def new_material(name):
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    if not eal.does_directory_exist(MAT_DIR):
        eal.make_directory(MAT_DIR)
    path = f"{MAT_DIR}/{name}"
    mat = eal.load_asset(path) if eal.does_asset_exist(path) else asset_tools.create_asset(name, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
    mel.delete_all_material_expressions(mat)
    return mat, path


def expr(mat, cls, x, y):
    return mel.create_material_expression(mat, cls, x, y)


def scalar_const(mat, value, x, y):
    c = expr(mat, unreal.MaterialExpressionConstant, x, y)
    c.set_editor_property("r", value)
    return c


def binop(mat, cls, a, b, x, y, a_pin="A", b_pin="B"):
    n = expr(mat, cls, x, y)
    if isinstance(a, (int, float)):
        a = scalar_const(mat, a, x - 200, y - 30)
    if isinstance(b, (int, float)):
        b = scalar_const(mat, b, x - 200, y + 30)
    mel.connect_material_expressions(a, "", n, a_pin)
    mel.connect_material_expressions(b, "", n, b_pin)
    return n


def mul(mat, a, b, x, y): return binop(mat, unreal.MaterialExpressionMultiply, a, b, x, y)
def add(mat, a, b, x, y): return binop(mat, unreal.MaterialExpressionAdd, a, b, x, y)
def sub(mat, a, b, x, y): return binop(mat, unreal.MaterialExpressionSubtract, a, b, x, y)
def div(mat, a, b, x, y): return binop(mat, unreal.MaterialExpressionDivide, a, b, x, y)


def one_input(mat, cls, a, x, y):
    n = expr(mat, cls, x, y)
    mel.connect_material_expressions(a, "", n, "")
    return n


def mask(mat, src, r, g, b, x, y, pin=""):
    m = expr(mat, unreal.MaterialExpressionComponentMask, x, y)
    m.set_editor_property("r", r); m.set_editor_property("g", g); m.set_editor_property("b", b); m.set_editor_property("a", False)
    mel.connect_material_expressions(src, pin, m, "")
    return m


def cpd_vector(mat, name, index, default, x, y):
    p = expr(mat, unreal.MaterialExpressionVectorParameter, x, y)
    p.set_editor_property("parameter_name", name)
    p.set_editor_property("default_value", default)
    p.set_editor_property("use_custom_primitive_data", True)
    p.set_editor_property("primitive_data_index", index)
    return p


def cpd_scalar(mat, name, index, default, x, y):
    p = expr(mat, unreal.MaterialExpressionScalarParameter, x, y)
    p.set_editor_property("parameter_name", name)
    p.set_editor_property("default_value", default)
    p.set_editor_property("use_custom_primitive_data", True)
    p.set_editor_property("primitive_data_index", index)
    return p


def build_shell(name, xray):
    mat, path = new_material(name)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    if xray:
        mat.set_editor_property("disable_depth_test", True)

    tint = cpd_vector(mat, "Tint", 0, unreal.LinearColor(1.0, 0.6, 0.1, 0.6), -1600, -300)
    tint_rgb = mask(mat, tint, True, True, True, -1400, -380)
    tint_a = mask(mat, tint, False, False, False, -1400, -220, "A")
    tint_a.set_editor_property("a", True)
    mode = cpd_scalar(mat, "Mode", 5, 0.0, -1600, 0)
    beam_h = cpd_scalar(mat, "BeamHeight", 6, 600.0, -1600, 120)

    # height above the building's foot, in metres
    wp = expr(mat, unreal.MaterialExpressionWorldPosition, -1600, 300)
    wz = mask(mat, wp, False, False, True, -1400, 300)
    obj = expr(mat, unreal.MaterialExpressionObjectPositionWS, -1600, 420)
    oz = mask(mat, obj, False, False, True, -1400, 420)
    h_m = div(mat, sub(mat, wz, oz, -1200, 340), 100.0, -1000, 340)

    # rim light: fresnel
    fres = expr(mat, unreal.MaterialExpressionFresnel, -1200, 560)
    fres.set_editor_property("exponent", 2.6)
    rim = fres

    # scan bands rising along the building
    t = expr(mat, unreal.MaterialExpressionTime, -1200, 700)
    phase = sub(mat, div(mat, h_m, 14.0, -1000, 640), mul(mat, t, 0.35, -1000, 720), -800, 680)
    fr = one_input(mat, unreal.MaterialExpressionFrac, phase, -650, 680)
    band = one_input(mat, unreal.MaterialExpressionSaturate, mul(mat, sub(mat, fr, 0.88, -520, 680), 9.0, -400, 680), -250, 680)

    # shell
    emis_k = add(mat, add(mat, 0.5, mul(mat, rim, 1.2, -700, 560), -500, 560), mul(mat, band, 0.9, -500, 760), -300, 620)
    shell_emis = mul(mat, tint_rgb, emis_k, -100, 560)
    op_k = add(mat, add(mat, 0.45, mul(mat, rim, 0.55, -700, 500), -500, 500), mul(mat, band, 0.25, -500, 820), -300, 520)
    shell_op = one_input(mat, unreal.MaterialExpressionSaturate, mul(mat, tint_a, op_k, -100, 500), 100, 500)

    # beam: bright, fading with height
    fade = one_input(mat, unreal.MaterialExpressionSaturate, sub(mat, 1.0, div(mat, h_m, beam_h, -700, 160), -500, 160), -300, 160)
    beam_emis = mul(mat, tint_rgb, 1.6, -100, 200)
    beam_op = mul(mat, tint_a, fade, 100, 200)

    lerp_e = expr(mat, unreal.MaterialExpressionLinearInterpolate, 300, 380)
    mel.connect_material_expressions(shell_emis, "", lerp_e, "A")
    mel.connect_material_expressions(beam_emis, "", lerp_e, "B")
    mel.connect_material_expressions(mode, "", lerp_e, "Alpha")
    lerp_o = expr(mat, unreal.MaterialExpressionLinearInterpolate, 300, 560)
    mel.connect_material_expressions(shell_op, "", lerp_o, "A")
    mel.connect_material_expressions(beam_op, "", lerp_o, "B")
    mel.connect_material_expressions(mode, "", lerp_o, "Alpha")
    mel.connect_material_property(lerp_e, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(lerp_o, "", unreal.MaterialProperty.MP_OPACITY)
    mel.recompile_material(mat)
    eal.save_asset(path, only_if_is_dirty=False)
    unreal.log(f"highlight: saved {path}")


def build_sparks():
    mat, path = new_material("M_TA_Sparks")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)

    tint = cpd_vector(mat, "Tint", 0, unreal.LinearColor(1.0, 0.7, 0.2, 1.0), -1600, -300)
    tint_rgb = mask(mat, tint, True, True, True, -1400, -380)
    rise_h = cpd_scalar(mat, "RiseHeight", 6, 6000.0, -1600, 0)  # cm

    rnd = expr(mat, unreal.MaterialExpressionPerInstanceRandom, -1600, 200)
    t = expr(mat, unreal.MaterialExpressionTime, -1600, 320)
    speed = add(mat, 0.16, mul(mat, rnd, 0.22, -1400, 200), -1200, 200)
    ph = one_input(mat, unreal.MaterialExpressionFrac, add(mat, mul(mat, t, speed, -1000, 260), mul(mat, rnd, 7.0, -1000, 340), -800, 300), -600, 300)

    rise = mul(mat, ph, rise_h, -400, 300)
    sway_a = add(mat, mul(mat, t, add(mat, 0.9, rnd, -900, 460), -700, 460), mul(mat, rnd, 20.0, -700, 520), -500, 480)
    sway_x = mul(mat, one_input(mat, unreal.MaterialExpressionSine, sway_a, -300, 460), 180.0, -100, 460)
    sway_y = mul(mat, one_input(mat, unreal.MaterialExpressionCosine, sway_a, -300, 540), 180.0, -100, 540)
    app1 = expr(mat, unreal.MaterialExpressionAppendVector, 100, 460)
    mel.connect_material_expressions(sway_x, "", app1, "A")
    mel.connect_material_expressions(sway_y, "", app1, "B")
    app2 = expr(mat, unreal.MaterialExpressionAppendVector, 300, 460)
    mel.connect_material_expressions(app1, "", app2, "A")
    mel.connect_material_expressions(rise, "", app2, "B")
    # Python's MaterialProperty enum has no WPO entry in UE 5.5; a small C++ helper connects that pin (the same one the weather material uses).
    if not unreal.TAWeatherLibrary.connect_world_position_offset(mat, app2):
        raise RuntimeError("ConnectWorldPositionOffset failed")

    # fade in and out along the life
    life = one_input(mat, unreal.MaterialExpressionSaturate, one_input(mat, unreal.MaterialExpressionSine, mul(mat, ph, 3.14159, -400, 700), -250, 700), -100, 700)
    emis = mul(mat, tint_rgb, mul(mat, life, 4.0, 100, 700), 300, 700)
    mel.connect_material_property(emis, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(life, "", unreal.MaterialProperty.MP_OPACITY)
    mel.recompile_material(mat)
    eal.save_asset(path, only_if_is_dirty=False)
    unreal.log(f"highlight: saved {path}")


build_shell("M_TA_Highlight", False)
build_shell("M_TA_HighlightXray", True)
build_sparks()
