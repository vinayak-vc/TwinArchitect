# Twin Architect

An Unreal Engine 5.5 digital-twin application built in C++ on top of the Esri ArcGIS Maps SDK.
It covers three flows:

1. **Twin Builder:** pick a site, generate a building, change its facade, explode floors, and set weather and time of day.
2. **Designer and Mapper:** design a use case (rules, triggers, actions), and import an IFC model into a semantic map.
3. **Flood resilience:** run a rainfall and flood simulation with insights, decision support, an agency dashboard and building intelligence.

Four one-click scripted showcases play these flows as cinematic demos.

## Requirements

- Windows with Visual Studio 2022 (C++ game development workload).
- Unreal Engine 5.5.4.
- **Esri ArcGIS Maps SDK for Unreal Engine.** It is not in this repository (licensed vendor plugin, too large for GitHub). Install it from Esri into `Plugins/ArcGISMapsSDK`.
- An ArcGIS API key.

## Setup

1. Clone the repository and install the ArcGIS Maps SDK plugin as above.
2. Create a `.env` file in the project root (it is git-ignored; never commit it):

   ```
   ARCGIS_API_KEY=<your ArcGIS API key>
   MAILBOX_API_KEY=<optional, only for the project mailbox tooling>
   ```
3. Build the editor:

   ```powershell
   powershell -NoProfile -File Tools/BuildEditor.ps1
   ```

   Close any running `UnrealEditor.exe` first; it blocks the build.
4. Open `TwinArchitect.uproject`, load the `L_TwinArchitect` map and press Play (PIE).

## Showcases

In the console screen, the SHOWCASES row has four buttons:

| Showcase | What it shows |
| --- | --- |
| 1. Twin Builder | Fly-in, a twisting tower rising, exploded floors, facade, golden hour, night, rain |
| 2. Designer and Mapper | Use-case designer test and deploy, IFC import and tagging in the mapper |
| 3. Flood resilience | Cloudburst, flood run, insights, decide, dashboard, building intelligence |
| 4. Storm story | Dubai-style glass HUD, glowing network lines, risk colouring, callouts |

Esc stops a showcase and resets the scene. The console command is `ta.showcase <id>|stop|list`.
Scripts are JSON files in `Content/Data/Showcase`. The glow lines follow real roads but are illustrative, not real pipe data, and the weather and callout figures are labelled simulated.

## Tests

```powershell
powershell -NoProfile -File Tools/RunTests.ps1            # all automation tests
powershell -NoProfile -File Tools/RunTests.ps1 -Filter Layers
```

Results are written to `Saved/Logs/TwinArchitect.log`.

## Project layout

- `Source/TwinArchitect`: C++ module (building, camera and cinematics, twin simulation, showcases, rules, IFC, UI).
- `Content`: maps, data (templates, showcase scripts, semantic samples), UI assets.
- `Tools`: build and test scripts, plus Python helpers that generate assets in the editor.
- `docs`: architecture, build plan and `PIE_TEST_MANUAL.md`, the manual checklist for testing in PIE.

## Status

Under active development. Logic is covered by automation tests; the visual result of the showcases is checked by hand in PIE using `docs/PIE_TEST_MANUAL.md`.
