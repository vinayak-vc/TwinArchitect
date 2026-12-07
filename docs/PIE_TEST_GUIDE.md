# PIE test guide (cards in review)

Level: `/Game/Maps/L_TwinArchitect` (the editor startup map and the game default map).
It is set up by `Tools/CreateMainLevel.py` and contains:
- World Settings game mode override: `TAGameMode` (it is also the project's `GlobalDefaultGameMode`).
- `TA_Map` (ArcGIS map actor).
- `TA_PlayerStart`.

Everything else spawns at Play:
- the HUD and the splash screen;
- the GIS camera pawn;
- the sun, moon, sky, fog, clouds, rain/snow and exposure rig;
- the building.

The ArcGIS key is read from `.env` / the secret store at Play, so it is never saved in the level.

**Before you start:**
- Open the editor and play in **Selected Viewport** or **New Editor Window**, at 1920×1080.
- Keep the Output Log open, filtered to `LogTwinArchitect`.
- Open the in-game console with the backtick key (`` ` ``). Console commands: `ta.build twin 18`, `ta.explode on|off`, `ta.surroundings hide|show`, `ta.time 0..24`, `ta.weather sunny|cloudy|rainy|snowy|foggy`, `ta.toast <text>`.

Record one take per block below.

## BT-2 · ArcGIS map (Doha West Bay)
1. Press Play. You should see Doha West Bay with satellite imagery, terrain and 3D buildings.
2. Check the log:
   - `ArcGIS map initialized at 25.3060, 51.5216` is there.
   - There are no ArcGIS auth or 401 errors, and no `ArcGIS camera update failed` lines. The `LogClass ... not initialized properly` lines come from the plugin itself and can be ignored.
3. Run `stat fps` and record the frame rate for 10 s.

## BT-4 · HUD shell
1. Check the layout: top bar (with Save, Settings and Console), the left accordion (8 sections), the map nav column (+ − N W C) and the chat button at the bottom right.
2. Open and close every accordion section.
3. Click and drag on top of panels: the camera must not move.
4. Repeat at 1280×720.

## BT-16 · Geo subsystem
- Hover over the map and press **F9**. The log shows the lat/lon under the mouse. Check it at 2–3 places.

## BT-17 · Camera
1. Try each control:
   - LMB drag: pan.
   - RMB or Alt+LMB drag: orbit.
   - Mouse wheel: zoom.
   - MMB or Ctrl+wheel: tilt.
   - WASD/QE: move.
   - `+` / `−` / `N` buttons: zoom in, zoom out, reset north.
2. Press **F10** for the smooth fly-to.
3. Movement should be smooth, with no jitter.
4. Save (Ctrl+S), stop, play again and load the project. The camera should come back to the same view.

## BT-38 · Explode / hide surroundings (you need a building)
1. Build a building:
   - In the panel: open **AI Builder**, pick **Twin**, click **Build with AI**. With no AI configured, it uses the static twin.
   - Or in the console: `ta.build twin 18`.
2. Open **Facade / material** and click **Explode floors**.
   - The floors spread apart over about 0.6 s, and the label becomes **Collapse floors**.
   - Click again: they collapse smoothly.
   - Click twice quickly: there should be no jump.
3. Click **Hide surroundings**: the city's 3D buildings disappear, and the label becomes **Show surroundings**. Click again to bring them back.
4. With the building exploded, click a floor: that floor is the one that gets picked.

## BT-39 · Facade panel
1. Before any build, the panel is greyed out and only the hint shows.
2. After a build, the controls are enabled and **Silver glass** is selected.
3. Click each of the 10 presets: each one applies at once, and its tile is highlighted. Check the hover and selected looks.
4. Drag **Opacity** from 100% to 0% and back. The value label updates live, and the building fades.
5. Change the preset at 40%: the opacity stays at 40%.
6. Save, then load. The preset, the opacity and the exploded state are restored.

## BT-11 + BT-46 · Time of day
1. Open **Time of day** and click Morning, Afternoon, Evening and Night. The sun moves over about 1.5 s, and the clicked tile stays lit.
2. Drag the slider:
   - It moves in 5-minute steps, and the HH:MM label follows.
   - There should be no lighting pops.
3. Set **00:00**: the scene goes dark, and the window bands glow.
4. Set **08:00**: shadows fall to the west (the sun is east in the morning in Doha).

## BT-45 + BT-46 · Weather
- Click each tile in turn: Sunny, Cloudy, Rainy (rain, plus the building looks wet), Snowy (snow, and roofs whiten) and Foggy. Each one blends in over about 2 s.
- `ta.weather rainy` in the console also updates the panel.

## BT-13 · Save / load
1. Make changes: build a building, set the facade, opacity, explode, time and weather, and move the camera.
2. Press **Save** or Ctrl+S. The unsaved-changes marker clears.
3. Change something, then open the Console screen and pick another project. The unsaved-changes prompt appears.
4. Restart PIE and reopen the project. Everything comes back exactly as it was.

## BT-49 · Console screen
- Press **Console** in the top bar. Check:
  - the project list with thumbnails;
  - search;
  - New, Open, Rename, Duplicate and Delete.
- Deleting only removes files under `Saved/Projects`.

## BT-51 · Chat assistant
1. Click the chat button at the bottom right and send a message.
   - With a Claude API key set in Settings, the answer streams in.
   - With only MailSocket, the agent's reply appears.
   - With neither, the "needs config" message shows.
2. Do not record the Settings dialog with a key visible.
