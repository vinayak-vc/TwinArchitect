#!/usr/bin/env python3
"""G2-10 (BT-105): writes the 7 urban blueprints to Content/Data/UseCases/blueprints/<id>.json.

Each file is an FTAUseCaseDef in the project's JSON shape (rule model v2) plus "requiredFeeds" (the feed ids it reads: all exist in
Rules/TARuleFeeds.cpp, all SYNTHETIC). Only Flood Early Warning comes from the reference video; the other six are drafted by us and
are placeholders for the owner to review ("default - tune for your city").  Re-run after editing; the tests validate every file.
"""
import json
import os

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Content", "Data", "UseCases", "blueprints")
DISTRICT = "district:west-bay"


def act(kind, **params):
    return {"kind": kind, "params": {k: str(v) for k, v in params.items()}, "bStopOnFailure": False}


def threshold(src, op, value, unit, **extra):
    t = {"kind": "SensorThreshold", "sourceId": src, "operator": op, "value": value, "value2": 0.0, "unit": unit}
    t.update(extra)
    return t


def cond(src, op, value, unit):
    return {"sourceId": src, "operator": op, "value": value, "value2": 0.0, "unit": unit}


def kpi(label, target, unit, key=""):
    return {"label": label, "target": str(target), "unit": unit, "measureKey": key}


BLUEPRINTS = [
    dict(id="flood_early_warning", name="Flood Early Warning", sector="Public Safety",
         objective="Detect coastal surge early and coordinate a response before low-lying assets are affected.",
         trigger=threshold("wl_corniche", "RisesAbove", 18, "cm"),
         logic="Any", conditions=[cond("tide_offshore", "IsAbove", 1.8, "m"), cond("wx_forecast_rain", "IsAbove", 60, "% rain")],
         actions=[act("SendAlert", severity="High", message="{sensor} reached {value} in {district}"),
                  act("RaiseWorkOrder", title="Inspect {sensor} in {district}", crew="Field crew A", priority="High"),
                  act("NotifyTeam", team="Ops duty"),
                  act("RunSimulation", rainfallMm=150)],
         kpis=[kpi("Earlier warning", -45, "min"), kpi("Assets protected", 18, ""), kpi("Sensor uptime", 99.2, "%", "sensorUptime"),
               kpi("Agencies alerted", 3, "", "agenciesAlerted")],
         feeds=["wl_corniche", "tide_offshore", "wx_forecast_rain"]),
    dict(id="traffic_congestion_relief", name="Traffic Congestion Relief", sector="Transportation",
         objective="Keep the main corridor moving: react when speed collapses while an incident or event is active.",
         trigger=threshold("traffic_flow_kmh", "FallsBelow", 20, "km/h"),
         logic="Any", conditions=[cond("traffic_incident", "Equals", 1, ""), cond("traffic_volume_vph", "IsAbove", 3800, "veh/h")],
         actions=[act("UpdateDashboard", status="{usecase}: corridor speed {value} at {time}"),
                  act("SendControlCommand", target="Signal plan C", command="EXTEND_GREEN"),
                  act("PublicAdvisory", text="Heavy traffic on the corridor in {district}. Allow extra time or use an alternative route.")],
         kpis=[kpi("Faster clearance", -20, "%"), kpi("Corridors covered", 1, ""), kpi("Sensor uptime", 99.0, "%", "sensorUptime")],
         feeds=["traffic_flow_kmh", "traffic_incident", "traffic_volume_vph"]),
    dict(id="energy_peak_shaving", name="Energy Peak Shaving", sector="Energy & Utilities",
         objective="Cut the district's peak load by trimming cooling setpoints inside the peak tariff window.",
         trigger=threshold("energy_load_mw", "RisesAbove", 42, "MW"),
         logic="All", conditions=[cond("peak_window", "Equals", 1, "")],
         actions=[act("SendControlCommand", target="Building HVAC group", command="SETPOINT +2C"),
                  act("NotifyTeam", team="Energy desk")],
         kpis=[kpi("Peak reduction", 8, "%"), kpi("Buildings enrolled", 12, "")],
         feeds=["energy_load_mw", "peak_window"]),
    dict(id="air_quality_response", name="Air Quality Response", sector="Environment",
         objective="Warn residents and operators when air quality drops while the wind is too weak to clear it.",
         trigger=threshold("aqi_west_bay", "RisesAbove", 100, "AQI"),
         logic="All", conditions=[cond("wind_speed", "IsBelow", 3, "m/s")],
         actions=[act("PublicAdvisory", text="Air quality is poor in {district}. Sensitive groups should stay indoors."),
                  act("SendAlert", severity="Medium", message="{sensor} at {value} in {district}"),
                  act("UpdateDashboard", status="{usecase}: AQI {value} at {time}")],
         kpis=[kpi("Earlier advisory", -30, "min"), kpi("Sensor uptime", 98.0, "%", "sensorUptime")],
         feeds=["aqi_west_bay", "wind_speed"]),
    dict(id="crowd_safety", name="Crowd Safety", sector="Public Safety",
         objective="Prevent crush risk in the event zone by reacting to rising crowd density.",
         trigger=threshold("crowd_density", "RisesAbove", 4, "p/m2"),
         logic="Any", conditions=[],
         actions=[act("SendAlert", severity="High", message="{sensor} reached {value} in {district}"),
                  act("NotifyTeam", team="Event safety"),
                  act("UpdateDashboard", status="{usecase}: density {value} at {time}")],
         kpis=[kpi("Earlier warning", -15, "min"), kpi("Zones covered", 1, "")],
         feeds=["crowd_density"]),
    dict(id="water_leak_detection", name="Water Leak Detection", sector="Energy & Utilities",
         objective="Find hidden leaks from the night-flow anomaly and send a crew before water is lost.",
         trigger=threshold("night_flow_anomaly", "RisesAbove", 15, "%"),
         logic="Any", conditions=[],
         actions=[act("RaiseWorkOrder", title="Check for a leak near {sensor} in {district}", crew="Water crew", priority="Medium"),
                  act("NotifyTeam", team="Water network desk")],
         kpis=[kpi("Water saved", 12, "%"), kpi("Zones monitored", 4, "")],
         feeds=["night_flow_anomaly"]),
    dict(id="waste_collection_optimisation", name="Waste Collection Optimisation", sector="Environment",
         objective="Collect only the bins that are nearly full, planned every morning.",
         trigger={"kind": "Schedule", "scheduleKind": "DailyAt", "dailyAt": "05:00", "everyMin": 15, "sourceId": "", "operator": "RisesAbove",
                  "value": 0.0, "value2": 0.0, "unit": "", "windowMin": 30},
         logic="Any", conditions=[cond("bin_fill_pct", "IsAbove", 80, "%")],
         actions=[act("RaiseWorkOrder", title="Collection route for full bins in {district}", crew="Waste crew", priority="Medium"),
                  act("UpdateDashboard", status="{usecase}: route planned at {time}")],
         kpis=[kpi("Fewer trips", -20, "%"), kpi("Bins monitored", 150, "")],
         feeds=["bin_fill_pct"]),
]


def main():
    os.makedirs(OUT, exist_ok=True)
    for b in BLUEPRINTS:
        doc = {
            "name": b["name"], "sector": b["sector"], "deployToDistrictId": DISTRICT, "objective": b["objective"],
            "blueprintId": b["id"], "trigger": b["trigger"],
            "conditions": {"logic": b["logic"], "conditions": b["conditions"]},
            "actions": b["actions"], "targetKpis": b["kpis"], "status": "Draft", "version": 0, "cooldownMin": 10,
            "requiredFeeds": b["feeds"],
            "note": "Thresholds are placeholders: default - tune for your city. Drafted by the app team; owner review pending." if b["id"] != "flood_early_warning"
            else "From the reference video. Thresholds editable.",
        }
        with open(os.path.join(OUT, b["id"] + ".json"), "w", encoding="utf-8") as fh:
            json.dump(doc, fh, indent=2)
        print("wrote", b["id"])


if __name__ == "__main__":
    main()
