import os
import unreal

BASE_DIR = r"D:\GISProject\TwinArchitect"
SOREAL_DIR = r"D:\GISProject\SorealUI"
ICONS_64_DIR = os.path.join(BASE_DIR, "Content", "UI", "Source", "Icons_64")

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
editor_asset_lib = unreal.EditorAssetLibrary

def import_texture(src_path, dest_pkg, dest_name):
    full_asset = f"{dest_pkg}/{dest_name}"
    if editor_asset_lib.does_asset_exist(full_asset):
        return editor_asset_lib.load_asset(full_asset)
    if not os.path.exists(src_path):
        unreal.log_warning(f"Missing source texture: {src_path}")
        return None
    task = unreal.AssetImportTask()
    task.filename = src_path
    task.destination_path = dest_pkg
    task.destination_name = dest_name
    task.replace_existing = True
    task.automated = True
    task.save = True
    asset_tools.import_asset_tasks([task])
    tex = editor_asset_lib.load_asset(full_asset)
    if tex:
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
        tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
        editor_asset_lib.save_asset(full_asset)
    return tex

# 1. Allowed SorealUI PNGs (UI_ASSETS.md §3 only, never §4)
SOREAL_MAP = [
    ("0_HomeScreen/Navigation_Bg.png", "/Game/UI/Textures/TopBar", "T_UI_NavigationBg"),
    ("LandingPage/BlueButtonLandingPage.png", "/Game/UI/Textures/Common", "T_UI_BtnPrimary"),
    ("Common/Button-Background-White.png", "/Game/UI/Textures/Common", "T_UI_BtnSecondary"),
    ("0_HomeScreen/00_CustomizationPanel/customization_panel_bg.png", "/Game/UI/Textures/Panel", "T_UI_PanelBg"),
    ("0_HomeScreen/00_CustomizationPanel/Square Select Button BG.png", "/Game/UI/Textures/Panel", "T_UI_TileBg"),
    ("0_HomeScreen/Lights/toggleon.png", "/Game/UI/Textures/Common", "T_UI_ToggleOn"),
    ("0_HomeScreen/Lights/toggleoff.png", "/Game/UI/Textures/Common", "T_UI_ToggleOff"),
    ("Common/Input-Text-Field.png", "/Game/UI/Textures/Common", "T_UI_InputBg"),
    ("Common/Slider_Background.png", "/Game/UI/Textures/Common", "T_UI_SliderTrack"),
    ("Common/Slider_Fill_Bar.png", "/Game/UI/Textures/Common", "T_UI_SliderFill"),
    ("PrefrenceScreen/Knob.png", "/Game/UI/Textures/Common", "T_UI_SliderKnob"),
    ("0_HomeScreen/SunPosPopUp.png", "/Game/UI/Textures/Popup", "T_UI_PopupBg"),
    ("Common/checkbox_checked.png", "/Game/UI/Textures/Common", "T_UI_CheckboxChecked"),
    ("Common/checkbox_unchecked.png", "/Game/UI/Textures/Common", "T_UI_CheckboxUnchecked"),
]

imported = {}
for rel_path, dest_pkg, dest_name in SOREAL_MAP:
    tex = import_texture(os.path.join(SOREAL_DIR, rel_path), dest_pkg, dest_name)
    if tex:
        imported[dest_name] = tex

# 2. Generated 64px icons
if os.path.isdir(ICONS_64_DIR):
    for fname in os.listdir(ICONS_64_DIR):
        if fname.endswith(".png"):
            aname = os.path.splitext(fname)[0]
            import_texture(os.path.join(ICONS_64_DIR, fname), "/Game/UI/Textures/Icons", aname)

# 3. Create DA_UITheme
theme_path = "/Game/UI/DA_UITheme"
if not editor_asset_lib.does_asset_exist(theme_path):
    factory = unreal.DataAssetFactory()
    theme_class = unreal.load_class(None, "/Script/TwinArchitect.TAUITheme")
    theme = asset_tools.create_asset("DA_UITheme", "/Game/UI", theme_class, factory)
else:
    theme = editor_asset_lib.load_asset(theme_path)

if theme:
    def make_box_brush(tex_name, margin=0.25):
        b = unreal.SlateBrush()
        tex = imported.get(tex_name)
        if tex:
            b.set_editor_property("resource_object", tex)
            b.set_editor_property("draw_as", unreal.SlateBrushDrawType.BOX)
            b.set_editor_property("margin", unreal.Margin(margin, margin, margin, margin))
        return b

    theme.set_editor_property("panel_brush", make_box_brush("T_UI_PanelBg"))
    theme.set_editor_property("popup_brush", make_box_brush("T_UI_PopupBg"))
    theme.set_editor_property("primary_button_brush", make_box_brush("T_UI_BtnPrimary"))
    theme.set_editor_property("secondary_button_brush", make_box_brush("T_UI_BtnSecondary"))
    theme.set_editor_property("tile_brush", make_box_brush("T_UI_TileBg"))
    theme.set_editor_property("tile_selected_brush", make_box_brush("T_UI_TileBg"))
    theme.set_editor_property("input_brush", make_box_brush("T_UI_InputBg"))
    theme.set_editor_property("slider_track_brush", make_box_brush("T_UI_SliderTrack"))
    theme.set_editor_property("slider_fill_brush", make_box_brush("T_UI_SliderFill"))
    theme.set_editor_property("knob_brush", make_box_brush("T_UI_SliderKnob", 0.0))
    theme.set_editor_property("toggle_on_brush", make_box_brush("T_UI_ToggleOn", 0.0))
    theme.set_editor_property("toggle_off_brush", make_box_brush("T_UI_ToggleOff", 0.0))
    theme.set_editor_property("checkbox_brush", make_box_brush("T_UI_CheckboxChecked", 0.0))
    editor_asset_lib.save_asset(theme_path)

unreal.log("ImportUI.py completed.")
