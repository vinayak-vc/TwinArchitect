#!/usr/bin/env python3
"""BT-94 (G3-30): fetch REAL city data for the digital twin and store it as compact GeoJSON in Content/Data/Twin.

Source: OpenStreetMap through the public Overpass API (data (c) OpenStreetMap contributors, ODbL). It is the same open data
Esri's "OpenStreetMap 3D Buildings" layer is built from, so what the twin analyses is what the map shows. No key is needed and
nothing secret is read or written.

Writes (next to a manifest.json that records the source, licence, bounding box, counts and the fetch date):
    <area>_buildings.geojson   building footprints with height / levels / name / use
    <area>_roads.geojson       the classified road network (class, name, one-way, speed, lanes)
    <area>_facilities.geojson  critical facilities (hospitals, clinics, schools, universities, fire stations, police, shelters,
                               pumping stations, power substations) with their REAL names (bus shelters are NOT emergency
                               shelters, so amenity=shelter is not fetched; parking lots, gates and wards of a hospital are dropped)

Never invents anything: a facility without a name keeps an empty name, and a building without a height is marked
"heightEstimated" with the default of 3.2 m per level (levels default 2) so the dashboards can flag it as an estimate.

Usage:  python Tools/FetchTwinData.py [--area westbay] [--bbox south,west,north,east] [--out Content/Data/Twin]
"""
import argparse
import datetime
import json
import os
import re
import sys
import time
import urllib.parse
import urllib.request

ENDPOINTS = [
    "https://overpass-api.de/api/interpreter",
    "https://overpass.kumi.systems/api/interpreter",
]
USER_AGENT = "TwinArchitect-data-fetch/1.0 (digital twin research)"
AREAS = {
    # West Bay, Doha: the "Doha flood resilience" demo area of the reference video.
    "westbay": (25.290, 51.490, 25.345, 51.550),
}
HIGHWAY_CLASSES = {
    "motorway": "motorway", "motorway_link": "motorway", "trunk": "trunk", "trunk_link": "trunk",
    "primary": "primary", "primary_link": "primary", "secondary": "secondary", "secondary_link": "secondary",
    "tertiary": "tertiary", "tertiary_link": "tertiary", "unclassified": "local", "residential": "local",
    "living_street": "local", "service": "service",
}
FACILITY_KINDS = [
    ("amenity", "hospital", "hospital"), ("amenity", "clinic", "clinic"), ("amenity", "school", "school"),
    ("amenity", "university", "university"), ("amenity", "fire_station", "fire_station"), ("amenity", "police", "police"),
    ("amenity", "pumping_station", "pumping_station"),
    ("man_made", "pumping_station", "pumping_station"), ("power", "substation", "substation"),
]
# Kinds that are infrastructure: kept even without a name (labelled by their kind). Everything else needs a real name.
INFRASTRUCTURE = {"pumping_station", "substation"}
# Points of interest that OSM files under a hospital / school but are not the facility itself.
NOT_THE_FACILITY = re.compile(r"parking|gate|entrance|exit|ward|pharmacy|canteen|cafeteria|helipad|trauma|emergency|reception|bus", re.I)
LEVEL_HEIGHT_M = 3.2
DEFAULT_LEVELS = 2


def overpass(query, attempts=3):
    body = urllib.parse.urlencode({"data": query}).encode("utf-8")
    last = None
    for attempt in range(attempts):
        for url in ENDPOINTS:
            try:
                req = urllib.request.Request(url, data=body, headers={"User-Agent": USER_AGENT})
                with urllib.request.urlopen(req, timeout=120) as resp:
                    return json.loads(resp.read().decode("utf-8"))
            except Exception as ex:  # network, timeout, bad JSON: try the next mirror / attempt
                last = ex
                time.sleep(2 + attempt * 3)
    raise RuntimeError("Overpass failed: %s" % last)


def number(text):
    """The first number in a tag value such as '12', '12 m', '12.5'; None when there is none."""
    if text is None:
        return None
    m = re.search(r"-?\d+(?:[.,]\d+)?", str(text))
    return float(m.group(0).replace(",", ".")) if m else None


def ring(geometry):
    pts = [[round(p["lon"], 7), round(p["lat"], 7)] for p in geometry]
    if len(pts) >= 2 and pts[0] != pts[-1]:
        pts.append(pts[0])
    return pts


def building_use(tags):
    b = tags.get("building", "yes")
    if b in ("house", "residential", "apartments", "villa", "detached", "terrace", "dormitory"):
        return "residential"
    if b in ("commercial", "retail", "office", "hotel", "supermarket", "kiosk"):
        return "commercial"
    if b in ("industrial", "warehouse", "factory"):
        return "industrial"
    if b in ("hospital", "clinic"):
        return "health"
    if b in ("school", "university", "college", "kindergarten"):
        return "education"
    if b in ("mosque", "church", "religious", "temple"):
        return "religious"
    if b in ("government", "public", "civic", "fire_station", "police"):
        return "civic"
    am = tags.get("amenity", "")
    return {"hospital": "health", "clinic": "health", "school": "education", "university": "education"}.get(am, "other")


def fetch_buildings(bbox):
    s, w, n, e = bbox
    q = '[out:json][timeout:110];(way["building"](%f,%f,%f,%f););out tags geom;' % (s, w, n, e)
    data = overpass(q)
    feats = []
    for el in data.get("elements", []):
        geom = el.get("geometry")
        if el.get("type") != "way" or not geom or len(geom) < 4:
            continue
        tags = el.get("tags", {})
        height = number(tags.get("height")) or number(tags.get("building:height"))
        levels = number(tags.get("building:levels"))
        estimated = False
        if height is None and levels is None:
            levels, estimated = DEFAULT_LEVELS, True
        if height is None:
            height = round(levels * LEVEL_HEIGHT_M, 1)
            estimated = True
        if levels is None:
            levels = max(1, round(height / LEVEL_HEIGHT_M))
        feats.append({
            "type": "Feature",
            "properties": {
                "id": "w%d" % el["id"], "name": tags.get("name:en") or tags.get("name") or "",
                "use": building_use(tags), "levels": int(levels), "heightM": round(float(height), 1),
                "heightEstimated": estimated,
            },
            "geometry": {"type": "Polygon", "coordinates": [ring(geom)]},
        })
    return feats


def fetch_roads(bbox):
    s, w, n, e = bbox
    classes = "|".join(sorted(HIGHWAY_CLASSES))
    q = '[out:json][timeout:110];(way["highway"~"^(%s)$"](%f,%f,%f,%f););out tags geom;' % (classes, s, w, n, e)
    data = overpass(q)
    feats = []
    for el in data.get("elements", []):
        geom = el.get("geometry")
        tags = el.get("tags", {})
        cls = HIGHWAY_CLASSES.get(tags.get("highway"))
        if el.get("type") != "way" or not geom or len(geom) < 2 or not cls:
            continue
        feats.append({
            "type": "Feature",
            "properties": {
                "id": "w%d" % el["id"], "name": tags.get("name:en") or tags.get("name") or "", "class": cls,
                "oneway": tags.get("oneway") in ("yes", "true", "1") or tags.get("junction") == "roundabout",
                "maxspeed": number(tags.get("maxspeed")), "lanes": int(number(tags.get("lanes")) or 0),
                "bridge": tags.get("bridge") not in (None, "no"), "tunnel": tags.get("tunnel") not in (None, "no"),
            },
            "geometry": {"type": "LineString", "coordinates": [[round(p["lon"], 7), round(p["lat"], 7)] for p in geom]},
        })
    return feats


def fetch_facilities(bbox):
    s, w, n, e = bbox
    parts = []
    for key, value, _ in FACILITY_KINDS:
        for kind in ("node", "way"):
            parts.append('%s["%s"="%s"](%f,%f,%f,%f);' % (kind, key, value, s, w, n, e))
    q = "[out:json][timeout:110];(%s);out tags center;" % "".join(parts)
    data = overpass(q)
    kinds = {(k, v): kind for k, v, kind in FACILITY_KINDS}
    seen = set()
    feats = []
    for el in data.get("elements", []):
        tags = el.get("tags", {})
        kind = None
        for (k, v), name in kinds.items():
            if tags.get(k) == v:
                kind = name
                break
        if kind is None:
            continue
        lat = el.get("lat") if el["type"] == "node" else (el.get("center") or {}).get("lat")
        lon = el.get("lon") if el["type"] == "node" else (el.get("center") or {}).get("lon")
        if lat is None or lon is None:
            continue
        name = tags.get("name:en") or tags.get("name") or ""
        if kind not in INFRASTRUCTURE and (not name or NOT_THE_FACILITY.search(name)):
            continue  # never invent a name; entrances / car parks / wards are not the facility
        ident = "%s%d" % ("n" if el["type"] == "node" else "w", el["id"])
        if ident in seen:
            continue
        seen.add(ident)
        feats.append({
            "type": "Feature",
            "properties": {
                "id": ident, "kind": kind, "name": name,
                "nameAr": tags.get("name:ar") or "",
            },
            "geometry": {"type": "Point", "coordinates": [round(lon, 7), round(lat, 7)]},
        })
    return feats


def write_geojson(path, features, note):
    doc = {"type": "FeatureCollection", "copyright": "(c) OpenStreetMap contributors, ODbL 1.0", "note": note, "features": features}
    with open(path, "w", encoding="utf-8") as f:
        json.dump(doc, f, ensure_ascii=False, separators=(",", ":"))
    return os.path.getsize(path)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--area", default="westbay", help="name used in the file names (default westbay)")
    ap.add_argument("--bbox", default=None, help="south,west,north,east (default: the area's box)")
    ap.add_argument("--out", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Content", "Data", "Twin"))
    args = ap.parse_args()

    bbox = tuple(float(x) for x in args.bbox.split(",")) if args.bbox else AREAS.get(args.area)
    if not bbox or len(bbox) != 4 or not (-90 <= bbox[0] < bbox[2] <= 90 and -180 <= bbox[1] < bbox[3] <= 180):
        sys.exit("Give a valid --bbox south,west,north,east (or a known --area).")
    if (bbox[2] - bbox[0]) > 0.5 or (bbox[3] - bbox[1]) > 0.5:
        sys.exit("That box is larger than 0.5 degrees: fetch a smaller area (be kind to the public Overpass servers).")
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)

    counts = {}
    sizes = {}
    for name, fetch, note in (
        ("buildings", fetch_buildings, "heightEstimated=true where OSM has neither height nor levels (default 2 levels x 3.2 m)."),
        ("roads", fetch_roads, "class: motorway, trunk, primary, secondary, tertiary, local, service."),
        ("facilities", fetch_facilities, "Real names only; an unnamed facility has an empty name."),
    ):
        print("fetching %s ..." % name, flush=True)
        feats = fetch(bbox)
        path = os.path.join(out, "%s_%s.geojson" % (args.area, name))
        sizes[name] = write_geojson(path, feats, note)
        counts[name] = len(feats)
        print("  %d features, %.1f KB -> %s" % (len(feats), sizes[name] / 1024.0, path), flush=True)
        time.sleep(2)  # one request every couple of seconds

    manifest = {
        "area": args.area, "bbox": {"south": bbox[0], "west": bbox[1], "north": bbox[2], "east": bbox[3]},
        "source": "OpenStreetMap via the Overpass API", "licence": "ODbL 1.0, (c) OpenStreetMap contributors",
        "fetchedUtc": datetime.datetime.utcnow().strftime("%Y-%m-%dT%H:%M:%SZ"), "counts": counts, "bytes": sizes,
        "tool": "Tools/FetchTwinData.py",
    }
    with open(os.path.join(out, "%s_manifest.json" % args.area), "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)
    print("done:", counts)


if __name__ == "__main__":
    main()
