# G3 digital twin: architecture addendum (BT-64)

Binding: `VIDEO_SPEC_GIS3.md` (flow, owner decisions) and `ARCHITECTURE.md`. This file says how the G3 pieces fit the existing app. The owner decided on 2026-12-05 that G3 and the 3D map are ONE product (G2, the Use Case Designer and Semantic Mapper, stays a separate line of work). The goal is a cinematic showcase on a 3D wall (see BT-133), so every feature must work, animate and have a camera shot.

## 1. Principles
1. **Real data, never invented.** Buildings, roads and facilities come from OpenStreetMap (the same open data behind Esri's OSM 3D Buildings layer), fetched by `Tools/FetchTwinData.py` into `Content/Data/Twin/<area>_*.geojson` with a manifest (source, licence ODbL, bounding box, date). A facility with no real name is not stored. A building with no height is flagged `heightEstimated` and every screen that shows it says "estimated".
2. **Simulated things say so.** Sensor readings, rainfall, flood depth and agency actions are simulations. They carry a SIM / EST flag in data and a "SIMULATION - not an official alert" label on every brief, dashboard and message. Nothing is sent to a real agency.
3. **Pure cores, thin views.** Each G3 capability has a core with no world, no widgets and no ArcGIS (so it is unit-tested headless and deterministic), and a view that draws it. Looks and feel are judged by the owner in PIE.
4. **Deterministic scenarios.** Every simulation takes a seed and a scenario description; the same input gives the same output, so the showcase repeats exactly.
5. **Limits everywhere.** Grid sizes, sensor counts, rule counts, feature counts and file sizes have hard caps checked before allocation.

## 2. Modules (Source/TwinArchitect/Twin)
| Module | What | Card |
|---|---|---|
| `TATwinData` | Loads the fetched GeoJSON: buildings (footprint, height, use), roads (class, one-way, speed), facilities (kind, real name). Queries: building at a point, nearest facility, lengths by class. | BT-94, 65, 66, 67 |
| `TASensorRegistry` + simulated feeds | Sensors (rain gauge, water level, flow) with a position, a unit and a scripted feed (a function of scenario time). | BT-69 |
| `TATriggerEngine` | No-code rules: WHEN sensor/metric > threshold FOR n seconds THEN action; with hysteresis; each fire is logged. | BT-72 |
| `TAFloodModel` | Grid water simulation over a terrain grid (rain in, drainage out, flow to lower neighbours), stable and deterministic. Depth queries by lat/lon. | BT-76 |
| `TAImpactAnalysis` | Buildings by depth class, roads closed when water is deeper than a threshold, facilities cut off, counts and lengths. | BT-78 |
| `TAFloodView` (later) | Animated water surface (material + height field), depth labels, legend. | BT-77, 81 |
| `Camera/TACameraDirector` | Scene scripts, shots, tour, letterbox and captions. | BT-133 (done) |

## 3. Data flow
`Tools/FetchTwinData.py` -> `Content/Data/Twin` -> `FTATwinData::LoadArea` -> `FTATwinDataset` -> (sensors, flood model, impact) -> views and the camera director.
The terrain for the flood model comes from the ArcGIS elevation service at runtime (`UTAElevationService`), sampled into a grid; headless tests use synthetic terrain.

## 4. Scenario file (planned, `Content/Data/Twin/scenarios/*.json`)
```json
{ "name": "Doha flash flood", "seed": 7, "durationMin": 180,
  "rain": [ { "tMin": 0, "mmPerHour": 0 }, { "tMin": 30, "mmPerHour": 60 }, { "tMin": 120, "mmPerHour": 10 } ],
  "drainageMmPerHour": 12,
  "triggers": [ { "sensor": "rain_gauge_1", "above": 30, "forMin": 5, "action": "alert" } ] }
```

## 5. Testing
Each core has unit tests in `Source/TwinArchitect/Tests` (data honesty, determinism, stability, limits). The real West Bay data has its own test (`TwinArchitect.Twin.RealWestBayData`). PIE checks go in `docs/PIE_TEST_MANUAL.md`.

## 6. Order (from BT-133)
Foundation (map, outline, gizmo, lighting, dark-glass UI) -> camera director (done) -> data (done: BT-94, 65, 66; BT-67 routing graph next) -> sensors and triggers -> flood model, impact, rerouting -> water rendering and labels -> insights and agency briefs -> building intelligence -> console home and template -> QA.
