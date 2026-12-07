# Implementation Reference: existing code the G2 / G3 cards build on

This file is for the G2-* (gis2) and G3-* (gis3) cards. It lists the **existing** classes, functions and conventions a new feature should reuse, so nobody re-invents them. All paths are under `TwinArchitect/Source/TwinArchitect/` unless stated otherwise. When an API here and the code disagree, the code wins: update this file.

Related docs: `ARCHITECTURE.md` (contract), `VIDEO_SPEC_GIS3.md`, `VIDEO_SPEC_GIS2.md` (behaviour plus owner decisions), `UI_ASSETS.md` (look), `PIE_TEST_MANUAL.md` (manual tests).

---

## 1. Conventions (every card)

| Topic | Rule |
|---|---|
| Language | C++ only. UMG widgets are built in C++ via `WidgetTree` (see any `UTAPanel_*`). No logic in Blueprint graphs. |
| Prefixes | Classes `TA`. Widgets `UTA<Name>Widget` / `UTAPanel<Name>`. Materials `M_TA_*`. Data files in `Content/Data/<Area>/`. |
| Logging | `UE_LOG(LogTwinArchitect, …)` (`Core/TALog.h`). Never log keys, tokens, prompts with images, or PII. |
| Units | metres, degrees, WGS84 lat/lon (`FTAGeoPoint{Lat,Lon,Alt}`), minutes for simulation time, mm for rain, ha for area. |
| State | `UTAProjectSubsystem` is the **only** owner of `FTAProjectData`. Change it through its setters, which call `MarkDirtyAndNotify(ETAChangeKind)`. Widgets never keep their own copy. |
| Save format | `FTAProjectData` → JSON via `SerializeProjectToJson` / `DeserializeProjectFromJson`. `SchemaVersion` (currently **1**). Schema changes need a `Migrate(FromVersion, JsonObj)` step and a migration test. |
| Threading | Heavy work on `UE::Tasks::Launch(...)` (or `Async(EAsyncExecution::ThreadPool, …)`). Touch UObjects / components **only on the game thread** (`AsyncTask(ENamedThreads::GameThread, …)`). |
| Tests | `IMPLEMENT_SIMPLE_AUTOMATION_TEST(FName, "TwinArchitect.<Area>.<Case>", EAutomationTestFlags::EditorContext \| EAutomationTestFlags::EngineFilter)` in `Tests/TA<Area>Tests.cpp`. Use `Tests/TATestIsolation.h` (`FTATestIsolation`) to sandbox Saved/ paths and settings. Run with `Tools/RunTests.ps1` (headless `-nullrhi`). |
| Build gate | `Tools/BuildEditor.ps1`: 0 errors, 0 new warnings in our module, before a card moves to review. |
| Console cmds | `static FAutoConsoleCommandWithWorldAndArgs G…Cmd(TEXT("ta.<name>"), TEXT("help"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(...));` (example: `Building/TABuildingService.cpp`). |
| Secrets | `UTASecretStore` (`Core/TASecretStore.h`): `Get/Set/Has/Mask(ETASecretId)`. DPAPI on disk; `.env` bootstrap. Add a new `ETASecretId` entry for any new key. |
| Board | Cards live on MailSocket project **`gis-project`** (always pass `project` explicitly). The app's runtime mailbox is **`twinarchitect-unreal-project`**. |

## 2. Core

- **`Core/TAProjectTypes.h`**: `FTAGeoPoint`, `FTABuildingSpec`, `FTABuildingInstance`, `FTAPlacedComponent`, `FTAEnvironmentState`, `FTALayerState`, `FTAProjectData`. `ETAChangeKind` = { ProjectLoaded, ProjectRenamed, Location, AiStructure, Components, Environment, Layers, Facade, Camera, BuildingView }.
  - New G2/G3 change kinds (planned): `UseCase`, `Sensors`, `Semantic`. Add them at the end of the enum, and add them to `GetLoadApplyOrder()` if they need re-applying on load.
- **`Core/TAProjectSubsystem.h`** (GameInstanceSubsystem): `GetProject()`, `IsDirty()`, `Save()`, `Load(Path)`, setters (`SetLayers`, `SetEnvironment`, `AddComponent`, …), `OnProjectChanged(ETAChangeKind)`, `OnProjectLoaded`, `WriteFileAtomic(Path, Contents)` (use it for every file you write), `GetProjectsDir()`, `GetDefaultSavePath(Id)`. Autosave and backups are already handled.
- **`Core/TASettingsSubsystem.h`**: `FTASettingsData` (AI provider, MailSocket URLs, project / agent, city layer…); `GetSettings()`, `UpdateSettings(Data, bPersist)`, `OnSettingsChanged`. Add new user settings here (persisted to the user ini).
- **`Core/TAUndoSubsystem.h`**: implement `ITAUndoCommand { Execute(); Undo(); GetDescription(); }` and call `Do(MakeShared<…>())`.
- **`Core/TAProjectCatalog.h`**: Console project list: `ListProjects`, `CreateProject`, `DuplicateProject`, `ReadSummary`, thumbnails.

## 3. Geo / map

- **`Geo/TAGeoSubsystem.h`** (WorldSubsystem):
  - `GeoToWorld(FTAGeoPoint) → FVector (cm)`, `WorldToGeo`
  - `PickGeo(ScreenPos, OutGeo, OutHit)`
  - `GetTerrainHeight(Lat, Lon)`, `TraceTerrainAlt`
  - `SetLayerVisible(ETALayer, bool)` / `IsLayerVisible`, `OnLayersChanged`
  - `SetSurroundingsHidden`
  - `SetFootprintSource(FName, footprints)`: hides Esri OSM buildings under given footprints (sources "Components", "Tower"; add e.g. "Twin")
  - `IsMapReady()`, `GetCityLayersActor()`
  - `ETALayer` = { Satellite, Buildings3D, Landmarks, RoadNetwork, TrafficSignals, StreetLights, PowerGrid, MyComponents, UploadedRoads }. New layers (e.g. `Facilities`, `Sensors`, `TwinBuildings`, `Flood`) are added here plus `FTALayerState` plus the Layers panel.
- **`Geo/TAElevationService.h`** (WorldSubsystem): an ArcGIS elevation cache on a 2e-4° lattice. `Request(Lat, Lon)`, `TryGetGroundAlt(Lat, Lon, OutAltM)`, `OnElevationChanged`, `GetRevision()`. **Use this for terrain heights** (flood DEM, building bases). It's async: request first, then read when known. Tests use `SetElevationFunctionForTest`.
- **`Components/TATerrainField.h`**: `FTATerrainField::MakeGrid(Min, Max, StepM, MaxNodes)`, `Sample(X, Y)`, a regular height grid. `FTAGeoFrame::Make(Ref, Project)`, `At(WorldX, WorldY) → FTAGeoPoint`. Good base for the flood grid.
- **`Geo/TAGeoJsonLoader.h`**: `ParseGeoJson(Json, OutFeatures, OutError)`, `LoadLayerAsync(Path, Callback)`. `FTAGeoJsonFeature` holds geometry plus properties. Reuse it for every bundled GeoJSON (buildings, facilities, roads, districts).
- **`Geo/TACityLayersActor.h`**: draws static GeoJSON layers as merged `UDynamicMeshComponent`s, coloured via custom primitive data; `BuildLayer`, `SetLayerShown`, `SetRoadColor`.
- **`Geo/TAMapActor.h`**: the ArcGIS map: named layers, `SetHiddenBuildingFootprints`, `ApplyCityLayer`.
- **`Geo/TAAttributionService.h`**: footer text; add new data-source attributions here (`BuildAttributionText`).
- **`Geo/TASitePinActor.h`**: the existing map pin. A style reference for sensor / facility pins.

## 4. Mesh building

- **`Components/TAComponentMeshBuilder.h`** (static helpers on `UE::Geometry::FDynamicMesh3`):
  - `AppendExtrudedPolygon(Mesh, PolyM, …)` for twin buildings
  - `TriangulateCap`, `IsPointInPolygon`, `SignedAreaM2`, `Sanitize`, `IsValidArea`
  - `AppendStrip(Mesh, PointsM, …)` / `BuildLineMesh` for roads and reroutes
  - `ResamplePolyline`, `PolylineLengthM`, `SubPolyline`
  - `DrapeMesh(Mesh, TerrainField, MaxEdgeM, LiftM, …)` for draping on terrain
  - `ScatterPointsInPolygon`, `SeedFromGuid`
- Per-instance colour without new MIDs: write custom primitive data (slot 0..3), as BT-12 / BT-43 do, or use vertex colours.

## 5. Camera

- **`Camera/TAMapPawn.h`**: `FlyTo(Geo, DistanceM, HeadingDeg, PitchDeg, DurationSec = 1.2)`, `FlyToWorld`, `FrameBounds(FBox)`, `ResetNorth`, `ZoomStep`, `IsCursorOverUI()`.

## 6. UI

- **`UI/TAWidgetBase.h`**: base for every widget: `GetTheme()`, `GetProjectSubsystem()`, `GetSettingsSubsystem()`.
- **`UI/TAUITheme.h`**: `GetPoppinsFont(Weight, Size)`, `ApplyTextStyles(Tree)`, text style sizes. Colours and brushes come from `DA_UITheme`, never hard-coded.
- **`UI/TAStyledControls.h`**: `TAStyle::MakeButton(Tree, Name, Label, ETAButtonVariant, Theme)`, `MakeRoundedBrush`, `StyleTextBox`, `UTAStyledComboBox`, `TintedAccent`.
- **`UI/TAHudWidget.h`**: the root HUD. Mount new panels, drawers and full-screen pages here (see how `DashboardPanel`, `ChatPanel`, `ConsoleWidget` are created in `BuildHudTree()` and toggled with `OnDashboardClicked` / `OnChatClicked`). Use `CloseAllPopups()` and `ConfirmUnsavedThen(Fn)`.
- **`UI/TAAccordionWidget.h`**: the left accordion (`ETAAccordionSection`, `GetSectionBody`, `SetSectionCount`).
- **`UI/TAToastSubsystem.h`**: `Show(Text, ETAToastKind{Info,Success,Warning,Error}, DurationSec)` → id; `Dismiss(id)`.
- **`UI/TAConfirmDialogWidget.h`**: `ShowDialog(Title, Message, ButtonLabels, OnChoice(int32))`. Use it for every confirm (Disseminate, Undeploy, Overwrite).
- **`UI/TAComponentListView.h`**: a virtualised list for C++ entry widgets (UListView refuses C++ entries). Use it for long lists (sensors, buildings, facilities, assets, logs).
- **`UI/TAFilePicker.h`**: `TAFilePicker::PickFile(Title, "IFC File|*.ifc", OutPath)` → `ETAFilePickResult`.
- **`UI/TAConsoleWidget.h`**: the Console page (project grid, search, sort). G3-27 extends it.
- **`UI/TAChatPanelWidget.h`** + **`AI/TAChatService.h`**: the chat panel with streaming. `FTAChatService::Send(History, OnDelta, OnDone)`, `BuildSystemPrompt(Project)`; backends Claude / OpenAI / MailSocket. G2-19 adds a context mode.
- **`UI/TADashboardPanelWidget.h`**: a slide-in right panel pattern (open / close / slide alpha). Reuse the pattern for drawers.

## 7. Environment

- **`Environment/TAEnvironmentService.h`** (TickableWorldSubsystem): `SetWeather(ETAWeather, bInstant)`, `GetWeather()`, `OnWeatherChanged`, `SetTimeOfDay`, `GetPrecipitationActor()`, `GetHeightFog()`. `TAWeather.h`: `FTAWeatherParams`, `UTAWeatherLibrary::GetWeatherParams / BlendWeatherParams / FogDensityForVisibility`.

## 8. AI and MailSocket

- **`AI/TAProviderChain.h`**: `Build(Request, OnDone)` with the provider tiers; `GetSelectedProvider()`.
- **`AI/TAMailSocketProvider.h`**: `IsUrlAllowed(Url)` (localhost-only plain http/ws), the HTTP `POST /api/mailbox/post` + WebSocket pattern, and the `Authorization: Bearer <token>` header from `UTASecretStore`. G3-25 / G2-06 reuse the **HTTP post part only** (text message). Factor a small `FTAMailboxClient::PostText(Project, To, Body, OnDone)` out of it.
- Settings fields: `MailSocketHttpUrl`, `MailSocketProject` (default must be `twinarchitect-unreal-project`), `MailSocketAgent`.

## 9. Models

- **`Models/TAModelLibrary.h`** (GameInstanceSubsystem): `ImportFile(Path)`, `ImportBundled(FixedId, Path, Name)`, `LoadModel(Id)` → `FTAGltfModel`, `OnChanged`. **`Models/TAGltfParser.h`**: `FTAGltf::ParseFile(Path, Limits)`, `GltfToUe`. An IFC→glTF route (G2-11 option 3) would come through here.
- **`Models/TAModelActor.h`**: spawns a parsed model in the world.

## 10. Demo

- **`Demo/TADemoPreset.h`**: deterministic demo project (`FTADemoPreset::Build()`, `UTADemoSubsystem::Install / OpenDemo`). The G3-28 flood template should follow the same pattern (generator + committed `.tajson` + a test that checks they match).
