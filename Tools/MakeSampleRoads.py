#!/usr/bin/env python3
"""
Writes GeoJSON test files for "Upload roads (GeoJSON)" (BT-47 / card 45) into Saved/SampleRoads/ (or the folder given).

    roads_5000.geojson   5,000 LineStrings x 6 vertices around Doha West Bay (25,000 segments): the "~5 k segments, < 3 s" case.
    mixed_shapes.geojson 2 roads + a MultiLineString + a Point and a Polygon: roads draw, the toast says N other shapes were skipped.
    bad_crs.geojson      declares EPSG:3857: refused with a clear message, nothing changes.
    broken.geojson       cut off in the middle: one error toast, no crash, nothing changes.

Standard library only; synthetic data (no third-party or real map data).
Usage:  python Tools/MakeSampleRoads.py [output_folder]
"""
import json
import random
import sys
from pathlib import Path

CENTRE_LAT, CENTRE_LON = 25.3060, 51.5216       # Doha West Bay, the project default
DEG_PER_M_LAT = 1.0 / 110540.0
DEG_PER_M_LON = 1.0 / 111320.0 / 0.9036          # cos(25.3 deg) ~ 0.9036


def feature(coords, kind="LineString", props=None):
    return {"type": "Feature", "properties": props or {}, "geometry": {"type": kind, "coordinates": coords}}


def collection(features, extra=None):
    doc = {"type": "FeatureCollection", "features": features}
    if extra:
        doc.update(extra)
    return doc


def random_line(rng, vertices=6, spread_m=2000.0, step_m=60.0):
    lat = CENTRE_LAT + rng.uniform(-spread_m, spread_m) * DEG_PER_M_LAT
    lon = CENTRE_LON + rng.uniform(-spread_m, spread_m) * DEG_PER_M_LON
    heading = rng.uniform(0, 6.2831853)
    pts = []
    import math
    for _ in range(vertices):
        pts.append([round(lon, 6), round(lat, 6)])
        heading += rng.uniform(-0.5, 0.5)
        lat += math.cos(heading) * step_m * DEG_PER_M_LAT
        lon += math.sin(heading) * step_m * DEG_PER_M_LON
    return pts


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent.parent / "Saved" / "SampleRoads"
    out.mkdir(parents=True, exist_ok=True)
    rng = random.Random(20261204)

    big = collection([feature(random_line(rng), props={"name": "Road %d" % i}) for i in range(5000)])
    (out / "roads_5000.geojson").write_text(json.dumps(big, separators=(",", ":")), encoding="utf-8")

    mixed = collection([
        feature(random_line(rng)),
        feature(random_line(rng)),
        feature([random_line(rng), random_line(rng)], "MultiLineString"),
        feature([CENTRE_LON, CENTRE_LAT], "Point"),
        feature([[[51.51, 25.30], [51.52, 25.30], [51.52, 25.31], [51.51, 25.30]]], "Polygon"),
    ])
    (out / "mixed_shapes.geojson").write_text(json.dumps(mixed, indent=1), encoding="utf-8")

    bad_crs = collection([feature(random_line(rng))],
                         {"crs": {"type": "name", "properties": {"name": "urn:ogc:def:crs:EPSG::3857"}}})
    (out / "bad_crs.geojson").write_text(json.dumps(bad_crs), encoding="utf-8")

    text = json.dumps(collection([feature(random_line(rng)) for _ in range(20)]))
    (out / "broken.geojson").write_text(text[: len(text) // 2], encoding="utf-8")

    for f in sorted(out.glob("*.geojson")):
        print("wrote %s (%d bytes)" % (f, f.stat().st_size))


if __name__ == "__main__":
    main()
