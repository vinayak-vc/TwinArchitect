# Reference Video Spec — exact behaviour to reproduce

Source: `D:\GISProject\video\gis.mp4` (3:24, 1280×720, narration not transcribed). Times are mm:ss.
Visuals follow `UI_ASSETS.md` (light Soreal theme), **not** the dark/crimson look in the video. The video's dark/crimson is only a layout reference.
Text in quotes is the exact on-screen wording. Keep it, except: replace "server" wording with our AI-chain wording (ARCHITECTURE §5) and drop the "KH" initials.

## Layout (all screens)
- **Top bar**:
  - Left: "← Console" button; project badge (2-letter initials of the project name) + label "PROJECT" over the project name ("New project").
  - Right: user chip (initials avatar + "Twin Architect"), "Save" primary button, a small settings button.
  - Below the right side: a "Dashboard" button.
- **Left panel**: a vertical accordion, ~200 px wide, with sections in this order:
  1. Project location
  2. AI Builder
  3. Components
  4. Facade / material
  5. Time of day
  6. Weather
  7. My 3D models — shows a count badge, e.g. "(3)"
  8. Layers

  Each section has an icon and a chevron. Only one section is open at a time. The panel scrolls when content is tall.
- **Map nav column** (right of the panel, top): 5 square buttons — zoom in (+), zoom out (−), north / compass reset, pedestrian (walk) mode, capture view (camera-frame icon).
- **Bottom-left**: round theme/appearance button. **Bottom-right**: round chat button.
- **Footer**: a one-line attribution across the bottom ("Vantor | Sources: … GIS User Community | Map data OpenStreetMap contributors, Microsoft Building Footprints, Scene Layer by ESRI"), with "Powered by Esri" right-aligned. The text changes with the active layers.

## 00:00–00:20 Location & layers
- Project location: "LAT" and "LNG" fields (4 decimals, e.g. 25.3060 / 51.5216) + a "Set location" button.
- Layers section toggles:
  - Satellite imagery (on)
  - 3D buildings (off → on shows white extruded footprints across the city)
  - Road network
  - Road colour: 5 swatches (orange, blue, green, white, amber) + reset
  - "Upload roads (GeoJSON)" button
  - Traffic signals, Street lights, Power grid, My components (on)
- Detailed landmark towers stay visible when "3D buildings" is off (a separate scene layer). "Hide surroundings" (later) hides both.

## 00:20–01:10 AI Builder
- Status pill: "AI key not set on the server · prompts use the local parser". **Ours:** the three chain states from ARCHITECTURE §5.
- Prompt textarea, placeholder "Describe the building — e.g. a 40-storey twisted glass tower, 38×38 m plate, 3-storey podium, helipad…". The focused field has an accent border.
- Two dashed buttons: "Building image" (diamond icon) and "2D plan" (plan icon).
- "FORM — building type" grid, 4 columns × 3 rows: AUTO, BOX, TAPER, TWIST / SETBACK, ROUND, OVAL, CRYSTAL / BULGE, LEAN, TWIN, PODIUM. Each tile has a small silhouette icon; the selected tile has an accent border.
- Primary button "Build with AI" (house icon), with hint text below it: "Reads your prompt / photo / 2D plan and raises the tower right in this scene."
- **Build site:** clicking on the map before building sets the site and shows the toast "Build site set → 25.31740, 51.53198. Now press "Build with AI"." plus a pin marker.
- After building:
  - Toast "AI structure built — 18 floors · twin. Click a floor for its plan."
  - A result chip in the panel: "Twin · 18 fl · 83 m" with an ✕ that clears it.
  - "FLOOR" number field (e.g. 9) + "View 2D plan" button.
  - Hint: "Or click any floor directly in the 3D scene."
  - Button "Clear AI structure" (trash icon).
- In the video the form tile switches from AUTO to TWIN after the build, showing the form that was actually used.
- Building look: glass floors with a stepped 3-floor podium and two towers. Sky gardens (green slab + 3–4 round trees) at about floor 9 on the left tower and floor 13 on the right tower, plus a low garden near the base. Helipad "H" on the left tower roof and a plant box on the right roof. Lobby canopy at ground level.

## 01:10–01:50 Facade / material
- Grid of 10 preset buttons (2 columns), each with a colour swatch: Blue glass, Silver glass, Green glass, Bronze glass, Smoke glass, White concrete, Grey stone, Champagne metal, Terracotta, Charcoal panel. Hovered and selected states are distinct.
- "Opacity" slider (0–100%).
- "Explode floors" button (changes to "Collapse floors" when exploded) and "Hide surroundings" button.
- Hint: "Build a structure, then pick a facade. Drag opacity, explode the stack — or click any floor in the scene to see its plan."
- Opaque presets (White concrete, Champagne metal…) show alternating light slab / dark window bands.

## 01:50–02:00 Floor click & 3D plan
- Clicking a floor highlights it with an accent band. A 3D floor-plan overlay appears **beside the building**: coloured, labelled room tiles (VOID, SUITE, MEETING, OFFICE, SERVICE, LIVING, DINING) around a raised core block (lift / stair).

## 02:00–02:30 Components
- Grid (2 columns): Building, Road, Waterway, Pedestrian, Garden / Park, Plaza, Trees, Vehicles, POI / Signs, Street Light. Each has a coloured dot.
- Hint before selecting: "Pick a component, then click on the map." After selecting Building: "Draw on the map, double-click to finish."
- Drawing: crosshair cursor, orange vertex dots, dotted preview edges, and a rubber-band edge to the cursor.
- On finish: an extruded coloured mass appears, with the toast "Added building — tune it under "Placed components"."
- "Placed components (1)" list. Each row has:
  - a colour dot and the name ("Building 1")
  - icon buttons: Focus (frame), Rotate, Move, Delete (✕)
  - a visibility toggle
  - "Height" slider with a value (e.g. "128 m")
  - "Opacity" slider (%)
  - "Colour" bar with a hex value ("#c9a227"); clicking it opens a picker (SV square + hue bar + R/G/B fields + eyedropper)

## 02:30–03:00 Time of day
- Buttons Morning / Afternoon / Evening / Night (Night on its own row) and a slider with "HH:MM" (Morning ≈ 08:00, Afternoon ≈ 15:00).
- Dragging to 00:00 gives a dark scene with emissive window bands on the AI building.

## 03:00–03:15 Weather
- Buttons Sunny / Cloudy / Rainy / Snowy with Foggy on the second row. Rainy shows falling rain streaks over the whole view and a darker sky.

## 03:15–03:24 Layers again
- Same toggles as above, with rain still active.
