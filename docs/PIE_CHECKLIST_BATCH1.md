# PIE checklist: batch 1 (cards already in review)

Cards: BT-4, BT-16, BT-61, BT-11, BT-46, BT-39, BT-38, BT-13. About 20 minutes.
Mark each line ✅ or ❌. For a ❌, write one line on what you saw (a screenshot or short video helps).
Open the console with the backtick key (`` ` ``).

> **Known issue, not a failure:** once a building exists, a click on the bare map opens a
> "Move AI structure here?" Windows dialog. Click **No**. It is being removed in BT-60.
> The side panel is still narrow, and fonts are still uneven (BT-63 is not done). Judge only whether things work.

## 0. Start
- [ ] Open the level, press Play (PIE) at 1920×1080.
- [ ] Wait until the map tiles have loaded (Doha is visible).

## BT-4: HUD shell
- [ ] The splash screen fades out by itself.
- [ ] Top bar: Console, Save and Settings each show an icon and a readable label.
- [ ] Left accordion: click **each** section header. Its panel opens, and the chevron flips.
- [ ] Map nav buttons (right column): hover shows a tooltip; each button has an icon.
- [ ] Repeat a quick look at 1280×720 (PIE window size or `r.SetRes 1280x720w`). Nothing overlaps off-screen.

## BT-16 + BT-61: map coordinates
- [ ] Press **F9** over 3 different ground spots. The toast shows **Lat 25.x, Lon 51.x, Alt …** (NOT millions).
- [ ] Press F9 over the sky: "No ground under cursor".
- [ ] Console: `ta.build twin 18`. The tower rises in Doha, the camera frames it, and the **map stays visible** (no flight into space, no blue void).

## BT-11 + BT-46: time of day + weather
- [ ] Open the **Time of day** section. Click Morning / Afternoon / Evening / Night. The sun moves smoothly (about 1.5 s) and the clicked preset lights up.
- [ ] Drag the time slider. The HH:MM label follows, and the preset highlight goes off.
- [ ] Night: building windows / street lights glow. Morning: shadows point roughly west.
- [ ] Console check: `ta.time 0`, then `ta.time 8`. The result matches the panel.
- [ ] Open **Weather**: Sunny / Cloudy / Rainy / Snowy / Foggy each change the sky over about 2 s.

## BT-39 + BT-38: facade, explode, surroundings (needs the tower from above)
- [ ] Open the **Facade / material** section. 10 preset tiles appear. Click 3 of them: the tower material changes at once.
- [ ] Opacity slider: the tower becomes see-through while you drag, and the label shows %.
- [ ] **Explode floors** button: the floors separate over about 0.6 s. Click again: they collapse back. Clicking twice fast doesn't jump.
- [ ] **Hide surroundings**: the ArcGIS 3D buildings disappear around the tower. Click again: they return.
- [ ] Console check: `ta.explode on`, `ta.explode off`, `ta.surroundings hide`, `ta.surroundings show`.

## BT-13: save / load
- [ ] Change the facade, time and weather, and explode the tower. "•" appears after the project name.
- [ ] Click **Save**. The "•" disappears.
- [ ] Close the PIE window or open another project. The "Save changes to …?" prompt appears with Save / Don't save / Cancel. Cancel keeps you in the app.
- [ ] Open **Console**, load the saved project. The tower, facade, opacity, explode state, time and weather all come back.

## When done
Send me one line per card, for example `BT-4 ✅` or `BT-46 ❌ weather buttons do nothing`, plus any video.
I'll move ✅ cards to done and turn ❌ into CHANGES_REQUESTED for AG.
