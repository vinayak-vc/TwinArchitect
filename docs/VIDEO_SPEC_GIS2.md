# Reference Video Spec 2 (gis2.mp4): Use Case Designer + Semantic Mapper

Source: `D:\GISProject\video\gis2.mp4` (1:47, 1280×720, **silent**; built from frames sampled every 2 s). Timestamps are approximate.
Binding notes: visuals follow `UI_ASSETS.md` (Soreal light theme). The dark/crimson look is a layout reference only. Data rules: "Owner decisions" in `VIDEO_SPEC_GIS3.md` (real data from ArcGIS where it exists; synthetic only where missing, flagged SYN/EST).
Cards: the `G2-*` cards on the gis-project board (index at the end).

Both screens open from the Console **Capabilities** cards (see VIDEO_SPEC_GIS3 §1). Each is a full-screen page with "← Back to console".

---

## A. Use Case Designer (0:04–0:20)

Header: "← Back to console" · **Use Case Designer** · "No-code scenario & rule builder". Right side: context "Use Case Designer — West Bay, Doha".
Sub-header: "UC" badge, "Use Case Designer / NO-CODE SCENARIO & RULE BUILDER".
- Tabs: **Build** (active) and **Deploy & Monitor**.
- Use-case dropdown (e.g. "Flood Early Warning")
- Status chip: "• Draft" → "• Deployed"
- Buttons: **+ New**, **▶ Test run**, **✓ Deploy**

Three columns:

**Left: URBAN BLUEPRINTS** (template list; the selected one is highlighted; a "LIVE" badge marks deployed ones)

| Blueprint | Sector |
|---|---|
| Flood Early Warning | Public Safety |
| Traffic Congestion Relief (LIVE) | Transportation |
| Energy Peak Shaving | Energy & Utilities |
| Air Quality Response | Environment |
| Crowd Safety | Public Safety |
| Water Leak Detection | Energy & Utilities |
| Waste Collection Optimisation | Environment |

**USE CASE DETAILS**:
- Name ("Flood Early Warning")
- Sector dropdown (Public Safety)
- Deploy to dropdown ("West Bay District — Doha")
- Business objective textarea ("Detect coastal surge early and coordinate a response before low-lying assets are affected.")

**Centre: BEHAVIOUR & LOGIC FLOW** (block count, e.g. "7 blocks"). Three stacked cards joined by arrows:
- **WHEN this happens → Trigger** (type label "Sensor threshold"): a trigger-type dropdown ("Sensor threshold"), then a row: sensor ("Water-level sensor"), operator ("rises above"), value (18), unit (cm).
- **ONLY IF these hold → IF Conditions** ("2 conditions"):
  - rows of [source ▾][operator ▾][value][unit] with a remove ✕, joined by "OR"
  - "Tide gauge is above 1.8 m" OR "Weather forecast is above 60 % rain"
  - "+ Add condition"
- **THEN do this → Actions** ("4 actions"): a list with remove ✕. Send alert (to the operations command centre), Raise work order (auto-assigned to field crew), Notify team (email / SMS to a distribution list), Run simulation (on the 3D twin for impact forecast).
- Hint toast: "Build a rule, press Deploy, then open Deploy & Monitor to see it on the map".

**Right: ADD BUILDING BLOCKS**:
- TRIGGERS:
  - Sensor threshold ("When a live reading crosses a value")
  - Schedule ("On a recurring time")
  - System event ("When another system raises an event")
  - Manual trigger ("Started by an operator")
- ACTIONS:
  - Send alert ("to the operations command centre")
  - Raise work order ("auto-assigned to field crew")
  - Notify team ("email / SMS to a distribution list")
  - Run simulation ("on the 3D twin for impact forecast")
  - Update dashboard ("push live status to a dashboard")
  - Send control command ("to a connected actuator / system")
  - Public advisory ("publish a citizen-facing notice")
- **TARGET KPIS** tiles: "−45min Earlier warning", "18 Assets protected", "99.2% Sensor uptime", "3 Agencies alerted".
- **CONNECTED DATA**: Water-level sensor · Tide gauge · Weather forecast, each with a green dot and "live".
- **TEST & ACTIVITY**: counters "0 Triggers fired", "0 Actions run", plus a timestamped log ("17:37:12 Loaded: Flood Early Warning", "17:37:14 Deployed — now monitoring water-level sensor").

Deploy: the status chip changes to "• Deployed", the blueprint gets a LIVE badge, and a toast reads ""Flood Early Warning" deployed to West Bay District — now monitoring".
The Deploy & Monitor tab is **not opened in the video**, so we design it.

## B. Semantic Mapper (0:22–1:47)

Header: "← Back to console" · **Semantic Mapper** · "Auto-tag, metadata & relationships". Right side: "Semantic Mapper & Metadata Editor".
Sub-header: "Semantic Mapper / AUTO-TAG · METADATA · IFC LINKAGE".
- Tabs: **Auto-Tagging** · **3D Model** · **Relationships**
- Buttons: **▷ Run auto-tagging**, **⤒ Load IFC**

**Left column**:
- Counters ASSETS / TAGGED / RELATIONS (0/0/0 → 11/0/11 after import → 11/11/11 after tagging).
- **ONTOLOGY** (predefined) tree with per-class counts after tagging:
  - Built Environment
    - Building (High-rise Tower, Low-rise)
    - Facility
  - Building Element: Slab / Floor, Wall, Curtain wall, Window, Door, Roof, Column, … (scrolls)
- **IMPORTED FROM IFC (n)**: asset cards for the building ("King Khalid Hospital and Prince Sultan Center for Health Service") and 10 element categories (Other, Slabs / Floors, MEP, Columns, Walls, Stairs, Windows, Curtain wall, Doors, Beams). Each card has a status chip: Untagged → Classifying… → Tagged + class chip (e.g. "Low-rise", "Slab / Floor", "MEP", "Column", "Other element").
- Empty state: "Load an IFC file to populate assets."

**Centre**:
- Empty state: "3D model & imported assets — Load your .ifc file to see it here and link it to the ontology." Toast "Load your IFC file to link it to the semantic model".
- Load IFC opens a Windows file dialog filtered to "IFC File". The files shown in the video:
  - KKH-PSHSC_HospitalTwin_00_Complete.ifc
  - 01_Exterior-and-Site.ifc
  - 02_Floors-from-CAD-plans.ifc
  - 03_Services-and-Devices.ifc
  - 04_Walk-Interiors.ifc
  - a `textures` folder
- Parsing state: a spinner and "Parsing KKH-PSHSC_HospitalTwin_00_Complete.ifc …".
- Result: title "King Khalid Hospital and Prince Sultan Center for Health Service", subtitle "IFC4 · 14162 elements · 10 categories". Toast "IFC linked — 10 element categories imported".
- 3D viewer on a dark grid:
  - orbit, pan and zoom
  - an **ELEMENTS** colour legend (Other, Slabs / Floors, MEP, Columns, Walls, Stairs, Windows, Curtain wall, Doors, Beams)
- Bottom buttons: **Transform** (opens the MODEL TRANSFORM panel: Size slider 1.00×, POS X/Y/Z, ROT X/Y/Z, Reset, Fit view; the user sets ROT X −90 → 0 to stand the model upright), **Fit**, **Show all**.
- Selecting an element-category card isolates that category in full colour and ghosts the rest (translucent).

**Right: INSPECTOR → METADATA EDITOR**:
- Placeholder "Select an asset to view and edit its ontology class, tags and IFC metadata."
- For a selected asset: icon + name + "IFC ELEMENT · <building>" and a status line ("Not classified yet. Run auto-tagging, or set its class and tags below.")
- **ONTOLOGY CLASS** dropdown
- **SEMANTIC TAGS** chips (#beams #element #bim) + "add tag + Enter"
- **IFC METADATA** key/value grid:
  - element category: elements (count), parent, type
  - building: schema IFC4, storeys 4, elements 14162, categories 10, file, size 31.6 MB
- **Save metadata to twin** → toast "Metadata saved for Beams".

**Run auto-tagging** (≈1:20): cards change one by one, Classifying… → Tagged + class. The ontology counts update. Toast "Auto-tagging complete — 11 assets classified". The building is classified **Low-rise** (4 storeys).

**Relationships tab** (≈1:33): "Relationship graph" (IFC4 · 14162 elements · 10 categories):
- force-directed nodes: the building (centre, blue), its element categories (light blue, "contains" edges), districts (yellow: West Bay District with a "located_in" edge, Lusail Marina, Msheireb Downtown), and agencies (green: MME, Ashghal, MCIT)
- Fit / Reset
- Clicking a node highlights its edges (labelled) and dims the rest. The right panel becomes the **RELATIONSHIP INSPECTOR**: node name + type (e.g. "B3D"), "RELATIONSHIPS (11)" list (located_in → West Bay District; contains → Other, Slabs / Floors, MEP, …), and **CREATE A RELATIONSHIP** (relationship type, e.g. located_in, → target).

**Ask AI** floating button (bottom right).

## C. Also visible
- At 0:00 the twin scene from gis.mp4 (Doha towers + a placed component + rain), then "← Console".
- The Console page (VIDEO_SPEC_GIS3 §1) with the Use Case Designer and Semantic Mapper cards clicked.

---

## Owner decisions
Same as VIDEO_SPEC_GIS3.md "Owner decisions" (real data from ArcGIS, real agencies with a simulation label, Soreal theme, text-only MailSocket + file paths, planning phase only). Open items for gis2: see card G2-00.

## Board cards
| Card | Board id | Topic |
|---|---|---|
| G2-00 | BT-95 | Architecture addendum: rule model v2, semantic model, owner questions |
| G2-01 | BT-96 | Rule engine v2 (triggers, OR/AND conditions, actions, deploy); covers G3-08 |
| G2-02 | BT-97 | Use Case Designer screen shell |
| G2-03 | BT-98 | Urban blueprints list + use case details form |
| G2-04 | BT-99 | Behaviour & logic flow (WHEN / IF / THEN) |
| G2-05 | BT-100 | Add building blocks palette |
| G2-06 | BT-101 | Action handlers (simulated + logged) |
| G2-07 | BT-102 | Target KPIs, connected data, test & activity |
| G2-08 | BT-103 | Test run + Deploy lifecycle |
| G2-09 | BT-104 | Deploy & Monitor tab (our design) |
| G2-10 | BT-105 | Blueprint contents for all 7 + extra sensor types |
| G2-11 | BT-106 | Spike: runtime IFC import approach + licence |
| G2-12 | BT-107 | IFC import pipeline |
| G2-13 | BT-108 | Semantic Mapper screen shell |
| G2-14 | BT-109 | Ontology |
| G2-15 | BT-110 | IFC 3D viewer (transform, isolate, place on map) |
| G2-16 | BT-111 | Metadata editor |
| G2-17 | BT-112 | Run auto-tagging |
| G2-18 | BT-113 | Relationships graph + inspector |
| G2-19 | BT-114 | Ask AI (model-scoped chat) |
| G2-20 | BT-115 | Link semantic assets to the twin |
| G2-21 | BT-116 | End-to-end QA + perf |
| G3-30 | BT-94 | ArcGIS data acquisition (shared with G3) |

Related changes: G3-10 (BT-74) is superseded by G2-02…08; G3-08 (BT-72) is folded into G2-01.
Suggested order: G3-00 + G2-00 together → G3-30 → G2-11 (IFC spike, needs the owner's IFC files) → G2-01 → Use Case Designer UI (02–08) → Semantic Mapper (12–18) → 10, 09, 19, 20 → 21.
