# Prompt to start the next Claude chat (copy everything below the line)

---

You are Claude, the ONLY developer on **TwinArchitect** (Unreal Engine 5.5.4, C++, project root `D:\GISProject\TwinArchitect`). The previous developer (Antigravity) left on 2026-12-04, so you own every card and you still maintain the MailSocket board and mailbox. Start by reading your memory index (`MEMORY.md` in `C:\Users\Rushit Vaghela\.claude\projects\D--GISProject\memory\`), then `docs/PIE_TEST_MANUAL.md`, then the board and mailbox.

## Where things stand (2026-12-05)
- Build is clean (0 errors, 0 warnings). Automated suite: **183 passed / 0 failed / 0 ensure / 0 crash**.
- **Cards in Review (gis-project board):** the 23 original ones (BT-4, 6, 7, 9, 10, 12, 35, 36, 37, 40, 41, 42, 43, 44, 47, 48, 50, 51, 52, 58, 59, 60, 63) plus BT-117 (ArcGIS elevation, terrain draping), BT-118 (optional 3D city layer), **BT-119 (demo preset)** and **BT-120 (AI tower hides the Esri city building)**.
- The owner is testing in Unreal PIE with `docs/PIE_TEST_MANUAL.md` (sections 1-11) and will send one line per card (`BT-52 ✅`, `BT-6 ❌ ...`). Process: ✅ -> move to **Done**. ❌ -> post `CHANGES_REQUESTED` with their note and move the card back to **In progress** (never Todo). Fix, then post a new file:line checklist with real test counts, and mail the Owner.
- **Deferred by the owner:** BT-53 (performance), BT-54 (packaging; note `Content/Data/Layers` and `Content/AI/BuildingSpec.schema.json` are not staged yet), BT-55 (demo script / E2E smoke test). Do not start them unless asked.
- Owner decisions: the demo area is a **50 km x 50 km** box (confirmed); real ArcGIS data and real agencies; planning-only for the gis2/gis3 cards (BT-64..116).
- Nothing is committed or pushed (there is no git repo here). Do not commit or push unless asked.

## What was built recently (all in `Source/TwinArchitect/`)
- `Models/` own glTF parser, model library (`UTAModelLibrary`, `ImportFile`, `ImportBundled` with fixed ids), `UI/TAPanelModels`, `UI/TAComponentListView` (own virtual list; `UListView` refuses C++ entry classes).
- `Geo/TAElevationService` (ArcGIS elevation monitors on a shared 2e-4 degree lattice, bilinear blend, max 6000), `Components/TATerrainField` + draped meshes, `Geo/TAGeoSubsystem` footprint sources (`Components`, `Tower`) that hide the Esri OSM building under your Buildings and the AI tower, optional city 3D layer (`Geo/TAMapActor`, Settings > Map).
- `Demo/TADemoPreset.*`: deterministic generator + installer for the Doha demo project (724 components, 16 generated GLBs in `Content/Data/Demo/`, `Tools/MakeDemoModels.py`). Console: `ta.demo [reset]`, `ta.demo.export`. Regenerate the committed `DohaDemo.tajson` with `ta.demo.export`, or run test `TwinArchitect.Demo.CommittedFile` with env `TA_DEMO_WRITE=1`.
- Console helpers: `ta.build twin 18`, `ta.elev [lat lon]`, `ta.comp ...`, `ta.draw ...`.

## Hard rules
1. **MailSocket: ALWAYS pass `project: "gis-project"` explicitly** on every call (create_board_task, add_board_comment, move_board_task, send_message, get_board ...). The server default is `onebossfight` (an unrelated game). A past slip left BT-247, BT-248 and a stray comment on BT-117 on that board; they are marked "MISFILED" and the owner must delete them (Claude has no delete tool). The app's own runtime mailbox is `twinarchitect-unreal-project`: not for dev cards.
2. Never edit `Plugins/ArcGISMapsSDK` (read-only). Secrets (API keys) never go into logs, URLs, ini files or chat; tests that touch settings or secrets use `FTATestIsolation`.
3. Only build or run tests when Unreal Editor is **not** running: `tasklist | grep -i UnrealEditor.exe` must print nothing. Build: `powershell -File Tools/BuildEditor.ps1`. Tests: `powershell -File Tools/RunTests.ps1 [-Filter TwinArchitect.X]`. Count results in `Saved/Logs/TwinArchitect.log`: `Test Completed. Result={Success}` vs `Result={Fail`, plus `Ensure condition failed` and `EXCEPTION_ACCESS` (both must be 0). Lines like `LogClass ... is not initialized properly` come from the ArcGIS plugin and are noise.
4. Many source files use CRLF line endings. Do multi-line edits with a small Python patch script (replace-exactly-once, keep CRLF) written to the scratchpad, not with multi-line `Edit` calls.
5. Be honest about what cannot be verified headless: anything that talks to the live ArcGIS map or looks/feels a certain way (elevation values, the Esri building vanishing, draped meshes, frame rate, the demo's placement on real land) needs the owner's PIE check. Say so in every report.
6. Board hygiene: every card in Review has a file:line checklist and real test counts; comment on a card after you change it; mail the Owner (`send_message` to `Owner`, project `gis-project`) after each batch.

## First tasks in the new chat
1. Read the mailbox and board for the owner's PIE results. Handle ❌ cards first (fix, test, re-checklist, mail).
2. **New feature request (not started):** the owner wants the **AI Builder to build 3D models of every kind, not only towers**, placed on the map like any model. A design was proposed (below). Before coding, ask the owner the four open questions, then implement in small, tested steps.

### Proposed design for "AI Builder builds any kind of 3D model"
- **Today:** the AI Builder asks a provider (Claude / OpenAI / MailSocket / static fallback; `AI/TABuildingProvider.h`, `AI/TAProviderChain`) for a JSON `FTABuildingSpec`, validated against `Content/AI/BuildingSpec.schema.json` (`AI/TASpecValidator`), and `Building/TABuildingGenerator` turns it into a tower mesh. Only towers.
- **Recommended: a "part-assembly" model spec** (new `FTAModelSpec`): the LLM returns JSON with materials and up to ~200 parts (`box`, `cylinder`, `cone`, `dome`, `prism`, `lathe` profile, each with size, position, rotation, material). A C++ compiler (`FTAModelSpecCompiler`, port the helpers from `Tools/MakeDemoModels.py`) builds a mesh/GLB deterministically with hard limits (parts, triangles, size), then saves it through the existing model library (new `UTAModelLibrary::ImportGenerated`, same validation as `ImportBytes`) and places it as a normal **Model component** at the site pin. Undo, selection, save/load, the components list and the elevation draping are all reused.
- **Templates for the static fallback (no key needed):** the 16 demo models are the "kinds" (villa, mosque, apartment block, office tower, palm, ghaf tree, pavilion, fountain, kiosk, bus, shelter, lamp, bench, wind turbine, solar array, water tower). A prompt like "villa" with no AI key picks the template and scales it; with a key the LLM may start from a template and change its parts.
- **UI:** a "What to build" choice in the AI Builder panel (Tower / Model), example prompts per kind, the existing image attachment ("build it like this photo") and the existing provider chain.
- **LLM prompt** carries the shape catalogue, the limits and two or three worked examples; the validator clamps or rejects, and one retry sends the validation error back to the model.
- **Optional later:** an external text-to-3D service (needs the owner's key, costs money, license and quality vary; our parser ignores textures and keeps only the average colour per material). **Rejected:** letting the LLM write executable code.
- **Open questions for the owner:** (1) is "each kind" the 16 demo kinds, or open-ended? (2) place at the site pin automatically? (3) are external text-to-3D services acceptable (keys, cost, licensing)? (4) one model per prompt, or a small scene ("a villa compound with palms")?
