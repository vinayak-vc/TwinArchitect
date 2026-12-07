"""
BT-46 (card 43): import the Time of day + Weather icons. Run headless:
  UnrealEditor-Cmd.exe TwinArchitect.uproject -run=pythonscript -script=Tools/ImportEnvIcons.py -unattended -nullrhi

- Weather icons are our own line icons drawn by Tools/GenerateIcons.py (UI_ASSETS §5); re-imported with replace,
  because ImportUI.py skips assets that already exist.
- Time-of-day icons come from the SorealUI kit (UI_ASSETS §3 "Time of day": SunPosition/SunRise, Non (noon), Night).
"""
import os
import unreal

BASE_DIR = r"D:\GISProject\TwinArchitect"
SOREAL_DIR = r"D:\GISProject\SorealUI"
ICON_DIR = os.path.join(BASE_DIR, "Content", "UI", "Source", "Icons_64")
DEST = "/Game/UI/Textures/Icons"

eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

SOURCES = [(os.path.join(ICON_DIR, f"T_UI_Icon_Weather{n}.png"), f"T_UI_Icon_Weather{n}")
           for n in ("Sunny", "Cloudy", "Rainy", "Snowy", "Foggy")]
SOURCES += [
    (os.path.join(SOREAL_DIR, "SunPosition", "SunRise Icon.png"), "T_UI_Icon_TimeSunrise"),
    (os.path.join(SOREAL_DIR, "SunPosition", "Non  Icon.png"), "T_UI_Icon_TimeNoon"),
    (os.path.join(SOREAL_DIR, "SunPosition", "Night  Icon.png"), "T_UI_Icon_TimeNight"),
]

for src, name in SOURCES:
    if not os.path.exists(src):
        raise RuntimeError(f"ImportEnvIcons: missing source {src}")
    task = unreal.AssetImportTask()
    task.filename = src
    task.destination_path = DEST
    task.destination_name = name
    task.replace_existing = True
    task.automated = True
    task.save = True
    tools.import_asset_tasks([task])
    path = f"{DEST}/{name}"
    tex = eal.load_asset(path)
    if not tex:
        raise RuntimeError(f"ImportEnvIcons: import failed for {name}")
    tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
    tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    eal.save_asset(path)
    unreal.log(f"ImportEnvIcons: {name}")

unreal.log("ImportEnvIcons: done")
