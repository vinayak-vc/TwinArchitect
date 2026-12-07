"""
Sets up /Game/Maps/L_TwinArchitect for PIE testing. Run headless (editor closed):
  UnrealEditor-Cmd.exe TwinArchitect.uproject -run=pythonscript -script=Tools/CreateMainLevel.py -unattended -nullrhi

Idempotent (re-run safe). The level holds only what must exist before BeginPlay:
  - World Settings game mode override = ATAGameMode (ATAPlayerController + ATAMapPawn + C++ HUD)
  - TA_Map: ATAMapActor (ArcGIS map; the basemap, elevation and 3D buildings are configured at BeginPlay
    with the key from UTASecretStore, so no key is stored in the level)
  - TA_PlayerStart at the origin (Doha West Bay site), looking north
Everything else is spawned at runtime by the subsystems: the sun/moon/sky/fog/clouds/precipitation/exposure
rig (UTAEnvironmentService), the building (UTABuildingService), the HUD and splash (ATAPlayerController).
"""
import unreal

LEVEL_PATH = "/Game/Maps/L_TwinArchitect"

les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
eal = unreal.EditorAssetLibrary

if eal.does_asset_exist(LEVEL_PATH):
    les.load_level(LEVEL_PATH)
else:
    les.new_level(LEVEL_PATH)

world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()

# 1. Game mode override
game_mode = unreal.load_class(None, "/Script/TwinArchitect.TAGameMode")
if game_mode is None:
    raise RuntimeError("ATAGameMode not found: build the editor target first (Tools/BuildEditor.ps1)")
world.get_world_settings().set_editor_property("default_game_mode", game_mode)


def find_actor(cls):
    for a in eas.get_all_level_actors():
        if isinstance(a, cls):
            return a
    return None


# 2. ArcGIS map actor
map_cls = unreal.load_class(None, "/Script/TwinArchitect.TAMapActor")
if map_cls is None:
    raise RuntimeError("ATAMapActor class not found")
map_actor = None
for a in eas.get_all_level_actors():
    if a.get_class() == map_cls:
        map_actor = a
        break
if map_actor is None:
    map_actor = eas.spawn_actor_from_class(map_cls, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
map_actor.set_actor_label("TA_Map")

# 3. Player start
start = find_actor(unreal.PlayerStart)
if start is None:
    start = eas.spawn_actor_from_class(unreal.PlayerStart, unreal.Vector(0, 0, 200), unreal.Rotator(0, 0, 0))
start.set_actor_label("TA_PlayerStart")

les.save_current_level()
unreal.log("CreateMainLevel.py: L_TwinArchitect set up (TAGameMode override, TA_Map, TA_PlayerStart).")
for a in eas.get_all_level_actors():
    unreal.log("LEVELCHECK actor %s class=%s" % (a.get_actor_label(), a.get_class().get_name()))
unreal.log("LEVELCHECK gamemode=%s" % world.get_world_settings().get_editor_property("default_game_mode"))
