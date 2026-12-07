# UI Asset Guide — SorealUI kit

Source: `D:\GISProject\SorealUI` (297 files). Owner approved using these PNGs for the Twin Architect UI (2026-12-03).
This **replaces the dark/crimson look from the reference video**. The app uses the Soreal light style.

## 1. Style tokens (sampled from the kit)

| Token | Value | From |
|---|---|---|
| Accent / primary | `#5D5FEF` | BlueButtonLandingPage, Slider_Fill_Bar |
| Accent tint (10% bg) | `#5862EB` @ ~10% alpha | Transperent_Blue_Button |
| Panel background | `#FFFFFF` | customization_panel_bg, Navigation_Bg |
| Panel border / track | `#CFD9DE` | Navigation_Bg border, Slider_Background |
| Neutral button | `#DEDFE4` | NEWS Direction On |
| Warm highlight (sun) | `#EFB15D` | SunRise Icon |
| Font | **Poppins** Regular / Medium / SemiBold / Thin | `Fonts/*.ttf` |

Panels are white, with 1 px `#CFD9DE` borders and roughly 12 px rounded corners. Buttons are indigo pills. Icons sit on white rounded-square tiles.

## 2. Import rules (UE 5.5)

- Copy the used PNGs into `Content/UI/Textures/<Area>/`. Rename them to `T_UI_<Name>` with no spaces (e.g. `T_UI_PanelBg`, `T_UI_Btn_Primary`).
- Texture settings: Compression = **UserInterface2D (RGBA)**, Mip Gen = **NoMipmaps**, Texture Group = **UI**, sRGB on.
- Use **Box / 9-slice** brush margins for every panel, button and field background (`customization_panel_bg`, `SunPosPopUp`, `Navigation_Bg`, `BlueButtonLandingPage`, `Input-Text-Field`, `Slider_*`), so they scale without stretching the corners.
- Fonts: import the 4 Poppins `.ttf` files into a Composite Font `F_Poppins`. **Ignore the `*.asset` files** (they are Unity TextMeshPro data and can't be used in Unreal).
- Put all brushes and colours in one **`DA_UITheme`** data asset (or a C++ `UTAUITheme`) so widgets never hard-code textures or colours.

## 3. Mapping to app features

| App area (card) | Use these kit images |
|---|---|
| Top bar (BT-4) | `0_HomeScreen/Navigation_Bg` (bar bg), `BurgerMenu/*` (menu, back, info, preferences), `0_HomeScreen/Share-Button`, `Common/Button-Background-White`, `LandingPage/BlueButtonLandingPage` (Save) |
| Left accordion panel (BT-4) | `00_CustomizationPanel/customization_panel_bg` + `customization_panel_popout`, `Square Select Button BG` (selected tile), `previous_btn` / `next_btn`, `PrefrenceScreen/DownArrow Icon` (expand chevron) |
| Map nav buttons (BT-4) | `NEWS Direction On/Off` + `NEWS Direction 3D Base/Indicator` (compass / north), `Brochure/zoom_in`, `zoom_out`, `zoom_control_background`, `CharController On/Off` + `Joystick*` (pedestrian mode), `WalkThrough On/Off` |
| Toasts (BT-4) | `Common/ToastMessage/*` |
| Location / text inputs (BT-4) | `Common/Input-Text-Field`, `LoginScreen/InputFieldImage LoginUi` |
| AI Builder panel (BT-7) | Form grid tiles: `Square Select Button BG`, `Common/global_checkbox_container`. Build button: `BlueButtonLandingPage`. Image/plan inputs: `MediaGallery/Image Icon`, `CAD Icon`. Use `common_gray_button` when disabled. |
| Floor plan popup (BT-7) | `FloorPlanDisplayPopup/*` (frame, room tiles), `0_HomeScreen/Layout Button`, `CAD View Button` |
| Facade / material (BT-7) | `00_CustomizationPanel/color_mat_bg`, `Square Select Button BG`, `Common/Slider_Background` + `Slider_Fill_Bar` + `PrefrenceScreen/Knob` (opacity), `0_HomeScreen/Object Change Button` |
| Theme rename (BT-7, optional) | `00_CustomizationPanel/ThemeRenamePopup/*` |
| Components panel (BT-10) | `Square Select Button BG`, `0_HomeScreen/noun-delete-5695308` (delete — see §4), `00_CustomizationPanel/edit`, `Lights/toggleon/off` (visibility), slider set as above |
| Time of day (BT-11) | `0_HomeScreen/SunPosPopUp` (popup frame), `SunPos WhiteBG`, `SunPosActivate BG`, `DayNightButton`, `SunPosition/SunRise Icon`, `Non  Icon` (noon), `Night  Icon`, slider set |
| Weather (BT-11) | Same popup + tile assets. There are **no weather icons** in the kit (see §5). |
| Layers (BT-12) | `MediaGallery/Layers Icon Button`, `Layers icon`, `Lights/toggleon` / `toggleoff`, `Common/checkbox_checked` / `unchecked` |
| My 3D models (BT-12) | `MediaGallery/Gallery View Button`, `GalleryView Button Image`, `Grid BG`, `PrefrenceScreen/GridOptions/*` |
| Dashboard / Console / Save (BT-13) | `LandingPage/*` buttons (`white_border_button`, `GrayButtonLandingPage`, `IndexCountBackground`), `Common/next_button_*` / `previous_button_*` |
| Screenshot / share (later) | `ImageCapture360/*`, `ShareImages/*` |
| Chat button (BT-8) | `Common/VoiceInteractionBG` + `Union 3` |

## 4. Do NOT ship (licence / brand risk)

| Files | Why |
|---|---|
| `Common/Mahindra_Icon.png`, `Common/Sierra_Logo.png`, `MediaGallery/FloorPlan & Layout Plan of the TATA Rio De Goa Dabolim.png` | Third-party company brands and project material |
| `Common/*Soreal*` logos (`BlackSoreal1`, `WhiteSoreal1`, `Soreal Logo In White`, `soreal new logo`) | Owner decided the app is **unbranded** — do not use |
| `LandingPage/Property_Image_*`, `PropertyThumbnail*`, `DemoBGPoster`, `LoginScreen/BG LoginUi`, `LoginScreenImage`, `MediaGallery/GalleryImage*`, `WalkThroughImage` | Photos/renders of unknown origin and licence. Use them as placeholders in dev builds only. |
| `noun-*.png` (menu, delete, furniture, sunset) | Noun Project icons. These need attribution or a paid licence: credit them in the splash/about screen or replace them. |
| Real-estate-only controls (`sitdown`, `Seatable Button`, door animation, `Interior` / `No Interior`, `AddCustomerIcon`, `MEP_*`, `walk01*` sprites, QR/login screens) | Not part of this app's feature set. Ignore them. |

## 5. Gaps to fill (design in the same style)

The kit has no icons for: weather (sunny, cloudy, rain, snow, fog), the 12 building forms (Box, Taper, Twist…), the 10 component types (road, waterway, tree, vehicle…), the AI/sparkle mark, helipad, or explode/collapse floors.
Make these as simple line icons in `#1F2A44`-style navy on white tiles, matching `Layers Icon Button` (2 px stroke, rounded caps, 64 px and 128 px). Do not copy icons from other apps or icon sets without checking their licence.
