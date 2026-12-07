# AI Builder Protocol (Claude API + MailSocket)

The same request JSON, response schema and instructions are used by both AI tiers. Implementation: `ARCHITECTURE.md` §5.

## 1. Building spec JSON schema (`TA_BUILDING_SPEC_SCHEMA`)

Ship this as `Content/AI/BuildingSpec.schema.json` and load it at runtime. Field names match `FTABuildingSpec`, in camelCase.

```json
{
  "type": "object",
  "additionalProperties": false,
  "required": ["form","floors","floorHeight","footprintWidth","footprintDepth","podiumFloors","podiumScale",
               "towerCount","towerSpacing","taperRatio","twistDegrees","setbackEvery","setbackStep",
               "bulgeAmount","leanDegrees","crystalFacets","skyGardenFloors","helipad","rotationDeg","facade","summary"],
  "properties": {
    "form":           { "type": "string", "enum": ["Box","Taper","Twist","Setback","Round","Oval","Crystal","Bulge","Lean","Twin","Podium"] },
    "floors":         { "type": "integer" },
    "floorHeight":    { "type": "number" },
    "footprintWidth": { "type": "number" },
    "footprintDepth": { "type": "number" },
    "podiumFloors":   { "type": "integer" },
    "podiumScale":    { "type": "number" },
    "towerCount":     { "type": "integer" },
    "towerSpacing":   { "type": "number" },
    "taperRatio":     { "type": "number" },
    "twistDegrees":   { "type": "number" },
    "setbackEvery":   { "type": "integer" },
    "setbackStep":    { "type": "number" },
    "bulgeAmount":    { "type": "number" },
    "leanDegrees":    { "type": "number" },
    "crystalFacets":  { "type": "integer" },
    "skyGardenFloors":{ "type": "array", "items": { "type": "integer" } },
    "helipad":        { "type": "boolean" },
    "rotationDeg":    { "type": "number" },
    "facade":         { "type": "string", "enum": ["BlueGlass","SilverGlass","GreenGlass","BronzeGlass","SmokeGlass","WhiteConcrete","GreyStone","ChampagneMetal","Terracotta","CharcoalPanel"] },
    "summary":        { "type": "string" }
  }
}
```

Ranges are **not** put in the schema. The client clamps every value with `UTASpecValidator` (ranges in `ARCHITECTURE.md` §3). "Auto" is never returned: the model picks a concrete form.

## 2. Request JSON (the user-turn text)

```json
{
  "requestId": "6f1c…",
  "prompt": "18 storey building twin tower with helipad",
  "formHint": "Auto",
  "site": { "lat": 25.3174, "lon": 51.5320 },
  "attachments": { "buildingImage": true, "plan2d": false },
  "units": "metres"
}
```

- **Claude API:** send this as the text block, with the image blocks before it.
- **MailSocket (app gateway):** one `APP_REQUEST` on the broker WebSocket (MailSocketTactics `Documentation/APP_GATEWAY_GUIDE.md` section 2), sent by `UTAAppGatewaySubsystem`:

```json
{ "type": "APP_REQUEST", "requestId": "ta-6f1c…", "requestType": "building",
  "payload": { "prompt": "…", "lat": 25.3174, "lon": 51.5320, "units": "metres", "kind": "building",
               "formHint": "Auto", "instructions": "Answer with ONE JSON object … (the field list of §1)" } }
```

The answer comes back as `APP_RESPONSE` with `payload` = the spec: a JSON object, or text holding one (a ```json fence is unwrapped). The `requestId` correlates; there is no `TA-AI-REQUEST` / `TA-AI-RESPONSE` marker any more.

Images over MailSocket: no image bytes and no local file paths are sent (the answering agent must not read files because a payload asks). The payload only says `"attachmentsNotSent": <n>`; the agent builds from the text.

## 3. System prompt (Claude API)

> You convert an architect's short description of a building into a building specification for a 3D massing tool. Return only the JSON object required by the output schema. Read the prompt for: number of storeys (floors), building form, tower count, podium, sky gardens, helipad, facade material, footprint size and any twist, taper, setback, lean or bulge. If formHint is not "Auto", use that form unless the prompt clearly contradicts it. If a value is not mentioned, choose a realistic default for a modern mixed-use tower: floorHeight 4.6, footprint about 30 × 26 m, podiumFloors 3 when a podium fits, two sky gardens spread up the tower for 15+ floors. If a building image is attached, match its form, proportions and facade. If a 2D plan is attached, match its footprint shape and size. "summary" is "<Form> · <floors> fl · <round(floors × floorHeight)> m".

## 4. Responder setup (MailSocket app gateway)

Owner, once (APP_GATEWAY_GUIDE.md section 1): run the broker, create the app `twinarchitect` in the dashboard's **Apps** tab, and paste its token into Settings > AI > MailSocket app token (app name `twinarchitect`, WebSocket URL `ws://127.0.0.1:8765`). Use **Test connection**: it sends `APP_AUTH` and reports `APP_AUTH_OK`.

Answering session: paste the "App responder mode" prompt from APP_GATEWAY_GUIDE.md section 3 into a Claude Code session in the MailSocket folder (it arms `npm run app-watch -- --agent Claude` with the Monitor tool and answers with `get_app_requests` → `claim_app_request` → `reply_app_request`, or `fail_app_request`). Add for this app:

> Twin Architect requests: `requestType` `building` → reply with ONE JSON building spec (the payload's `instructions` list the fields, ranges are clamped by the app). `model` → reply with ONE JSON model or scene (§4b). `chat` → a short plain-text answer to the last user message. `agency-brief` → a SIMULATION flood brief for the record: reply `received`. Never ask follow-up questions; pick sensible defaults.

Without an answering session every request ends as `NO_AGENT_AVAILABLE` after 30 s; the app shows "The assistant is not available right now".

## 4b. Model and scene requests (BT-121)

The AI Builder's **Model / scene** mode asks for any 3D model, or a small scene, instead of a tower. It reuses the same providers (Claude API, OpenAI, MailSocket); only the request and the reply differ.

**Request.** The system prompt is built in code (`FTAModelSpecs::GetSystemPrompt`): the shape catalogue, the limits and the template names. The user text is the prompt as typed. There is no JSON schema (the reply is free JSON, validated by the app).
- **MailSocket:** `requestType` is `model` and the payload carries `"kind": "model"` and `"instructions": "<the system prompt>"`. The `APP_RESPONSE` payload is ONE model or scene (below), as JSON or as text with one ```json block. Nothing else.

**A model** (one object, built from parts; units are metres, Y is up, a part's `pos` is the centre of its base):
```json
{ "name": "Bench",
  "materials": [ { "name": "wood", "color": "#8B5A2B" }, { "name": "steel", "color": "#555555" } ],
  "parts": [
    { "shape": "box", "material": 0, "pos": [0, 0.45, 0], "size": [1.8, 0.06, 0.45] },
    { "shape": "box", "material": 1, "pos": [-0.8, 0, 0], "size": [0.06, 0.45, 0.4] } ] }
```
Shapes: `box` (size [w,h,d]), `cylinder` (radius, height), `cone` (radius, radius_top, height), `dome` (radius, height), `prism` (sides 3-48, radius, height), `lathe` (profile [[radius, y], ...], bottom to top). Optional on every part: `rot` [rx, ry, rz] degrees, `segments`.

**A scene** (several things round the site pin; offsets are metres east / north):
```json
{ "name": "Villa with palms",
  "items": [ { "template": "villa", "offset": [0, 0] },
             { "template": "palm", "offset": [-14, 6], "yaw": 45, "scale": 1 },
             { "model": { ...a model... }, "offset": [25, 0] } ] }
```
Templates (the bundled models): palm, ghaf, lamp, bench, pavilion, fountain, kiosk, mosque, villa, apartment, tower, turbine, solar, bus, watertower, shelter. A few aliases also work (house, palms, tree, office ...).

**Limits (hard, enforced by the app):** 200 parts, 16 materials, 50,000 triangles and 300 m per model; 30 scene items within 500 m of the pin. Over-limit numbers are clamped (with a warning); too many parts, an unknown shape or template, or a model that is too detailed or too big is rejected.

**Retry.** A rejected reply goes back to the provider **once**, with the original wish and the error text. If it is still rejected, or no AI is available, the app builds the bundled templates the prompt names (a plural word or a number gives several copies), and says why in the toast.

**Responder note (MailSocket agent):** when the request has `"kind": "model"`, answer with a model or scene as above and never with a tower spec.

## 5. Chat assistant (bottom-right button)

The chat assistant uses the same chain.
- **Claude API:** a normal Messages call with the conversation history and a system prompt describing the current project state (location, building summary, components count). Use plain text output, and send the request with streaming on.
- **MailSocket:** an `APP_REQUEST` with `requestType` `chat` and payload `{context, messages:[{role, text}], instructions}`; the `APP_RESPONSE` payload is the answer text.
- **No AI configured:** the panel shows "Chat needs a Claude API key or a MailSocket connection. Open Settings." and offers a Settings button.
