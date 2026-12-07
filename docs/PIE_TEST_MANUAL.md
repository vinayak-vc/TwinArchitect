# PIE test manual: all cards in Review (2026-12-04)

Also covers the demo preset and the tower hiding the city building (section 11). Covers all **23 cards in Review**: BT-4, BT-6, BT-7, BT-9, BT-10, BT-12, BT-35, BT-36, BT-37, BT-40, BT-41, BT-42, BT-43, BT-44, BT-47, BT-48, BT-50, BT-51, **BT-52**, BT-58, BT-59, BT-60, BT-63.
(Card 51 = BT-52, "My 3D models". It is the newest and the least seen in a real window, so it gets the most steps: do it first.)

**State of the code:** a clean rebuild of the whole module has 0 errors and 0 warnings, and the automation suite is 183 passed / 0 failed. Those tests check logic with fake maps and fake keys. This manual covers what only eyes and hands can check: how it looks, how it feels, the real ArcGIS map, the Windows file dialog, real AI keys.

Not in this manual (not started, as you decided): BT-53 performance, BT-54 packaging. BT-55 (demo script and E2E smoke test) is still in Todo.

---

## How to use this

- Mark each line ✅ or ❌. For a ❌, write one line on what you saw (screenshot or short video helps). Do not record the Settings dialog with a key visible.
- About 2.5 hours in total. Each block says its time. The order below is the suggested order.
- Anything in **Known limits** (below) is not a failure.
- Send me one line per card, for example `BT-52 ✅` or `BT-6 ❌ hover clears the selection`.
  - ✅ cards: I move them to Done.
  - ❌ cards: I post `CHANGES_REQUESTED` and move them back to In progress (not Todo).
- Nothing is committed or pushed. Tell me when you want that.

## 0. Setup (10 min, once)

1. **Make the sample files.** They were already generated on 2026-12-04. Running the commands again only rewrites the same content. From the project folder `D:\GISProject\TwinArchitect`:
   ```powershell
   python Tools/MakeSampleGlbs.py
   python Tools/MakeSampleRoads.py
   ```
   - `Saved\SampleModels\`: `Sample Box.glb` (12 triangles), `Sample Pyramid.glb` (6 triangles, only 1.5 m big), `Sample Twin Towers.glb` (24 triangles, two towers 24 m wide).
   - `Saved\SampleRoads\`: `roads_5000.geojson` (5,000 lines), `mixed_shapes.geojson`, `bad_crs.geojson`, `broken.geojson`.
2. Open `TwinArchitect.uproject` in UE 5.5. Do not rebuild from the editor; the binaries are fresh. The level is `/Game/Maps/L_TwinArchitect` (it opens by itself).
3. Play in **Selected Viewport** or **New Editor Window** at **1920×1080**. Keep the Output Log open, filtered to `LogTwinArchitect`.
4. The ArcGIS key is read from `.env` / the secret store at Play. You never type it. If the map stays grey, tell me before testing anything else.
5. Open the in-game console with the backtick key (`` ` ``).

**Keys and mouse**

| Action | Input |
|---|---|
| Pan / orbit / zoom / tilt | LMB drag / RMB or Alt+LMB drag / wheel / MMB or Ctrl+wheel |
| Move camera | W A S D, Q E |
| Lat/lon under the mouse | F9 |
| Smooth fly-to test | F10 |
| Save | Ctrl+S |
| Undo / Redo | Ctrl+Z / Ctrl+Y |
| Finish / confirm | Enter (or click), double-click ends a drawn line or shape |
| Cancel / deselect | Esc |
| Delete selected | Delete |
| Keep a point tool armed | hold Shift while clicking |

**Console commands:** `ta.build twin 18`, `ta.explode on|off`, `ta.surroundings hide|show`, `ta.time 0..24`, `ta.weather sunny|cloudy|rainy|snowy|foggy`, `ta.toast <text>`, `ta.draw <type|point|line|polygon>`, `ta.comp ...`, `ta.comp.tool ...`.

**Known limits (not failures)**
- 3D models: textures are not mapped (a model only gets the average colour of its material). Animations are ignored. The row's **Colour** bar does not recolour a model (it keeps its file colours). Models come from `.glb` or an embedded `.gltf` only; a `.gltf` with a separate `.bin` is refused on purpose.
- The model library is per machine (`Saved\Models`), not inside the project.
- Layers use synthetic sample data (roads, signals, street lights, power grid), credited as "City layers: Twin Architect sample data (synthetic, CC0)". Real OSM data needs your approval to download.
- AI features need keys you own. If you have none, mark those lines N/A (the "no key" behaviour is itself a check).

---

## 1. BT-52 · My 3D models (25 min). Test this first

### 1a. Panel, empty state (BT-52 + BT-4)
- [ ] Left panel: open **My 3D models**. The header reads **My 3D models (0)**.
- [ ] Empty line: "No 3D models yet — use Import model to add a .glb or .gltf file."
- [ ] Hint line: "Import a .glb or .gltf, click a model, then click the map to place it."
- [ ] There is an **Import model** button, readable, not clipped.

### 1b. Import (the real Windows file dialog)
- [ ] Click **Import model**. A Windows "Open" dialog appears. Pick `Saved\SampleModels\Sample Box.glb`.
- [ ] A row appears: a **thumbnail** (a small picture of a box, not blank), the name **Sample Box**, and a stats line like `12 triangles · 4.0 × 2.0 × 3.0 m` (the order of the three sizes follows the engine axes). Also an **✕** button.
- [ ] A status line says "Imported Sample Box", a toast shows, and the header says **(1)**. The empty-state line is gone.
- [ ] Import `Sample Pyramid.glb` and `Sample Twin Towers.glb`. The header says **(3)** and the rows are in import order.
- [ ] Open the dialog and press Cancel: nothing happens and no error appears.
- [ ] Make a fake file, then import it:
  ```powershell
  Set-Content -Path "D:\GISProject\TwinArchitect\Saved\SampleModels\junk.glb" -Value "this is not a glb"
  ```
  - [ ] The status says "Not imported: …" with a reason, an error toast shows, no row is added, and the count stays (3).
- [ ] Importing the same file twice makes a second library entry (expected). Delete the extra one with ✕ afterwards.

### 1c. Place on the map
- [ ] Click the **Sample Box** row. The row is highlighted, the hint changes to "Click on the map to place Sample Box · Shift-click keeps placing · Esc cancels." and the cursor is a crosshair.
- [ ] Click on the ground. The box stands **on the ground at the click**, is visible, lit and not mirrored or inside-out. The tool ends by itself, the highlight goes off and the hint goes back.
- [ ] Open **Components**. **Placed components (n)** lists **Sample Box 1**.
- [ ] Place **Sample Pyramid**: expand its row in **Placed components** and the slider reads **Scale x2.00**, because 1.5 m is below the 3 m minimum and it is scaled up automatically.
- [ ] Place **Sample Twin Towers**: two towers about 24 m apart, scale **x1.00**.
- [ ] Click the **Sample Box** row, then click the row again: placing is cancelled. Click it again and press **Esc**: nothing is placed.
- [ ] Arm Sample Box, hold **Shift** and click 3 spots: 3 boxes appear and the tool stays armed. Release Shift and click once more: the last box is placed and the tool ends. Names count up (Sample Box 2, 3, 4, 5).
- [ ] Arm a model, then click a type in **Components** (for example Trees): the model placement is replaced by the tree tool and the model row is no longer highlighted. Press Esc.
- [ ] Console `ta.draw model`: it is refused (a model needs the panel).
- [ ] While a model is armed, a click does **not** move the site pin or open "Move AI structure here?".

### 1d. Select, move, rotate, scale, delete (card-39 tools)
- [ ] Click a placed model in the scene: it gets an outline highlight and its row expands. Click empty ground: it deselects.
- [ ] **Focus**: the camera flies to frame the model.
- [ ] **Rotate**: drag left/right and the model turns about its **own centre** (not around some far point). Hold Shift for 15° steps. Click or Enter confirms, Esc cancels and restores.
- [ ] **Move**: drag over the terrain and the model follows the ground under the cursor. Enter confirms, Esc cancels and restores.
- [ ] **Scale** slider (Placed components row): drag from x1 to about x4. The label shows `x4.00`, the model grows while you drag, and **one Ctrl+Z reverts the whole drag**.
- [ ] Drag the Scale slider to both ends (0.01x and 1000x): the model becomes tiny / huge, the app stays responsive and nothing crashes. Put it back to about x1.
- [ ] **Opacity** slider: the model fades. The **eye** toggle hides and shows it (a hidden model cannot be clicked).
- [ ] **Delete** (row button or the Delete key): toast "Deleted Sample Box N — Undo (Ctrl+Z)". Ctrl+Z brings it back with the **same position, rotation and scale**. Ctrl+Y deletes it again.

### 1e. Save and reload
- [ ] Ctrl+S. Stop PIE and play again. Open **Console** (top bar) and open the project.
- [ ] All placed models are back, in the same places, with the same rotation and scale, and the real mesh is shown (not red boxes). The header still reads **(3)** (the library is separate from the project).

### 1f. Delete a library model
- [ ] Click **✕** on a row. A dialog asks "Delete <name>?" with **Delete** and **Cancel**. The text says how many placed copies are removed too.
- [ ] **Cancel**: nothing changes.
- [ ] **Delete**: the row disappears, the header count drops, **its placed copies disappear from the scene too**, and the status says "Deleted …". Other models stay.
- [ ] **Ctrl+Z**: the placed copies come back as **red boxes** (the model itself is gone). They can still be selected and deleted. This is the same picture you get when you open a project on a machine that does not have the model.
- [ ] Check the folder `Saved\Models\`: the deleted model's folder is gone.

### 1g. Dashboard and limits
- [ ] With models placed, open the **Dashboard** (top right): components show a **3D models** count.
- [ ] Import `Sample Box.glb` 5 times quickly: the app stays responsive.
- [ ] (Optional) If you have a larger `.glb` (a real city model, 10-50 MB): import it. Write down how many seconds it took and whether the app froze. That is the one number I could not measure here.

---

## 2. Boot, HUD, readability: BT-4, BT-63 (10 min)

- [ ] **BT-4:** the splash fades out by itself (at least 1.5 s). Top bar: `← Console`, project badge with initials + name (double-click the name to rename), user chip, **Save** (a • appears when changed), settings icon, **Dashboard** below it.
- [ ] Left accordion: **8 sections in this order**: Project location, AI Builder, Components, Facade / material, Time of day, Weather, My 3D models, Layers. One opens at a time, with a chevron that flips.
- [ ] Map nav column: **5** visible buttons (+ − N W C) with hover tooltips and dark icons. Chat button at the bottom right.
- [ ] Output Log: no "HUD icon missing" lines.
- [ ] **BT-63:** the left panel is about 340 px wide. No label is clipped ("Facade / material" and "My 3D models (n)" are complete).
- [ ] AI Builder form chips are 2 per row and do not overlap. Facade preset tiles are 2 per row with full labels. **Components** chips do not overlap, and the list shows **no** "No EntryWidgetClass" error.
- [ ] Text sizes look even across all panels (no giant or tiny text).
- [ ] Repeat a quick look at **1280×720**: nothing overlaps off-screen.
- [ ] Drag with the mouse on top of panels: the camera does not move.

## 3. Settings and AI: BT-58, BT-59, BT-51 (20 min)

- [ ] **BT-58:** click the settings icon. The card fits in the window (about 560×620). Body scrolls; **Save / Cancel stay at the bottom**, outside the scroll area.
- [ ] **AI provider** dropdown with 4 options: **Claude API, OpenAI API, MailSocket (agent), None**. Help text under the dropdown. Only the selected provider's fields show.
- [ ] Every field has a label **above** it. Claude: key (with a Show/Hide eye), model, effort, **Test connection**. OpenAI: key (eye), model (default `gpt-4o`), Test. MailSocket: WebSocket URL, app name, app token (eye), Test (it sends APP_AUTH: "MailSocket connected as app 'twinarchitect'").
- [ ] Pick a provider you have **no real key saved for** (the secret field says "Not set"). Type a fake key `test-123`, Save, reopen: the field shows it as saved (masked). **Clear** (a small link) asks "Remove the saved …?" with **Remove / Keep**. Remove it afterwards. (Do not do this on a provider that holds your real key: the fake key would replace it.)
- [ ] Open `Saved\Config\TwinArchitectUser.ini` in a text editor: it must contain **no key text**, only the chosen provider. (Do not paste its contents anywhere.)
- [ ] Select a provider, Save, stop PIE, play again, open Settings: the same provider is selected.
- [ ] **Test connection** with a deliberately wrong key: a clear result (for example "401"), the key is never shown in the text.
- [ ] **BT-51 with no provider:** pick **None**. Click the round chat button (bottom right). The panel (~380×520) says "Chat needs a Claude API key or a MailSocket connection. Open Settings." with a **Settings** button (one button, not two) and a **Build the default twin** button. The second button builds the default tower at the build site.
- [ ] **BT-51 with a real key** (Claude, or MailSocket with an agent running): send "hello". The answer **streams in** (Claude) or appears (MailSocket). Typing indicator while waiting. **Clear** empties the list. Unplug the network or use a bad key: an inline error with **Retry**. Restart PIE: the history is empty (not saved).
- [ ] **BT-59 with an OpenAI key (skip if you have none):** pick OpenAI, Save. In AI Builder describe a building and **Build with AI**: a building appears. In chat, the answer streams. The status line in Settings says OpenAI is active.

## 4. Build site and the tower: BT-60, BT-6, BT-7 (20 min)

- [ ] **BT-60:** with the map visible, click once on the ground (a plain click, not a drag). A **site pin** appears there and a toast says "Site set: lat, lon". A drag does **not** set the site (move the camera with LMB a little and release).
- [ ] AI Builder: **Pick site on map** shows a hint toast. Click **Build with AI** (or `ta.build twin 18`): the tower rises **on the pin, in Doha, with the map tiles around it**. The camera frames it. No blue void, no flight into space.
- [ ] Click the bare map again with the tower built: the dialog **"Move AI structure here?"** with **Move / Cancel**. The pin and the saved site follow your click either way. **Move** also moves the tower there; **Cancel** leaves the tower where it was.
- [ ] Ctrl+S, then open the **Console** screen and reopen the project: the pin is back at the saved site.
- [ ] **BT-6 floors:** click a floor of the tower: exactly that floor gets a violet accent band. Hover a different floor: a faint highlight, and the selected floor stays highlighted. The **FLOOR** field in AI Builder shows the number. Type another number: that floor gets selected.
- [ ] Twin tower: clicking a floor of the second tower shows "Tower B · Floor n". **Esc** or a click on empty ground deselects. The same checks work with **Explode floors** on and with opacity below 100%.
- [ ] No false hits through glass: clicking the facade selects the floor you clicked, not one behind it.
- [ ] **BT-7 facade:** open **Facade / material**. 10 presets (5 glass: Blue, Silver, Green, Bronze, Smoke; 5 opaque: White Concrete, Grey Stone, Champagne Metal, Terracotta, Charcoal Panel). Click each: the tower changes at once and the tile highlights. Opaque presets show light slabs and dark window bands.
- [ ] Opacity slider 100% → 0% → 100%: the tower fades and the label follows. Change preset at 40%: opacity stays 40%.
- [ ] `ta.time 0`: the scene is dark and the windows glow warm (roughly 60% lit, in a random pattern). `ta.time 15`: the glow is off.
- [ ] **Explode floors**: floors spread over about 0.6 s, label becomes **Collapse floors**. Click twice quickly: no jump. **Hide surroundings** hides the city's 3D buildings and the label changes.

## 5. Floor plans: BT-35, BT-36, BT-37 (15 min)

- [ ] **BT-36:** select a floor. A 3D plan overlay appears **beside** the tower (to the right of the camera view), with coloured room tiles that **rise** over about 0.3 s, one after another. Labels face the camera and are readable. The core is a raised block labelled LIFT / STAIR.
- [ ] Hover a tile: "<TYPE> · N m²" and "Click: open 2D plan". Select another floor: the overlay is replaced (only one at a time). Deselect: it disappears. Explode the tower: the overlay follows the floor.
- [ ] **BT-35:** different floors have different programmes (lower floors: OFFICE / MEETING / SERVICE; middle: OFFICE / MEETING / SUITE; upper: LIVING / DINING / SUITE; sky-garden floors: mostly VOID). Select floor 9, select floor 10, select floor 9 again: floor 9 is **identical** to the first time (the plan is deterministic).
- [ ] **BT-37:** click a room tile, or the AI Builder **View 2D plan**. A popup opens in the middle: title "Floor n · Twin" (with the tower letter), a drawn plan (rooms, labels with m², hatched core, north arrow, scale bar), a legend and a footer "Gross area x m² · Core y m²".
- [ ] **Prev / Next** change the floor, and the 3D selection follows. **Export PNG**: a toast shows the path `Saved\Exports\Plan_<project>_<floor>.png`. Open the PNG: it is a clean picture of the plan.
- [ ] **Esc** closes only the plan (the floor stays selected). The ✕ closes it too.

## 6. Components: BT-10, BT-9, BT-40, BT-41, BT-42, BT-43, BT-44 (35 min)

### Panel and drawing (BT-10, BT-9)
- [ ] Open **Components**. A 2-column grid of **10 types** with a coloured dot each: Building, Road, Waterway, Pedestrian, Garden / Park, Plaza, Trees, Vehicles, POI / Signs, Street Light.
- [ ] Hint at start: "Pick a component, then click on the map." After picking an area or a line type: "Draw on the map, double-click to finish." After picking a point type: "Click on the map to place."
- [ ] Pick **Building**: the cursor is a crosshair. Click 4 corners: **orange** vertex dots, **dotted** edges, a **rubber band** to the cursor, a closing edge for polygons. **Backspace** removes the last vertex. **Esc** cancels. Double-click or Enter finishes.
- [ ] Draw a figure-8 (crossing edges): toast "Shape crosses itself — try again", nothing is created.
- [ ] While drawing, RMB / MMB still move the camera. Click the same type again: drawing is cancelled.
- [ ] **Placed components (n)** list: count in the header, a row per component with: colour dot, name (double-click to rename), Focus / Rotate / Move / Delete, visibility, Height or Width, Opacity, Colour. Draw about 30 components and scroll the list: it stays smooth.

### Area, line and point types (BT-40, BT-41, BT-42)
- [ ] **Building:** finishing shows the toast "Added building — tune it under "Placed components"." It is an extruded block, default 30 m, gold (#c9a227), flat roof. The Height slider ranges 3-300 m and re-extrudes. Works for a concave (L-shaped) outline too.
- [ ] **Garden / Park:** a green slab with trees inside (about one per 60 m²). **Plaza:** a paved slab with a light-grey kerb. Names count per type (Building 1, Garden 1, Plaza 1).
- [ ] **Road** (8 m, asphalt, kerbs, white centre dashes), **Waterway** (12 m, water look, darker banks), **Pedestrian** (3 m, light paving, dotted edge): each follows the terrain (no floating, no z-fighting). The Width slider: Road 4-30, Waterway 4-60, Pedestrian 1-8 m. A sharp corner has no spike.
- [ ] **Trees** (random size and yaw), **Vehicles** (car / van / bus variants, facing camera-right at first), **POI / Signs** (post, pin, label = the name; rename it and the label changes; the label faces the camera), **Street Light** (pole, arm, lamp). **Shift-click** keeps a point tool armed for several placements.
- [ ] `ta.time 0`: street lights give light at night only (and only the nearest 64 give real light). `ta.time 15`: off.
- [ ] Place about 200 trees (Shift-click quickly or drag-click): the frame rate stays smooth. (Frame-rate numbers are BT-53, deferred, so just report if it feels slow.)

### Tools and undo (BT-43)
- [ ] Click a component in the scene: outline highlight, its row expands. Click empty ground: deselect. Works for areas, lines **and** single trees / vehicles.
- [ ] **Focus** frames it in about 1.2 s. **Rotate**: 0.5° per pixel, Shift = 15° steps, click / Enter confirms, Esc cancels. **Move**: follows the ground, click / Enter confirms, Esc cancels.
- [ ] **Delete** (button or key): toast "Deleted <name> — Undo (Ctrl+Z)" for 6 s.
- [ ] **Ctrl+Z / Ctrl+Y** undo and redo add, delete, move, rotate and property changes. A slider drag is **one** undo step. Do 5 different edits, undo all 5, redo all 5: the scene matches each time. Loading a project clears the undo list.

### Colour picker (BT-44)
- [ ] Click the **Colour** bar of a Building: a picker opens next to it with a square (saturation / brightness), a hue strip, R / G / B fields (0-255), a hex field, an eyedropper and 8 recent colours.
- [ ] Drag in the square and strip: the building changes **live**. Type a hex like `#3366cc`: it applies. Type garbage (`#zzz`, `12`): refused, the old colour stays. Type 300 in R: it clamps to 255.
- [ ] Eyedropper: arm it, click somewhere in the scene: the colour under the pixel is taken. Arm it and press **Esc**: the colour is unchanged and the picker stays open.
- [ ] Recent colours fill up. Close with a click outside or Esc. **One** Ctrl+Z restores the colour from before the picker opened.
- [ ] The hex round-trips: set `#c9a227`, close, reopen: the hex field says `#c9a227`.

## 7. Layers and roads upload: BT-12, BT-48, BT-47 (20 min)

- [ ] **BT-48:** open **Layers**. Rows in this order: Satellite imagery, 3D buildings, Road network (indented: **Road colour** with 5 round swatches + a reset, and **Upload roads (GeoJSON)**), Traffic signals, Street lights, Power grid, My components. Defaults: Satellite on, 3D buildings off, the rest on.
- [ ] **BT-12:** every toggle works at once. Satellite off: a plain basemap. 3D buildings on: the city's buildings appear. Road network on: ribbons over the terrain; click a swatch: the roads recolour; **reset** goes back to amber. Signals / Street lights / Power grid show small markers or lines. The attribution footer (bottom) says "City layers: Twin Architect sample data (synthetic, CC0)" while any of them is on, and it shows at all times while the map is visible.
- [ ] Toggle things, Ctrl+S, reopen the project from the **Console** screen: the toggles and the road colour are restored.
- [ ] **BT-47 import:** click **Upload roads (GeoJSON)** and pick `Saved\SampleRoads\roads_5000.geojson`. It loads in **under 3 s**, a toast says how many lines were imported, and an **Uploaded roads** toggle row appears under Road network. The roads are drawn in the **current road colour** (change the swatch: they recolour). The toggle hides / shows them. The app does not freeze.
- [ ] Ctrl+S, stop, play, open the project: the uploaded roads are back.
- [ ] Console screen → **Duplicate** the project → open the copy: it has the uploaded roads too.
- [ ] `mixed_shapes.geojson`: the roads draw, and the toast says other shapes were skipped (about 2).
- [ ] `bad_crs.geojson`: refused with a clear message about the coordinate system. Nothing changes.
- [ ] `broken.geojson`: one error toast, no crash, nothing changes (the roads you had stay).
- [ ] Pick a file that is not GeoJSON (for example a `.png`): refused politely.

## 8. Dashboard: BT-50 (10 min)

- [ ] Click **Dashboard** (below the top-right). A panel about 360 px wide **slides in** from the right. Click again or press the close button: it slides out.
- [ ] With a tower built: form, towers, floors, height, footprint, **GFA**, **core %** and a bar chart of room-type areas (bars grow with the share). Change the tower (different floors count or form): the numbers update **live** without reopening.
- [ ] Components: a count per type (including **3D models**), total **road length (km)**, total **park + plaza area (m²)**, component **GFA** for buildings. Draw one more Building: its count and the GFA go up immediately. Delete it: they go back.
- [ ] Environment: time and weather match the Time of day / Weather panels.
- [ ] **Export summary** writes `Saved\Exports\Summary_<project>.json` and `.csv` and shows a toast with the path. Open the CSV in Excel: it opens cleanly (UTF-8, no garbled characters) and the numbers match the panel. Open the JSON: it is readable text.
- [ ] Hand-check one number: draw a rectangle building about 20 m × 20 m at the default 30 m height. The **component GFA** should rise by about 400 m² × 7 storeys (30 m / 4 m, rounded down) = about 2,800 m².

## 9. Last checks (5 min)

- [ ] **Time of day / Weather / Save / Load** still work together with all the above: set `ta.time 0` and `ta.weather rainy`, place a model, Save, restart, open: models, tower, time and weather are all back.
- [ ] Output Log filtered to `LogTwinArchitect`: no repeated errors. Copy any `Error` line you see into your report. Lines starting `LogClass ... not initialized properly` come from the ArcGIS plugin and can be ignored.
- [ ] Close PIE with models, a tower and several components in the scene: the editor does not crash on exit.

## 10. Round 2: fixes from your recordings (2026-12-04, 20 min)

You reported four problems after the first pass. They are fixed in code and covered by automated tests; these steps check them in the real map. Test these **before** the unticked steps above that depend on them (sections 1d, 6 "Tools and undo", 6 "Colour picker").

### 10a. Placed components list shows its rows (was blank for every type)
- [ ] Open **Components**. Place a Building and a Tree. Under **Placed components (2)** you now see **two rows** (colour dot, name, eye checkbox). Before the fix the header counted but the list area was empty and showed a grey sentence, "EntryWidgetClass … is not a Blueprint class".
- [ ] Place 30 components (Shift-click Trees) and scroll the list: it scrolls and stays smooth (only the rows on screen exist).
- [ ] Click a row: it expands (Focus / Rotate / Move / Delete, sliders, colour). Double-click the name: it renames. This is how you select, rotate, move, scale and delete a model, so redo section 1d now.

### 10b. Selecting a component in the map is visible
- [ ] Click a placed **model**, a **Building**, a **Garden** and a **Tree** in the map, one after another. Each gets a **violet/amber accent glow**, and its row in the list expands. Click empty ground: the glow goes.
- [ ] Output Log (filter `LogTwinArchitect`): each click prints `Selected <name> (ETAComponentType::...)`. If the log line appears but nothing glows, tell me which type.

### 10c. Nothing goes underground (needs ArcGIS elevation, so use a hilly spot)
Doha West Bay is mostly flat; the dunes near the site in your recording are bumpy enough.
- [ ] Run `ta.elev` (no arguments) in the console. The log shows `Elevation: N monitors ... M known ...`. Run it again after 10 s: **known** grows. If `map ready no` or `PROVIDER FAILED` shows, report it.
- [ ] Point the camera at an uneven spot, run `ta.elev <lat> <lon>` with the lat/lon you get from **F9** (run it twice, a second apart). It prints the ArcGIS ground height and the rendered-terrain height. The two should be within about **1-3 m** of each other. A constant difference of 10 m or more means a height-datum mismatch: report both numbers (nothing is placed using ArcGIS elevation that is that far above the terrain: the app ignores it and warns once).
- [ ] Draw a **Garden / Park** (about 60 m) over bumpy ground. It follows the terrain like a thin green carpet: the green is visible everywhere, **no ground pokes through it**, and its trees stand on the ground. Same for a **Plaza** (paved with a kerb).
- [ ] Draw a **Building** on a slope: its base is at the lowest ground (a hidden foundation, no gap on the low side), and it is 30 m above that.
- [ ] Draw a **Road** across a bump: the ribbon climbs it (no tunnel through the hill).
- [ ] Place a 3D **model** on a slope or dune: it stands on the ground. Zoom out, fly away, come back: still on the ground. Save, reopen the project: still on the ground.
- [ ] Zoom far out and place a garden from there (coarse terrain), then zoom in: it is not buried when the fine terrain loads (it re-fits within a couple of seconds).
- [ ] If elevation never arrives (offline), everything behaves as before this fix (flat at the drawn height): nothing crashes.

### 10d. The city's own building is hidden under yours
- [ ] Fly to a spot with a real building in the Esri 3D buildings (the West Bay towers). Draw a **Building** component over it. After about half a second the city's building under your footprint **disappears**, so yours does not overlap it. Delete yours (or untick its eye): the city building returns.
- [ ] Gardens, roads and trees do **not** hide city buildings (only Buildings do).

### 10e. Optional extra 3D city layer: Settings > Map > **3D city layer** (off by default)
Esri's OpenStreetMap 3D Buildings (what you saw around the lagoon) are always on. Your site is an empty park, so there is nothing to show there; this lets you add a photoreal source on top. **Experimental: I cannot test the services themselves without your keys.**
- [ ] Open Settings > Map. **3D city layer** reads "None (OpenStreetMap buildings only)" and no extra fields show.
- [ ] Pick **Google Photorealistic 3D Tiles**: a **3D layer key** field appears (no URL field) and the help text mentions your own Google Maps Platform key, billing and Google's terms. Without a saved key nothing loads and nothing is contacted.
- [ ] Pick **3D Tiles (URL)** / **Esri scene layer (URL)** / **Esri integrated mesh (URL)**: a **3D layer URL** field appears, plus the key field. Type `http://example.com/t.json` and press Save: refused, "must start with https://". Type a URL with `?key=...` in it: refused, "type it in the key field". Type a clean `https://...` URL: saves.
- [ ] Open `Saved\Config\TwinArchitectUser.ini`: it has `CityLayerKind=...` and `CityLayerUrl=...` but **never the key**.
- [ ] (Only if you have a Google Maps Platform key with the Map Tiles API enabled; this can cost money on your Google account.) Pick Google, paste the key, Save. After a few seconds photoreal tiles appear over Doha, the OpenStreetMap building boxes are hidden (the tiles show buildings themselves) and the footer says "Photorealistic 3D Tiles © Google". Pick **None**: it goes back to normal.
- [ ] If the tiles do not draw, send me the Output Log lines containing `3D city layer` (they never contain your key). The first thing to try is a different material for the layer.

## 11. Round 3: the demo preset and the tower over the city (2026-12-05, 25 min)

Two things you asked for. Both are built and tested in code (183 automated tests pass); these steps check them in the real window.

**What the demo is.** A ready-made project, "**Doha Demo - City District**", with 724 components and 16 bundled 3D models, spread over the 50 km x 50 km box around the map centre (25.306, 51.5216), so a demonstration never starts on an empty map:
- a **city district** about 1 km x 1 km (16 blocks between 10 streets): apartment blocks, villas, office towers, a mosque, parks with fountains, pavilions, a canal and paths, plazas, shops, bus shelters, a bus, cars, street lights, trees, and your **AI twin tower** on the block with the two plazas;
- a **ring** of six neighbourhoods 1.5 - 5 km to the west and south-west, each with a ring street, villas, a park and (in some) a mosque;
- **far hubs** out to about 22 km: two business parks, three villages, a wind farm (6 turbines), a solar park and water towers.
Everything is made by the app's own component types plus 16 models generated by `Tools/MakeDemoModels.py` (no third-party assets, nothing licensed). **I read "50x50 sqkm" as a 50 km x 50 km box** and filled it the way a city is filled: dense in the middle, thinner outwards. If you meant 50 km2 (about 7 km x 7 km) tell me and I will compress it.

**Honest limit:** I placed everything from the map's coordinates and general knowledge of Doha, and could not look at the real map. I kept it west and south-west of the bay on purpose so nothing should stand in the sea, but the real city's streets and buildings are not the demo's: where they overlap you will see the demo's roads painted over real ones. If anything looks wrong (in the water, on a motorway, floating), send me a screenshot and the nearest label.

### 11a. It is in the project list
- [ ] Start the app (the first start installs the demo; the editor log shows `Demo installed: 16 models (16 new), project added.`). Click **Console** (top bar). A card **Doha Demo - City District** is in the list: **724 components**, "Twin · 22 floors". (If it is not there, open the in-game console with the backtick key and run `ta.demo`.)
- [ ] Open **My 3D models**: **16 models** are listed (Date Palm, Ghaf Tree, Street Lamp, Park Bench, Garden Pavilion, Courtyard Fountain, Cafe Kiosk, Neighbourhood Mosque, Family Villa, Apartment Block, Office Tower, Wind Turbine, Solar Array, City Bus, Water Tower, Bus Shelter), each with a thumbnail. You can place any of them yourself.

### 11b. Open it and look around
- [ ] Click the card (or run `ta.demo`). The camera flies to the district (about 950 m away, late-afternoon light). Within a few seconds it fills with buildings, roads, parks and trees. **It is not empty.** Note the time until the last things appear.
- [ ] Zoom in on a **park** (a green blob with a ring path): the fountain in the middle, two pavilions, benches, ghaf trees and palms stand **on the ground**, none floating or buried. The canal is a blue ribbon.
- [ ] Zoom in on a **street**: grey road with kerbs and dashes, street lights alternating sides, cars on the two wide streets, a bus.
- [ ] Look at the **office towers** (glass, set-backs and a red spire) and **apartment blocks** (window bands, balconies) from the side: they look like buildings, not boxes.
- [ ] **Placed components** (Components panel) lists them and scrolls smoothly. Click a row: the item glows in the map.
- [ ] Frame rate while orbiting the district: write down roughly what you see (smooth / a bit slow / slow). Performance is not tuned yet (BT-53), but I want the number.

### 11c. The AI tower hides the city's building under it
- [ ] The twin tower stands on the block just north-west of the middle (the pin **Signature Tower**). Under it there is **no leftover grey city building poking through** the podium: the Esri building that stood there is gone. (If the Esri map has no building at that spot there is nothing to see: also fine, then try the next step.)
- [ ] Fly to a place with a **real building** (the West Bay towers, for example). Click the ground right at its base (a plain click sets the **site pin**), then run `ta.build twin 18` (or **Build with AI**). After about half a second the city building under the new tower's footprint **disappears**.
- [ ] Click the bare map somewhere else and answer **Move** to "Move AI structure here?": the tower moves, the first spot's city building **comes back** and the new spot's goes.
- [ ] In the **AI Builder** panel press **Clear AI structure**: the tower goes and the city building under it returns.
- [ ] Draw a **Building** component next to the tower: its city building hides too, and the tower's stays hidden (both at once).

### 11d. The wide area (use the **Location** panel: type the latitude and longitude and press its go button)
Some places carry a small name sign (a pin you can read only when you are close). For each, fly there, then orbit low:
- [ ] **Old District** 25.3141, 51.5027: a neighbourhood with a ring street, villas, a park, a mosque.
- [ ] **West Estates** 25.3258, 51.4858.
- [ ] **Education Park** 25.3105, 51.4272: two office towers, three buildings, a plaza with a fountain and a pavilion.
- [ ] **Solar Park** 25.2566, 51.3825: six large solar arrays in a grid.
- [ ] **Wind Farm** 25.2252, 51.3427: six turbines in a staggered line (each 117 m tall).
- [ ] The far villages: **West village** 25.3329, 51.3030, **South village** 25.1982, 51.4421, **North Estates** 25.3913, 51.3974.
- [ ] At every place the structures **stand on the ground** (no floating, no burying) after a couple of seconds. Far places have only coarse terrain at first and re-fit when the finer terrain loads.
- [ ] Nothing is in the **sea** or on an obviously impossible spot. Write down any that is.
- [ ] Console: `ta.elev` prints `Elevation: N monitors (max 6000) ...` with N **below about 3,500** once you have visited the district, and nothing says `PROVIDER FAILED`.

### 11d2. Your own work and the reset
- [ ] In the demo, delete a few things and add a Garden, press Ctrl+S, close the app, start it again, open the demo from the Console: **your changes are kept** (the app never overwrites the demo on a normal start).
- [ ] Run `ta.demo reset`: the demo is back exactly as shipped (your Garden is gone). Run `ta.demo` after deleting the demo card in the Console: it comes back.
- [ ] Delete the demo from the Console: it stays deleted on the next start (the app only installs it once; `ta.demo` brings it back).

### 11e. Where the files are (for your information)
- `Content\Data\Demo\DohaDemo.tajson`: the preset project; `Content\Data\Demo\Models\*.glb`: the 16 models. Both are staged for packaged builds.
- `ta.demo.export` rewrites the preset file from the generator (`Source/TwinArchitect/Demo/TADemoPreset.cpp`) after a layout change; an automated test fails if the file and the generator ever disagree.
- Installed copies: `Saved\Projects\DE30A000-2026-1204-0D0A-000100000001.tajson` (the project) and `Saved\Models\demo*\` (the models).

## 12. Round 4: the AI Builder builds any model or scene (BT-121, 2026-12-05, 20 min)

Open **AI Builder**. At the top there is a new row **WHAT TO BUILD**: **Tower** (as before) and **Model / scene**.

### 12a. Without an AI key (the templates)
In **Settings > AI** choose **None** (or leave it with no key).
- [ ] Click **Model / scene**: the 12-form grid disappears, the hint now says "Describe what to build ..." and the selected button is tinted. Click **Tower**: everything is back.
- [ ] In Model mode type **a villa compound with palms** and press **Build with AI**. A villa appears on the site pin with 4 palms in a ring round it (about 22 m out). A toast says "Built 5 objects (0 custom models, 5 templates) - No AI selected, so the bundled templates were used." The camera frames them, the **map stays visible**.
- [ ] Every object stands on the ground, can be clicked (it highlights, the list row selects), moved and deleted, and **Ctrl+Z** undoes the move. Save (Ctrl+S), close, reopen the project: all of them are back.
- [ ] Try **3 benches**, **two palms**, **a mosque**, **a wind turbine**, **a bus**: each gives that many models (a plural word without a number gives 4).
- [ ] Type **something very abstract**: nothing is built and the toast lists the words that work (palm, ghaf, lamp, ...).
- [ ] Click the map first (the pin moves), then build: the objects go round the **new** pin.

### 12b. With an AI (Claude key in Settings > AI, or OpenAI, or MailSocket with an agent that answers `kind: model`)
- [ ] **a small garden pavilion with a round table and four stools** (no template named): the AI returns its own parts; a new entry appears in **My 3D models** (named by the AI) and one Model component is placed on the pin. It looks like what you asked for, not a plain box.
- [ ] **a villa compound with a guard house and palms**: a scene with templates plus at least one custom model. The toast says "(1 custom model, N templates)" and has **no** "templates were used" tail.
- [ ] Attach a **photo** with the existing **Building image** button and ask **build it like this photo**: the result follows the photo's shapes and colours (best effort).
- [ ] Press **Build with AI**, then **Cancel** while it works: the button returns, nothing is placed, and a late answer does not place anything afterwards.
- [ ] Settings > AI set to a provider **without** a key: the build still works from the templates and the toast says which key is missing.
- [ ] The Output Log shows `AI Provider [...]` and `AI scene '...': N placed`; a rejected answer logs `AI model reply rejected (attempt 1): ...` and the second attempt follows.

### 12c. Limits (nothing here may hang or crash)
- [ ] Ask for something huge ("a skyscraper made of 500 floors, each a separate box"): you get a model or a polite error, never a freeze; the toast says "too detailed" or builds a smaller version.
- [ ] Open **My 3D models**: generated models are listed like imported ones and can be placed again or deleted.

Not verifiable without you: how good the AI's custom models look, how fast the answer is, the MailSocket agent's behaviour (it has to know `kind: model`, see `docs/AI_PROTOCOL.md` section 4b), and the camera framing.

## 13. Round 5: the flood simulation (BT-78, BT-79, BT-82, 2026-12-05, 15 min)

Everything here is a SIMULATION on real West Bay data (OpenStreetMap). The panel says so.

1. Open the map, wait until the city has loaded, press **F6** (or type `ta.sim start`). A card opens top-right: Flood simulation, "SIMULATION - not an official alert", a clock and numbers.
2. If it says *Terrain is an estimate*, wait a few seconds: the map's elevation loads and the note goes away by itself (log: "real elevation arrived").
3. Press **Play**. The storm runs 180 minutes in about 30 seconds at the default speed. Check:
   - blue water appears on low ground (light, medium and deep blue by depth);
   - flooded buildings turn amber, orange or red;
   - closed roads turn red; amber detour lines appear and small white cars drive them (`ta.sim cars off` hides the cars);
   - the Rain, Deepest water, Flooded land, Buildings affected, Roads closed and Trips lines change as time goes on;
   - the weather turns rainy and foggier while it runs (heavier at the 60 mm/h peak) and your own weather comes back after **Restart** or **Close**.
4. **Speed** cycles 3 / 6 / 12 / 30 minutes per second. **Restart** clears the water. **Close** (or F6) hides everything.
5. Pick a weather yourself while the storm runs: the storm lets go of the weather.
6. `ta.sim status` prints one line with the numbers; `ta.sim seek 90` jumps to minute 90.

Known limits to tell me about: water height against the real terrain (it uses the map elevation, shifted so the lowest point is sea level), the water looks opaque (no translucent material yet), the flood grid is about 160 m cells (the map elevation can only be watched for a few thousand points).

## 14. Round 6: agency briefs and Disseminate (BT-84, BT-89, 2026-12-05, 10 min)

SIMULATION on real data; the six agencies are real, nothing is sent to any agency system.

1. Run the flood simulation (section 13) to the end, or at least past minute 60.
2. Press **Decide** in the Flood simulation card (or F8, section 17), then **Disseminate** in the Decide card (or type `ta.sim disseminate`). A dialog lists the six agencies, the run, the MailSocket app and the "SIMULATION - not an official alert" line. Nothing happens before you press **Send to 6 agencies**; **Cancel** does nothing.
3. After Send: a toast says "Disseminated to 6/6 agencies" (or "4/6 sent - 2 failed", then `ta.sim retry` re-sends only the failed ones). With no MailSocket token the toast says the briefs were saved only.
4. Open `Saved/Exports/Flood_<project>_<run>/`: per agency a `.json` and a readable `.md`, plus `summary.csv` and `run.json`. Every file carries the SIMULATION line.
5. In the MailSocket dashboard's **Apps** tab the request log shows six `agency-brief` requests from `twinarchitect` (answered by the responder session), each a text starting `TA-FLOOD-BRIEF <run> agency=<id> severity=<LEVEL>`. With no responder running they end as `NO_AGENT_AVAILABLE` after 30 s and the cards show FAILED with that reason.
6. MME and MCIT are drafts (their definitions and the severity limits are in `Content/Data/Twin/agencies.json` for you to review).

Not built yet: the Decide step cards in the UI, the agency dashboards, `map.png` in the export, an "Open folder" button on the toast.

## 15. Round 7: the Flood insights drawer (BT-83, 2026-12-06, 10 min)

SIMULATION on real data. Run the storm (F6) to the end, or at least past minute 60.

1. Press **F7**, press **Insights** in the Flood simulation card, or type `ta.sim insights`. The drawer slides in from the right and replaces the card. It says "SIMULATION - not an official alert". **Esc**, the x button or F7 closes it and the card comes back.
2. The four tab chips show live counts: Buildings, Roads, Facilities, Sensors.
3. **Buildings:** a proportional bar by depth band (< 0.3 m, 0.3-0.8 m, 0.8-1.5 m, > 1.5 m), chips with counts and distribution bars. Press a chip: only the buildings of that band stay tinted on the map and the camera frames them (at least 300 m wide). The hint reads "Showing 0.8-1.5 m · 82 buildings - Show all on map". Press the chip again, or **Show all on map**, to clear.
4. **Roads:** closed links by Major / Secondary / Local. Press a group: those links stay red, the other closed links dim to about 25 %, and the camera frames them.
5. **Facilities:** every real facility, deepest first, with SAFE or its depth. Press a row: the camera flies there.
6. **Sensors:** breached / online (all readings are simulated); press a row to fly to its pin position.
7. Press play while the drawer is open: the numbers move and an active filter stays applied to the new minute. Restart clears the filter.
8. A snapshot line sits under every tab (peak depth, flooded land, roads closed, reroutes).

Not built yet: round donut charts (a proportional bar stands in), depth labels on the isolated buildings (BT-81), the round floating pie button and the HUD's "opening the Dashboard or Chat closes the drawer" rule, the 0.3 s animated count sweep.

## 16. Round 8: depth labels and focus (BT-81, BT-88, 2026-12-06, 10 min)

SIMULATION on real data. Run the storm (F6) past minute 60.

**Depth labels**
1. Press **Labels: Off** in the Flood simulation card (or `ta.sim labels on`). White pills like "1.2 m" appear over the flooded buildings, deepest first.
2. Orbit and zoom: at most 60 labels, none overlapping, none beyond 6 km; the labels follow the camera and follow the water as the storm plays.
3. Open the insights drawer (F7), Buildings tab, press a depth band: only that set is labelled, even with Labels off, and the camera frames it.

**Focus**
4. Insights drawer, Facilities tab: press a row. The camera flies there at the fixed -35 degree pitch, a yellow pole pulses at the spot, a yellow name label appears and a toast says "Focused <name> - Esc to clear". Same for a Sensors row.
5. Type `ta.focus building <id>` with an id from `Content/Data/Twin/westbay_buildings.geojson` (for example the id of a building the Civil Defense brief lists): the camera frames it, a yellow wireframe volume stands on it, its footprint is tinted in its flood band colour (blue accent when dry) and its name or "Building #<id>" floats above.
6. `ta.focus link <n>` (any link number from 0): the road link turns yellow and pulses to twice its width for 1.5 s.
7. Focus something else: only one focus exists at a time. **Esc** clears the focus (a second Esc closes the drawer). `ta.focus clear` also clears it. Closing the simulation (F6) clears it too.

Not built yet: clicking a twin building or an empty map spot to focus or clear, focus from the agency lists (they have no UI yet), the 15 % translucent fill of the volume (wireframe only, no translucent material), and labels at the roof for the closest-to-camera case.

## 17. Round 9: the Decide step (BT-85, 2026-12-06, 10 min)

SIMULATION on real data. Run the storm (F6) past minute 60.

1. Press **Decide** in the Flood simulation card, press **F8**, or type `ta.sim decide`. The storm pauses where it is (the map behind shows the flood as it stands), the Flood simulation card hides and the Decide card slides in. Esc, the x button or F8 closes it; the card comes back.
2. Top to bottom: the SIMULATION label, the one-line intro, "DECISION KPIS" with the run label, **BUILDINGS BY FLOOD DEPTH** (a proportional bar, "N EXPOSED" and the four depth bands with counts), four KPI bars (peak depth, area flooded, roads closed with reroutes, sensors breached n/N).
3. **CROSS-DEPARTMENT INSIGHTS**: one card per agency (six), each with a left stripe and a chip in the severity colour (CRITICAL red, HIGH amber, MEDIUM yellow, NORMAL green), its action line, three KPI tiles and a status line. MME and MCIT say DRAFT.
4. Before sending, every card says READY. Press **Disseminate**: the confirm dialog opens (section 14). After Send, the status lines turn QUEUED / SENDING / SENT (or FAILED with the reason, or SAVED when the mailbox is not configured) as the messages go out.
5. F7 (insights) closes Decide and Decide closes insights; they never show together.

Dropped on purpose: the "OPTICS 2-D" chip (nobody knows what it means). Not built yet: the donut chart (a proportional bar stands in), and the map freezing at the LAST storm step (it freezes at the minute you are at, so you can decide at any point).

## 18. Round 10: the six agency dashboards (BT-86, BT-87, 2026-12-06, 10 min)

SIMULATION on real data. Run the storm (F6) past minute 60, then open Decide (F8).

1. On any agency card press **Open dashboard →** (or type `ta.sim dashboard civil_defense`; ids: `civil_defense`, `traffic_police`, `ashghal_drainage`, `iccc`, `mme`, `mcit`). A centred card opens over a dimmed scene with the agency name, the SIMULATION banner, "<action> · <run>", four KPI tiles, scrollable sections, and the disclaimer footer. Esc or the x closes it.
2. **Civil Defense:** most exposed high-rise buildings (rescue priority, top 8 by height, depth badge red over 1.5 m, amber otherwise) and schools and civil-defense stations (SAFE green or a depth).
3. **Traffic Police:** closed road links by class (red badge for major roads, amber for the rest; the counts add up to the links closed) and the police asset. The West Bay data has NO police station, so the section says so instead of inventing one.
4. **Drainage (Ashghal):** lowest ponding points (deepest first, nearest real road name, cell area) and pumping stations.
5. **ICCC:** breached gauges and AGENCY STATUS (one row per agency with QUEUED / SENDING / SENT / FAILED once you have pressed Disseminate; empty before).
6. **MME (draft):** affected public facilities and buildings needing inspection (over 0.8 m, deepest first). **MCIT (draft):** every sensor Online or Breached, and the public alert channel (nothing is set up; nothing is ever published automatically). MME and MCIT say DRAFT in the title and the footer.
7. Press a row: the dashboard closes and the map flies there and highlights it (buildings, facilities, sensors, ponding spots). A road-class row highlights that road group (same as the insights Roads tab). Rows without a position do nothing.

Not built yet: parks and plazas in the MME list (the data has none), the time each gauge breached, ponding clusters (the cells are about 160 m, so each deep cell is one point), an export of the dashboard view.

## 19. Round 11: building intelligence (BT-90, 2026-12-06, 10 min)

REAL data only (OpenStreetMap buildings in West Bay). Needs the map loaded; no simulation needed.

1. Press **F9** (or type `ta.intel open`). A full-screen layout opens: top bar (**← Console**, "West Bay · building intelligence", **Color by**, **Reset**), a left panel CADASTRAL OVERVIEW, a right panel BUILDING DATA and a legend bar at the bottom. Every building on the map is drawn in the colour of the current mode. Esc or ← Console closes it.
2. **Color by** cycles Land use, Height band, Floors, Footprint area, Height source; the legend bar follows it.
3. Left panel: tiles (buildings, facilities, named), then land use, footprint area and height source rows (label, count, coloured bar). Right panel: tiles (share of buildings whose height is in the data, average height including estimates), height bands, floors, and the critical facilities list (real names). Groups that rest on estimates say "EST n".
4. Press a row: those buildings keep their colour and every other building turns dark navy. Press the same row again to clear. **Ctrl** + row adds to the selection. A row with no buildings is disabled.
5. Press a facility: the camera flies there. **Reset** clears the isolation, goes back to Land use and flies to the overview.
6. `ta.intel info <building id>` prints the info card lines (id, name, land use, height and floors flagged EST when estimated, footprint). `ta.intel colorby height`, `ta.intel select landuse 0`, `ta.intel clear` also work.

SYN = SYNTHETIC demo values (you asked for them): **Approval status** (Approved 60 %, Pending 20 %, Under review 15 %, Rejected 5 %), **Master plan zone** (Zone A to D, a quarter each) and **BIM** (41 % have it). No real data has these, so they are made up from the building id (the same building always gets the same value) and tagged SYN on the screen: a SYN chip in the top bar, "SYN" on each of the three group headings, "HAVE BIM (SYN)" on the tile and SYN on the info lines. Colour by now also offers Approval status, Master plan zone and BIM (8 modes); `ta.intel colorby approval|zone|bim`. The BIM group sits in the right panel: press "Has BIM" to isolate the BIM buildings.

Not built yet: hover preview of an isolation, clicking a building on the map for the info card, the Dashboard-button entry (use F9), a measured frame rate with all 3,037 buildings drawn (they sit 0.5 m above the city's own buildings; heights come from the map elevation and are re-prepared as it loads, so tell me if they float or sink).

## 20. Round 12: Console home and the flood template (BT-91, BT-92, 2026-12-06, 10 min)

1. Open the Console (the Projects button in the HUD). Under the header you now see a dark **hero card**: "DIGITAL TWIN", "Digital Twin Builder", the one-line description and **Start building →** (opens the same New project row as + New project).
2. **Status chips** under the hero: System (Operational / Operational with no AI provider / Degraded when the map is not ready), Active twins (projects located inside a twin data area, for example West Bay, out of all projects), Live layers (layers on in your most recently edited project), Alerts (unread) and the local time at that project's location, for example "UTC+3 15:13".
3. **Four capability cards:** Twin Builder (new project), Use Case Designer (opens the flood template), Semantic Mapper (greyed out, coming soon), Simulation Engine (opens the flood template).
4. **Alerts bell** in the header with a red badge. Run the flood storm (F6) to the end and press Disseminate: when you open the Console again the badge shows the new alerts ("Flood simulation finished: ...", "Disseminated to 6/6 agencies (SIMULATION)"). Press the bell: the list shows the latest 20 (newest first) and the badge clears; click one to open its project.
5. **Search** (now "Search projects, layers and assets"): type a project name, a layer that is on in a project (for example "traffic") or a model / component name: the grid shows only the projects that match.
6. **New from template** (header) or the Simulation Engine card: creates a copy of "Doha flood resilience" (a new project each time, never overwriting anything) and opens it: West Bay, camera 40 degrees down from 3.2 km, weather Rainy, satellite + 3D buildings + roads + traffic signals + street lights on. Then press F6 to run the storm.
7. A missing or invalid template gives one toast with the reason and creates nothing.

Not built yet: the top-bar menu button and user chip, grouped search results (projects / layers / models in separate lists; the grid is filtered instead), the hero background image, the "NATIONAL DIGITAL TWIN" eyebrow wording (I used "DIGITAL TWIN" until you confirm), the shared-model progress toasts ("Preparing <model>", "Loading N shared model(s)"). The template does not carry a use case, sensors, a trigger rule or a scenario: the project file has no place for them yet, the simulation has its own built-in storm, sensors and rules (F6).

## 21. Round 13: the flood use-case wizard and sensor pins (BT-70, BT-71, BT-73, 2026-12-06, 15 min)

All sensor values are SIMULATED (there is no real feed). Needs the map loaded.

1. Open the Console, press **New from template** (or the Simulation Engine card). The project opens and the **step card** appears at the top right: "Build" (the West Bay scene text) and **View IoT sensors →**. (`ta.flow open` brings it back at any time; the × closes the card but keeps the pins; − collapses it to its title.)
2. **View sensors:** five rows, each with a coloured dot, its name, its live value and [ON]/[off]: three water-level sensors named after real places (for example "Water level @ <hospital>") and two rain gauges. Press a row to switch it on: the camera flies to it (1.2 s, keeping heading and pitch), a coloured round pin with a white rim and a pole appears with a short pulse ring, a label with its name and live value floats above it, and a toast says "<name> sensor online.". The counter reads "IOT SENSORS n/5". Switching off removes the pin. **Configure use case →** stays grey until one sensor is on.
3. **Configure:** USE CASE (Flood resilience), WATCH (the water-level sensors; the ones that are off say "(off)" and cannot be picked), TRIGGER THRESHOLD "≥ 18 cm in 30 min" with an **Edit** button (threshold in cm and window in minutes, Apply / Cancel; an invalid value shows the reason in red and nothing changes), ON TRIGGER, and the **LIVE TRIGGER WATCH** box: the rise over the window ("+13 cm / 30 min"), a bar that fills from amber to red, and the status ("watching the live gauge…", then "threshold breached — ready to run"). With no water-level sensor on it says "Switch on the watched sensor to arm the trigger".
4. The live storm clock starts calm and runs 1 storm minute per second; `ta.flow speed 10|30|60` makes it faster. When the watched sensor rises by the threshold inside the window, the status flips, the pin turns red and pulses slowly, a toast says it is ready, and **Run simulation →** turns blue. Editing the threshold restarts the watch.
5. **Run simulation →** starts the flood simulation (the F6 card takes over, the wizard card hides, the pins and labels stay). Closing the simulation card and pressing `ta.flow next` goes on to Decide. `ta.flow back`, `ta.flow reset`, `ta.flow status`.
6. Close the project and open it again from the Console: the wizard resumes at the step you left (a finished run resumes at Configure) with the same sensors on; the breach is not remembered, the watch starts again.

Not built yet: the hover tooltip on a pin (the label always shows the live value), labels that scale with distance, an offshore tide gauge, Ctrl+Z for the threshold edit, the "Demo speed" and "Arm storm scenario" toggles in Settings > Developer (use `ta.flow speed`), the link to the Use Case Designer, the card closing when you open Dashboard or Chat, and the use case being saved inside the project file (it is a small file in Saved/UseCase). The five sensors are real places from the data, not the "Corniche gauge" of the video.

## 22. gis3: Twin operations - the whole demo, start to finish (BT-93, 2026-12-06, 30 min)

One path through everything G3 has, in the order you would show it. Sections 13 to 21 above hold the details of each step; this is the single script. Everything is a SIMULATION on real West Bay data (OpenStreetMap); the app says so on every card.

| # | Do this | You should see |
|---|---|---|
| 1 | Open the Console. | Hero "Digital Twin Builder", five status chips, four capability cards, the alerts bell, your project grid. |
| 2 | Press **New from template**. | A project "Doha flood resilience" opens: West Bay, 40 degrees down at 3.2 km, rainy sky, roads, signals and street lights on. The step card "Build" appears at the top right. |
| 3 | Press **View IoT sensors →**. | "View sensors" with five rows, all "–" and off; "IOT SENSORS 0/5"; the next button is grey. |
| 4 | Press each of the five rows. | Per sensor: the camera flies there, a coloured pin pulses in, a label shows its live value, a toast says "<name> sensor online.". Counter reaches 5/5. |
| 5 | Press **Configure use case →**. | "Configure": watched sensor, "≥ 18 cm in 30 min", a bar at 0, "watching the live gauge…", the Run button grey. |
| 6 | Type `ta.flow speed 30`, wait about 20 s. | The bar fills amber to red, the status turns to "threshold breached — ready to run", the watched pin turns red and pulses, a toast, the Run button turns blue. (Try **Edit**, set 25 / 30, Apply: the watch restarts.) |
| 7 | Press **Run simulation →**. | The Flood simulation card (F6) takes over and the storm plays: blue water on low ground, flooded buildings amber to red, closed roads red, amber detours with cars, the sky turns rainy and foggier. Numbers move in the card. |
| 8 | Press **Speed**, then **Labels: Off** (turn on). | Faster clock; white depth pills "1.2 m" over the flooded buildings, no overlaps. `ta.sim seek 90` jumps to minute 90. |
| 9 | Press **Insights** (or F7). | The drawer: Buildings / Roads / Facilities / Sensors with counts. Press a depth band: only those buildings stay tinted, labelled, camera frames them. **Show all on map**. Roads tab: press a class (others dim). Facilities / Sensors: press a row, the camera flies there with a yellow pole and name. Esc closes. |
| 10 | Press **Decide** (or F8). | The storm pauses. Buildings by depth, four KPI bars, six agency cards with severity stripes (MME and MCIT say DRAFT), all READY. |
| 11 | On Civil Defense press **Open dashboard →**; press the first building; Esc. On Traffic Police open the dashboard, press a road class. | Dashboards with the SIMULATION banner; a row flies to the building with a yellow volume and its name; the road class highlights; Traffic Police says there is no police station in the data. |
| 12 | Press **Disseminate**, then **Send to 6 agencies**. | The confirm dialog first (nothing happens before Send). Then the cards go QUEUED, SENDING, SENT and a toast "Disseminated to 6/6 agencies". Open `Saved/Exports/Flood_<project>_<run>`: 6 json, 6 md, summary.csv, run.json. In the app mailbox: six `TA-FLOOD-BRIEF` text messages (with a MailSocket token; without one the cards say SAVED). |
| 13 | Close Decide (Esc). Press **F9**. | Building intelligence: all 3,037 buildings coloured; left and right panels. |
| 14 | Press **Color by** eight times; press a row; Ctrl + another row; the BIM row; **Reset**. | Eight modes (Land use, Height, Floors, Footprint, Height source, Approval, Zone, BIM; SYN on the three synthetic ones); isolation turns the rest dark navy; Reset clears it and flies to the overview. |
| 15 | Esc, then open the Console again. | The alerts bell shows the new alerts ("Flood simulation finished...", "Disseminated to 6/6 agencies (SIMULATION)"); press one: it opens its project. Search "traffic": the template project is found by its layer. |
| 16 | Close and reopen the project from the Console. | The wizard resumes where you left it (a finished run resumes at Configure), sensors still on. |

**Automation:** `TwinArchitect.Gis3.Flow` runs steps 1 to 14 headless on the real data (template, wizard, breach, storm, impact, insights, briefs, export, building intelligence) and asserts the numbers agree from one stage to the next (for example, buildings affected is the same in the impact analysis, the insights, the Decide breakdown and the Civil Defense brief). `Tools/RunTests.ps1` runs it with the rest: 255 tests, all green.

**Performance (measured headless in the editor on this PC; the in-game frame rate needs your PIE run):**

| What | Result | Target |
|---|---|---|
| Whole 180-minute storm (38 x 38 grid, 3,037 buildings, 11,290 road links) | 0.11 s | 3 s |
| One frame of the simulation while playing (30 min/s) | 2.0 ms average (spikes of 70 ms when the first road closes and at the end of the storm) | under 6 ms average |
| Insights model / six briefs / Decide model | 4 ms / 4 ms / 4 ms | under 50 ms |
| Export of six briefs (files + messages, fake sender) | 8 ms | - |
| Depth-label declutter, 3,000 candidates | 0.3 ms | under 16 ms |
| Start the simulation / open the wizard / open building intelligence (data load) | 0.17 s each | - |

What I fixed because of these numbers: the driver first cost 14 ms a frame (spikes of 66 ms); the heavy refresh is now at most 5 times a second and detours are recomputed only when the closed roads change by 5 percent, so it averages 2 ms.

Please record from PIE: the frame rate (`stat unit`, `stat fps`) at 1080p during step 7 with labels on, and in step 13 (all buildings coloured). Targets: 50 fps or more in both. If building intelligence is slow, tell me: the 3,037 coloured buildings are one mesh per colour and can be simplified.

**Regression of the earlier features:** this work added no project schema (the flood use case is a small file in `Saved/UseCase`), so old projects load as before; the template and the Console tests load and copy projects of schema 1. Please still run the checks of sections 1 to 12 (AI Builder, facade, components, time and weather, layers, save and load).

**Still open in G3** (listed on the board): BT-77 and BT-80 (now in Review, section 23), BT-68 (per-building twin layer, partly covered by building intelligence), BT-75 (the donut and bar chart widgets; bars and proportional bars stand in), BT-74 (superseded by G2), BT-115 (IFC link, G2).

## 23. Round 14: translucent smooth water, rainfall slider, scrubber, map legend (BT-77, BT-80, 2026-12-06, 10 min)

SIMULATION on real data. Start the simulation (F6) with the map loaded.

1. **Water:** press Play. The water is now see-through (you can see the street and the ground under it) in three blues by depth, and it spreads smoothly between simulated minutes instead of jumping a minute at a time. Water under 5 cm is not drawn.
2. **Card:** under the title there is the intro text, the storm clock with a **scrubber**, the **RAINFALL SCENARIO** slider, the **BUILDING IMPACT (WATER DEPTH)** legend (amber, orange, red) and the live numbers (now with Elapsed hours such as "0.25 h" and the Corniche state Open / Closed / No data).
3. **Scrubber:** drag it: the storm jumps to that minute (water, buildings, roads, numbers follow; it keeps playing if it was playing). Let the storm play: the scrubber follows the clock.
4. **Rainfall slider:** it shows the total rain of the storm in mm (the data's own storm is about 66 mm, "×1.00") and goes from 25 to 300 mm. Drag it: the mm value changes at once. Let go: about 0.3 s later the storm re-runs from minute 0 with that much rain (same shape), the chip shows the new multiplier (for example "×2.27" at 150 mm), the insights filter is cleared and it keeps playing if it was playing. Try 300 mm: much deeper water. `ta.sim rain 150` does the same from the console.
5. **Map legend** (bottom left): press "Map legend ▾": water depth ramp, building bands, closed road, reroute, sensor colours (rain gauge, water level, breached) and **Show reroutes: on/off**, which hides or shows the amber detour lines and the cars (`ta.sim reroutes off`).
6. **Insights button** (bottom right, above the chat button): appears while the simulation is on and opens the insights drawer (same as F7).
7. The card's **Decide** button is the "Disseminate →" step of the spec (Disseminate itself is inside the Decide card).

Differences from the cards: the rainfall is shown against the data's own 66 mm storm (the "150 mm" of the video is not this storm), the speeds are 3 / 6 / 12 / 30 minutes per second (not 1x / 2x / 4x), the water is rebuilt about 4 times a second from the interpolated depths (not a per-vertex update; fine for the 38 x 38 grid), no ripple texture or wetness link on the water, no "Loading flood step n / 13" line (a whole storm computes in about 0.1 s), and the pie icon on the Insights button is the word "Insights".

## 24. Round 15: chart widgets, designer link, per-building twin layer (BT-75, BT-74, BT-68, 2026-12-06, 10 min)

**Charts (BT-75).** Type `ta.ChartGallery` in the console: one screen with every chart on sample data (a donut, bars, two stat tiles, a KPI bar, four filter chips, a stat row). Check: the donut ring sweeps in over about 0.3 s; hovering a segment thickens it; clicking a segment keeps its colour and dims the others, clicking it again clears; the centre shows "1,730" and "buildings"; bars show the value above and the label below, click selects (the others dim); chips toggle blue when clicked; numbers have thousands separators. Run the command again to close it. These widgets are not yet used by the insights drawer or the intelligence screen (they still use their proportional bars); the gallery is where to judge them.

**Designer link (BT-74).** The Use Case Designer (G2) does not exist yet, so there is nothing to click: the wizard's Configure card still says "Set in the Use Case Designer (not built yet)". The wizard side is built and tested with a fake designer: when a designer registers, the card shows "Open in Use Case Designer"; trigger edits from the designer update the threshold chip and reset the meter; closing the designer brings the card back; the back label is "← Back to flood workflow". Nothing to test in PIE except that the Configure card is unchanged.

**Per-building twin layer (BT-68).** Engineering is in and tested headless (mapping of 1,000 buildings to chunks of 256, id and triangle both ways, isolate/dim, highlight, tint, reset, recolour without rebuilding geometry, 20,000 buildings recoloured in under a millisecond of state work). The ArcGIS spike answer: we draw our own extrusions (the plugin's building layer is not touched). The material `M_TA_TwinBuilding` (vertex colour) was created by `Tools/CreateTwinBuildingMaterial.py`. What is NOT wired yet: nothing in the app builds the layer or switches twin mode on, so there is no PIE step beyond `ta.twin info` (prints "no layer" style status). Still to verify in PIE when it is wired: 60 fps with the whole city, building alignment within 2 m of the city's own buildings, hover outline (not built).

## 25. Round 16: floors, outline, lines, quality, shortcuts, glass tokens, gizmo maths (BT-130, BT-126, BT-129, BT-131, BT-132, BT-134, BT-125, BT-128, 2026-12-06, 15 min)

1. **Floors (BT-130):** build the default twin. With a building on the map press **Page Up**: floor 1 lights and its plan shows beside it; Page Up again goes up, Page Down goes down (it stops at the first and last floor; with no floor chosen Page Down picks the top floor). Esc clears the floor. `StepFloor` also works with the facade opacity at any level. Not built: an on-screen floor list with buttons, and the roof-cut slider.
2. **Outline (BT-126):** hover a floor: thin pale outline. Select a floor, a placed model or a component: strong amber outline. Deselect: it goes. The outline is a post-process material (`M_TA_Outline`, created by `Tools/CreateOutlineMaterial.py`, attached to the environment's post-process volume) that has not been seen on screen yet: tell me if there is no outline, or if it is too thin or thick (the edge width is about 2 px at 1080p). Hover outline for models and area components is not wired yet (only floors); selection works for floors, models, components and point instances (a selected point layer outlines all its instances, not one).
3. **Drawn lines (BT-129):** draw a road, a waterway and a path across a slope or dune: they now ride 0.6 m above the points, so they should no longer sink into the terrain tiles. Tell me if one still disappears. Not built: the live preview while drawing, distance and area readouts, note pins, label declutter. The far-away widening of lines exists as a rule (`VisibleWidthM`) but is not yet re-applied when you zoom.
4. **Quality (BT-131):** type `ta.quality 0`, `1`, `2`, `3` (Low, Medium, High, Cinematic): the engine's own shadow, post-process, anti-aliasing, view distance, GI, reflection and effects groups and the screen percentage change. `ta.quality` alone prints the current level. Noon washed-out look, exposure and sky tuning: not changed in this round; please compare noon, evening and night at level 2 and 3 and tell me what looks off.
5. **Shortcuts (BT-132):** press **F1**: a card lists every shortcut (General, Edit, Building, Flood simulation, Camera). F1 or Esc closes it. The plain-words status line text exists (`FTAShortcuts::HintFor`) but is not on screen yet; the guided tour, bottom toolbar, context bar and thumbnail gallery are not built (they need your choice of toolbar layout).
6. **Glass look (BT-134):** the colour tokens (dark glass, text, muted, accent, status colours) are in `UI/TAGlassTheme.h` and tested for 4.5:1 text contrast (white text on glass even over a white map). Only the map legend, the chart widgets and the F1 card use them so far; the rest of the app is still the old look, and there is no real background blur yet.
7. **Gizmo (BT-125):** nothing visible yet. The maths and tool keys (W move, E rotate, R scale, Q hand, Ctrl snaps to 1 m / 15 degrees / 10 percent, Shift fine, constant screen size) are tested; the drawn arrows and rings and their wiring into selection are not built.
8. **3D buildings (BT-128):** unchanged this round; the diagnosis tools from the earlier round are in. In West Bay run `ta.buildings` and tell me whether the real towers show, and send me the printed line if they do not.

## 26. Demo scene from the real map (BT-127, 2026-12-06, 10 min)

Scope: the DISTRICT only (owner decision 2026-12-06), data from OpenStreetMap only (no ArcGIS credits spent). The old layout (invented grid of blocks, ring of neighbourhoods, far hubs across 50 km) is gone.

1. **Regenerate the project:** run `ta.demo.export` (or `TA_DEMO_WRITE=1` with the `TwinArchitect.Demo.CommittedFile` test), then `ta.demo` with reset so the Console shows the new demo (a reset discards edits to the old demo project). The Console card shows about 576 components.
2. **Open "Doha Demo - City District":** the camera looks at the twin towers on the free plot nearest the district centre (West Bay, between the real streets and the real shoreline).
3. **Check by eye:** (a) nothing stands in the sea or on the beach; the district stops at the real shoreline; (b) villas, apartments and towers sit beside the real streets and face them, with irregular gaps, not in rows of equal squares; (c) palms, trees and lamps line the streets, none on the carriageway; (d) 8 parks have their real outlines with trees, benches and (in the bigger ones) a fountain, pavilion, kiosk and a path; (e) nothing is on top of an existing real building; (f) a few plazas with fountains, 2 mosques, 2 water towers, 3 wind turbines and a solar field stand on empty land; (g) cars and 2 buses are on main roads.
4. **Tell me:** any object in water, on a road or on a real building (send its name); whether the district feels too sparse or too crowded; whether "nothing on the beach" needs a bigger margin. Edge case: the coastline side test (land on the left of each OSM coast way) is verified on the real data by tests, but a tiny islet or marina could still be wrong.
5. **Data refresh (developers):** `python Tools/FetchDemoDistrict.py` rewrites `Content/Data/Demo/district_source.json` (OSM coast / water / parks via Overpass, roads and footprints from `Content/Data/Twin`); then regenerate as in step 1. Attribution: (c) OpenStreetMap contributors, ODbL.
6. **Not done:** the elevation-ground check of the sea (the coastline decides, the ArcGIS elevation service is not asked), and the district is one area: other places have no demo.

## 27. gis2 engineering (BT-95..BT-116, 2026-12-06, 10 min)

Most of gis2 is logic with automated tests; the designer and mapper SCREENS and the 3D IFC model are not built yet, so there is little to click. What you can check:

1. **IFC probe (BT-106):** open the console and run `ta.ifc.probe D:/GISProject/SampleData/ifc/ifc4_Infra-Landscaping.ifc`. Expect one line like `IFC probe: schema=IFC4 elements=111 categories=... tris=20190 parse=...s mesh=...s mem=...MB site=none`. Run it on `D:/GISProject/TwinArchitect/Tests/Data/ifc/wall-with-opening-and-window.ifc` (site=24.4667,54.4167: a geolocated sample) and on `C:/Windows/win.ini` (expect `IFC probe failed: Choose an IFC file (.ifc).`). Nothing is drawn: there is no 3D actor yet. If you have a real large IFC (20 to 50 MB), run it and send me the line: that is the one measurement I could not take.
2. **Schema v3 (BT-95):** open an old project, save it, open the `.tajson` in a text editor: `"schemaVersion": 3` with `useCases`, `workOrders`, `semantic` present. The log has one line `Migrated project schema 1 -> 3 (<name>)` on the first load. The Console's demo project was regenerated (schema 3).
3. **Rule engine, blueprints, actions (BT-96, 101, 103, 105):** run `TwinArchitect.Rules`, `TwinArchitect.Designer` and `TwinArchitect.Schema` in the Automation window. The flood rule of the video runs headless (`Rules.FloodEarlyWarningHeadless`: one fire, conditions pass, four actions). The seven blueprints are in `Content/Data/UseCases/blueprints/*.json`: the six besides Flood Early Warning are MY drafts with placeholder thresholds ("default - tune for your city"): please review them.
4. **Semantic Mapper (BT-108..BT-115):** `TwinArchitect.Ifc` and `TwinArchitect.Semantic` cover import, ontology, auto-tagging, metadata editing, the relationships graph layout, the viewer model, Ask AI context and the link to the twin, on real public samples.

**Not built (needs your decision or more work):** the Use Case Designer and Semantic Mapper widgets (full-screen pages, tabs, drag and drop, charts), the Load IFC dialog, the 3D IFC viewer actor, an engine owned by the running app (so nothing evaluates rules while you play yet), the Ask AI chat panel and its provider hook, the guided "Place in twin" click flow. Their logic is tested; the screens are the next step.

## 28. gis2 screens: Use Case Designer and Semantic Mapper (BT-97..BT-115, 2026-12-06, 20 min)

Open them from the console (`~`): **`ta.designer`** and **`ta.mapper`**. The Console's "Semantic Mapper" card now opens the mapper; the flood wizard's "Open in Use Case Designer" button opens the designer. Rules run on a simulated clock; two demo commands: `ta.rules.speed 30` (30 simulated seconds per real second) and `ta.rules.surge` (pushes the flood feeds over their thresholds); `ta.rules.list` prints the use cases.

**Use Case Designer (Build tab)**
1. Click **Flood Early Warning** in URBAN BLUEPRINTS: the centre shows WHEN (water-level sensor rises above 18 cm), IF (OR: tide gauge above 1.8 m, forecast above 60 % rain), THEN (4 actions); the header says "7 blocks".
2. Change the threshold, add / remove a condition (click the OR to switch to AND), add an action from ADD BUILDING BLOCKS, reorder with up / down, expand an action's fields. Typing a team name is fine; an e-mail address or phone number is refused.
3. **Test run** (use the two small toggles next to it for "conditions pass / fail" and "dry run only / with simulation"): the TEST lines appear under TEST & ACTIVITY, nothing is posted anywhere.
4. **Deploy**: toast `"Flood Early Warning" deployed to West Bay District - Doha - now monitoring`, the chip turns Deployed, the blueprint gets LIVE, the button becomes Undeploy. Edit something: the bar "Changes not deployed - Redeploy" appears (Redeploy or Revert to deployed).
5. Press **Deploy & Monitor**: the card shows Monitoring. Click "Demo: force a flood surge": within a few seconds the card turns Triggered, the timeline shows the fire with "conditions passed", an alert toast appears, a work order is listed (Start, then Done), the action log shows the actions. The Run simulation action FAILS on purpose ("No flood simulation is available"): the flood model is not callable from rules yet. Pause / Resume work.
6. A blank use case cannot be deployed: Deploy is greyed with the reasons in its tooltip.
7. Everything is saved in the project (Ctrl+S). Reopening the project resumes a deployed use case ("Resumed" in the log).

**Semantic Mapper**
1. **Load IFC**: choose `Tests/Data/ifc/Building-Architecture.ifc` (or any file in `D:\GISProject\SampleData\ifc`). "Parsing ... NN%" with Cancel, then "IFC linked - N element categories imported"; ASSETS / TAGGED / RELATIONS update, the left list fills with Untagged cards.
2. **Run auto-tagging**: all assets turn Tagged; the ontology tree on the left shows counts. Click an asset: the right panel shows its class dropdown, tag chips (click x to remove, type to add), the read-only IFC metadata and your own notes (`key: value`); **Save metadata to twin**.
3. **3D Model**: a box PREVIEW of the elements (NOT the real triangles): drag to orbit, wheel to zoom, click an element for its class, name, storey and properties; **Isolate** a category (the others ghost), **Show all**, **Fit**; the Transform fields; **Place in twin** (the model's own IfcSite position when it has one, else the project location; nothing is drawn on the map yet).
4. **Relationships**: the graph; click a node to focus (click again to clear), click a line to inspect it (imported lines cannot be deleted); create a new one with the form (duplicates and self links are refused with a reason).
5. **Ask AI**: suggested questions are answered from the model without any AI; anything else says the assistant is not connected.

**Not built or not verified:** drag-and-drop for the palette and reordering (buttons instead), map pins and district outline in Deploy & Monitor, the real 3D triangles of the IFC, a KPI "pencil" popup (the target is edited in place), the AI chat provider. I have NOT seen these screens rendered (they are tested headless): please tell me about layout, clipping and colour problems.

## When done

Send me one line per card (for example `BT-52 ✅`, `BT-43 ❌ undo of move restores the wrong height`), plus any videos or log lines. I will:
- move ✅ cards to **Done**;
- put `CHANGES_REQUESTED` plus your note on ❌ cards and move them back to **In progress**;
- fix them and post a new file:line checklist with real test counts.

Cards **BT-53 (performance)** and **BT-54 (packaging)** stay in Todo until you ask for them. **BT-55** also stays in Todo.

## 29. Lighting and 3D quality (BT-131)
Level 2 (High) is applied when the game starts; `ta.quality 0..3` changes it live. Compare Low / High / Cinematic at noon (time of day about 12:00), evening (about 18:30) and night (about 22:00).
1. Noon: the picture should not look washed out; walls have shading, shadows are crisp, colours are slightly richer than before. If still too bright, tell me and I will lower the day exposure bias (now -0.6 EV at High).
2. Evening and night: no visible change from before (the exposure is pinned there); night stays dark but readable, windows glow.
3. `ta.quality 0` then `ta.quality 3`: noticeable step in shadows and view distance; Cinematic should still hold 30 fps on your machine.
4. Not built (needs your decision): a Settings > Graphics dropdown (use `ta.quality` for now).

## 30. Dark glass look (BT-134)
The game now starts in the dark glass theme (`ta.theme light` / `ta.theme glass` switches and is remembered; panels that are already open keep their old colours until you close and reopen them).
1. Start the game: the left panel, Settings, Console, Dashboard and the new Designer / Mapper screens should read as one dark UI with light text; nothing white-on-white or dark-on-dark.
2. Open every panel and dialog once (accordion sections, AI Builder, Components, Layers, Settings, colour picker, floor plan popup, toasts, chat). Note anything unreadable, any white box left over, or any icon that vanished on the dark colour.
3. `ta.theme light` and reopen a panel: the original light look returns.
4. NOT built: real background blur behind the panels, open/close motion, a Compact / Comfortable density switch, a Settings toggle for the theme (console only). Older panels that use 9-slice textures for their frame may still show a light frame: please report which.

## 31. Easy UX: guide bar and first-run tour (BT-132)
1. First start (or after `ta.tour`): a card "Step 1 of 4 - Pick a place" appears in the middle. Next / Back move through the four steps, Skip tour or Done closes it; it does not come back on the next start.
2. The bar at the bottom shows one plain sentence ("Click the map to pick a place...") and five big buttons: Build, Add, Look, Time and weather, Share, plus "?".
3. Build / Add / Look / Time and weather each open the matching section on the left. Share saves a picture of the view (a toast says where). "?" shows the F1 shortcuts list.
4. The sentence changes with what you do: start a drawing (it explains Enter / Backspace / Esc), select a component, start the flood simulation, open Insights.
5. During the camera tour (F5, showcase) the bar hides; toasts appear above the bar and are not covered by it.
6. NOT built yet: bottom context bar next to a selected thing, thumbnail gallery of the 16 models, drag a model onto the map, friendly-error rewrite, fly-through paths, the bar is a mock-up of my choice: tell me if you want it elsewhere or smaller.

## 32. Context bar (BT-137)
1. Place a tree and a 3D model, click each one: a small dark bar appears just above it. A tree shows Move, Rotate, Colour, Delete. A model shows Move, Rotate, Smaller, Bigger, Delete.
2. Orbit and zoom the camera: the bar follows the selected thing and never goes under the left panel, the top bar or the bottom guide bar.
3. Move / Rotate: the bar hides while you drag; click to confirm (Esc cancels) and it comes back.
4. Smaller / Bigger on a model change its size by 10 percent; Ctrl+Z undoes one step per click.
5. Colour opens the Components section and the colour picker for that component.
6. Delete removes it (Ctrl+Z brings it back). Esc or a click on empty map hides the bar. During the camera tour (F5) it is hidden.

## 33. Model gallery (BT-138)
1. Press Add in the bottom bar: a card "Add a 3D model" opens with a tile for each model in My 3D models (thumbnail, name, size). With no models it explains how to import one.
2. Click a tile: the model appears at your site pin (or the project location) and is selected (the context bar shows). Click the same tile again several times: each copy lands a little apart on a spiral, never on top of the last one.
3. Press a tile, keep the button down, move onto the map and let go: the model is placed under the cursor. Letting go over the sky or outside the map shows a toast and places nothing.
4. "More: trees, roads and areas" closes the card and opens the Components section. The x closes the card.
5. The placed models can be selected, moved, scaled (Smaller / Bigger) and deleted like any other.

## 34. Friendly errors (BT-139)
Error toasts are now dark glass with plain words and at most one button.
1. No AI key: press Build and try to build with no key set (or choose a provider with an empty key): the toast says to add the key in Settings and shows "Open Settings"; the button opens the Settings dialog.
2. A bad file: in Layers choose "Upload roads (GeoJSON)" and pick a text file: the toast explains the file is not a roads file and shows "Open Layers"; the button opens the Layers section.
3. Map not ready: act while the map is still loading (for example set the site right at start): "The map is still loading. Wait a moment, then try again." with no button.
4. A wrong key (use a deliberately wrong test key): "The AI service did not accept your key. Check the key in Settings." with "Open Settings".
5. No toast ever shows a key, a token, an HTTP code, a code word like "stream error", or a full file path. (The log file has the details with secrets and paths removed.)
6. Clicking the toast text still dismisses it; clicking the button runs the fix and dismisses it.

## 35. Camera paths (BT-140)
1. Fly the camera to a nice view and press K: a toast says "Keyframe 1 added to Path 1". Move to a second and third view, pressing K each time.
2. Press P: the Camera paths panel opens at the top right and lists "Path 1 - 3 keyframes, N s". Press Play: the camera flies through the three views smoothly (ease in and out, a lift on long hops), then stops. Esc or the Stop button stops it early.
3. Rename the path in its text box, press New path (a second path starts with a keyframe at the current view), use Record to choose which path K adds to.
4. Save the project (Ctrl+S), reopen it from the Console: the paths are still there and Play works.
5. Delete a path with its red x. A path holds at most 100 keyframes and a project 20 paths (a toast says so).
6. Press F1: K and P are listed under Camera.

## 36. Settings: Appearance and the tour (BT-141)
1. Open Settings (gear), tab Graphics: under "Graphics preset" there is "Appearance" (Dark glass / Light) and a button "Show the tour again".
2. Choose Light: new panels you open use the light look at once (panels already open change when you close and reopen them); choose Dark glass to go back. Close and restart the game: the choice is remembered. (`ta.theme glass|light` does the same.)
3. "Show the tour again" closes nothing and starts the four-step tour from step 1 over the map.
4. In the bottom bar press "?": the shortcuts card has a "Show the tour" button at the bottom; it hides the card and starts the tour.
5. Opening Settings never changes the theme by itself.

## 37. 3D buildings, names, dark panels and drawing (owner round 3, 2026-12-06)
1. 3D buildings: the app used a retired Esri service (OpenStreetMap_3D_Buildings_v1 answers 404), so nothing ever loaded. It now uses Esri's Open 3D Buildings (the same layer as the ArcGIS Scene Viewer webscene in your recording). Start the game, fly over Doha West Bay: white 3D blocks should stream in as the camera comes down (give it a few seconds). `ta.buildings` prints the layer state. If still nothing: tell me what `ta.buildings` says.
2. Names (streamed like the website): with "Names: on" (bottom bar) the names float over the buildings as you fly, read on demand from Esri's public Open 3D Labels layer (the same names as the Scene Viewer: Ezdan Towers, Olympic Tower, Al Qassar Tower, Law Courts, Corniche ...). Nothing is downloaded up front or saved; fly toward an area and its names appear a moment later, tallest / most important first, never overlapping. `ta.names` prints the source ("Esri Open 3D Labels (streamed)" or the offline West Bay dataset when there is no network), how many nodes are loaded and requests in flight. `ta.names off` or the bar button hides them; remembered. Labels sit on the roof of the building under them when its 3D tile has loaded.
3. Dark panels: the left panel, top bar, Components tiles, Layers, AI Builder, Settings tabs and dropdown popups are dark glass with light text now; a selected button is accent blue. Open each panel and every dropdown once and tell me what is still white or unreadable.
4. Bottom bar: the "v" button hides it, a small "^ Tools" tab brings it back (remembered). Toasts now draw over the bar, never behind it.
5. Console: Back to map / Alerts / New from template / New project are all 150 x 34; the project card buttons are equal thirds.
6. Drawing: start a Building, Road or Garden draw: the points are white dots (first point green), the line is amber and a rubber band follows the cursor, all drawn on top of the terrain and the 3D buildings and sized to stay visible from high up.
7. MailSocket: the MailSocket token is also read from MAILBOX_API_KEY in the project .env file (when no token is saved yet).

## 38. Round 4: pick site, readability, names (2026-12-06)

1. **Pick site on map** (AI Builder): click the button. The guide bar says "Click the map where the building should go". Move the mouse over the map: an amber ring and dot follow it on the ground (steady, no blinking). Click: the ring turns green for 3 s and the site is set. Esc cancels. Expected: the click works in PIE (it was ignored before).
2. **Draw tool**: the dots and the line stay steady while you move the mouse (they were blinking).
3. **Prompt box** (AI Builder): dark box, light text, readable while typing.
4. **Panels**: Components, Facade, Time of day, Models, AI Builder mode buttons are dark with light text and icons; the selected tile is accent blue with white text. Model rows show name, triangles, size on three lines.
5. **Status pill** (AI Builder top): dark, small readable text.
6. **Footer**: no white strip. "Powered by Esri" and Sources are a small pill at the bottom left, under the side panel. The Assistant button (bottom right) is labelled.
7. **Names**: building names never sit under the left panel, top bar, guide bar or right edge; Arabic names are not shown.
8. **Agent**: "NO_AGENT_AVAILABLE" in the request log means no agent session is answering the `twinarchitect` mailbox.

## 39. Showcases (2026-12-07)

One click plays a scripted, captioned tour of a whole flow: the camera flies, the captions appear and the real features are driven (weather, time of day, the AI tower, the flood run, the drawers, Decide, dashboards, Designer, Mapper). Esc stops it and puts everything back.

1. **Console**: under the four capability cards there is a **SHOWCASES** row with four buttons. Press one: the right project opens (the Doha demo for 1, 2 and 4; the flood-resilience project for 3), the console closes, and the showcase starts as soon as the map is ready (up to a minute).
2. **Showcase 1, Twin Builder** (about 80 s): Doha, the skyline, the waterfront site, a 60-floor twisting tower rising, exploded floors, silver facade, golden hour, night, rain, pull back.
3. **Showcase 2, Designer and Mapper** (about 80 s): the flood early-warning use case opens, test run, deploy; then the Mapper loads the sample IFC, auto-tags it, shows the 3D tab and the relationships tab.
4. **Showcase 3, Flood resilience** (about 2 min): sensors, 150 mm cloudburst, the flood run with depth labels, insights (buildings, roads), Decide, the Civil Defense dashboard, building intelligence by land use then height.
5. **Showcase 4, Storm story** (about 70 s, the Dubai look): the cinematic HUD (place, layers card, weather card), rain, glowing water-supply and drainage lines, risk-zone buildings with the legend, a fly-through, the affected-area list and four info cards, street level. Capitals captions are cyan.
6. Console command: `ta.showcase list`, `ta.showcase <id>`, `ta.showcase stop`. The scripts are the files in `Content/Data/Showcase`; edit them to change a shot, a caption or an action (`FTAShowcase::GetActionNames` lists the actions).

What to look at, because only PIE shows it:
- the glow lines sit on the roads and glow (they use the room-tile material tinted above 1.0 so the bloom lights them; if they look flat, the material ignores the tint and the lines need a dedicated emissive material);
- the lines follow the terrain (far roads get their ground height a few seconds later; the lines are rebuilt once after 4 s);
- every figure on the info cards and the 22 C of the weather card is illustrative and labelled so; the pipelines are drawn along real roads, not real pipes;
- Showcase 2 needs the Designer and Mapper screens to open over the map and the IFC import to finish within a shot (8 s);
- Esc: the cinematic stops and the weather, panels and glow go back.

## 40. Semantic Mapper: 3D view, Relationships, hospital IFC (2026-12-07)

- Load KKH-PSHSC_HospitalTwin_00_Complete.ifc (D:/GISProject/Hospital Twin.../IFC). 3D Model tab: the model must sit in the middle of the picture, and orbit around the building (not drift away). Left drag orbits, right or middle drag (or Shift + left drag) pans, wheel zooms, Fit re-centres, a left click selects an element and shows its details.
- Relationships tab: the graph fills and centres the canvas on a dark background; nodes are labelled pills. Click any pill to focus it (click again to clear); click a line to inspect it.
- Automated: TwinArchitect.Hospital.AllFilesRead and TwinArchitect.Hospital.MapperFlow (skip when the files are not on this PC).

## 41. IST clock, place search, building info card (2026-12-07)

- Every clock the app shows is IST (UTC+05:30): the console time chip ("IST hh:mm"), project cards ("Edited ... IST"), the autosave dialog, the dashboard export and the decision brief. Stored times in files stay UTC. The sun and the day/night cycle still follow the project's own location.
- Project location panel: type a place name (for example West Bay Doha) and press Enter or Search; up to five matches are listed; choosing one fills LAT/LNG and flies there. Needs the ArcGIS key with the Geocoding privilege; without it the panel says so.
- Click a building (not in pick-site mode): a glass card opens top right with its name and facts (use, floors, height, footprint, source) for West Bay buildings, or the name and coordinates elsewhere. X or Esc closes it. Hover still shows only the name.

## 42. Showcases, round 2 (2026-12-07)

- Tower site: showcase 1 now builds at 25.3078, 51.5174 (free land 160 m from the shore, 190 m from the nearest building, on Al Corniche Road per Esri's reverse geocoder). The old site 25.3060, 51.5216 was in the sea. Test: TwinArchitect.Showcase.SiteIsFreeLand.
- Rain: a screen-space rain overlay (rain streaks / snow flakes, two depth layers) shows from any camera height whenever the weather is rainy or snowy. Check showcases 1 (Storm shot) and 4: streaks must fall across the whole picture, not only darken it.
- Border: the stone-like border (bloom dirt mask / vignette / lens flare) is switched off in the TA_Exposure post-process volume. Check the screen edges are clean.
- DLSS: switched on at start in Balanced mode where the GPU supports it (log line 'DLSS: on, Balanced mode.'). Console: ta.dlss off|auto|dlaa|quality|balanced|performance|ultra.
- FPS: when a showcase ends the log prints 'Showcase perf': average fps, 1% low, worst frame, and a line per shot. Run each showcase in PIE and send me that block. Command line for a measured run: -game -TAShowcase=showcase4_storm_story -TAProfileGPU (opens the demo, plays, logs, quits).
- Showcase 2 now loads the real hospital (KKH-Hospital-Twin.ifc, 14,167 elements): auto-tag, a slow 3D orbit, isolate services, isolate structure, then a click on the building node in the Relationships tab. The Mapper actions wait for the import to finish.

- (round 2b) The glow lines are built hidden during the first shots (no mesh-build hitch when their shot arrives); the water and drainage networks fade in on their own. Building names are off while a showcase plays (they update 5 times a second, jerky on a moving camera) and return to your own setting when it ends; a shot can use the action names on|off.
- Mapper 3D preview: boxes smaller than a pixel or off screen are skipped before sorting, so a slow orbit of the 14,000-element hospital stays smooth.

## 43. Round 3 (2026-12-07, after the owner's PIE of round 2)

- Stone frame: found by screenshot A/B runs (ta.shot with -TAExec): it came from the hover/selection OUTLINE post-process material, which reads the custom-depth stencil that the project never enabled (garbage buffer). The material is no longer added to the post-process volume, so the frame is gone. Side effect: the hover/selection outline on components is off until the stencil is set up properly (r.CustomDepth=3 gave a black screen with DLSS).
- Tower on the sea: the demo project is saved with the tower of the previous run; the showcase reset (start and end) now clears any tower. The shot-3 camera and site 25.3078, 51.5174 are on land (checked against Esri imagery: all 576 demo components are on land).
- IFC 3D preview and the Relationships graph now fill the whole card and follow its real size, so the model sits in the middle of the card.
- FPS counter: F10 or ta.fps (also automatic while a showcase plays): fps, frame ms, 1% low, worst frame, DLSS state.
- Test helpers: ta.shot <name> saves the 3D picture to Saved/QA; -TAExec="@40|ta.shot a|ta.ppv|quit" runs console commands unattended in a -game run; ta.ppv lists post-process volumes.

- (round 3b, from the owner's first log: avg 26.8 fps, 1% low 1.2 fps, 2.7 s hitch at the site shot) The 'site' action called SetBuildSite, which broadcasts a Location change: the component service re-placed all 724 components and the environment re-applied itself. Showcases now use SetBuildSiteQuiet (no broadcast). While a showcase plays the map tiles' mesh colliders are switched off (no collision cooked for streamed tiles) and restored when it ends. The log now also prints 'Showcase threads': average game / render / GPU ms per shot, so the next run says which side limits the frame rate.

## 44. Round 3c (2026-12-07, from the owner's second perf log)
- Perf log 2 (avg 36.2 fps): GPU 8-12 ms per frame, GAME thread 17-50 ms: the CPU limits the frame rate, not the GPU. DLSS cannot help a CPU limit.
- The buildings and roads in the sea (screenshot 5) were the demo project's OLD layout: Saved/Projects held a copy installed by an early build (724 components); the installer never replaced it. Layout version is now 2: an install with an older version is replaced by the bundled project (marker file DohaDemo.layout), and showcases always open the pristine bundled demo (autosave dropped).
- New console switch for finding what costs frames, with the F10 counter on: ta.hide buildings | components | clouds | fog | sky | roads [on|off] (on = hidden). Try each during a showcase and note the fps change.
- Not done: a 500 m load radius for the Esri 3D buildings (the SDK has no distance setting; an extent circle would reload the map as the camera moves).

## 45. Round 3d (2026-12-07, owner log 3: avg 70.4 fps, GPU 7-8 ms, game 11-17 ms, 1% low 4.9 fps)
- The average is fine; the stutter is a hitch of 180-260 ms in every shot. Cause: every time new terrain arrived during a flight, the elevation service fired and the component service re-placed all 576 components (a line trace each). Now: suspended while a showcase plays (one catch-up re-place when it ends) and, in a running game, at most one every 3 s.
- The 1.3 s hitch at the start of shot 0 was the first load work (placing components, first tiles): the showcase now waits 4 s after the map is ready before it starts.
- Remote desktop (RDC) adds its own lag and caps what you see: judge smoothness by the F10 counter and the Showcase perf block, and if possible record on the machine itself.

## 46. Building colour feedback, showcase 2 / 4 speed (2026-12-07)
- Hover over a West Bay building (not over a panel, not while dragging, not in a cinematic): a cyan glowing shell appears over its footprint with an elastic pop (the height springs past its size and settles, a little squash in width). Click a building: its shell turns amber and breathes, the info card opens, the hover shell stays off that building. X, Esc or a click on empty ground clears it. Outside the West Bay data there is no footprint, so no shell (the card still opens with the name and place).
- Showcase 2: the Mapper 3D preview works out the camera once per paint (it was recomputed 100,000 times a frame for the hospital) and draws at most the 5000 biggest boxes, so the slow orbit stays smooth.
- Showcases 2 and 4: the log now says 'action X took N ms (a hitch of that size)' for any action over 30 ms, next to the Showcase perf block. Paste both and I will fix the slow action (the building colouring of showcase 4 builds ~3000 footprints at once and is the likely one).

## 47. Building shell, round 2 (2026-12-07, from the owner's recording)
- The recording showed no shell at all and wrong info (e.g. 'Qatar Insurance Company, 2 floors, 6 m' on a tower). Causes: the shell waited for the elevation service (often not known yet, so it never appeared); its height came from the OpenStreetMap data (often 6 m estimated while the Esri building is 100+ m, so it hid inside the real building); and the FIRST footprint holding the click was taken (a big site polygon). Now: ground and height come from a trace down from the clicked point (no map data needed), the shell is never lower than the clicked point, the SMALLEST footprint holding the point wins (hover, click and the info card), and the shell is bigger, brighter and more solid (cyan 62%, amber 82%).
- F flies the camera to the selected (else hovered) building: it keeps the way you are looking, comes to 2.2 x the building size (140 to 1200 m) and centres the building. Listed under Camera in the F1 shortcuts.

## 48. Building highlight, round 3 (2026-12-07)
- Why it was invisible: the shell material was the room-tile one, which puts the colour in BASE colour (lit, translucent) instead of emission, and the shell sat inside the opaque Esri building. New materials (Tools/CreateHighlightMaterials.py): M_TA_Highlight (unlit emissive shell: fresnel rim + scan bands climbing the building), M_TA_HighlightXray (same, depth test off: a tinted ghost of the whole cube shows even through the real building), M_TA_Sparks (instanced glowing points that rise and sway, animated in the vertex shader: no CPU per particle). The selected building also gets a 700 m light beam (visible from kilometres).
- Hover = cyan, selected = amber; elastic pop on appear.
- F: selected building, else the hovered one, else the last clicked point (no building data needed): flies close and centres it.
- Test helper: ta.shell [hover|selected|off] puts a test building in front of the camera (use with ta.shot).

## 49. Building names, redesigned (2026-12-07)
- Tiers by camera height: from high up 10 names (towers of 90 m and up, within 7 km); lower 18 / 28; at street level up to 45 within 1.4 km, any height. Names shrink (to 0.62x at 4 km) and fade out over the last quarter of their range.
- Each name is a roof DOT, a thin LEADER line and a pill above it. The widget re-projects every name every frame (it used to jump 5 times a second), and a name fades in / out (about 0.2 s) when it enters or leaves the set. A name that was shown stays a little past the limits, so nothing flickers at a tier edge.
- The hovered building's name is always shown, full, bigger, with a cyan border; the selected one's amber. Hover over a building and check its name appears even from high up.
- Modes: the guide-bar button cycles Names: smart -> hover -> off (hover = only the hovered / selected name); console ta.names smart|hover|off|on. Remembered.
- Not done: styling by type (parks as plain text, road names flat along the road): the labels carry no category yet.

## 50. Building highlight from the Esri mesh (2026-12-07)
- The highlight, the info card and F now read a building from the map's own triangle mesh, so it works for ANY building, with or without OpenStreetMap data: a complex ray gives the tile mesh; the tile's collision mesh is welded by position into connected pieces (once per tile, the last 24 tiles are kept); the piece nearest the hit is the building: its height, the outline of its footprint (convex hull at the base) and its bounds come from the geometry. The map layer of the hit (Buildings3D or terrain / imagery) is asked once per tile.
- Settings > Map > Building highlight shape: 'Esri map mesh (any building)' (default) or 'OpenStreetMap footprints (West Bay)'. Whichever is chosen, if it finds nothing the other one is tried (nothing is switched off).
- The info card for a building without data shows its measured height and outline area, the source 'Esri 3D Buildings (measured from the map mesh)', and the name when the labels have one.
- Log line on every click: 'Building click: Esri mesh, N m tall, ...' or the reason the mesh gave nothing (no collision mesh yet, no piece near the hit, layer class). Paste it if a building does not light up.
- Known limit: attached buildings that share a wall (same vertices) are welded into ONE piece and highlight together; a building cut by a tile border is highlighted per tile.
