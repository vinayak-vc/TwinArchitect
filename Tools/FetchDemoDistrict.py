#!/usr/bin/env python3
"""BT-127: build the REAL-MAP source of the demo preset's district and store it as Content/Data/Demo/district_source.json.

Sources (no key, nothing secret is read or written):
  * OpenStreetMap through the public Overpass API (one request, only a bounding box is sent): coastline, water polygons,
    parks and gardens.  Data (c) OpenStreetMap contributors, ODbL 1.0.
  * Content/Data/Twin/westbay_roads.geojson and westbay_buildings.geojson, already fetched by Tools/FetchTwinData.py.

The result is cropped to a circle around the project location and converted to METRES east / north of the demo's map centre
(Demo/TADemoPreset.h CentreLat / CentreLon), so the C++ preset builder needs no projection code:
  roads      [{class, name, width, pts:[[e,n],...]}]   roads that are not motorway/trunk links drawn as ramps
  buildings  [[e,n],...] rings                          REAL footprints: nothing is ever placed on top of one
  parks      [[e,n],...] rings                          REAL parks / gardens
  water      [[e,n],...] rings                          REAL water polygons
  coast      [[e,n],...] lines                          REAL coastline; in OSM the land is on the LEFT of the way direction

Usage:  python Tools/FetchDemoDistrict.py [--radius 1500] [--offline-cache FILE]
"""
import argparse
import json
import math
import os
import sys
import time
import urllib.parse
import urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
CENTRE_LAT, CENTRE_LON = 25.3060, 51.5216          # FTADemoPreset::CentreLat / CentreLon
DISTRICT_E, DISTRICT_N = -800.0, 0.0                # the project location: West Bay land that runs up to the real shoreline
M_PER_DEG_LAT = 111320.0
ENDPOINTS = ["https://overpass-api.de/api/interpreter", "https://overpass.kumi.systems/api/interpreter"]
USER_AGENT = "TwinArchitect-data-fetch/1.0 (digital twin research)"
ROAD_WIDTH = {"motorway": 22, "trunk": 20, "primary": 16, "secondary": 14, "tertiary": 12, "local": 9, "service": 6}


def to_m(lon, lat):
    return ((lon - CENTRE_LON) * M_PER_DEG_LAT * math.cos(math.radians(CENTRE_LAT)), (lat - CENTRE_LAT) * M_PER_DEG_LAT)


def overpass(query):
    last = None
    for url in ENDPOINTS:
        for attempt in range(2):
            try:
                req = urllib.request.Request(url, data=urllib.parse.urlencode({"data": query}).encode(), headers={"User-Agent": USER_AGENT})
                with urllib.request.urlopen(req, timeout=120) as r:
                    return json.loads(r.read().decode("utf-8"))
            except Exception as e:  # network / rate limit: try the next attempt or endpoint
                last = e
                time.sleep(3)
    raise RuntimeError(f"Overpass failed: {last}")


def ways(data):
    out = []
    for el in data.get("elements", []):
        if el.get("type") == "way" and el.get("geometry"):
            out.append((el.get("tags", {}), [to_m(p["lon"], p["lat"]) for p in el["geometry"]]))
    return out


def near(pts, r):
    return any(math.hypot(e - DISTRICT_E, n - DISTRICT_N) <= r for e, n in pts)


def rnd(pts):
    return [[round(e, 1), round(n, 1)] for e, n in pts]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--radius", type=float, default=1300.0)
    ap.add_argument("--offline-cache", default=None, help="read/write the Overpass answer here (so a re-run needs no network)")
    args = ap.parse_args()
    r = args.radius
    pad = r + 400.0  # a margin so a coastline just outside the circle still decides what is sea inside it
    lat0 = CENTRE_LAT + (DISTRICT_N - pad) / M_PER_DEG_LAT
    lat1 = CENTRE_LAT + (DISTRICT_N + pad) / M_PER_DEG_LAT
    k = M_PER_DEG_LAT * math.cos(math.radians(CENTRE_LAT))
    lon0 = CENTRE_LON + (DISTRICT_E - pad) / k
    lon1 = CENTRE_LON + (DISTRICT_E + pad) / k
    bb = f"({lat0:.5f},{lon0:.5f},{lat1:.5f},{lon1:.5f})"
    query = (f'[out:json][timeout:90];(way["natural"="coastline"]{bb};way["natural"="water"]{bb};way["landuse"="basin"]{bb};'
             f'way["leisure"~"^(park|garden)$"]{bb};way["landuse"~"^(grass|recreation_ground)$"]{bb};);out geom;')
    if args.offline_cache and os.path.exists(args.offline_cache):
        data = json.load(open(args.offline_cache, encoding="utf-8"))
    else:
        data = overpass(query)
        if args.offline_cache:
            json.dump(data, open(args.offline_cache, "w", encoding="utf-8"))
    coast, water, parks = [], [], []
    for tags, pts in ways(data):
        if tags.get("natural") == "coastline":
            coast.append(pts)
        elif tags.get("natural") == "water" or tags.get("landuse") == "basin":
            if len(pts) >= 4:
                water.append(pts)
        elif len(pts) >= 4 and near(pts, r):
            parks.append(pts)

    roads = []
    rd = json.load(open(os.path.join(ROOT, "Content/Data/Twin/westbay_roads.geojson"), encoding="utf-8"))
    for f in rd["features"]:
        p = f["properties"]
        pts = [to_m(lon, lat) for lon, lat in f["geometry"]["coordinates"]]
        if near(pts, r) and not p.get("tunnel"):
            roads.append({"class": p["class"], "name": p.get("name", ""), "width": ROAD_WIDTH.get(p["class"], 9), "pts": rnd(pts)})
    blds = []
    bd = json.load(open(os.path.join(ROOT, "Content/Data/Twin/westbay_buildings.geojson"), encoding="utf-8"))
    for f in bd["features"]:
        ring = [to_m(lon, lat) for lon, lat in f["geometry"]["coordinates"][0]]
        if near(ring, r):
            blds.append(rnd(ring))
    out = {"source": "OpenStreetMap (c) contributors, ODbL 1.0; Tools/FetchDemoDistrict.py", "centreLat": CENTRE_LAT, "centreLon": CENTRE_LON,
           "districtE": DISTRICT_E, "districtN": DISTRICT_N, "radiusM": r,
           "roads": roads, "buildings": blds, "parks": [rnd(p) for p in parks], "water": [rnd(p) for p in water], "coast": [rnd(c) for c in coast]}
    path = os.path.join(ROOT, "Content/Data/Demo/district_source.json")
    with open(path, "w", encoding="utf-8") as fh:
        json.dump(out, fh, separators=(",", ":"))
    print(f"wrote {path}: {len(roads)} roads, {len(blds)} buildings, {len(parks)} parks, {len(water)} water, {len(coast)} coastline ways, "
          f"{os.path.getsize(path)} bytes")


if __name__ == "__main__":
    sys.exit(main())
