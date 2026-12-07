# Twin Architect — Architecture Contract (v1, 2026-12-03)

Owner: Claude (lead). Implementer: Antigravity (AG).
This file is the **contract** every card builds against. If you need to change a type or a rule here, post a message to Claude first. Don't silently diverge.

Related: `BUILD_PLAN.md` (scope), `UI_ASSETS.md` (look), `VIDEO_SPEC.md` (exact behaviour seen in the reference video).

---

## 1. Owner decisions (binding)

| Topic | Decision |
|---|---|
| Engine / map | UE 5.5.4 + ArcGIS Maps SDK for Unreal **2.3.0** (in `Plugins/ArcGISMapsSDK`). Never edit plugin source. |
| Language | C++ core, UMG widgets derive from C++ base classes. No gameplay logic in Blueprint graphs. |
| AI chain | **1) Claude API** if the user has entered an API key → **2) MailSocket** if a broker URL is configured → **3) static 18-storey twin tower** (always works). No other tiers. |
| Data layers | Road network, traffic signals, street lights and power grid are **static bundled datasets** for now (no live feed). GeoJSON road upload stays. |
| Branding | **Unbranded.** App name "Twin Architect". No Soreal, Mahindra, Sierra or TATA marks. Esri attribution is mandatory. |
| UI look | SorealUI light kit (see `UI_ASSETS.md`). |

---

## 2. Module layout (`Source/TwinArchitect/`)

```
Core/         TAProjectTypes.h (all USTRUCTs below), UTAProjectSubsystem, UTASettingsSubsystem,
              UTASecretStore, UTAUndoSubsystem (simple command stack), TALog.h (LogTwinArchitect)
Geo/          UTAGeoSubsystem, ATAMapActor (owns ArcGISMapComponent), UTAAttributionService,
              UTAStaticLayerService, UTAGeoJsonImporter
Camera/       ATAMapPawn (orbit / pan / zoom / tilt / fly-to / pedestrian mode)
Building/     UTABuildingGenerator, UTAFootprintLibrary, ATABuildingActor, UTAFloorComponent,
              UTAFloorPlanGenerator, ATAFloorPlanOverlay, UTABuildAnimator
AI/           ITABuildingProvider, UTAProviderChain, UTAClaudeApiProvider, UTAMailSocketProvider,
              UTAStaticTwinProvider, UTASpecValidator, UTAChatService
Components/   UTADrawTool, ATAPlacedComponent (+ Area, Line, Point subclasses), UTAComponentRegistry
Environment/  ATAEnvironmentController (sun, sky, clouds, fog, Niagara), UTAEnvPresets
Models/       UTAModelLibrary (runtime glTF import), ATAImportedModel
UI/           UTAWidgetBase, UTAUITheme (DataAsset), one C++ base per panel (UTAPanel_*), UTAToastSubsystem
Tests/        Automation tests (IMPLEMENT_SIMPLE_AUTOMATION_TEST), prefix "TwinArchitect."
```

Naming: C++ prefix `TA`. Widgets: `WBP_TA_<Name>`. Materials: `M_TA_*` / `MI_TA_*`. Textures: `T_UI_*`. Niagara: `NS_TA_*`.

---

## 3. Data model (`Core/TAProjectTypes.h`)

All of these are `USTRUCT(BlueprintType)` with `UPROPERTY` fields, serialised with `FJsonObjectConverter`. Every struct has defaults. **Units: metres, degrees, WGS84 lat/long.**

```cpp
UENUM() enum class ETABuildingForm : uint8 { Auto, Box, Taper, Twist, Setback, Round, Oval, Crystal, Bulge, Lean, Twin, Podium };
UENUM() enum class ETAFacadePreset : uint8 { BlueGlass, SilverGlass, GreenGlass, BronzeGlass, SmokeGlass,
                                             WhiteConcrete, GreyStone, ChampagneMetal, Terracotta, CharcoalPanel };
UENUM() enum class ETAComponentType : uint8 { Building, Road, Waterway, Pedestrian, GardenPark, Plaza,
                                             Trees, Vehicles, PoiSigns, StreetLight };
UENUM() enum class ETAWeather : uint8 { Sunny, Cloudy, Rainy, Snowy, Foggy };
UENUM() enum class ETAAiSource : uint8 { ClaudeApi, MailSocket, StaticFallback };
UENUM() enum class ETARoomType : uint8 { Suite, Office, Meeting, Service, Living, Dining, Lobby, Retail, Void, Lift, Stair };

USTRUCT() struct FTAGeoPoint { double Lat = 0; double Lon = 0; double Alt = 0; };

USTRUCT() struct FTABuildingSpec {
  ETABuildingForm Form = ETABuildingForm::Twin;
  int32  Floors = 18;               // 1..150  (tower floors incl. podium)
  float  FloorHeight = 4.6f;        // 3.0..6.0 m  → 18 fl ≈ 83 m (matches video chip)
  float  FootprintWidth = 32.f;     // 8..200 m (per tower for Twin)
  float  FootprintDepth = 28.f;     // 8..200 m
  int32  PodiumFloors = 3;          // 0..10
  float  PodiumScale = 1.45f;       // podium footprint multiplier 1..3
  int32  TowerCount = 1;            // 1..3 (Twin forces 2)
  float  TowerSpacing = 6.f;        // gap between towers, m
  float  TaperRatio = 0.6f;         // Taper: top/bottom scale 0.2..1
  float  TwistDegrees = 90.f;       // Twist: total twist 0..360
  int32  SetbackEvery = 6;          // Setback: step every N floors
  float  SetbackStep = 3.f;         // metres inset per step
  float  BulgeAmount = 0.25f;       // Bulge: 0..0.6
  float  LeanDegrees = 8.f;         // Lean: 0..20
  int32  CrystalFacets = 7;         // Crystal / Round segment count 5..64
  TArray<int32> SkyGardenFloors;    // e.g. {9, 13}; green slab + trees
  bool   bHelipad = true;
  float  RotationDeg = 0.f;         // site rotation (yaw)
  ETAFacadePreset Facade = ETAFacadePreset::SilverGlass;
  FString Summary;                  // short human text, e.g. "Twin · 18 fl · 83 m"
};

USTRUCT() struct FTABuildingInstance {   // the one "AI structure" in the scene
  FGuid Id; FTAGeoPoint Site; FTABuildingSpec Spec;
  ETAAiSource Source; FString Prompt; float Opacity = 1.f; bool bExploded = false; int32 SelectedFloor = -1;
};

USTRUCT() struct FTARoom { ETARoomType Type; TArray<FVector2D> Polygon; FString Label; float AreaM2; };
USTRUCT() struct FTAFloorPlan { int32 Floor; TArray<FTARoom> Rooms; float GrossAreaM2; };

USTRUCT() struct FTAPlacedComponent {
  FGuid Id; ETAComponentType Type; FString Name;           // "Building 1"
  TArray<FTAGeoPoint> Points;                             // polygon / polyline / single point
  float Height = 30.f; float Opacity = 1.f; FLinearColor Colour; float YawDeg = 0.f; bool bVisible = true;
  float Width = 0.f;                                      // roads / paths / waterways
};

USTRUCT() struct FTAEnvironmentState { float TimeOfDayHours = 15.f; FDateTime Date; ETAWeather Weather = ETAWeather::Sunny; };

USTRUCT() struct FTALayerState {
  bool bSatellite = true; bool bBuildings3D = true; bool bRoadNetwork = false; FLinearColor RoadColour;
  bool bTrafficSignals = false; bool bStreetLights = false; bool bPowerGrid = false; bool bMyComponents = true;
};

USTRUCT() struct FTAProjectData {
  int32 SchemaVersion = 1; FGuid ProjectId; FString Name = TEXT("New project");
  FDateTime CreatedUtc, ModifiedUtc;
  FTAGeoPoint Location { 25.3060, 51.5216, 0 };            // Doha West Bay default
  FTAGeoPoint CameraTarget; float CameraHeading = 0, CameraPitch = -35, CameraDistance = 2500;
  TOptional<FTABuildingInstance> AiStructure;              // serialise as object or null
  TArray<FTAPlacedComponent> Components;
  TArray<FString> ImportedModelPaths;
  FTAEnvironmentState Environment; FTALayerState Layers;
  ETAFacadePreset Facade = ETAFacadePreset::SilverGlass;
};
```

Rules:
- `UTAProjectSubsystem` is the **single owner** of `FTAProjectData`. Every change goes through its methods, which raise `OnProjectChanged(EChangeKind)` and set `bDirty`. Widgets never hold their own copy.
- `UTASpecValidator::Clamp(FTABuildingSpec&)` runs on **every** spec before generation, whatever its source. Out-of-range values are clamped and a warning is logged, never a crash. Unknown JSON fields are ignored.
- Save file: `Saved/Projects/<ProjectId>.tajson` (UTF-8 JSON) with `SchemaVersion`. A `Migrate(int32 From)` hook is required, even if it's empty for v1.

---

## 4. Settings & secrets

- `UTASettingsSubsystem` holds:
  - **AI:** `ClaudeModel` (default `claude-opus-5-5`), `ClaudeEffort` (default `medium`), `MailSocketWsUrl` (default `ws://127.0.0.1:8765`), `MailSocketApp` (default `twinarchitect`, the app name from the MailSocket dashboard's Apps tab), `MailSocketTimeoutSec` (local safety deadline, default 180, never below 160)
  - **graphics:** quality preset
  - **units**
- Secrets (`ClaudeApiKey`, `MailSocketToken`, `ArcGisApiKey`) live in `UTASecretStore`:
  - Stored encrypted with **Windows DPAPI** (`CryptProtectData`, current-user scope) in `Saved/Secure/secrets.bin`.
  - Dev bootstrap: if a secret is empty, read it once from `<ProjectDir>/.env` (`ARCGIS_API_KEY`, `ANTHROPIC_API_KEY`, `MAILSOCKET_TOKEN`). Never copy the `.env` file into a packaged build.
  - Secrets are **never** logged, never shown unmasked in the UI (only `••••1234`), never written to the project JSON, and never sent anywhere except their own service.
  - The MailSocket token must be a real configured token. Warn in Settings if it equals the public default `mailbox-socket-secret-token`.

---

## 5. AI provider chain

```cpp
DECLARE_DELEGATE_OneParam(FTAOnBuildResult, const FTABuildResult&);
struct FTABuildRequest { FString Prompt; ETABuildingForm Form; FString ImagePath; FString PlanPath; FTAGeoPoint Site; FGuid RequestId; };
struct FTABuildResult  { bool bOk; FTABuildingSpec Spec; ETAAiSource Source; FString Message; /* user-facing */ };

class ITABuildingProvider {
  virtual ETAAiSource GetSource() const = 0;
  virtual bool IsConfigured() const = 0;     // key / URL present
  virtual void Build(const FTABuildRequest&, FTAOnBuildResult OnDone) = 0;   // async, game thread callback
  virtual void Cancel(const FGuid& RequestId) = 0;
};
```

`UTAProviderChain::Build(Request)`:
1. If the **Claude API** provider is configured → try it. On success, done.
2. Else, or on failure/timeout/refusal → if **MailSocket** is configured → try it.
3. Else, or on failure/timeout → the **StaticTwin** provider returns the fixed spec (§5.3). It never fails.
4. The result carries `Source`. The UI status banner and the toast say which tier produced the building, e.g. "Built with Claude API", "Built via MailSocket (agent Claude)", or "AI offline: built the default 18-storey twin tower".
5. While a build is running, the Build button is disabled and shows a spinner. Clicking Cancel calls `Cancel()` and falls through to nothing (no fallback on a user cancel).
6. Every attempt is logged as one line: `LogTwinArchitect: AI tier=<ClaudeApi|MailSocket|Static> result=<ok|fail> ms=<n> reason=<...>`. Never log prompts' image data, keys or tokens.

Status banner states (top of the AI Builder panel), checked on panel open and after settings change:
- `Claude API ready · <model>`
- `MailSocket ready · app <name>` (MailSocket selected, WebSocket URL, app name and app token set)
- `No AI configured · Build uses the default 18-storey twin tower`

### 5.1 Claude API provider (raw HTTPS from C++, `FHttpModule`)

- `POST https://api.anthropic.com/v1/messages`
- Headers: `x-api-key: <key>`, `anthropic-version: 2026-10-21`, `content-type: application/json`, and `anthropic-beta: server-side-fallback-2026-07-01` (for the `fallbacks` field below).
- Body:
  ```json
  {
    "model": "claude-opus-5-5",
    "max_tokens": 16000,
    "fallbacks": "default",
    "output_config": { "effort": "medium", "format": { "type": "json_schema", "schema": <TA_BUILDING_SPEC_SCHEMA> } },
    "system": "<SYSTEM_PROMPT, see AI_PROTOCOL.md §3>",
    "messages": [ { "role": "user", "content": [ <optional image blocks>, { "type": "text", "text": "<request JSON, see AI_PROTOCOL.md §2>" } ] } ]
  }
  ```
- Do **not** send `thinking`, `temperature`, `top_p`, `top_k` or an assistant prefill. Each of those returns a 400 on this model.
- Images (building photo / 2D plan): `{ "type": "image", "source": { "type": "base64", "media_type": "image/png|image/jpeg", "data": "<b64, no newlines>" } }`. Downscale to a long side of ≤1568 px and JPEG quality ~85 before encoding. Reject files over 20 MB before reading.
- Response handling:
  1. HTTP ≠ 200 → fail (log the status and error type only).
  2. `stop_reason == "refusal"` → fail, with the message "Claude declined this request".
  3. `stop_reason == "max_tokens"` → fail.
  4. Otherwise take the first `text` block, parse it as JSON → `FTABuildingSpec` → validate.
- Retries: one retry on 429/5xx/timeout, honouring `retry-after`. HTTP timeout 120 s.
- The model is configurable in Settings (default `claude-opus-5-5`).

### 5.2 MailSocket provider (app gateway, `MailBoxSocketTactics/Documentation/APP_GATEWAY_GUIDE.md` and `APP_GATEWAY.md`)

One shared client, `UTAAppGatewaySubsystem` (game-instance subsystem), used by the AI builder, the chat and the brief dissemination.

1. **Connect** a WebSocket to `{MailSocketWsUrl}` and send `{"type":"APP_AUTH","app":"<MailSocketApp>","token":"<app token>"}`; wait for `APP_AUTH_OK`.
2. **Ask:** `{"type":"APP_REQUEST","requestId":"ta-<guid>","requestType":"building|model|chat|agency-brief","payload":{...}}` (AI_PROTOCOL.md §2, §4b, §5). Payload limit 64 KB, checked before sending.
3. **Answer:** `APP_ACK` (queued), then exactly one `APP_RESPONSE` (`payload` = the answer) or `APP_ERROR` (`code`, `message`). Errors shown in the UI: `NO_AGENT_AVAILABLE`, `TIMEOUT`, `RATE_LIMITED`, `TOO_LARGE`, `UNAUTHORIZED`, `BAD_REQUEST`, or a code the AI chose.
4. The socket stays open between questions. On a drop it reconnects with backoff (1, 2, 4, 8, 16, 30 s) and resends waiting requests with the **same** `requestId`, so the broker answers from its registry instead of asking the AI twice. After 3 failed connects, requests that never reached the broker fail as "MailSocket isn't reachable". `UNAUTHORIZED` stops reconnecting until the next request.
5. A local safety deadline (`MailSocketTimeoutSec`, at least 160 s = 30 s pickup + 120 s answer) ends a request if the broker goes silent. Cancel abandons the request locally (the gateway has no cancel frame).
6. WebSocket ping/pong is answered by the engine's WebSockets module. Token and payloads are never logged.
7. Plain `ws://` is allowed **only** for `127.0.0.1` / `localhost`. Any other host requires `wss://`, otherwise refuse with a clear message.
8. The app token works only for the app socket: the old mailbox flow (`POST /api/mailbox/post` as H, polling `/api/mailbox/search`) is removed.

### 5.3 Static fallback (fixed spec)

`Form=Twin, Floors=18, FloorHeight=4.6, FootprintWidth=24, FootprintDepth=22, PodiumFloors=3, PodiumScale=1.45, TowerCount=2, TowerSpacing=6, SkyGardenFloors={9,13}, bHelipad=true, Facade=SilverGlass, Summary="Twin · 18 fl · 83 m"`.
It ignores the prompt, form and images. It always plays the full build-up animation (§6).

---

## 6. Building generation & animation

- `UTABuildingGenerator::Generate(Spec) → TArray<FTAFloorMeshData>` (pure, deterministic, unit-testable, no actors).
- `ATABuildingActor` owns one `UTAFloorComponent` (a `UDynamicMeshComponent`) **per floor per tower**, plus a podium, sky-garden slabs, trees (HISM) and a helipad mesh. Each floor has its own collision so clicks resolve to a floor index.
- Floor geometry: slab (0.4 m) + glass band (floor height − 0.4) + vertical mullions every ~1.5 m, which show as material lines. The material slot is shared across floors so a facade change is one parameter update.
- **Build-up animation (`UTABuildAnimator`):**
  - Floors appear bottom-up, ~0.08 s apart. Each one scales Z 0→1 with ease-out (0.25 s) and fades its opacity 0→target.
  - Then sky-garden trees pop in (scale 0→1, 0.2 s, staggered).
  - Then the helipad drops in.
  - The camera frames the building as it starts (fly-to over 1.2 s).
  - The total stays under 3 s for 18 floors and is capped at 4 s for tall buildings (stagger shrinks).
  - Skippable by clicking anywhere.
- **Explode:** floor *i* gets an offset of *i* × 2.2 m (animated over 0.4 s). Collapse reverses it.

---

## 7. Threading & performance

- HTTP and WebSocket callbacks run on the game thread via `FHttpModule` / `IWebSocket` (`WebSockets` module).
- Generate geometry on a background task (`UE::Tasks::Launch`) and apply it to components on the game thread.
- Target **60 fps at 1080p on an RTX 3060** with ArcGIS scene layers on.
- No per-tick allocations in UI widgets. Use invalidation boxes for static panels.

---

## 8. Testing (every card)

- Add or extend automation tests under `TwinArchitect.*` for every pure function: spec clamp, JSON round-trip, generator vertex/triangle sanity, floor-plan determinism, GeoJSON parse, provider-chain fallthrough (with fake providers).
- Before moving a card to **review**:
  1. Build the editor target with `BuildEditor.ps1`: 0 errors and 0 new warnings in our module.
  2. Run the automation tests: all pass.
  3. Write a short manual check in the card comment: what you clicked, what you saw.

## 10. Use cases and semantics (gis2, added 2026-12-06)

Binding addendum for the Use Case Designer and the Semantic Mapper. Owner decisions (2026-12-04): Q1 public sample IFC4 files; Q2 every action is
simulated and logged, the only outbound channel is the app mailbox as text plus an absolute file path; Q3 the weather forecast is a synthetic SYN feed;
Q4 industry standards (IFC4, Brick Schema, CityGML 3.0); Q5 six real agencies (Civil Defense, Drainage Affairs, Traffic Police, ICCC, MME, MCIT), with
"SIMULATION - not an official alert" on simulated figures.

- **Schema v3** (`CurrentSchemaVersion = 3`): `useCases`, `workOrders`, `semantic` blocks (types in `Rules/TARuleTypes.h`, `Semantic/TASemanticTypes.h`).
  `Migrate` adds the empty blocks to v1 / v2 files; a newer schema is refused; duplicate ids keep the first; relationships to missing assets are dropped on load.
  v1 -> v2 adds nothing in this build (the G3 sensor / scenario / flow state is not saved in the project).
- **Rule model v2**: WHEN (sensor threshold / schedule / system event / manual) IF (OR / AND conditions) THEN (ordered actions), with a cooldown.
  `FTARuleEvaluator` (pure) and `FTARuleEngine` (plain class: deploy / undeploy / pause / revert, activity log, handlers with a 60 s watchdog). A deployed use case
  RUNS its deploy snapshot: edits are not live until Redeploy. `FTARuleActionHandlers` are the seven simulated actions; nothing contacts a real system.
- **Feeds**: `Rules/TARuleFeeds.*` are the synthetic (SYN) sources the seven blueprints read (`Content/Data/UseCases/blueprints`, `Tools/MakeUseCaseBlueprints.py`).
- **Semantic model**: assets (building, category, element, district, agency, sensor, facility), tags, six relationship types, IFC model references. IFC geometry is never
  in the project file. `Semantic/TAIfcParser.*` reads IFC (see `docs/IFC_STRATEGY.md`), `TAOntology.*` holds the standards-based classes (`Content/Data/Semantic/ontology.json`,
  `Tools/MakeOntology.py`), `TASemanticTools.*` has auto-tagging, the metadata editor, the relationship graph, the viewer state, Ask AI context and the link to the twin.
- **Not wired yet**: nothing in the running app owns an engine or a semantic UI yet (no designer / mapper widgets, no 3D IFC actor); see the cards.
