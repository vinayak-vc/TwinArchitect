import unreal

def create_facade_material():
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    mel = unreal.MaterialEditingLibrary
    eal = unreal.EditorAssetLibrary

    mat_dir = "/Game/Materials"
    if not eal.does_directory_exist(mat_dir):
        eal.make_directory(mat_dir)

    mat_path = f"{mat_dir}/M_TA_Facade"
    if eal.does_asset_exist(mat_path):
        mat = eal.load_asset(mat_path)
    else:
        mat = asset_tools.create_asset("M_TA_Facade", mat_dir, unreal.Material, unreal.MaterialFactoryNew())

    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", True)
    mel.delete_all_material_expressions(mat)

    # Vector param: BaseColor
    base_color = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -400, -200)
    base_color.set_editor_property("parameter_name", "BaseColor")
    base_color.set_editor_property("default_value", unreal.LinearColor(0.6, 0.7, 0.8, 1.0))
    mel.connect_material_property(base_color, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Scalar params: Metallic, Roughness, Opacity
    metallic = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -400, 0)
    metallic.set_editor_property("parameter_name", "Metallic")
    metallic.set_editor_property("default_value", 0.1)
    mel.connect_material_property(metallic, "", unreal.MaterialProperty.MP_METALLIC)

    roughness = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -400, 120)
    roughness.set_editor_property("parameter_name", "Roughness")
    roughness.set_editor_property("default_value", 0.35)
    mel.connect_material_property(roughness, "", unreal.MaterialProperty.MP_ROUGHNESS)

    opacity = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -400, 240)
    opacity.set_editor_property("parameter_name", "Opacity")
    opacity.set_editor_property("default_value", 1.0)
    mel.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY)

    # Emissive: NightEmissive + Selected * AccentColor
    night_emissive = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -400, 380)
    night_emissive.set_editor_property("parameter_name", "NightEmissive")
    night_emissive.set_editor_property("default_value", 0.0)

    selected = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -400, 500)
    selected.set_editor_property("parameter_name", "Selected")
    selected.set_editor_property("default_value", 0.0)
    selected.set_editor_property("use_custom_primitive_data", True)
    selected.set_editor_property("primitive_data_index", 0)

    # BT-6: hover uses its own slot (CPD 1) so hovering never overwrites the selection (CPD 0).
    hovered = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -400, 760)
    hovered.set_editor_property("parameter_name", "Hovered")
    hovered.set_editor_property("default_value", 0.0)
    hovered.set_editor_property("use_custom_primitive_data", True)
    hovered.set_editor_property("primitive_data_index", 1)

    accent = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -400, 620)
    accent.set_editor_property("constant", unreal.LinearColor(0.96, 0.62, 0.04, 1.0))

    mul_sel = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -180, 500)
    mel.connect_material_expressions(selected, "", mul_sel, "A")
    mel.connect_material_expressions(accent, "", mul_sel, "B")

    # Faint hover glow: Hovered * 0.25 * accent; the selection (full accent) still wins visually.
    hover_scale = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -400, 880)
    hover_scale.set_editor_property("r", 0.25)
    mul_hov_a = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -180, 760)
    mel.connect_material_expressions(hovered, "", mul_hov_a, "A")
    mel.connect_material_expressions(hover_scale, "", mul_hov_a, "B")
    mul_hov = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -60, 760)
    mel.connect_material_expressions(mul_hov_a, "", mul_hov, "A")
    mel.connect_material_expressions(accent, "", mul_hov, "B")

    add_sel = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, 60, 600)
    mel.connect_material_expressions(mul_sel, "", add_sel, "A")
    mel.connect_material_expressions(mul_hov, "", add_sel, "B")

    add_emissive = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, 180, 420)
    mel.connect_material_expressions(night_emissive, "", add_emissive, "A")
    mel.connect_material_expressions(add_sel, "", add_emissive, "B")
    mel.connect_material_property(add_emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    mel.recompile_material(mat)
    eal.save_asset(mat_path, only_if_is_dirty=False)

    # Delete stale MI_TA_Facade_* assets not in the 10 ETAFacadePreset names
    valid_names = {
        "BlueGlass", "SilverGlass", "GreenGlass", "BronzeGlass", "SmokeGlass",
        "WhiteConcrete", "GreyStone", "ChampagneMetal", "Terracotta", "CharcoalPanel"
    }
    for asset_path in eal.list_assets(mat_dir, recursive=False):
        asset_name = asset_path.split("/")[-1].split(".")[0]
        if asset_name.startswith("MI_TA_Facade_") and asset_name.replace("MI_TA_Facade_", "") not in valid_names:
            eal.delete_asset(asset_path)

    # 10 preset MIs. Values come from the C++ library (UTAFacadeLibrary::GetPresetData), the same table the
    # runtime uses, so MI, DA and the rendered building always agree (BT-7). Enum is looked up by name, never by index.
    preset_names = ["BlueGlass", "SilverGlass", "GreenGlass", "BronzeGlass", "SmokeGlass",
                    "WhiteConcrete", "GreyStone", "ChampagneMetal", "Terracotta", "CharcoalPanel"]

    def upper_snake(name):
        out = ""
        for i, ch in enumerate(name):
            if ch.isupper() and i > 0:
                out += "_"
            out += ch.upper()
        return out

    mi_factory = unreal.MaterialInstanceConstantFactoryNew()
    preset_map = {}
    for name in preset_names:
        enum_val = getattr(unreal.TAFacadePreset, upper_snake(name))
        data = unreal.TAFacadeLibrary.get_preset_data(enum_val)
        mi_path = f"{mat_dir}/MI_TA_Facade_{name}"
        if eal.does_asset_exist(mi_path):
            mi = eal.load_asset(mi_path)
        else:
            mi = asset_tools.create_asset(f"MI_TA_Facade_{name}", mat_dir, unreal.MaterialInstanceConstant, mi_factory)
        mel.set_material_instance_parent(mi, mat)
        mel.set_material_instance_vector_parameter_value(mi, "BaseColor", data.base_color)
        mel.set_material_instance_scalar_parameter_value(mi, "Metallic", data.metallic)
        mel.set_material_instance_scalar_parameter_value(mi, "Roughness", data.roughness)
        mel.set_material_instance_scalar_parameter_value(mi, "Opacity", data.default_opacity)
        overrides = mi.get_editor_property("base_property_overrides")
        overrides.set_editor_property("override_blend_mode", bool(data.opaque))
        overrides.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE if data.opaque else unreal.BlendMode.BLEND_TRANSLUCENT)
        mi.set_editor_property("base_property_overrides", overrides)
        eal.save_asset(mi_path, only_if_is_dirty=False)
        preset_map[enum_val] = mi

    # DataAsset: DA_FacadePresets, keyed by enum value looked up by name.
    da_path = f"{mat_dir}/DA_FacadePresets"
    if eal.does_asset_exist(da_path):
        eal.delete_asset(da_path)
    da = asset_tools.create_asset("DA_FacadePresets", mat_dir, unreal.TAFacadePresetDataAsset, unreal.DataAssetFactory())
    da.set_editor_property("preset_materials", preset_map)
    eal.save_asset(da_path, only_if_is_dirty=False)

    unreal.log("CreateFacadeMaterial.py: Created M_TA_Facade, 10 MI_TA_Facade_* instances, and DA_FacadePresets.")

if __name__ == "__main__":
    create_facade_material()
