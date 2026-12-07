# Twin Architect (Unreal) — Build Plan

Source of truth for recreating the reference demo (`D:\GISProject\video\gis.mp4`) as a
native Unreal Engine application. Owner: Claude (tech lead). Team: Codex, Antigravity.

> **Superseded in parts (2026-12-03, later):** the owner decided the AI chain is Claude API → MailSocket → static 18-storey twin tower (no backend proxy, no local parser), data layers are static, the UI uses the SorealUI light kit, and the app is unbranded. The binding contract is now `ARCHITECTURE.md`; the exact behaviour is in `VIDEO_SPEC.md`; the cards on the gis-project board are the task list. Where this file disagrees with those, they win.

## 0. Decisions (confirmed with owner, 2026-12-03)

| Topic | Decision |
|---|---|
| Engine | Unreal Engine **5.5.4** (installed), Visual Studio 2022, RTX 3060 target |
| Map / 3D city | **ArcGIS Maps SDK for Unreal Engine** (a 2.x release that lists UE 5.5 — 2.2 / 2.3; verify on Esri's system-requirements page before install) |
| Code | **C++ core + UMG UI** (UMG widgets derive from C++ base classes) |
| AI Builder | Pluggable provider: **Claude API** (via backend proxy) → optional MailSocket bridge → local rule parser → **fixed 18-storey twin tower with build-up animation** |
| Project path | `D:\GISProject\TwinArchitect` |
| Attribution | Splash screen with full data credits **plus** a small on-screen "Powered by Esri" + sources line (required by Esri — see §9) |

## 1. Feature inventory (everything seen in the video)

| # | Area | Features |
|---|---|---|
| F1 | App shell | Top bar: Console (back), project badge + name, "Twin Architect" role chip, **Save**, **Dashboard**, settings. Left accordion panel. Map nav buttons: zoom +/-, compass/north, pedestrian/tilt, view toggle. Bottom-left theme button, bottom-right **chat** button. Toast notifications. Attribution footer. |
| F2 | Project location | Lat / Long fields, **Set location** → re-centre world + camera fly-to. |
| F3 | AI Builder | Prompt box, input modes **Building image** / **2D plan**, 12 forms (Auto, Box, Taper, Twist, Setback, Round, Oval, Crystal, Bulge, Lean, Twin, Podium), **Build with AI**, status banner ("AI unavailable — using local parser"), result chip (`Twin · 18 fl · 83 m`), Floor selector + **View 2D plan**, click any floor in 3D to select it, **Clear AI structure**. |
| F4 | Procedural building | Glass floors, stepped podium, sky gardens with trees, helipad, twin towers, per-floor meshes (selectable / explodable). |
| F5 | Facade / material | 10 presets (Blue / Silver / Green / Bronze / Smoke glass, White concrete, Grey stone, Champagne metal, Terracotta, Charcoal panel), **Opacity** slider, **Explode floors / Collapse floors** (animated), **Hide surroundings**. |
| F6 | Floor plan | Per-floor room layout (Suite, Office, Meeting, Stair, Lift, Lobby…) shown as 2D UMG plan **and** as coloured tiles on the slab in 3D. |
| F7 | Components | Draw on map (click points, double-click to finish): Building, Road, Waterway, Pedestrian, Garden/Park, Plaza, Trees, Vehicles, POI/Signs, Street Light. **Placed components** list: show/hide, height, opacity, colour picker (RGB/hex), reset, delete. |
| F8 | Time of day | Morning / Afternoon / Evening / Night presets + HH:MM slider; sun follows real lat/long. |
| F9 | Weather | Sunny / Cloudy / Rainy / Snowy / Foggy with particle rain/snow, clouds, fog. |
| F10 | My 3D models | Library of imported models (count badge), place into scene. |
| F11 | Layers | Satellite imagery, 3D buildings, road network + road colour swatches, **Upload roads (GeoJSON)**, traffic signals, street lights, power grid, my components. |
| F12 | Persistence | Save / load project; Dashboard (project stats); Console (project list). |
| F13 | Chat | Assistant panel (same AI provider as F3). |

## 2. Architecture

```
TwinArchitect (Game module, C++)
├── Core/        UTAProjectSubsystem (GameInstanceSubsystem: current project, dirty flag, save/load)
│                FTAProjectData (USTRUCT, JSON-serialisable root)
├── Geo/         UTAGeoSubsystem (wraps ArcGISMapComponent: origin, basemap, elevation,
│                scene layers, lon/lat <-> world conversion, layer visibility)
│                UTAGeoJsonImporter (roads / power grid / signals from .geojson)
├── Building/    FTABuildingSpec (form, floors, floorHeight, footprint, podium, setbacks,
│                twist, taper, towers, helipad, skyGardenFloors…)
│                UTABuildingGenerator (spec -> per-floor UDynamicMesh via GeometryScripting)
│                ATABuildingActor (floors as components, select/explode/material/opacity)
│                UTAFloorPlanGenerator (core + room ring layout per floor)
├── Components/  UTADrawTool (polygon/polyline capture on terrain via line traces)
│                ATAPlacedComponent + subclasses (Extrusion, SplineRoad, Area, Scatter, Prop)
├── Environment/ ATAEnvironmentController (SunPosition, SkyAtmosphere, VolumetricCloud,
│                ExponentialHeightFog, Niagara rain/snow, PostProcess)
├── AI/          ITABuildingProvider (async: prompt/image/plan -> FTABuildingSpec)
│                ClaudeApiProvider | MailSocketProvider (experimental) | LocalParserProvider
│                | FixedTwinTowerProvider (always succeeds)
├── Models/      UTAModelLibrary (runtime glTF import — plugin to be confirmed, see §8)
└── UI/          UTAWidgetBase + C++ base classes for every panel; WBP_* in Content/UI
```

Rules:
- All state lives in `FTAProjectData`; UI only reads / writes through subsystems (no logic in widgets).
- Building generation is **deterministic from the spec**, so save files store specs, not meshes.
- Every async call (AI, HTTP, file import) reports progress / failure through a toast + `UE_LOG(LogTwinArchitect, …)`.
- Secrets are never compiled in or committed: ArcGIS key in `Saved/Config/…` user settings; the Claude key lives **only** on the backend proxy.

## 3. AI Builder pipeline

1. UI builds `FTABuildRequest {prompt, form, imagePath?, planPath?, location}`.
2. Provider chain tries in order, falling through on error or timeout (default 20 s):
   1. **ClaudeApiProvider**: POST to our backend (`/v1/building-spec`), which calls the Claude Messages API with a strict JSON schema (structured output / tool use) and returns `FTABuildingSpec` JSON. Images and plans are sent as image content blocks.
   2. **MailSocketProvider** (optional, dev only): posts the request to the MailSocket mailbox and waits for an agent reply. Needs owner confirmation (§10).
   3. **LocalParserProvider**: regex / keywords (`18 storey`, `twin`, `helipad`, `podium`, `twist 30°`, `48 x 36 m`…).
   4. **FixedTwinTowerProvider**: hard-coded 18 floors, twin towers, podium, 2 sky gardens, helipad.
3. Every spec is **validated and clamped** (floors 1–150, footprint 5–200 m, twist ≤ 180°…) before generation. Never trust model output.
4. **Build-up animation**: floors spawn bottom-up (~0.08 s stagger, ease-out scale-Z plus fade-in), then trees pop in, then the helipad. This runs for every provider; the fixed fallback always shows it.

Backend proxy (small service, separate repo or folder `Backend/`): holds `ANTHROPIC_API_KEY`, rate-limits, validates the request size, logs request ids and never logs prompts that contain PII. Language and hosting are still to be decided with the owner.

## 4. Procedural building forms

| Form | Generator notes |
|---|---|
| Box | Extruded rectangle per floor |
| Taper | Footprint scale lerps 1 → taperRatio with height |
| Twist | Per-floor rotation = twistDeg × t |
| Setback | Step footprint inwards every N floors |
| Round / Oval | Circle / ellipse polygon (n segments) |
| Crystal | Faceted polygon with chamfered top |
| Bulge | Scale follows sin(π·t) curve |
| Lean | Per-floor XY offset = tan(lean) × z |
| Twin | Two towers with spacing over a shared podium (as in video) |
| Podium | Wide base floors plus a narrower tower |
| Auto | Chosen by parser / AI from the prompt |

Each floor = slab + glass band + mullion pattern (material param), as separate dynamic mesh components so that click-select, explode and per-floor plans all work.

## 5. Environment

- **Sun**: UE *SunPosition* plugin driven by project lat/long + date + slider time. Presets: Morning 08:00, Afternoon 15:00, Evening 18:30, Night 22:00. At night, emissive window lights and street lights turn on.
- **Weather** presets drive: VolumetricCloud coverage, fog density, sky light intensity, Niagara systems (rain with ground-splash, snow), a wetness material parameter collection, and an optional thunder flash.

## 6. Components and layers

- The draw tool traces against the ArcGIS terrain and mesh layers, previews with a dynamic line, finishes on double-click or Enter, and cancels on Esc.
- Road / Waterway / Pedestrian → spline mesh; Garden / Plaza → triangulated area mesh with material; Building → extruded polygon (default 30 m); Trees / Vehicles / Signs / Lights → instanced static meshes (HISM).
- GeoJSON import: LineString / MultiLineString / Point / Polygon with WGS84 → world conversion through the ArcGIS location API. Validate file size and geometry count, and report skipped features.
- "Road network", "traffic signals", "street lights" and "power grid" layers come from ArcGIS feature services or owner-supplied GeoJSON (data source to be decided, §10).

## 7. Delivery phases (each ends with a runnable build plus a short demo clip)

| Phase | Scope | Done when |
|---|---|---|
| P0 Setup | C++ project, ArcGIS plugin, API key config, Doha (25.3060, 51.5216) scene, log category, CI build script | Packaged dev build shows satellite + 3D buildings at Doha |
| P1 Shell + Location | F1, F2, layer toggles for imagery / buildings, attribution footer + splash | Set location flies anywhere; layers toggle |
| P2 Building core | FTABuildingSpec, generator (all 12 forms), fixed twin tower + build-up animation, local parser | Typing the video prompt builds the 18-floor twin tower |
| P3 Building editing | F5 materials / opacity / explode / hide surroundings, floor select, F6 floor plans (2D + 3D tiles) | Matches video 1:10–1:50 |
| P4 Claude AI | Backend proxy, ClaudeApiProvider, image / plan input, chat panel (F13) | Prompt → AI spec → building, with fallback chain proven |
| P5 Components | F7 draw tools, placed components panel, colour picker | Matches video 1:50–2:30 |
| P6 Environment | F8, F9 | Matches video 2:30–3:15 |
| P7 Data layers + models | F11 GeoJSON, F10 model library | Uploaded GeoJSON roads render and recolour |
| P8 Persistence + polish | F12 save / load / dashboard / console, perf pass (60 fps on RTX 3060 at 1080p), packaging | Save → restart → load restores everything |

Suggested ownership: Claude — architecture, specs, reviews, AI pipeline. Codex — C++ subsystems and generators. Antigravity — UMG widgets, materials, Niagara, look-dev. (To be confirmed by owner before cards are created.)

## 8. Third-party dependencies

| Dependency | Purpose | Status |
|---|---|---|
| ArcGIS Maps SDK for Unreal | Basemap, elevation, 3D buildings | Owner installs from Esri / Fab; needs an ArcGIS Location Platform API key |
| GeometryScripting (engine plugin) | Procedural meshes | Built-in, enable |
| SunPosition (engine plugin) | Sun by lat/long/time | Built-in, enable |
| Niagara | Rain / snow | Built-in |
| Runtime glTF import | My 3D models | **To be confirmed** (e.g. glTFRuntime, or UE Interchange at runtime) — licence check needed |

Known issue: Esri's FAQ mentions a UE 5.5 problem when rebuilding the SDK plugin inside a C++ project, with a workaround. Read it before P0.

## 9. Attribution / licensing (owner question)

- **Cesium**: a paid plan does **not** remove the Cesium ion logo while ion data is used. Moving it to a splash or about page is allowed only for mobile apps. → Rejected for this desktop app.
- **Esri**: "Powered by Esri" plus data-source attribution are required in apps that use ArcGIS. They may be styled to fit the UI if legible; Esri guidance also mentions placement in a pop-up. **Plan**: a small, styled footer line ("Powered by Esri · Sources ⓘ") with a pop-up listing all data providers, plus the full credits on the splash screen. Confirm against Esri's current Terms of Use before release.

## 10. Open items for owner

1. Install the ArcGIS SDK (2.x version that supports UE 5.5) and create an API key with basemap, elevation and scene-layer privileges.
2. AI route: Claude API needs an Anthropic **API key** (billed separately from a Claude.ai subscription). Using a Claude subscription as a backend through MailSocket is not an officially supported API path. Check the terms before relying on it; it is kept as an optional, dev-only provider.
3. Backend language / hosting for the AI proxy.
4. Data source for road network / traffic signals / street lights / power grid layers.
5. Confirm team ownership split, then Claude creates the board cards per phase.
