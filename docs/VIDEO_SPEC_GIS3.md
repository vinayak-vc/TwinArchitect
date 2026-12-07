# Reference Video Spec 3 (gis3.mp4): IoT, flood simulation, decisions, building intelligence

Binding notes: visuals follow `UI_ASSETS.md` (Soreal light theme). The dark/crimson look in the video is a layout reference only, as in `VIDEO_SPEC.md`. Cards: the `G3-*` cards on the gis-project board.


Source: `video/gis3.mp4` (4:42, 1280×720, **silent**: no narration, so this is built from the screen only).
Product shown: a **Digital Twin Builder** web app on an ESRI/ArcGIS 3D map. The demo project is **"Doha flood resilience"** (West Bay, Doha, Qatar).
Timestamps are approximate, from frames taken every 3.5 seconds.

## Flow at a glance
Console → open project → **Build** → **View Sensors** → **Configure** (trigger) → **Simulate** (flood) → **Flood insights** → **Decide** (per-agency dashboards) → **Dashboard** (building intelligence) → back to Console.
The right-side panel works as a step wizard. Each step ends with a call-to-action button that opens the next step.

---

## 1. Console / home (0:00, 4:30–4:42)
- Top bar: hamburger menu, global search ("Search projects, layers and assets"), currency/locale button (£), notifications bell, user chip (initials, name, role "Twin Architect").
- Hero: "NATIONAL DIGITAL TWIN · Digital Twin Builder" with the line "Create live digital replicas of environments, systems and assets on a real ESRI map. Link data, run simulations, and decide from one place." and a **Start building →** button.
- Hero status chips: System **Operational**, Active twins **3**, Live layers **18**, Alerts **1**, Doha time **15:13**.
- **Capabilities** cards: Twin Builder (3D scenes on ESRI), Use Case Designer (persona scenarios), Semantic Mapper (metadata and links), Simulation Engine (flood and traffic).
- **Recent projects** grid: satellite thumbnail, SAVED badge, name, "N parts, date". Plus a **Create a project +** button.
- Floating buttons: bottom-left (theme/palette) and bottom-right (chat/assistant).

## 2. Project workspace shell (0:04 →)
- Header: **← Console**, project avatar "TS", label "PROJECT · Doha flood resilience", role chip "Twin Architect", **Save**, and £.
- **Left accordion menu:** Project location · AI Builder · Components · Facade / material · Time of day · Weather · My 3D models (count badge, e.g. 3) · Layers.
- Loading toasts: "Preparing qatar_doha_west_bay_p1 — placing it on the map…" and "Loading 1 shared model(s) — large files can take a minute…"
- Camera fly-in from a regional view to West Bay. A cyan pulse ring marks the project location.
- **Weather FX:** animated rain streaks plus fog/haze over the scene.
- Footer shows the ESRI attribution and "Powered by Esri". Later frames add "OpenStreetMap contributors, Microsoft Building Footprints, Scene Layer by ESRI".

## 3. Build step (0:04–0:38)
- Card text: "A live ArcGIS scene of West Bay on ESRI imagery — 3D buildings, your road network, traffic signals and street lights with sun-accurate shadows."
- Detailed, textured 3D landmark towers on the Corniche (custom or shared models).
- CTA: **View IoT sensors →**

## 4. Layers panel (~0:42)
- Toggles: Satellite imagery, 3D buildings, Road network, **Road colour** swatches (orange, blue, green, white, amber, plus reset), **Upload roads (GeoJSON)**, Traffic signals, Street lights, Power grid, My components.
- Turning on 3D buildings adds white extruded OSM/MS footprint massing around the detailed towers.

## 5. View Sensors step (0:38–1:08)
- Text: "The sensors are wired into the twin — switch each one on individually. Toggling a sensor places it on the map, highlights its location and starts its live feed."
- 5 IoT sensors with a counter (0/5 → 5/5). Each one has its own colour and shows a live value:
  - Water level: cyan, ~6 cm
  - Tide gauge: purple, ~41–45 cm (offshore)
  - Traffic flow: amber, ~1306–1553 veh/h
  - Air quality: green, ~89–96 AQI
  - Rain gauge: pink, ~2 mm/h
- Toggling a sensor flies the camera to it, drops a labelled map pin, and shows a toast ("Water level sensor online.").
- Hint: "Switch on at least one sensor to arm the trigger watch in the next step." CTA: **Configure use case →**

## 6. Configure step: no-code trigger (1:12–1:30)
- Text: "No-code design. Declare the objective and the trigger the twin should watch — water level at the Corniche gauge."
- Fields: Use case = **Flood resilience** · Watch = **Water level @ Corniche gauge** · Trigger threshold = **≥ 18 cm in 30 min** ("Set in the Use Case Designer") · On trigger = **Run flood simulation + reroute traffic**.
- **Live trigger watch:** a rising value (+0 → +6 → +9 → +13 → +18 → +21 cm / 30 min) with a gradient bar and threshold marker. It reads "watching the live gauge…" and then "threshold breached — ready to run".
- **Run simulation →** stays disabled until the threshold is breached.

## 7. Simulate step: flood simulation (1:33–2:18)
- Text: "Cloudburst over West Bay. Water rises over the real surface; flooded buildings turn amber → red with live depth labels, the corridor auto-closes and traffic reroutes." There is a loading indicator ("Loading flood step 7 / 13").
- **Rainfall scenario** slider: 150 mm, multiplier ×1.00.
- **Timeline:** play/pause, scrubber t+0 → t+180 min, speed (1×), **Depth labels** toggle.
- **Building impact legend:** 0.3–0.8 m amber · 0.8–1.5 m orange · > 1.5 m red.
- **Live state tiles:** Elapsed (0 → 3.00 h), Peak depth (2.6 m), Area (0 → 341 ha, peaking at about 361 ha), Buildings (0 → 370, peaking at about 401), Roads closed (0 → 601), Corniche (Open → **Closed**).
- On the map: a blue flood-depth grid over the terrain, flooded buildings tinted by depth, and closed road corridors in red/pink.
- **Map legend** dropdown at bottom-left. A new yellow floating button (pie chart) opens Flood insights. CTA: **Disseminate →**

## 8. Flood insights drawer (2:18–2:52)
- Tabs: **Buildings 370 · Roads 601 · Facilities 14 · Sensors 5**
- Buildings: donut "Flooded buildings by depth" (370), filter chips by band, and a distribution bar (112 / 82 / 176). Selecting a band highlights it on the map with depth labels per building (e.g. 0.9 m, 1.2 m). **Show all on map** button.
- Roads: donut "Closed road links by class" (601), Major 209 / Secondary 392 / Local 0. Selecting a class highlights it on the map.
- Sensors: "Gauges by status" with 2 breached and 3 online.
- **Flood snapshot** in every tab: Peak depth 2.6 m · Flooded area 341 ha · Roads closed 601 · Reroutes 347. Hint: "Tap a class to highlight it on the map."

## 9. Decide step: cross-agency decision board (2:55–3:25)
- Text: "Model to decision on one screen. One AOI2 run becomes a tailored insight for each authority and is routed to all six in parallel."
- Decision KPIs (150 mm AOI2): donut "Buildings by flood depth" (370 exposed: <0.3 m 36, 0.3–0.8 m 76, 0.8–1.5 m 82, >1.5 m 176), plus bars for Peak depth 2.6 m, Area flooded 341 ha, Roads closed 601 · 347 reroutes, Sensors breached 2/5.
- **Cross-department insights**, each card marked CRITICAL with 3 KPIs, a QUEUED status and **Open dashboard →**:
  - **Civil Defense:** "Stage rescue & pumps at deepest zones"
  - **Drainage Affairs – Ashghal:** "Deploy tankers to low points; clear gully inlets"
  - **Traffic Police:** "Close flooded links; publish signed reroutes"
  - **ICCC:** "Escalate breached gauges…"
  - About 6 agencies in total; the rest are below the fold.
- **Disseminate** button sends the insights to all agencies.
- **Agency dashboard modals:**
  - Civil Defense: Buildings exposed 370, high-rise hit (≥15 fl) 55, rescue-zone bldgs (>1.5 m) 258, peak depth 2.6 m. **Most exposed high-rise buildings (rescue priority)** lists Building #196 (#1 tallest, 56 floors, ≈178 m) and others, each with a depth badge. **Schools & civil-defense assets** lists Onaiza Primary School 2.2 m, West Bay International School SAFE, and Civil Defense Station 4 2.2 m.
  - Traffic Police: Links closed 601, reroutes 347, major closed 102, local closed 321. **Closed road links by class** covers trunk, primary, secondary, tertiary and their link roads (e.g. trunk 65 closed), each tagged "major — needs signed reroute" or "local link". Police asset: West Bay Police Station SAFE. Disclaimer: "Critical-assets registry is illustrative for this AOI2 demo; in production it is sourced from your GIS facilities layer."
- Clicking an item (e.g. Building #196) flies the camera to the building, adds a highlight box, and shows a footprint outline with its flood-depth tint.
- Map navigation controls appear (zoom +/−, compass, tilt, basemap), plus a **Dashboard** button at the top right.

## 10. West Bay: building intelligence dashboard (3:28–4:28)
- Header: "← Console · West Bay · building intelligence". **Color by** dropdown (Land use → Height band), a "synthetic dims flagged" chip, £, and **Reset**.
- **Left (Cadastral overview):** 1,730 buildings, 14 facilities.
  - Approval status (SYN): Approved 1,091 · Pending 347 · Under review 225 · Rejected 67
  - Land use (SYN): Residential 841 · Commercial 388 · Diplomatic/Govt 243 · Mixed use 147 · Utility 58 · Recreational 53
  - Master plan zone (SYN): Diplomatic Quarter 450 · West Bay Central 438 · Corniche 434 · Marina District 408
- **Right (Building data):** 41% have BIM · average height 20.6 m.
  - Height bands: Low-rise 644 · Mid-rise 993 · High-rise 12 · Tall 42 · Tower 39
  - Floors (EST): 1–4 543 · 5–9 1,084 · 10–19 17 · 20–39 54 · 40+ 22
  - Critical facilities: Hamad West Bay Hospital, Al Khaleej Medical Center, Corniche Health Clinic, Diplomatic District Clinic, Onaiza Primary School, West Bay International School, Civil Defense Station 4, West Bay Police Station, Corniche / Onaiza / Diplomatic pumping stations.
- **Interactions:** every buildings layer is colour-coded by the selected attribute, with a legend at the bottom. Hovering or clicking a stat row (e.g. Approved, Pending, Residential, Commercial, Diplomatic Quarter, Low-rise, 5–9 floors, 41% BIM) **isolates those buildings**: matches keep their colour and all other buildings turn dark navy. Red dots mark facility locations.
- "SYN" / "EST" tags mark data that is synthetic or estimated.

## Cross-cutting UI patterns
- Dark glassmorphism panels, crimson primary buttons, monospace labels for small captions.
- Collapsible, closable right-hand step card (− and ×).
- Toasts at bottom-centre. Camera fly-to on every selection.
- Persistent floating action buttons (theme, chat, insights).

## Owner decisions (2026-12-04, revised; binding)

| Topic | Decision |
|---|---|
| Theme | Soreal light theme (UI_ASSETS.md). The video's dark/crimson look is a layout reference only. |
| Data | **Real data wherever it exists**, fetched from ArcGIS (Living Atlas / location services; card G3-30). Synthetic only for data we don't have (live sensor values, approval status, BIM flag…), always flagged SYN/EST. No fake names or positions for real things. |
| Agencies | **Real**: Civil Defense, Drainage Affairs (Ashghal), Traffic Police, ICCC. The two cut-off agencies are **MME and MCIT** (owner confirmed 2026-12-04; their actions and dashboards are drafts for review; full names to be confirmed). Since the figures are simulated, every brief, dashboard and message is labelled "SIMULATION — not an official alert"; nothing is sent to real agency endpoints. |
| Facilities | Real names and positions from ArcGIS. Not found → not shown (never invented). |
| Dissemination | MailSocket is text-only: write each brief to a file in Saved/Exports, then post a text message with a summary and the absolute file path. |
| Semantic Mapper | **In scope**: see VIDEO_SPEC_GIS2.md and the G2-* cards. |
| Phase | Planning only (2026-12-04): cards, no development yet. |

---|---|
| Theme | Soreal light theme (UI_ASSETS.md). The video's dark/crimson look is a layout reference only. |
| Data | Synthetic, flagged SYN/EST, for now. Real feeds later (source unknown): keep the pluggable feed and loader interfaces. |
| Agencies | The names in the video are fictional. Use 6 generic fictional roles: Civil Defense, Drainage Authority, Traffic Police, Command Centre (ICCC), Health Services, Utilities. No real organisation names. |
| Dissemination | MailSocket is text-only: write each brief to a file in Saved/Exports, then post a text message with a summary and the absolute file path. |
| Semantic Mapper | Out of scope for now. The Console card shows "coming soon". |

---

## Board cards (gis-project, backlog, 2026-12-04)

| Card | Board id | Topic |
|---|---|---|
| G3-00 | BT-64 | Architecture addendum + owner decisions (blocks all) |
| G3-01 | BT-65 | West Bay building inventory dataset |
| G3-02 | BT-66 | Critical facilities registry |
| G3-03 | BT-67 | Classified road network + routing graph |
| G3-04 | BT-68 | Per-building twin layer (pick / colour / isolate) |
| G3-05 | BT-69 | Sensor registry + simulated live feeds |
| G3-06 | BT-70 | Sensor map pins |
| G3-07 | BT-71 | Use-case step wizard + Build / View Sensors steps |
| G3-08 | BT-72 | Trigger rule engine |
| G3-09 | BT-73 | Configure step + live trigger watch |
| G3-10 | BT-74 | Use Case Designer |
| G3-11 | BT-75 | Reusable chart widgets |
| G3-12 | BT-76 | Flood model core |
| G3-13 | BT-77 | Flood water rendering |
| G3-14 | BT-78 | Impact analysis + building tint + road closures |
| G3-15 | BT-79 | Traffic rerouting |
| G3-16 | BT-80 | Simulate step panel + map legend |
| G3-17 | BT-81 | Live depth labels |
| G3-18 | BT-82 | Scenario-driven weather |
| G3-19 | BT-83 | Flood insights drawer |
| G3-20 | BT-84 | Agency insight generator |
| G3-21 | BT-85 | Decide step panel |
| G3-22 | BT-86 | Agency dashboards A (Civil Defense, Traffic Police) |
| G3-23 | BT-87 | Agency dashboards B (Drainage, ICCC, +2) |
| G3-24 | BT-88 | Focus entity: fly-to + highlight |
| G3-25 | BT-89 | Disseminate (MailSocket / export) |
| G3-26 | BT-90 | Building intelligence dashboard |
| G3-27 | BT-91 | Console home (hero, chips, capabilities, search, bell) |
| G3-28 | BT-92 | Doha flood resilience template + shared-model toasts |
| G3-29 | BT-93 | End-to-end QA, perf, regression |
| G3-30 | BT-94 | ArcGIS data acquisition pipeline (real data) |

Suggested order: G3-00 → data (01, 02, 03, 05) → 04, 11 → 06–09 → 12–17 → 19 → 20–25 → 26 → 18, 10, 27, 28 → 29.
