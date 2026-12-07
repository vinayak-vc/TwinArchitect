#!/usr/bin/env python3
"""G2-14 (BT-109): writes Content/Data/Semantic/ontology.json: the ontology on industry standards.

Standards (owner decision Q4, 2026-12-04): IFC4 for building elements, Brick Schema for sensors / equipment, CityGML 3.0 for city objects.
Class ids are CURIEs: ifc:IfcWall, brick:Water_Level_Sensor, citygml:Building. The "display" tree is the simple view of the reference video;
every leaf points at a standard class. "ifcMap" maps every IFC class the importer knows to an ontology class and default tags.

Class names follow the public IFC4 (ISO 16739-1), Brick (brickschema.org) and OGC CityGML 3.0 vocabularies. Re-run after editing; the tests
check that every id used is defined and every parent exists.
"""
import json
import os

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Content", "Data", "Semantic", "ontology.json")

STANDARDS = [
    {"id": "ifc", "name": "IFC4", "full": "Industry Foundation Classes 4 (ISO 16739-1)", "scope": "building elements"},
    {"id": "brick", "name": "Brick Schema", "full": "Brick Schema (brickschema.org)", "scope": "sensors and equipment"},
    {"id": "citygml", "name": "CityGML 3.0", "full": "OGC City Geography Markup Language 3.0", "scope": "city objects"},
]

# (id, label, parent)
IFC = [
    ("IfcProduct", "Product", None), ("IfcElement", "Element", "IfcProduct"), ("IfcBuildingElement", "Building element", "IfcElement"),
    ("IfcWall", "Wall", "IfcBuildingElement"), ("IfcWallStandardCase", "Wall (standard case)", "IfcWall"), ("IfcCurtainWall", "Curtain wall", "IfcBuildingElement"),
    ("IfcWallElementedCase", "Wall (elemented case)", "IfcWall"),
    ("IfcSlab", "Slab", "IfcBuildingElement"), ("IfcSlabStandardCase", "Slab (standard case)", "IfcSlab"), ("IfcSlabElementedCase", "Slab (elemented case)", "IfcSlab"),
    ("IfcRoof", "Roof", "IfcBuildingElement"),
    ("IfcBeam", "Beam", "IfcBuildingElement"), ("IfcBeamStandardCase", "Beam (standard case)", "IfcBeam"),
    ("IfcColumn", "Column", "IfcBuildingElement"), ("IfcColumnStandardCase", "Column (standard case)", "IfcColumn"),
    ("IfcMember", "Member", "IfcBuildingElement"), ("IfcMemberStandardCase", "Member (standard case)", "IfcMember"),
    ("IfcPlate", "Plate", "IfcBuildingElement"), ("IfcPlateStandardCase", "Plate (standard case)", "IfcPlate"),
    ("IfcFooting", "Footing", "IfcBuildingElement"), ("IfcPile", "Pile", "IfcBuildingElement"),
    ("IfcReinforcingBar", "Reinforcing bar", "IfcElement"), ("IfcReinforcingMesh", "Reinforcing mesh", "IfcElement"),
    ("IfcDoor", "Door", "IfcBuildingElement"), ("IfcDoorStandardCase", "Door (standard case)", "IfcDoor"),
    ("IfcWindow", "Window", "IfcBuildingElement"), ("IfcWindowStandardCase", "Window (standard case)", "IfcWindow"),
    ("IfcStair", "Stair", "IfcBuildingElement"), ("IfcStairFlight", "Stair flight", "IfcBuildingElement"),
    ("IfcRamp", "Ramp", "IfcBuildingElement"), ("IfcRampFlight", "Ramp flight", "IfcBuildingElement"), ("IfcRailing", "Railing", "IfcBuildingElement"),
    ("IfcCovering", "Covering", "IfcBuildingElement"), ("IfcChimney", "Chimney", "IfcBuildingElement"), ("IfcShadingDevice", "Shading device", "IfcBuildingElement"),
    ("IfcBuildingElementProxy", "Building element proxy", "IfcBuildingElement"), ("IfcElementAssembly", "Element assembly", "IfcElement"),
    ("IfcFurnishingElement", "Furnishing element", "IfcElement"), ("IfcFurniture", "Furniture", "IfcFurnishingElement"),
    ("IfcSystemFurnitureElement", "System furniture element", "IfcFurnishingElement"), ("IfcTransportElement", "Transport element", "IfcElement"),
    ("IfcGeographicElement", "Geographic element", "IfcElement"), ("IfcCivilElement", "Civil element", "IfcElement"),
    ("IfcDistributionElement", "Distribution element", "IfcElement"), ("IfcFlowSegment", "Flow segment", "IfcDistributionElement"),
    ("IfcFlowTerminal", "Flow terminal", "IfcDistributionElement"), ("IfcFlowFitting", "Flow fitting", "IfcDistributionElement"),
    ("IfcPipeSegment", "Pipe segment", "IfcFlowSegment"), ("IfcDuctSegment", "Duct segment", "IfcFlowSegment"), ("IfcCableSegment", "Cable segment", "IfcFlowSegment"),
    ("IfcAirTerminal", "Air terminal", "IfcFlowTerminal"), ("IfcLightFixture", "Light fixture", "IfcFlowTerminal"), ("IfcSanitaryTerminal", "Sanitary terminal", "IfcFlowTerminal"),
    ("IfcSpatialElement", "Spatial element", "IfcProduct"), ("IfcSite", "Site", "IfcSpatialElement"), ("IfcBuilding", "Building", "IfcSpatialElement"),
    ("IfcBuildingStorey", "Building storey", "IfcSpatialElement"), ("IfcSpace", "Space", "IfcSpatialElement"),
]
BRICK = [
    ("Point", "Point", None), ("Sensor", "Sensor", "Point"), ("Water_Level_Sensor", "Water level sensor", "Sensor"),
    ("Air_Quality_Sensor", "Air quality sensor", "Sensor"), ("Temperature_Sensor", "Temperature sensor", "Sensor"),
    ("Wind_Speed_Sensor", "Wind speed sensor", "Sensor"), ("Speed_Sensor", "Speed sensor", "Sensor"), ("Flow_Sensor", "Flow sensor", "Sensor"),
    ("Water_Flow_Sensor", "Water flow sensor", "Flow_Sensor"), ("Electric_Power_Sensor", "Electric power sensor", "Sensor"),
    ("Occupancy_Sensor", "Occupancy sensor", "Sensor"), ("Level_Sensor", "Level sensor", "Sensor"),
    ("Equipment", "Equipment", None), ("HVAC_Equipment", "HVAC equipment", "Equipment"), ("Fan", "Fan", "HVAC_Equipment"), ("Pump", "Pump", "Equipment"),
    ("Electrical_Equipment", "Electrical equipment", "Equipment"), ("Location", "Location", None), ("Building", "Building", "Location"),
    ("Floor", "Floor", "Location"), ("Room", "Room", "Location"),
]
CITYGML = [
    ("AbstractCityObject", "City object", None), ("Building", "Building", "AbstractCityObject"), ("BuildingPart", "Building part", "Building"),
    ("BuildingInstallation", "Building installation", "AbstractCityObject"), ("Room", "Room", "AbstractCityObject"),
    ("Road", "Road", "AbstractCityObject"), ("Bridge", "Bridge", "AbstractCityObject"), ("Tunnel", "Tunnel", "AbstractCityObject"),
    ("WaterBody", "Water body", "AbstractCityObject"), ("SolitaryVegetationObject", "Solitary vegetation", "AbstractCityObject"),
    ("PlantCover", "Plant cover", "AbstractCityObject"), ("CityFurniture", "City furniture", "AbstractCityObject"),
    ("LandUse", "Land use", "AbstractCityObject"), ("GenericCityObject", "Generic city object", "AbstractCityObject"),
]

# IFC class -> (ontology class, default tags)
MAP = {
    "IfcWall": ("ifc:IfcWall", ["#walls", "#envelope"]), "IfcWallStandardCase": ("ifc:IfcWallStandardCase", ["#walls", "#envelope"]),
    "IfcCurtainWall": ("ifc:IfcCurtainWall", ["#walls", "#facade"]), "IfcWallElementedCase": ("ifc:IfcWallElementedCase", ["#walls"]),
    "IfcSlab": ("ifc:IfcSlab", ["#slabs", "#floors"]), "IfcSlabStandardCase": ("ifc:IfcSlabStandardCase", ["#slabs", "#floors"]), "IfcSlabElementedCase": ("ifc:IfcSlabElementedCase", ["#slabs"]),
    "IfcRoof": ("ifc:IfcRoof", ["#roofs", "#envelope"]),
    "IfcBeam": ("ifc:IfcBeam", ["#beams", "#structure"]), "IfcBeamStandardCase": ("ifc:IfcBeamStandardCase", ["#beams", "#structure"]),
    "IfcColumn": ("ifc:IfcColumn", ["#columns", "#structure"]), "IfcColumnStandardCase": ("ifc:IfcColumnStandardCase", ["#columns", "#structure"]),
    "IfcMember": ("ifc:IfcMember", ["#members", "#structure"]), "IfcMemberStandardCase": ("ifc:IfcMemberStandardCase", ["#members", "#structure"]),
    "IfcPlate": ("ifc:IfcPlate", ["#plates", "#structure"]), "IfcPlateStandardCase": ("ifc:IfcPlateStandardCase", ["#plates", "#structure"]),
    "IfcFooting": ("ifc:IfcFooting", ["#footings", "#structure"]), "IfcPile": ("ifc:IfcPile", ["#piles", "#structure"]),
    "IfcReinforcingBar": ("ifc:IfcReinforcingBar", ["#reinforcement", "#structure"]), "IfcReinforcingMesh": ("ifc:IfcReinforcingMesh", ["#reinforcement", "#structure"]),
    "IfcDoor": ("ifc:IfcDoor", ["#doors", "#openings"]), "IfcDoorStandardCase": ("ifc:IfcDoorStandardCase", ["#doors", "#openings"]),
    "IfcWindow": ("ifc:IfcWindow", ["#windows", "#openings"]), "IfcWindowStandardCase": ("ifc:IfcWindowStandardCase", ["#windows", "#openings"]),
    "IfcStair": ("ifc:IfcStair", ["#stairs", "#circulation"]), "IfcStairFlight": ("ifc:IfcStairFlight", ["#stairs", "#circulation"]),
    "IfcRamp": ("ifc:IfcRamp", ["#ramps", "#circulation"]), "IfcRampFlight": ("ifc:IfcRampFlight", ["#ramps", "#circulation"]), "IfcRailing": ("ifc:IfcRailing", ["#railings", "#safety"]),
    "IfcCovering": ("ifc:IfcCovering", ["#finishes", "#coverings"]), "IfcChimney": ("ifc:IfcChimney", ["#chimneys"]), "IfcShadingDevice": ("ifc:IfcShadingDevice", ["#shading", "#envelope"]),
    "IfcBuildingElementProxy": ("ifc:IfcBuildingElementProxy", ["#generic"]), "IfcElementAssembly": ("ifc:IfcElementAssembly", ["#assemblies"]),
    "IfcFurnishingElement": ("ifc:IfcFurnishingElement", ["#furniture"]), "IfcFurniture": ("ifc:IfcFurniture", ["#furniture"]),
    "IfcSystemFurnitureElement": ("ifc:IfcSystemFurnitureElement", ["#furniture"]), "IfcTransportElement": ("ifc:IfcTransportElement", ["#transport", "#equipment"]),
    "IfcGeographicElement": ("ifc:IfcGeographicElement", ["#landscape", "#site"]), "IfcCivilElement": ("ifc:IfcCivilElement", ["#civil", "#site"]),
    "IfcDistributionElement": ("ifc:IfcDistributionElement", ["#mep"]), "IfcFlowSegment": ("ifc:IfcFlowSegment", ["#mep", "#flow"]),
    "IfcFlowTerminal": ("ifc:IfcFlowTerminal", ["#mep", "#terminals"]), "IfcFlowFitting": ("ifc:IfcFlowFitting", ["#mep", "#fittings"]),
    "IfcPipeSegment": ("ifc:IfcPipeSegment", ["#mep", "#pipes"]), "IfcDuctSegment": ("ifc:IfcDuctSegment", ["#mep", "#ducts"]), "IfcCableSegment": ("ifc:IfcCableSegment", ["#mep", "#cables"]),
    "IfcAirTerminal": ("ifc:IfcAirTerminal", ["#mep", "#hvac"]), "IfcLightFixture": ("ifc:IfcLightFixture", ["#mep", "#lighting"]), "IfcSanitaryTerminal": ("ifc:IfcSanitaryTerminal", ["#mep", "#plumbing"]),
}

DISPLAY = {
    "label": "Facility", "class": "citygml:Building", "children": [
        {"label": "Envelope", "children": [
            {"label": "Walls", "class": "ifc:IfcWall"}, {"label": "Curtain walls", "class": "ifc:IfcCurtainWall"},
            {"label": "Roofs", "class": "ifc:IfcRoof"}, {"label": "Doors", "class": "ifc:IfcDoor"}, {"label": "Windows", "class": "ifc:IfcWindow"}]},
        {"label": "Structure", "children": [
            {"label": "Slabs", "class": "ifc:IfcSlab"}, {"label": "Beams", "class": "ifc:IfcBeam"}, {"label": "Columns", "class": "ifc:IfcColumn"},
            {"label": "Footings", "class": "ifc:IfcFooting"}]},
        {"label": "Circulation", "children": [
            {"label": "Stairs", "class": "ifc:IfcStair"}, {"label": "Ramps", "class": "ifc:IfcRamp"}, {"label": "Railings", "class": "ifc:IfcRailing"}]},
        {"label": "Services", "children": [
            {"label": "Distribution", "class": "ifc:IfcDistributionElement"}, {"label": "Air terminals", "class": "ifc:IfcAirTerminal"},
            {"label": "Lighting", "class": "ifc:IfcLightFixture"}, {"label": "Water level sensors", "class": "brick:Water_Level_Sensor"}]},
        {"label": "Interior", "children": [
            {"label": "Coverings", "class": "ifc:IfcCovering"}, {"label": "Furniture", "class": "ifc:IfcFurnishingElement"}]},
        {"label": "Site", "children": [
            {"label": "Roads", "class": "citygml:Road"}, {"label": "Vegetation", "class": "citygml:SolitaryVegetationObject"}]},
    ]}


def main():
    classes = []
    for std, rows in (("ifc", IFC), ("brick", BRICK), ("citygml", CITYGML)):
        for cid, label, parent in rows:
            classes.append({"id": f"{std}:{cid}", "label": label, "standard": std, "parent": f"{std}:{parent}" if parent else ""})
    ids = {c["id"] for c in classes}
    for ifc_class, (cls, tags) in MAP.items():
        assert cls in ids, cls
    ifc_map = [{"ifc": k, "class": v[0], "tags": v[1]} for k, v in sorted(MAP.items())]
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8") as fh:
        json.dump({"version": 1, "standards": STANDARDS, "classes": classes, "display": DISPLAY, "ifcMap": ifc_map}, fh, indent=1)
    print(f"wrote {OUT}: {len(classes)} classes, {len(ifc_map)} IFC mappings")


if __name__ == "__main__":
    main()
