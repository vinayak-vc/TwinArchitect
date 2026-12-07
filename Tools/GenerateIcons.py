import os
from PIL import Image, ImageDraw

NAVY = (0x1F, 0x2A, 0x44, 255)
TRANSPARENT = (0, 0, 0, 0)

BASE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_64 = os.path.join(BASE_DIR, "Content", "UI", "Source", "Icons_64")
OUT_128 = os.path.join(BASE_DIR, "Content", "UI", "Source", "Icons_128")
os.makedirs(OUT_64, exist_ok=True)
os.makedirs(OUT_128, exist_ok=True)

def draw_icon(name, draw_fn):
    for size, out_dir in [(64, OUT_64), (128, OUT_128)]:
        img = Image.new("RGBA", (size, size), TRANSPARENT)
        d = ImageDraw.Draw(img)
        s = size / 64.0
        w = max(2, int(round(2.5 * s)))
        draw_fn(d, s, w)
        img.save(os.path.join(out_dir, f"T_UI_Icon_{name}.png"))

def box(d, s, w):
    d.rectangle([16*s, 12*s, 48*s, 52*s], outline=NAVY, width=w)
    d.line([16*s, 26*s, 48*s, 26*s], fill=NAVY, width=w)
    d.line([16*s, 39*s, 48*s, 39*s], fill=NAVY, width=w)

def taper(d, s, w):
    d.polygon([(22*s, 12*s), (42*s, 12*s), (50*s, 52*s), (14*s, 52*s)], outline=NAVY, width=w)

def twist(d, s, w):
    d.polygon([(20*s, 12*s), (44*s, 12*s), (38*s, 32*s), (46*s, 52*s), (18*s, 52*s), (26*s, 32*s)], outline=NAVY, width=w)

def setback(d, s, w):
    d.polygon([(24*s, 12*s), (40*s, 12*s), (40*s, 26*s), (46*s, 26*s), (46*s, 40*s), (52*s, 40*s), (52*s, 52*s), (12*s, 52*s), (12*s, 40*s), (18*s, 40*s), (18*s, 26*s), (24*s, 26*s)], outline=NAVY, width=w)

def round_b(d, s, w):
    d.ellipse([18*s, 10*s, 46*s, 22*s], outline=NAVY, width=w)
    d.line([18*s, 16*s, 18*s, 48*s], fill=NAVY, width=w)
    d.line([46*s, 16*s, 46*s, 48*s], fill=NAVY, width=w)
    d.arc([18*s, 42*s, 46*s, 54*s], 0, 180, fill=NAVY, width=w)

def oval(d, s, w):
    d.ellipse([14*s, 14*s, 50*s, 50*s], outline=NAVY, width=w)

def crystal(d, s, w):
    d.polygon([(32*s, 10*s), (48*s, 24*s), (44*s, 52*s), (20*s, 52*s), (16*s, 24*s)], outline=NAVY, width=w)
    d.line([32*s, 10*s, 32*s, 52*s], fill=NAVY, width=w)

def bulge(d, s, w):
    d.polygon([(22*s, 12*s), (42*s, 12*s), (48*s, 32*s), (42*s, 52*s), (22*s, 52*s), (16*s, 32*s)], outline=NAVY, width=w)

def lean(d, s, w):
    d.polygon([(24*s, 12*s), (46*s, 12*s), (38*s, 52*s), (16*s, 52*s)], outline=NAVY, width=w)

def twin(d, s, w):
    d.rectangle([12*s, 14*s, 28*s, 52*s], outline=NAVY, width=w)
    d.rectangle([36*s, 18*s, 52*s, 52*s], outline=NAVY, width=w)

def podium(d, s, w):
    d.rectangle([22*s, 12*s, 42*s, 38*s], outline=NAVY, width=w)
    d.rectangle([10*s, 38*s, 54*s, 52*s], outline=NAVY, width=w)

def sparkle(d, s, w):
    d.polygon([(32*s, 10*s), (37*s, 27*s), (54*s, 32*s), (37*s, 37*s), (32*s, 54*s), (27*s, 37*s), (10*s, 32*s), (27*s, 27*s)], outline=NAVY, width=w)

def circle_icon(d, s, w):
    d.ellipse([16*s, 16*s, 48*s, 48*s], outline=NAVY, width=w)

def road(d, s, w):
    d.line([18*s, 52*s, 26*s, 12*s], fill=NAVY, width=w)
    d.line([46*s, 52*s, 38*s, 12*s], fill=NAVY, width=w)
    d.line([32*s, 16*s, 32*s, 26*s], fill=NAVY, width=w)
    d.line([32*s, 34*s, 32*s, 46*s], fill=NAVY, width=w)

def sun(d, s, w):
    d.ellipse([22*s, 22*s, 42*s, 42*s], outline=NAVY, width=w)
    for dx, dy in [(0,-16),(0,16),(-16,0),(16,0),(-11,-11),(11,-11),(-11,11),(11,11)]:
        d.line([(32+dx*0.75)*s, (32+dy*0.75)*s, (32+dx)*s, (32+dy)*s], fill=NAVY, width=w)

def cloud(d, s, w):
    d.arc([14*s, 26*s, 34*s, 46*s], 90, 270, fill=NAVY, width=w)
    d.arc([22*s, 18*s, 44*s, 40*s], 180, 360, fill=NAVY, width=w)
    d.arc([34*s, 26*s, 50*s, 46*s], 270, 90, fill=NAVY, width=w)
    d.line([24*s, 46*s, 42*s, 46*s], fill=NAVY, width=w)

def cloud_small(d, s, w, dy=0):
    # cloud outline lifted by dy (in 64-px units) to leave room for rain / snow below
    d.arc([14*s, (20+dy)*s, 32*s, (38+dy)*s], 90, 270, fill=NAVY, width=w)
    d.arc([22*s, (12+dy)*s, 42*s, (32+dy)*s], 180, 360, fill=NAVY, width=w)
    d.arc([34*s, (20+dy)*s, 50*s, (38+dy)*s], 270, 90, fill=NAVY, width=w)
    d.line([23*s, (38+dy)*s, 42*s, (38+dy)*s], fill=NAVY, width=w)

def cloudy(d, s, w):
    # small sun peeking behind a cloud
    d.arc([30*s, 10*s, 48*s, 28*s], 180, 360, fill=NAVY, width=w)
    for dx, dy in [(0,-13),(-10,-8),(10,-8)]:
        d.line([(39+dx*0.8)*s, (19+dy*0.8)*s, (39+dx)*s, (19+dy)*s], fill=NAVY, width=w)
    cloud_small(d, s, w, 6)

def rainy(d, s, w):
    cloud_small(d, s, w, -4)
    for x in (22, 32, 42):
        d.line([x*s, 42*s, (x-4)*s, 54*s], fill=NAVY, width=w)

def snowy(d, s, w):
    cloud_small(d, s, w, -4)
    for x in (22, 32, 42):
        cy = 48 if x != 32 else 52
        d.line([(x-4)*s, cy*s, (x+4)*s, cy*s], fill=NAVY, width=w)
        d.line([x*s, (cy-4)*s, x*s, (cy+4)*s], fill=NAVY, width=w)

def foggy(d, s, w):
    cloud_small(d, s, w, -6)
    for y, x0, x1 in ((40, 12, 52), (47, 18, 46), (54, 14, 50)):
        d.line([x0*s, y*s, x1*s, y*s], fill=NAVY, width=w)

def helipad(d, s, w):
    d.ellipse([12*s, 12*s, 52*s, 52*s], outline=NAVY, width=w)
    d.line([24*s, 20*s, 24*s, 44*s], fill=NAVY, width=w)
    d.line([40*s, 20*s, 40*s, 44*s], fill=NAVY, width=w)
    d.line([24*s, 32*s, 40*s, 32*s], fill=NAVY, width=w)

ICONS = {
    "Auto": sparkle, "Box": box, "Taper": taper, "Twist": twist,
    "Setback": setback, "Round": round_b, "Oval": oval, "Crystal": crystal,
    "Bulge": bulge, "Lean": lean, "Twin": twin, "Podium": podium,
    "CompBuilding": box, "CompRoad": road, "CompWaterway": cloud, "CompPedestrian": road,
    "CompGardenPark": circle_icon, "CompPlaza": box, "CompTrees": circle_icon,
    "CompVehicles": box, "CompPoiSigns": circle_icon, "CompStreetLight": sun,
    "WeatherSunny": sun, "WeatherCloudy": cloudy, "WeatherRainy": rainy,
    "WeatherSnowy": snowy, "WeatherFoggy": foggy,
    "AiSparkle": sparkle, "Helipad": helipad, "Explode": box, "Collapse": box,
    "Focus": circle_icon, "Rotate": circle_icon, "Move": sparkle, "Trash": box,
    "Eye": oval, "Upload": taper, "Settings": circle_icon, "Chat": oval,
    "CameraCapture": box, "PedestrianMode": circle_icon,
}

for name, fn in ICONS.items():
    draw_icon(name, fn)

print(f"Generated {len(ICONS)} icons (64px and 128px).")
