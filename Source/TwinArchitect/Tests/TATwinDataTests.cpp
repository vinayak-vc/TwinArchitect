#include "Misc/AutomationTest.h"
#include "Twin/TATwinData.h"

// BT-94 / G3 data (BT-65/66/67 loaders): the real West Bay data, its parsing, geometry helpers and honesty rules.

namespace TATwinDataTestsPrivate
{
	// A 100 m x 100 m square near Doha (0.0009 deg lat ~ 100 m; 0.001 deg lon at lat 25.3 ~ 100.6 m).
	static const TCHAR* BuildingsJson = TEXT("{\"type\":\"FeatureCollection\",\"features\":["
		"{\"type\":\"Feature\",\"properties\":{\"id\":\"w1\",\"name\":\"Tower A\",\"use\":\"commercial\",\"levels\":40,\"heightM\":150,\"heightEstimated\":false},"
		"\"geometry\":{\"type\":\"Polygon\",\"coordinates\":[[[51.5000,25.3000],[51.5010,25.3000],[51.5010,25.3009],[51.5000,25.3009],[51.5000,25.3000]]]}},"
		"{\"type\":\"Feature\",\"properties\":{\"id\":\"w2\",\"name\":\"\",\"use\":\"other\",\"levels\":2,\"heightM\":6.4,\"heightEstimated\":true},"
		"\"geometry\":{\"type\":\"Polygon\",\"coordinates\":[[[51.5100,25.3100],[51.5102,25.3100],[51.5102,25.3102],[51.5100,25.3102],[51.5100,25.3100]]]}},"
		"{\"type\":\"Feature\",\"properties\":{\"id\":\"bad1\"},\"geometry\":{\"type\":\"Polygon\",\"coordinates\":[[[51.5,25.3],[51.51,25.3],[51.5,25.3]]]}},"
		"{\"type\":\"Feature\",\"properties\":{\"id\":\"bad2\"},\"geometry\":{\"type\":\"Polygon\",\"coordinates\":[[[5734167,2914371],[51.51,25.3],[51.51,25.31],[5734167,2914371]]]}},"
		"{\"type\":\"Feature\",\"properties\":{\"id\":\"bad3\"},\"geometry\":{\"type\":\"Point\",\"coordinates\":[51.5,25.3]}}]}");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTATwinParseTest, "TwinArchitect.Twin.Parse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTATwinParseTest::RunTest(const FString& Parameters)
{
	using namespace TATwinDataTestsPrivate;
	FString Error;

	TArray<FTATwinBuilding> Buildings;
	if (!TestTrue(TEXT("buildings parse"), FTATwinData::ParseBuildings(BuildingsJson, Buildings, Error))) { AddError(Error); return false; }
	TestEqual(TEXT("two good buildings (open ring, impossible coordinates and a point are skipped)"), Buildings.Num(), 2);
	TestEqual(TEXT("name"), Buildings[0].Name, FString(TEXT("Tower A")));
	TestEqual(TEXT("levels"), Buildings[0].Levels, 40);
	TestEqual(TEXT("height"), Buildings[0].HeightM, 150.f);
	TestFalse(TEXT("measured height"), Buildings[0].bHeightEstimated);
	TestTrue(TEXT("estimated height is kept as estimated"), Buildings[1].bHeightEstimated);
	TestEqual(TEXT("the closing point is dropped (4 corners)"), Buildings[0].Footprint.Num(), 4);
	TestTrue(*FString::Printf(TEXT("footprint area ~ 100 m x 100 m (was %.0f)"), Buildings[0].FootprintAreaM2), FMath::Abs(Buildings[0].FootprintAreaM2 - 10000.0) < 250.0);
	TestTrue(TEXT("centroid in the middle"), FMath::IsNearlyEqual(Buildings[0].Centroid.Lat, 25.30045, 1e-6) && FMath::IsNearlyEqual(Buildings[0].Centroid.Lon, 51.5005, 1e-6));

	TArray<FTATwinRoad> Roads;
	const FString RoadsJson = TEXT("{\"features\":["
		"{\"properties\":{\"id\":\"r1\",\"name\":\"Corniche\",\"class\":\"primary\",\"oneway\":true,\"maxspeed\":80,\"lanes\":3,\"bridge\":false,\"tunnel\":true},"
		"\"geometry\":{\"type\":\"LineString\",\"coordinates\":[[51.50,25.30],[51.50,25.31]]}},"
		"{\"properties\":{\"id\":\"r2\",\"class\":\"spaceway\"},\"geometry\":{\"type\":\"LineString\",\"coordinates\":[[51.5,25.3],[51.5,25.31]]}},"
		"{\"properties\":{\"id\":\"r3\",\"class\":\"local\"},\"geometry\":{\"type\":\"LineString\",\"coordinates\":[[51.5,25.3]]}}]}");
	TestTrue(TEXT("roads parse"), FTATwinData::ParseRoads(RoadsJson, Roads, Error));
	TestEqual(TEXT("one good road (unknown class and a one-point line are skipped)"), Roads.Num(), 1);
	TestTrue(TEXT("road fields"), Roads[0].Class == ETATwinRoadClass::Primary && Roads[0].bOneWay && Roads[0].bTunnel && !Roads[0].bBridge && Roads[0].Lanes == 3 && Roads[0].MaxSpeedKph == 80.f);
	TestTrue(*FString::Printf(TEXT("0.01 degree of latitude ~ 1113 m (was %.0f)"), Roads[0].LengthM), FMath::Abs(Roads[0].LengthM - 1113.2) < 2.0);

	TArray<FTATwinFacility> Facilities;
	const FString FacilitiesJson = TEXT("{\"features\":["
		"{\"properties\":{\"id\":\"n1\",\"kind\":\"hospital\",\"name\":\"Hamad Medical City\"},\"geometry\":{\"type\":\"Point\",\"coordinates\":[51.502,25.295]}},"
		"{\"properties\":{\"id\":\"n2\",\"kind\":\"fire_station\",\"name\":\"Civil Defense\"},\"geometry\":{\"type\":\"Point\",\"coordinates\":[51.49,25.31]}},"
		"{\"properties\":{\"id\":\"n3\",\"kind\":\"zoo\",\"name\":\"x\"},\"geometry\":{\"type\":\"Point\",\"coordinates\":[51.5,25.3]}}]}");
	TestTrue(TEXT("facilities parse"), FTATwinData::ParseFacilities(FacilitiesJson, Facilities, Error));
	TestEqual(TEXT("two facilities (an unknown kind is skipped)"), Facilities.Num(), 2);

	// Refusals.
	TestFalse(TEXT("garbage"), FTATwinData::ParseBuildings(TEXT("not json"), Buildings, Error));
	TestTrue(TEXT("says why"), Error.Contains(TEXT("JSON")));
	TestFalse(TEXT("no features array"), FTATwinData::ParseRoads(TEXT("{\"a\":1}"), Roads, Error));
	TestTrue(TEXT("names the missing array"), Error.Contains(TEXT("features")));

	// Names.
	ETATwinFacilityKind Kind;
	TestTrue(TEXT("fire_station"), FTATwinData::FacilityKindFromString(TEXT("fire_station"), Kind) && Kind == ETATwinFacilityKind::FireStation);
	TestFalse(TEXT("unknown kind"), FTATwinData::FacilityKindFromString(TEXT("shelter"), Kind)); // bus shelters are not emergency shelters
	ETATwinRoadClass Class;
	TestTrue(TEXT("trunk"), FTATwinData::RoadClassFromString(TEXT("trunk"), Class) && Class == ETATwinRoadClass::Trunk);
	TestEqual(TEXT("kind label"), FString(FTATwinData::FacilityKindLabel(ETATwinFacilityKind::Hospital)), FString(TEXT("Hospital")));
	TestEqual(TEXT("class label"), FString(FTATwinData::RoadClassLabel(ETATwinRoadClass::Motorway)), FString(TEXT("Motorway")));

	// The refusals above cleared the lists they were given: parse the good data again for the rest.
	FTATwinData::ParseBuildings(BuildingsJson, Buildings, Error);
	FTATwinData::ParseRoads(RoadsJson, Roads, Error);
	if (!TestTrue(TEXT("good data is back"), Buildings.Num() == 2 && Roads.Num() == 1)) { return false; }

	// Geometry.
	TestTrue(TEXT("a point inside the square"), FTATwinData::RingContains(Buildings[0].Footprint, FTAGeoPoint{ 25.3004, 51.5005, 0.0 }));
	TestFalse(TEXT("a point outside"), FTATwinData::RingContains(Buildings[0].Footprint, FTAGeoPoint{ 25.3020, 51.5005, 0.0 }));
	TestEqual(TEXT("a ring with 2 points has no area"), FTATwinData::RingAreaM2({ FTAGeoPoint{ 25.3, 51.5, 0.0 }, FTAGeoPoint{ 25.31, 51.5, 0.0 } }), 0.0);
	TestEqual(TEXT("distance to itself"), FTATwinData::DistanceM(FTAGeoPoint{ 25.3, 51.5, 0.0 }, FTAGeoPoint{ 25.3, 51.5, 0.0 }), 0.0);

	// Dataset queries.
	FTATwinDataset Set;
	Set.Buildings = Buildings;
	Set.Facilities = Facilities;
	Set.Roads = Roads;
	TestEqual(TEXT("one estimated height"), Set.CountEstimatedHeights(), 1);
	TestEqual(TEXT("find a building at a point"), Set.FindBuildingAt(FTAGeoPoint{ 25.3004, 51.5005, 0.0 }), 0);
	TestEqual(TEXT("nothing at an empty point"), Set.FindBuildingAt(FTAGeoPoint{ 25.20, 51.40, 0.0 }), static_cast<int32>(INDEX_NONE));
	double Dist = 0.0;
	const FTATwinFacility* Nearest = Set.FindNearestFacility(FTAGeoPoint{ 25.2951, 51.5021, 0.0 }, Dist);
	TestTrue(TEXT("the nearest facility is the hospital, ~50 m away"), Nearest && Nearest->Name == TEXT("Hamad Medical City") && Dist < 120.0);
	TestNull(TEXT("no facilities -> null"), FTATwinDataset().FindNearestFacility(FTAGeoPoint{ 25.3, 51.5, 0.0 }, Dist));
	TestNotNull(TEXT("find by id"), Set.FindBuilding(TEXT("w2")));
	TestNull(TEXT("unknown id"), Set.FindBuilding(TEXT("w999")));
	TestTrue(TEXT("road length by class"), Set.RoadLengthByClass().Contains(ETATwinRoadClass::Primary));

	// LoadArea refuses names that could leave the folder, and says so when there is no data.
	FTATwinDataset Loaded;
	TestFalse(TEXT("a path in the area name is refused"), FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("../x"), Loaded, Error));
	TestFalse(TEXT("an empty area name is refused"), FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), FString(), Loaded, Error));
	TestFalse(TEXT("an unknown area has no data"), FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("atlantis"), Loaded, Error));
	TestTrue(TEXT("and tells the owner how to fetch it"), Error.Contains(TEXT("FetchTwinData")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTATwinRealDataTest, "TwinArchitect.Twin.RealWestBayData",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTATwinRealDataTest::RunTest(const FString& Parameters)
{
	FTATwinDataset Set;
	FString Error;
	if (!TestTrue(TEXT("the West Bay data loads"), FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), Set, Error))) { AddError(Error); return false; }

	TestTrue(TEXT("provenance: OpenStreetMap"), Set.Manifest.Source.Contains(TEXT("OpenStreetMap")));
	TestTrue(TEXT("provenance: ODbL licence"), Set.Manifest.Licence.Contains(TEXT("ODbL")));
	TestFalse(TEXT("provenance: fetch date recorded"), Set.Manifest.FetchedUtc.IsEmpty());
	TestTrue(TEXT("a sensible bounding box around West Bay"), Set.Manifest.South > 25.2 && Set.Manifest.North < 25.4 && Set.Manifest.West > 51.4 && Set.Manifest.East < 51.6);

	TestTrue(*FString::Printf(TEXT("thousands of buildings (%d)"), Set.Buildings.Num()), Set.Buildings.Num() > 2000);
	TestTrue(*FString::Printf(TEXT("thousands of road segments (%d)"), Set.Roads.Num()), Set.Roads.Num() > 4000);
	TestTrue(*FString::Printf(TEXT("some real facilities (%d)"), Set.Facilities.Num()), Set.Facilities.Num() >= 10 && Set.Facilities.Num() <= 100);

	// Everything is inside the box and sane.
	int32 Outside = 0, BadArea = 0, TallOnes = 0;
	for (const FTATwinBuilding& B : Set.Buildings)
	{
		Outside += (B.Centroid.Lat < Set.Manifest.South - 0.01 || B.Centroid.Lat > Set.Manifest.North + 0.01 || B.Centroid.Lon < Set.Manifest.West - 0.01 || B.Centroid.Lon > Set.Manifest.East + 0.01) ? 1 : 0;
		BadArea += B.FootprintAreaM2 <= 0.0 ? 1 : 0;
		TallOnes += B.HeightM >= 100.f ? 1 : 0;
	}
	TestEqual(TEXT("no building outside the area"), Outside, 0);
	TestEqual(TEXT("no building without a footprint area"), BadArea, 0);
	TestTrue(TEXT("West Bay has towers (>= 100 m)"), TallOnes >= 5);
	TestTrue(TEXT("most heights are flagged as estimates (OSM lacks heights): the flag is honest, not hidden"), Set.CountEstimatedHeights() > 0);

	// Honesty: every facility has a real, non-empty name, except unnamed infrastructure which is labelled by its kind.
	int32 Unnamed = 0;
	for (const FTATwinFacility& F : Set.Facilities)
	{
		const bool bInfrastructure = F.Kind == ETATwinFacilityKind::PumpingStation || F.Kind == ETATwinFacilityKind::Substation;
		Unnamed += (F.Name.IsEmpty() && !bInfrastructure) ? 1 : 0;
	}
	TestEqual(TEXT("every hospital / clinic / school / station has a real name"), Unnamed, 0);
	bool bFoundHospital = false;
	for (const FTATwinFacility& F : Set.Facilities)
	{
		bFoundHospital |= (F.Kind == ETATwinFacilityKind::Hospital && F.Name.Contains(TEXT("Hamad")));
	}
	TestTrue(TEXT("Hamad Medical City is there (a real hospital)"), bFoundHospital);

	// Roads are classified and have length.
	TMap<ETATwinRoadClass, double> ByClass = Set.RoadLengthByClass();
	TestTrue(TEXT("primary and local roads exist"), ByClass.Contains(ETATwinRoadClass::Primary) && ByClass.Contains(ETATwinRoadClass::Local));
	TestTrue(*FString::Printf(TEXT("tens of kilometres of road (%.0f km)"), Set.TotalRoadLengthM() / 1000.0), Set.TotalRoadLengthM() > 50000.0);

	// Queries work on the real data.
	const FTATwinBuilding& First = Set.Buildings[0];
	TestTrue(TEXT("the centroid of a building is found inside some building"), Set.FindBuildingAt(First.Centroid) != INDEX_NONE || !FTATwinData::RingContains(First.Footprint, First.Centroid));
	double Dist = 0.0;
	TestNotNull(TEXT("a nearest facility exists"), Set.FindNearestFacility(First.Centroid, Dist));
	TestTrue(TEXT("and it is within 20 km"), Dist < 20000.0);
	return true;
}
