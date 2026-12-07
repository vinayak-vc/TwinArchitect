"""
BT-45 (card 42) weather assets. Run headless:
  UnrealEditor-Cmd.exe TwinArchitect.uproject -run=pythonscript -script=Tools/CreateWeatherAssets.py -unattended -nullrhi

Creates (idempotent, re-run safe):
  /Game/Environment/MPC_TA_Weather   scalars Wetness, SnowCover (0..1), driven by UTAEnvironmentService.
  /Game/Environment/M_TA_Precip      translucent unlit material for camera-attached rain / snow.

M_TA_Precip: each particle is a quad whose 4 vertices sit at the particle centre (UV0 = corner, UV1 = random seed).
World Position Offset moves the centre (fall + wrap inside a box around the camera) and expands the quad along
AxisA (width) and AxisB (length). Everything is GPU-side; C++ only updates a few parameters per frame.
Why not Niagara: Niagara emitter stacks can't be authored from Python in UE 5.5, and this needs no extra assets.
"""
import unreal

ASSET_DIR = "/Game/Environment"

mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def load_or_create(name, cls, factory):
    path = f"{ASSET_DIR}/{name}"
    if eal.does_asset_exist(path):
        return eal.load_asset(path)
    return tools.create_asset(name, ASSET_DIR, cls, factory)


def scalar_param(mat, name, default, x, y):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", default)
    return e


def vector_param(mat, name, default, x, y):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", default)
    return e


def connect(src, src_pin, dst, dst_pin):
    if not mel.connect_material_expressions(src, src_pin, dst, dst_pin):
        raise RuntimeError("failed to connect %s.%s -> %s" % (src.get_name(), src_pin, dst_pin))


def custom_node(mat, code, out_type, input_names, x, y, desc):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionCustom, x, y)
    e.set_editor_property("code", code)
    e.set_editor_property("output_type", out_type)
    e.set_editor_property("description", desc)
    inputs = []
    for n in input_names:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", n)
        inputs.append(ci)
    e.set_editor_property("inputs", inputs)
    return e


def create_mpc():
    mpc = load_or_create("MPC_TA_Weather", unreal.MaterialParameterCollection,
                         unreal.MaterialParameterCollectionFactoryNew())
    params = []
    for name in ("Wetness", "SnowCover"):
        p = unreal.CollectionScalarParameter()
        p.set_editor_property("parameter_name", name)
        p.set_editor_property("default_value", 0.0)
        params.append(p)
    mpc.set_editor_property("scalar_parameters", params)
    eal.save_loaded_asset(mpc)
    unreal.log("CreateWeatherAssets: MPC_TA_Weather saved (Wetness, SnowCover)")


WPO_CODE = r"""
float3 P = LocalPos - CamOffset;
P.z -= FallOffset;
P.xy += Wobble * float2(sin(Time * 1.3 + Seed.x * 6.2832), cos(Time * 1.1 + Seed.y * 6.2832));
P = (frac(P / Box + 0.5) - 0.5) * Box;
float S = 0.7 + 0.6 * Seed.y;
float3 V = P + AxisA * (Corner.x * Width * S) + AxisB * (Corner.y * Length * S);
return V - LocalPos;
"""

OPACITY_CODE = r"""
float Edge = 1.0 - saturate(abs(Corner.x) * 2.0);
float Along = sin(saturate(Corner.y) * 3.14159);
float2 D = float2(Corner.x * 2.0, Corner.y * 2.0 - 1.0);
float Disc = saturate(1.0 - dot(D, D));
float Shape = lerp(Edge * Along, Disc, Round);
float NearF = saturate((Depth - 50.0) / 150.0);
float FarF = 1.0 - saturate((Depth - Box * 0.3) / (Box * 0.2));
return Alpha * Shape * NearF * FarF;
"""


def create_precip_material():
    mat = load_or_create("M_TA_Precip", unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    mel.delete_all_material_expressions(mat)

    # Inputs
    local_pos = mel.create_material_expression(mat, unreal.MaterialExpressionLocalPosition, -900, -300)
    uv0 = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -900, -200)
    uv1 = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -900, -120)
    uv1.set_editor_property("coordinate_index", 1)
    time = mel.create_material_expression(mat, unreal.MaterialExpressionTime, -900, -40)
    depth = mel.create_material_expression(mat, unreal.MaterialExpressionPixelDepth, -900, 400)

    box = scalar_param(mat, "BoxSize", 4000.0, -900, 40)
    fall = scalar_param(mat, "FallOffset", 0.0, -900, 100)
    length = scalar_param(mat, "Length", 60.0, -900, 160)
    width = scalar_param(mat, "Width", 1.2, -900, 220)
    wobble = scalar_param(mat, "Wobble", 0.0, -900, 280)
    cam_off = vector_param(mat, "CamOffset", unreal.LinearColor(0, 0, 0, 0), -1150, -300)
    axis_a = vector_param(mat, "AxisA", unreal.LinearColor(0, 1, 0, 0), -1150, -100)
    axis_b = vector_param(mat, "AxisB", unreal.LinearColor(0, 0, -1, 0), -1150, 100)

    alpha = scalar_param(mat, "Alpha", 0.0, -900, 480)
    round_p = scalar_param(mat, "Round", 0.0, -900, 540)
    color = vector_param(mat, "Color", unreal.LinearColor(0.75, 0.8, 0.9, 1), -500, 400)
    brightness = scalar_param(mat, "Brightness", 1.0, -500, 560)

    # World Position Offset
    wpo = custom_node(mat, WPO_CODE, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                      ["LocalPos", "CamOffset", "FallOffset", "Wobble", "Time", "Seed", "Box",
                       "AxisA", "AxisB", "Corner", "Width", "Length"], -500, -200, "PrecipWPO")
    for src, pin, name in ((local_pos, "", "LocalPos"), (cam_off, "", "CamOffset"), (fall, "", "FallOffset"),
                           (wobble, "", "Wobble"), (time, "", "Time"), (uv1, "", "Seed"), (box, "", "Box"),
                           (axis_a, "", "AxisA"), (axis_b, "", "AxisB"), (uv0, "", "Corner"),
                           (width, "", "Width"), (length, "", "Length")):
        connect(src, pin, wpo, name)
    # Python's MaterialProperty enum has no WPO entry in UE 5.5; a small C++ helper connects that pin.
    if not unreal.TAWeatherLibrary.connect_world_position_offset(mat, wpo):
        raise RuntimeError("ConnectWorldPositionOffset failed")

    # Opacity
    opa = custom_node(mat, OPACITY_CODE, unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                      ["Corner", "Depth", "Box", "Round", "Alpha"], -500, 200, "PrecipOpacity")
    for src, name in ((uv0, "Corner"), (depth, "Depth"), (box, "Box"), (round_p, "Round"), (alpha, "Alpha")):
        connect(src, "", opa, name)
    mel.connect_material_property(opa, "", unreal.MaterialProperty.MP_OPACITY)

    # Emissive = Color * Brightness
    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -250, 450)
    connect(color, "", mul, "A")
    connect(brightness, "", mul, "B")
    mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    mel.recompile_material(mat)
    eal.save_loaded_asset(mat)
    unreal.log("CreateWeatherAssets: M_TA_Precip saved")


def report_cloud_params():
    path = "/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst"
    mi = eal.load_asset(path)
    if mi:
        unreal.log("CreateWeatherAssets: cloud scalar params = %s" % [str(n) for n in mel.get_scalar_parameter_names(mi)])
        unreal.log("CreateWeatherAssets: cloud vector params = %s" % [str(n) for n in mel.get_vector_parameter_names(mi)])


if not eal.does_directory_exist(ASSET_DIR):
    eal.make_directory(ASSET_DIR)
create_mpc()
create_precip_material()
report_cloud_params()
