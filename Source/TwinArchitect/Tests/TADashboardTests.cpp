// BT-50: Dashboard (project metrics + export). The numbers asserted here were worked out by hand / with an
// independent implementation, not read back from the code under test:
//  - Static twin: 24 x 22 m plates = 528 m2. Tower A 18 floors + tower B 16 floors (= max(18-2, 3+1)) = 34 plates,
//    GFA 34 x 528 = 17,952 m2. Core = (0.35 x 24) x (0.35 x 22) = 8.4 x 7.7 = 64.68 m2 per plate, 2,199.12 m2 in all,
//    12.25 % of the GFA. Height 18 x 4.6 = 82.8 m.
//  - Component lengths / areas: WGS84 scale factors, checked against a separate Python implementation and against
//    Vincenty's inverse formula (road 1,560.8816 m both ways; building rectangle 1,338.615 m2 vs 40.2795 x 33.2332 m).
#include "Misc/AutomationTest.h"
#include <limits>
#include "Algo/Reverse.h"
#include "AI/TAStaticTwinProvider.h"
#include "Building/TABuildingGenerator.h"
#include "Building/TAFloorPlanGenerator.h"
#include "Components/Button.h"
#include "Components/CanvasPanelSlot.h"
#include "Core/TAProjectMetrics.h"
#include "Core/TAProjectSubsystem.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/TATestIsolation.h"
#include "UI/TAChatPanelWidget.h"
#include "UI/TADashboardPanelWidget.h"
#include "UI/TAHudWidget.h"
#include "UI/TAToastSubsystem.h"

#define TA_NEAR(What, Actual, Expected, Tol) \
	TestTrue(*FString::Printf(TEXT("%s (got %.4f, want %.4f)"), What, static_cast<double>(Actual), static_cast<double>(Expected)), \
		FMath::Abs(static_cast<double>(Actual) - static_cast<double>(Expected)) <= static_cast<double>(Tol))

namespace TADashboardTest
{
	/** One building id everywhere: the seeded room-type split is then identical in every run. */
	const FGuid TestBuildingId(0x1234ABCD, 0x5678EF01, 0x9ABC2345, 0xDEF06789);

	// Independent expected values (Python, see the header comment).
	constexpr double ExpectedBuildingFootprintM2 = 1338.6150441501;
	constexpr double ExpectedRoadLengthM = 1560.88162744;
	constexpr double VincentyRoadLengthM = 1560.88162716;
	constexpr double ExpectedParkAreaM2 = 10039.2643494136;
	constexpr double ExpectedPlazaAreaM2 = 2230.7719953742;
	constexpr double ExpectedEquatorSquareM2 = 12309.0720788387; // 110,574.276 m x 0.001 x 111,319.491 m x 0.001

	FTABuildingInstance MakeStaticTwin()
	{
		FTABuildingInstance Inst;
		Inst.Id = TestBuildingId;
		Inst.Spec = UTAStaticTwinProvider::GetFixedSpec();
		return Inst;
	}

	FTAGeoPoint P(double Lat, double Lon)
	{
		FTAGeoPoint G;
		G.Lat = Lat;
		G.Lon = Lon;
		return G;
	}

	FTAPlacedComponent MakeComponent(ETAComponentType Type, const TArray<FTAGeoPoint>& Points, float Height = 30.f)
	{
		FTAPlacedComponent C;
		C.Id = FGuid::NewGuid();
		C.Type = Type;
		C.Points = Points;
		C.Height = Height;
		return C;
	}

	FTAPlacedComponent MakeBuilding() // 30 m tall: 7 storeys at 4 m
	{
		return MakeComponent(ETAComponentType::Building,
			{ P(25.3060, 51.5216), P(25.3060, 51.5220), P(25.3063, 51.5220), P(25.3063, 51.5216) }, 30.f);
	}
	FTAPlacedComponent MakeRoad()
	{
		return MakeComponent(ETAComponentType::Road, { P(25.3000, 51.5200), P(25.3050, 51.5200), P(25.3050, 51.5300) });
	}
	FTAPlacedComponent MakePark()
	{
		return MakeComponent(ETAComponentType::GardenPark,
			{ P(25.3100, 51.5100), P(25.3100, 51.5110), P(25.3109, 51.5110), P(25.3109, 51.5100) });
	}
	FTAPlacedComponent MakePlaza()
	{
		return MakeComponent(ETAComponentType::Plaza,
			{ P(25.3200, 51.5100), P(25.3200, 51.5105), P(25.3204, 51.5105), P(25.3204, 51.5100) });
	}

	/** "The static twin plus 3 components" from the card's Done-when. */
	FTAProjectData MakeStaticTwinProject()
	{
		FTAProjectData Data;
		Data.Name = TEXT("BT50 Demo");
		Data.AiStructure = MakeStaticTwin();
		Data.Components = { MakeBuilding(), MakeRoad(), MakePark() };
		Data.Environment.TimeOfDayHours = 15.f;
		Data.Environment.Weather = ETAWeather::Rainy;
		return Data;
	}

	FString TempDir(const TCHAR* Leaf)
	{
		return FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("BT50") / Leaf;
	}

	/** Shuts a test GameInstance down on every return path. */
	struct FGameInstanceGuard
	{
		UWorld* World = nullptr;
		UGameInstance* GI = nullptr;
		FGameInstanceGuard(UWorld* InWorld, UGameInstance* InGI) : World(InWorld), GI(InGI) {}
		~FGameInstanceGuard()
		{
			if (World) { World->SetGameInstance(nullptr); }
			if (GI) { GI->Shutdown(); }
		}
	};

	TSharedPtr<FJsonObject> ParseJson(const FString& Text)
	{
		TSharedPtr<FJsonObject> Obj;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		return FJsonSerializer::Deserialize(Reader, Obj) ? Obj : nullptr;
	}
}

// ---------------------------------------------------------------------------------------------
// Tower floor counts: the helper the dashboard shares with the generator
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADashboardTowerFloorsTest, "TwinArchitect.Dashboard.TowerFloors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADashboardTowerFloorsTest::RunTest(const FString& Parameters)
{
	FTABuildingSpec Twin = UTAStaticTwinProvider::GetFixedSpec();
	TestEqual(TEXT("twin has 2 towers"), UTABuildingGenerator::GetTowerCount(Twin), 2);
	TestEqual(TEXT("tower A = Floors"), UTABuildingGenerator::GetTowerFloorCount(Twin, 0), 18);
	TestEqual(TEXT("tower B = max(18 - 2, 3 + 1)"), UTABuildingGenerator::GetTowerFloorCount(Twin, 1), 16);
	TestEqual(TEXT("no tower C"), UTABuildingGenerator::GetTowerFloorCount(Twin, 2), 0);
	TestEqual(TEXT("negative tower index"), UTABuildingGenerator::GetTowerFloorCount(Twin, -1), 0);

	Twin.Floors = 5;
	Twin.PodiumFloors = 3;
	TestEqual(TEXT("5 floors, podium 3: B = max(3, 4)"), UTABuildingGenerator::GetTowerFloorCount(Twin, 1), 4);
	Twin.Floors = 2;
	Twin.PodiumFloors = 1;
	TestEqual(TEXT("2 floors, podium 1: B = max(0, 2) = 2"), UTABuildingGenerator::GetTowerFloorCount(Twin, 1), 2);
	Twin.Floors = 3;
	Twin.PodiumFloors = 5; // invalid, but a project file can hold it: B can never exceed Floors
	TestEqual(TEXT("podium above Floors is capped at Floors"), UTABuildingGenerator::GetTowerFloorCount(Twin, 1), 3);

	FTABuildingSpec Box;
	Box.Form = ETABuildingForm::Box;
	Box.Floors = 10;
	Box.TowerCount = 3; // only Twin builds more than one tower
	TestEqual(TEXT("box has 1 tower"), UTABuildingGenerator::GetTowerCount(Box), 1);
	TestEqual(TEXT("box tower = Floors"), UTABuildingGenerator::GetTowerFloorCount(Box, 0), 10);
	TestEqual(TEXT("box has no second tower"), UTABuildingGenerator::GetTowerFloorCount(Box, 1), 0);
	Box.Floors = 0;
	TestEqual(TEXT("0 floors"), UTABuildingGenerator::GetTowerFloorCount(Box, 0), 0);
	Box.Floors = -4;
	TestEqual(TEXT("negative floors"), UTABuildingGenerator::GetTowerFloorCount(Box, 0), 0);

	// The helper must describe what Generate really builds.
	const FTABuildingSpec Static = UTAStaticTwinProvider::GetFixedSpec();
	const FTABuildingMeshData Mesh = UTABuildingGenerator::Generate(Static, 1337);
	int32 TowerA = 0;
	int32 TowerB = 0;
	for (const FTAFloorMeshData& Floor : Mesh.Floors)
	{
		(Floor.TowerIndex == 0 ? TowerA : TowerB) += 1;
	}
	// Floors below the podium line are one shared slab (tower 0 only), so count plates above it separately.
	TestEqual(TEXT("generator: tower A meshes"), TowerA, 18);
	TestEqual(TEXT("generator: tower B meshes = podium-free storeys of B"), TowerB, UTABuildingGenerator::GetTowerFloorCount(Static, 1) - Static.PodiumFloors);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Static twin: the hand-checked structure numbers
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADashboardStaticTwinTest, "TwinArchitect.Dashboard.StaticTwinMetrics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADashboardStaticTwinTest::RunTest(const FString& Parameters)
{
	FTAProjectData Data;
	Data.AiStructure = TADashboardTest::MakeStaticTwin();
	const FTAProjectMetrics M = FTAProjectMetrics::Compute(Data);
	const FTAStructureMetrics& S = M.Structure;

	TestTrue(TEXT("has structure"), S.bHasStructure);
	TestTrue(TEXT("form is Twin"), S.Form == ETABuildingForm::Twin);
	TestEqual(TEXT("2 towers"), S.TowerCount, 2);
	TestEqual(TEXT("18 floors"), S.Floors, 18);
	TestEqual(TEXT("34 floor plates (18 + 16)"), S.FloorPlates, 34);
	TA_NEAR("height 18 x 4.6 m", S.HeightM, 82.8, 0.01);
	TA_NEAR("footprint width", S.FootprintWidthM, 24.0, 0.001);
	TA_NEAR("footprint depth", S.FootprintDepthM, 22.0, 0.001);
	TA_NEAR("footprint 24 x 22", S.FootprintAreaM2, 528.0, 0.01);
	TA_NEAR("GFA 34 x 528", S.GfaM2, 17952.0, 0.01);
	TA_NEAR("core 34 x 8.4 x 7.7", S.CoreAreaM2, 2199.12, 0.05);
	TA_NEAR("core share 0.35^2", S.CorePercent, 12.25, 0.01);
	TA_NEAR("rooms tile the plate: room total = GFA", S.RoomAreaTotalM2, 17952.0, 0.5);

	// Breakdown: sums back to the total, is largest-first, lift and stair are the two halves of the core.
	double Sum = 0.0;
	bool bSorted = true;
	for (int32 i = 0; i < S.RoomAreas.Num(); ++i)
	{
		Sum += S.RoomAreas[i].AreaM2;
		if (i > 0 && S.RoomAreas[i].AreaM2 > S.RoomAreas[i - 1].AreaM2)
		{
			bSorted = false;
		}
		TestTrue(TEXT("every listed room type has area"), S.RoomAreas[i].AreaM2 > 0.0);
	}
	TA_NEAR("breakdown sums to the room total", Sum, S.RoomAreaTotalM2, 0.01);
	TestTrue(TEXT("breakdown is largest first"), bSorted);
	TA_NEAR("lift = 34 x 4.2 x 7.7", S.GetRoomAreaM2(ETARoomType::Lift), 1099.56, 0.03);
	TA_NEAR("stair = lift", S.GetRoomAreaM2(ETARoomType::Stair), S.GetRoomAreaM2(ETARoomType::Lift), 0.01);
	TA_NEAR("lift + stair = core", S.GetRoomAreaM2(ETARoomType::Lift) + S.GetRoomAreaM2(ETARoomType::Stair), S.CoreAreaM2, 0.01);
	TestEqual(TEXT("no lobby or retail in the generator"), S.GetRoomAreaM2(ETARoomType::Lobby) + S.GetRoomAreaM2(ETARoomType::Retail), 0.0);

	// Independent re-sum straight from the floor-plan generator (the plans the 2D popup shows).
	double Expected[static_cast<int32>(ETARoomType::Stair) + 1] = {};
	const FTABuildingSpec& Spec = Data.AiStructure.GetValue().Spec;
	const int32 Storeys[2] = { 18, 16 };
	for (int32 Tower = 0; Tower < 2; ++Tower)
	{
		for (int32 Floor = 1; Floor <= Storeys[Tower]; ++Floor)
		{
			const FTAFloorPlan Plan = UTAFloorPlanGenerator::Generate(Spec, Tower, Floor, TADashboardTest::TestBuildingId);
			for (const FTARoom& Room : Plan.Rooms)
			{
				Expected[static_cast<int32>(Room.Type)] += Room.AreaM2;
			}
		}
	}
	for (int32 i = 0; i < UE_ARRAY_COUNT(Expected); ++i)
	{
		const ETARoomType Type = static_cast<ETARoomType>(i);
		TA_NEAR(*UTAFloorPlanGenerator::GetRoomTypeName(Type), S.GetRoomAreaM2(Type), Expected[i], 0.01);
	}

	// No structure -> empty, never garbage.
	const FTAProjectMetrics Empty = FTAProjectMetrics::Compute(FTAProjectData());
	TestFalse(TEXT("empty: no structure"), Empty.Structure.bHasStructure);
	TestEqual(TEXT("empty: GFA 0"), Empty.Structure.GfaM2, 0.0);
	TestEqual(TEXT("empty: no room rows"), Empty.Structure.RoomAreas.Num(), 0);
	TestEqual(TEXT("empty: no components"), Empty.Components.TotalCount, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADashboardFormsTest, "TwinArchitect.Dashboard.StructureForms",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADashboardFormsTest::RunTest(const FString& Parameters)
{
	auto MakeProject = [](ETABuildingForm Form, int32 Floors, float W, float D, float FloorHeight)
	{
		FTABuildingInstance Inst;
		Inst.Id = TADashboardTest::TestBuildingId;
		Inst.Spec.Form = Form;
		Inst.Spec.Floors = Floors;
		Inst.Spec.FootprintWidth = W;
		Inst.Spec.FootprintDepth = D;
		Inst.Spec.FloorHeight = FloorHeight;
		Inst.Spec.TowerCount = 3; // ignored unless Twin
		FTAProjectData Data;
		Data.AiStructure = Inst;
		return Data;
	};

	// Box 30 x 20, 10 floors: plate 600, GFA 6,000, core (10.5 x 7) = 73.5 per plate = 735, 12.25 %.
	{
		const FTAStructureMetrics S = FTAProjectMetrics::Compute(MakeProject(ETABuildingForm::Box, 10, 30.f, 20.f, 4.f)).Structure;
		TestEqual(TEXT("box: 1 tower"), S.TowerCount, 1);
		TestEqual(TEXT("box: 10 plates"), S.FloorPlates, 10);
		TA_NEAR("box: height", S.HeightM, 40.0, 0.001);
		TA_NEAR("box: footprint", S.FootprintAreaM2, 600.0, 0.01);
		TA_NEAR("box: GFA", S.GfaM2, 6000.0, 0.01);
		TA_NEAR("box: core", S.CoreAreaM2, 735.0, 0.05);
		TA_NEAR("box: core share", S.CorePercent, 12.25, 0.01);
		TA_NEAR("box: rooms tile the plate", S.RoomAreaTotalM2, 6000.0, 0.5);
	}
	// Round 40 x 40: plate = pi/4 x 1600 = 1,256.637; GFA x10 = 12,566.37; core 14 x 14 = 196 per plate = 1,960 (15.597 %).
	{
		const FTAStructureMetrics S = FTAProjectMetrics::Compute(MakeProject(ETABuildingForm::Round, 10, 40.f, 40.f, 4.f)).Structure;
		TA_NEAR("round: footprint pi/4 x 40 x 40", S.FootprintAreaM2, 1256.637, 0.01);
		TA_NEAR("round: GFA", S.GfaM2, 12566.37, 0.1);
		TA_NEAR("round: core", S.CoreAreaM2, 1960.0, 0.05);
		TA_NEAR("round: core share", S.CorePercent, 15.597, 0.01);
	}
	// 8 x 8 (the smallest plate the validator allows): the 6 m core minimum kicks in. Core 6 x 6 = 36 of 64 = 56.25 %.
	{
		const FTAStructureMetrics S = FTAProjectMetrics::Compute(MakeProject(ETABuildingForm::Box, 3, 8.f, 8.f, 3.f)).Structure;
		TA_NEAR("small: GFA 3 x 64", S.GfaM2, 192.0, 0.01);
		TA_NEAR("small: core 3 x 36", S.CoreAreaM2, 108.0, 0.05);
		TA_NEAR("small: core share", S.CorePercent, 56.25, 0.01);
	}
	// A zero / missing plate size falls back to 36 x 36 exactly like the floor-plan generator.
	{
		const FTAStructureMetrics S = FTAProjectMetrics::Compute(MakeProject(ETABuildingForm::Box, 2, 0.f, -5.f, 4.f)).Structure;
		TA_NEAR("fallback width", S.FootprintWidthM, 36.0, 0.001);
		TA_NEAR("fallback depth", S.FootprintDepthM, 36.0, 0.001);
		TA_NEAR("fallback GFA 2 x 1296", S.GfaM2, 2592.0, 0.01);
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Components: counts, road length, park / plaza area, component GFA
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADashboardComponentsTest, "TwinArchitect.Dashboard.ComponentMetrics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADashboardComponentsTest::RunTest(const FString& Parameters)
{
	using namespace TADashboardTest;

	// --- Hand check at the equator: 1 deg lat = 110,574.276 m, 1 deg lon = 111,319.491 m ---
	TA_NEAR("equator: 0.01 deg lat", FTAProjectMetrics::PolylineLengthM({ P(0, 0), P(0.01, 0) }), 1105.743, 0.01);
	TA_NEAR("equator: 0.01 deg lon", FTAProjectMetrics::PolylineLengthM({ P(0, 0), P(0, 0.01) }), 1113.195, 0.01);
	TA_NEAR("equator: L-shaped road", FTAProjectMetrics::PolylineLengthM({ P(0, 0), P(0.01, 0), P(0.01, 0.01) }), 2218.9376, 0.001);
	TA_NEAR("equator: 0.001 x 0.001 deg square", FTAProjectMetrics::PolygonAreaM2({ P(0, 0), P(0, 0.001), P(0.001, 0.001), P(0.001, 0) }), ExpectedEquatorSquareM2, 0.01);
	TA_NEAR("1 deg of latitude (about 110.57 km)", FTAProjectMetrics::PolylineLengthM({ P(0, 0), P(1, 0) }), 110574.0, 5.0);

	// --- Doha: road length agrees with Vincenty's geodesic to better than 1 mm ---
	const FTAPlacedComponent Road = MakeRoad();
	TA_NEAR("road length (scale factors)", FTAProjectMetrics::PolylineLengthM(Road.Points), ExpectedRoadLengthM, 0.001);
	TA_NEAR("road length vs Vincenty", FTAProjectMetrics::PolylineLengthM(Road.Points), VincentyRoadLengthM, 0.01);
	// A rectangle of Vincenty side lengths 40.2795 x 33.2332 m = 1,338.617 m2 (the shape is a near-rectangle).
	TA_NEAR("building footprint", FTAProjectMetrics::PolygonAreaM2(MakeBuilding().Points), ExpectedBuildingFootprintM2, 0.01);
	TA_NEAR("building footprint vs Vincenty sides", FTAProjectMetrics::PolygonAreaM2(MakeBuilding().Points), 40.279452467 * 33.233239531, 0.2);
	TA_NEAR("park area", FTAProjectMetrics::PolygonAreaM2(MakePark().Points), ExpectedParkAreaM2, 0.01);
	TA_NEAR("park area vs Vincenty sides", FTAProjectMetrics::PolygonAreaM2(MakePark().Points), 10039.3014, 0.2);
	// Winding does not matter.
	TArray<FTAGeoPoint> Reversed = MakePark().Points;
	Algo::Reverse(Reversed);
	TA_NEAR("reversed winding", FTAProjectMetrics::PolygonAreaM2(Reversed), ExpectedParkAreaM2, 0.01);

	// --- The card's scenario: static twin + building + road + park ---
	const FTAProjectMetrics M = FTAProjectMetrics::Compute(MakeStaticTwinProject());
	const FTAComponentMetrics& C = M.Components;
	TestEqual(TEXT("3 components"), C.TotalCount, 3);
	TestEqual(TEXT("1 building"), C.GetCount(ETAComponentType::Building), 1);
	TestEqual(TEXT("1 road"), C.GetCount(ETAComponentType::Road), 1);
	TestEqual(TEXT("1 garden / park"), C.GetCount(ETAComponentType::GardenPark), 1);
	TestEqual(TEXT("0 plazas"), C.GetCount(ETAComponentType::Plaza), 0);
	TA_NEAR("road km", C.RoadLengthKm, ExpectedRoadLengthM / 1000.0, 0.000001);
	TA_NEAR("park / plaza m2", C.ParkPlazaAreaM2, ExpectedParkAreaM2, 0.01);
	TA_NEAR("component GFA = footprint x 7 storeys (30 m / 4 m)", C.ComponentGfaM2, ExpectedBuildingFootprintM2 * 7.0, 0.05);
	TestEqual(TEXT("time text"), M.Environment.TimeText, FString(TEXT("15:00")));
	TestEqual(TEXT("weather name"), M.Environment.WeatherName, FString(TEXT("Rainy")));
	TestEqual(TEXT("project name"), M.ProjectName, FString(TEXT("BT50 Demo")));

	// --- Park + plaza are added together; roads only count Road; waterways and paths do not add road length ---
	{
		FTAProjectData Data;
		Data.Components = { MakePark(), MakePlaza(), MakeRoad(),
			MakeComponent(ETAComponentType::Waterway, Road.Points), MakeComponent(ETAComponentType::Pedestrian, Road.Points),
			MakeComponent(ETAComponentType::Trees, { P(25.3, 51.5) }), MakeComponent(ETAComponentType::StreetLight, { P(25.3, 51.5) }) };
		const FTAComponentMetrics Mixed = FTAProjectMetrics::Compute(Data).Components;
		TestEqual(TEXT("mixed total"), Mixed.TotalCount, 7);
		TA_NEAR("park + plaza", Mixed.ParkPlazaAreaM2, ExpectedParkAreaM2 + ExpectedPlazaAreaM2, 0.02);
		TA_NEAR("road km ignores waterway / path", Mixed.RoadLengthKm, ExpectedRoadLengthM / 1000.0, 0.000001);
		TestEqual(TEXT("1 waterway"), Mixed.GetCount(ETAComponentType::Waterway), 1);
		TestEqual(TEXT("1 pedestrian"), Mixed.GetCount(ETAComponentType::Pedestrian), 1);
		TestEqual(TEXT("1 tree"), Mixed.GetCount(ETAComponentType::Trees), 1);
		TestEqual(TEXT("1 street light"), Mixed.GetCount(ETAComponentType::StreetLight), 1);
		TA_NEAR("no building -> component GFA 0", Mixed.ComponentGfaM2, 0.0, 0.0001);
		TestEqual(TEXT("per-type counts add up to the total"),
			Mixed.GetCount(ETAComponentType::GardenPark) + Mixed.GetCount(ETAComponentType::Plaza) + Mixed.GetCount(ETAComponentType::Road)
			+ Mixed.GetCount(ETAComponentType::Waterway) + Mixed.GetCount(ETAComponentType::Pedestrian)
			+ Mixed.GetCount(ETAComponentType::Trees) + Mixed.GetCount(ETAComponentType::StreetLight), Mixed.TotalCount);
	}

	// --- Storeys of a component building: one per full 4 m, at least 1, height clamped to the 3-300 m the tool allows ---
	TestEqual(TEXT("30 m -> 7"), FTAProjectMetrics::ComponentFloors(30.f), 7);
	TestEqual(TEXT("12 m -> 3"), FTAProjectMetrics::ComponentFloors(12.f), 3);
	TestEqual(TEXT("11.9 m -> 2"), FTAProjectMetrics::ComponentFloors(11.9f), 2);
	TestEqual(TEXT("4 m -> 1"), FTAProjectMetrics::ComponentFloors(4.f), 1);
	TestEqual(TEXT("3.5 m -> still 1"), FTAProjectMetrics::ComponentFloors(3.5f), 1);
	TestEqual(TEXT("2 m (clamped to 3) -> 1"), FTAProjectMetrics::ComponentFloors(2.f), 1);
	TestEqual(TEXT("0 m -> 1"), FTAProjectMetrics::ComponentFloors(0.f), 1);
	TestEqual(TEXT("300 m -> 75"), FTAProjectMetrics::ComponentFloors(300.f), 75);
	TestEqual(TEXT("1000 m clamps to 300 -> 75"), FTAProjectMetrics::ComponentFloors(1000.f), 75);
	TestEqual(TEXT("NaN -> 1"), FTAProjectMetrics::ComponentFloors(std::numeric_limits<float>::quiet_NaN()), 1);

	// --- Antimeridian: 179.995 -> -179.995 is 0.01 degrees, not 359.99 ---
	TA_NEAR("line over the antimeridian", FTAProjectMetrics::PolylineLengthM({ P(0, 179.995), P(0, -179.995) }), 1113.195, 0.01);
	TA_NEAR("square over the antimeridian",
		FTAProjectMetrics::PolygonAreaM2({ P(0, 179.9995), P(0, -179.9995), P(0.001, -179.9995), P(0.001, 179.9995) }), ExpectedEquatorSquareM2, 0.1);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Hostile / broken project data
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADashboardHostileTest, "TwinArchitect.Dashboard.HostileInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADashboardHostileTest::RunTest(const FString& Parameters)
{
	using namespace TADashboardTest;
	const double NaN = std::numeric_limits<double>::quiet_NaN();
	const double Inf = std::numeric_limits<double>::infinity();

	// Geometry: invalid points are dropped, short shapes are 0.
	TestEqual(TEXT("empty polyline"), FTAProjectMetrics::PolylineLengthM({}), 0.0);
	TestEqual(TEXT("one-point polyline"), FTAProjectMetrics::PolylineLengthM({ P(1, 1) }), 0.0);
	TestEqual(TEXT("two-point polygon"), FTAProjectMetrics::PolygonAreaM2({ P(1, 1), P(1, 2) }), 0.0);
	TestEqual(TEXT("empty polygon"), FTAProjectMetrics::PolygonAreaM2({}), 0.0);
	TestFalse(TEXT("NaN lat invalid"), FTAProjectMetrics::IsValidGeoPoint(P(NaN, 0)));
	TestFalse(TEXT("NaN lon invalid"), FTAProjectMetrics::IsValidGeoPoint(P(0, NaN)));
	TestFalse(TEXT("lat 91 invalid"), FTAProjectMetrics::IsValidGeoPoint(P(91, 0)));
	TestFalse(TEXT("lon 181 invalid"), FTAProjectMetrics::IsValidGeoPoint(P(0, 181)));
	TestFalse(TEXT("inf invalid"), FTAProjectMetrics::IsValidGeoPoint(P(Inf, 0)));
	TestTrue(TEXT("pole and date line are valid"), FTAProjectMetrics::IsValidGeoPoint(P(-90, 180)));
	TA_NEAR("bad points skipped, the rest measured", FTAProjectMetrics::PolylineLengthM({ P(0, 0), P(NaN, 0), P(Inf, 5), P(0.01, 0) }), 1105.743, 0.01);
	TA_NEAR("bad polygon points skipped", FTAProjectMetrics::PolygonAreaM2({ P(0, 0), P(0, 0.001), P(999, 0), P(0.001, 0.001), P(0.001, 0) }), ExpectedEquatorSquareM2, 0.01);
	TestTrue(TEXT("a polygon at the pole is finite"), FMath::IsFinite(FTAProjectMetrics::PolygonAreaM2({ P(90, 0), P(90, 90), P(89.9, 45) })));

	// Structure: absurd numbers neither hang nor crash, and the figures stay finite.
	{
		FTABuildingInstance Inst;
		Inst.Id = TestBuildingId;
		Inst.Spec = UTAStaticTwinProvider::GetFixedSpec();
		Inst.Spec.Floors = TNumericLimits<int32>::Max();
		Inst.Spec.PodiumFloors = TNumericLimits<int32>::Max();
		Inst.Spec.FloorHeight = static_cast<float>(NaN);
		Inst.Spec.FootprintWidth = static_cast<float>(Inf);
		Inst.Spec.FootprintDepth = static_cast<float>(NaN);
		FTAProjectData Data;
		Data.AiStructure = Inst;
		const double Start = FPlatformTime::Seconds();
		const FTAStructureMetrics S = FTAProjectMetrics::Compute(Data).Structure;
		const double Elapsed = FPlatformTime::Seconds() - Start;
		TestTrue(TEXT("absurd structure finished quickly"), Elapsed < 2.0);
		TestEqual(TEXT("floors capped at 150"), S.Floors, FTAProjectMetrics::MaxFloorsPerTower);
		TestTrue(TEXT("plates capped at 2 x 150"), S.FloorPlates <= 2 * FTAProjectMetrics::MaxFloorsPerTower);
		TestEqual(TEXT("NaN floor height -> height 0"), S.HeightM, 0.0);
		TestTrue(TEXT("GFA finite"), FMath::IsFinite(S.GfaM2));
		TestTrue(TEXT("core finite"), FMath::IsFinite(S.CoreAreaM2));
		TestTrue(TEXT("core % finite"), FMath::IsFinite(S.CorePercent));
		TestTrue(TEXT("footprint finite"), FMath::IsFinite(S.FootprintWidthM) && FMath::IsFinite(S.FootprintAreaM2));
		for (const FTARoomTypeArea& Row : S.RoomAreas)
		{
			TestTrue(TEXT("room area finite"), FMath::IsFinite(Row.AreaM2));
		}
	}

	// Components: an unknown type byte is not counted; bad heights and bad points are tolerated.
	{
		FTAProjectData Data;
		Data.Components.Add(MakeComponent(static_cast<ETAComponentType>(200), { P(1, 1) }));
		FTAPlacedComponent NanHeight = MakeBuilding();
		NanHeight.Height = std::numeric_limits<float>::quiet_NaN();
		Data.Components.Add(NanHeight);
		Data.Components.Add(MakeComponent(ETAComponentType::Road, { P(0, 0), P(NaN, 0), P(0.01, 0) }));
		Data.Components.Add(MakeComponent(ETAComponentType::GardenPark, { P(0, 0), P(0, 1) })); // only 2 points
		Data.Environment.TimeOfDayHours = std::numeric_limits<float>::quiet_NaN();
		Data.Environment.Weather = static_cast<ETAWeather>(77);
		const FTAProjectMetrics M = FTAProjectMetrics::Compute(Data);
		TestEqual(TEXT("unknown type not counted"), M.Components.TotalCount, 3);
		TA_NEAR("NaN height -> 1 storey", M.Components.ComponentGfaM2, ExpectedBuildingFootprintM2, 0.01);
		TA_NEAR("road with a bad point", M.Components.RoadLengthKm, 1.105743, 0.00001);
		TA_NEAR("two-point park -> 0 m2", M.Components.ParkPlazaAreaM2, 0.0, 0.0001);
		TestEqual(TEXT("NaN time -> 00:00"), M.Environment.TimeText, FString(TEXT("00:00")));
		TestEqual(TEXT("unknown weather has a name"), M.Environment.WeatherName, FString(TEXT("Unknown")));
		// The export survives the same data.
		TestTrue(TEXT("JSON of hostile data parses"), ParseJson(M.ToJson(FDateTime(2026, 1, 1))).IsValid());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADashboardPerformanceTest, "TwinArchitect.Dashboard.Performance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADashboardPerformanceTest::RunTest(const FString& Parameters)
{
	using namespace TADashboardTest;
	FTAProjectData Data;
	FTABuildingInstance Inst = MakeStaticTwin();
	Inst.Spec.Floors = 150; // the validator's maximum
	Data.AiStructure = Inst;
	TArray<FTAGeoPoint> Ring;
	for (int32 i = 0; i < 12; ++i)
	{
		const double A = i * (2.0 * PI / 12.0);
		Ring.Add(P(25.3 + 0.0005 * FMath::Sin(A), 51.5 + 0.0005 * FMath::Cos(A)));
	}
	TArray<FTAGeoPoint> Line;
	for (int32 i = 0; i < 50; ++i)
	{
		Line.Add(P(25.3 + i * 0.0001, 51.5 + i * 0.0001));
	}
	for (int32 i = 0; i < 2000; ++i)
	{
		Data.Components.Add(MakeComponent(ETAComponentType::Building, Ring, 20.f + (i % 40)));
		Data.Components.Add(MakeComponent(ETAComponentType::Road, Line));
	}
	const double Start = FPlatformTime::Seconds();
	const FTAProjectMetrics M = FTAProjectMetrics::Compute(Data);
	const double Elapsed = FPlatformTime::Seconds() - Start;
	AddInfo(FString::Printf(TEXT("Dashboard Compute: 150-floor twin + 4,000 components in %.3f s"), Elapsed));
	TestEqual(TEXT("4,000 components counted"), M.Components.TotalCount, 4000);
	TestEqual(TEXT("2,000 roads"), M.Components.GetCount(ETAComponentType::Road), 2000);
	TestEqual(TEXT("300 floor plates"), M.Structure.FloorPlates, 150 + 148);
	TestTrue(TEXT("computes in under 1 s"), Elapsed < 1.0);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Display text + file naming
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADashboardFormatTest, "TwinArchitect.Dashboard.Formatting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADashboardFormatTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("0"), FTAProjectMetrics::FormatGrouped(0), FString(TEXT("0")));
	TestEqual(TEXT("999"), FTAProjectMetrics::FormatGrouped(999), FString(TEXT("999")));
	TestEqual(TEXT("1,000"), FTAProjectMetrics::FormatGrouped(1000), FString(TEXT("1,000")));
	TestEqual(TEXT("17,952"), FTAProjectMetrics::FormatGrouped(17952), FString(TEXT("17,952")));
	TestEqual(TEXT("1,234,567"), FTAProjectMetrics::FormatGrouped(1234567), FString(TEXT("1,234,567")));
	TestEqual(TEXT("-1,234"), FTAProjectMetrics::FormatGrouped(-1234), FString(TEXT("-1,234")));
	TestEqual(TEXT("INT64_MIN does not overflow"), FTAProjectMetrics::FormatGrouped(TNumericLimits<int64>::Min()), FString(TEXT("-9,223,372,036,854,775,808")));

	TestEqual(TEXT("area"), FTAProjectMetrics::FormatAreaM2(17951.6), FString(TEXT("17,952 m²")));
	TestEqual(TEXT("area 0"), FTAProjectMetrics::FormatAreaM2(0.0), FString(TEXT("0 m²")));
	TestEqual(TEXT("area NaN"), FTAProjectMetrics::FormatAreaM2(std::numeric_limits<double>::quiet_NaN()), FString(TEXT("0 m²")));
	TestEqual(TEXT("length"), FTAProjectMetrics::FormatLengthKm(1.5608816), FString(TEXT("1.56 km")));
	TestEqual(TEXT("height"), FTAProjectMetrics::FormatHeightM(82.8), FString(TEXT("82.8 m")));
	TestEqual(TEXT("percent"), FTAProjectMetrics::FormatPercent(12.26), FString(TEXT("12.3%")));
	TestEqual(TEXT("percent down"), FTAProjectMetrics::FormatPercent(12.24), FString(TEXT("12.2%")));

	TestEqual(TEXT("15:00"), FTAProjectMetrics::FormatTimeOfDay(15.f), FString(TEXT("15:00")));
	TestEqual(TEXT("15:30"), FTAProjectMetrics::FormatTimeOfDay(15.5f), FString(TEXT("15:30")));
	TestEqual(TEXT("midnight"), FTAProjectMetrics::FormatTimeOfDay(0.f), FString(TEXT("00:00")));
	TestEqual(TEXT("24 h wraps"), FTAProjectMetrics::FormatTimeOfDay(24.f), FString(TEXT("00:00")));
	TestEqual(TEXT("23.999 rounds up and wraps"), FTAProjectMetrics::FormatTimeOfDay(23.999f), FString(TEXT("00:00")));
	TestEqual(TEXT("negative wraps"), FTAProjectMetrics::FormatTimeOfDay(-1.f), FString(TEXT("23:00")));
	TestEqual(TEXT("NaN"), FTAProjectMetrics::FormatTimeOfDay(std::numeric_limits<float>::quiet_NaN()), FString(TEXT("00:00")));

	TestEqual(TEXT("number 2 decimals"), FTAProjectMetrics::FormatNumber(2199.12), FString(TEXT("2199.12")));
	TestEqual(TEXT("whole number"), FTAProjectMetrics::FormatNumber(528.0), FString(TEXT("528")));
	TestEqual(TEXT("one decimal trimmed"), FTAProjectMetrics::FormatNumber(82.8), FString(TEXT("82.8")));
	TestEqual(TEXT("tiny -> 0"), FTAProjectMetrics::FormatNumber(0.004), FString(TEXT("0")));
	TestEqual(TEXT("tiny negative -> 0, not -0"), FTAProjectMetrics::FormatNumber(-0.001), FString(TEXT("0")));
	TestEqual(TEXT("NaN -> 0"), FTAProjectMetrics::FormatNumber(std::numeric_limits<double>::quiet_NaN()), FString(TEXT("0")));
	TestEqual(TEXT("large"), FTAProjectMetrics::FormatNumber(1000000000000.0), FString(TEXT("1000000000000")));

	TestEqual(TEXT("component label"), FTAProjectMetrics::GetComponentTypeLabel(ETAComponentType::GardenPark), FString(TEXT("Garden / Park")));

	// CSV cells: quoting and spreadsheet-formula guard.
	TestEqual(TEXT("plain cell"), FTAProjectMetrics::CsvCell(TEXT("Plain")), FString(TEXT("Plain")));
	TestEqual(TEXT("comma is quoted"), FTAProjectMetrics::CsvCell(TEXT("a,b")), FString(TEXT("\"a,b\"")));
	TestEqual(TEXT("quote is doubled"), FTAProjectMetrics::CsvCell(TEXT("say \"hi\"")), FString(TEXT("\"say \"\"hi\"\"\"")));
	TestEqual(TEXT("= is guarded"), FTAProjectMetrics::CsvCell(TEXT("=1+1")), FString(TEXT("'=1+1")));
	TestEqual(TEXT("+ is guarded"), FTAProjectMetrics::CsvCell(TEXT("+1")), FString(TEXT("'+1")));
	TestEqual(TEXT("- is guarded"), FTAProjectMetrics::CsvCell(TEXT("-2")), FString(TEXT("'-2")));
	TestEqual(TEXT("@ is guarded"), FTAProjectMetrics::CsvCell(TEXT("@SUM(A1)")), FString(TEXT("'@SUM(A1)")));
	TestEqual(TEXT("guard sees through leading spaces"), FTAProjectMetrics::CsvCell(TEXT("  =1")), FString(TEXT("'  =1")));
	TestEqual(TEXT("newline becomes a space"), FTAProjectMetrics::CsvCell(TEXT("a\nb")), FString(TEXT("a b")));
	TestEqual(TEXT("tab becomes a space (and the guard still sees the formula)"), FTAProjectMetrics::CsvCell(TEXT("\t=1")), FString(TEXT("' =1")));
	TestEqual(TEXT("empty cell"), FTAProjectMetrics::CsvCell(FString()), FString());

	// File names: ASCII letters, digits, '-' and '_' only, never empty, never a path.
	TestEqual(TEXT("space"), FTAProjectMetrics::SanitizeFileStem(TEXT("My Project")), FString(TEXT("My_Project")));
	TestEqual(TEXT("kept characters"), FTAProjectMetrics::SanitizeFileStem(TEXT("Doha-1_x")), FString(TEXT("Doha-1_x")));
	TestEqual(TEXT("empty"), FTAProjectMetrics::SanitizeFileStem(FString()), FString(TEXT("Project")));
	TestEqual(TEXT("non-ASCII"), FTAProjectMetrics::SanitizeFileStem(TEXT("Caf\u00e9")), FString(TEXT("Caf_")));
	TestEqual(TEXT("path traversal"), FTAProjectMetrics::SanitizeFileStem(TEXT("../../evil")), FString(TEXT("______evil")));
	TestEqual(TEXT("drive and backslash"), FTAProjectMetrics::SanitizeFileStem(TEXT("C:\\x\\y")), FString(TEXT("C__x_y")));
	TestEqual(TEXT("long name is cut to 64"), FTAProjectMetrics::SanitizeFileStem(FString::ChrN(200, TEXT('a'))).Len(), 64);
	const FString JsonPath = FTAProjectMetrics::GetExportPath(TEXT("My Project"), TEXT("json"));
	TestTrue(TEXT("path ends with Summary_<stem>.json"), JsonPath.EndsWith(TEXT("Exports/Summary_My_Project.json")));
	TestEqual(TEXT("override dir"), FTAProjectMetrics::GetExportPath(TEXT("x"), TEXT("csv"), TEXT("D:/tmp")), FString(TEXT("D:/tmp/Summary_x.csv")));
	return true;
}

// ---------------------------------------------------------------------------------------------
// Export files
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADashboardExportTest, "TwinArchitect.Dashboard.Export",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADashboardExportTest::RunTest(const FString& Parameters)
{
	using namespace TADashboardTest;
	const FString Dir = TempDir(TEXT("Export"));
	IFileManager& FM = IFileManager::Get();
	FM.DeleteDirectory(*Dir, false, true);

	const FTAProjectMetrics M = FTAProjectMetrics::Compute(MakeStaticTwinProject());
	const FDateTime Now(2026, 12, 4, 10, 30, 0);
	FString JsonPath, CsvPath, Error;
	if (!TestTrue(TEXT("export succeeds"), M.Export(Now, JsonPath, CsvPath, Error, Dir)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("json path"), JsonPath, Dir / TEXT("Summary_BT50_Demo.json"));
	TestEqual(TEXT("csv path"), CsvPath, Dir / TEXT("Summary_BT50_Demo.csv"));
	TestTrue(TEXT("json exists"), FM.FileExists(*JsonPath));
	TestTrue(TEXT("csv exists"), FM.FileExists(*CsvPath));

	// --- JSON ---
	FString JsonText;
	TestTrue(TEXT("read json"), FFileHelper::LoadFileToString(JsonText, *JsonPath));
	const TSharedPtr<FJsonObject> Root = ParseJson(JsonText);
	if (!TestTrue(TEXT("json parses"), Root.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("schema"), static_cast<int32>(Root->GetNumberField(TEXT("schema"))), 1);
	TestEqual(TEXT("project"), Root->GetStringField(TEXT("project")), FString(TEXT("BT50 Demo")));
	TestEqual(TEXT("timestamp"), Root->GetStringField(TEXT("generatedUtc")), Now.ToIso8601());
	const TSharedPtr<FJsonObject> Structure = Root->GetObjectField(TEXT("structure"));
	TestTrue(TEXT("structure present"), Structure->GetBoolField(TEXT("present")));
	TestEqual(TEXT("form"), Structure->GetStringField(TEXT("form")), FString(TEXT("Twin")));
	TestEqual(TEXT("towers"), static_cast<int32>(Structure->GetNumberField(TEXT("towers"))), 2);
	TestEqual(TEXT("floors"), static_cast<int32>(Structure->GetNumberField(TEXT("floors"))), 18);
	TestEqual(TEXT("floor plates"), static_cast<int32>(Structure->GetNumberField(TEXT("floorPlates"))), 34);
	TA_NEAR("json height", Structure->GetNumberField(TEXT("heightM")), 82.8, 0.006);
	TA_NEAR("json footprint", Structure->GetNumberField(TEXT("footprintAreaM2")), 528.0, 0.006);
	TA_NEAR("json GFA", Structure->GetNumberField(TEXT("gfaM2")), 17952.0, 0.006);
	TA_NEAR("json core area", Structure->GetNumberField(TEXT("coreAreaM2")), 2199.12, 0.06);
	TA_NEAR("json core %", Structure->GetNumberField(TEXT("corePercent")), 12.25, 0.02);
	const TSharedPtr<FJsonObject> Rooms = Structure->GetObjectField(TEXT("roomAreasM2"));
	TA_NEAR("json lift", Rooms->GetNumberField(TEXT("Lift")), 1099.56, 0.05);
	TA_NEAR("json stair", Rooms->GetNumberField(TEXT("Stair")), 1099.56, 0.05);
	const TSharedPtr<FJsonObject> Components = Root->GetObjectField(TEXT("components"));
	TestEqual(TEXT("json total"), static_cast<int32>(Components->GetNumberField(TEXT("total"))), 3);
	const TSharedPtr<FJsonObject> Counts = Components->GetObjectField(TEXT("countByType"));
	TestEqual(TEXT("11 types listed (10 draw types + 3D models, BT-52)"), Counts->Values.Num(), 11);
	TestEqual(TEXT("json 3D models"), static_cast<int32>(Counts->GetNumberField(TEXT("Model"))), 0);
	TestEqual(TEXT("json buildings"), static_cast<int32>(Counts->GetNumberField(TEXT("Building"))), 1);
	TestEqual(TEXT("json roads"), static_cast<int32>(Counts->GetNumberField(TEXT("Road"))), 1);
	TestEqual(TEXT("json parks"), static_cast<int32>(Counts->GetNumberField(TEXT("GardenPark"))), 1);
	TestEqual(TEXT("json plazas"), static_cast<int32>(Counts->GetNumberField(TEXT("Plaza"))), 0);
	TA_NEAR("json road km", Components->GetNumberField(TEXT("roadLengthKm")), 1.56, 0.006);
	TA_NEAR("json park m2", Components->GetNumberField(TEXT("parkPlazaAreaM2")), 10039.26, 0.006);
	TA_NEAR("json component GFA", Components->GetNumberField(TEXT("componentGfaM2")), 9370.31, 0.006);
	const TSharedPtr<FJsonObject> Env = Root->GetObjectField(TEXT("environment"));
	TestEqual(TEXT("json time"), Env->GetStringField(TEXT("timeOfDay")), FString(TEXT("15:00")));
	TestEqual(TEXT("json weather"), Env->GetStringField(TEXT("weather")), FString(TEXT("Rainy")));

	// --- CSV ---
	TArray<uint8> CsvBytes;
	TestTrue(TEXT("read csv bytes"), FFileHelper::LoadFileToArray(CsvBytes, *CsvPath));
	TestTrue(TEXT("csv starts with a UTF-8 BOM (Excel)"), CsvBytes.Num() > 3 && CsvBytes[0] == 0xEF && CsvBytes[1] == 0xBB && CsvBytes[2] == 0xBF);
	TArray<uint8> JsonBytes;
	TestTrue(TEXT("read json bytes"), FFileHelper::LoadFileToArray(JsonBytes, *JsonPath));
	TestTrue(TEXT("json has no BOM"), JsonBytes.Num() > 0 && JsonBytes[0] == static_cast<uint8>('{'));
	FString CsvText;
	TestTrue(TEXT("read csv"), FFileHelper::LoadFileToString(CsvText, *CsvPath));
	TArray<FString> Lines;
	CsvText.ParseIntoArray(Lines, TEXT("\r\n"), true);
	TestTrue(TEXT("csv uses CRLF"), CsvText.Contains(TEXT("\r\n")) && !CsvText.Replace(TEXT("\r\n"), TEXT("")).Contains(TEXT("\n")));
	if (TestTrue(TEXT("csv has rows"), Lines.Num() > 20))
	{
		TestEqual(TEXT("csv header"), Lines[0], FString(TEXT("Section,Metric,Value,Unit")));
		for (const FString& Line : Lines)
		{
			int32 Commas = 0;
			for (const TCHAR C : Line) { if (C == TEXT(',')) { ++Commas; } }
			TestEqual(*FString::Printf(TEXT("4 columns: %s"), *Line), Commas, 3);
		}
	}
	for (const TCHAR* Expected : {
		TEXT("Project,Name,BT50 Demo,"),
		TEXT("Structure,Present,yes,"),
		TEXT("Structure,Form,Twin,"),
		TEXT("Structure,Towers,2,"),
		TEXT("Structure,Floors,18,"),
		TEXT("Structure,Floor plates,34,"),
		TEXT("Structure,Height,82.8,m"),
		TEXT("Structure,Footprint area (per tower),528,m2"),
		TEXT("Structure,Gross floor area,17952,m2"),
		TEXT("Structure,Core area,2199.12,m2"),
		TEXT("Components,Count: Building,1,"),
		TEXT("Components,Count: Road,1,"),
		TEXT("Components,Count: Garden / Park,1,"),
		TEXT("Components,Count: Plaza,0,"),
		TEXT("Components,Total components,3,"),
		TEXT("Components,Road length,1.56,km"),
		TEXT("Components,Park and plaza area,10039.26,m2"),
		TEXT("Components,Component gross floor area,9370.31,m2"),
		TEXT("Environment,Time of day,15:00,"),
		TEXT("Environment,Weather,Rainy,") })
	{
		TestTrue(*FString::Printf(TEXT("csv row: %s"), Expected), Lines.Contains(FString(Expected)));
	}

	// --- Re-export overwrites in place and leaves no .tmp behind ---
	const FDateTime Later(2026, 12, 5, 8, 0, 0);
	FString Json2, Csv2;
	TestTrue(TEXT("second export"), M.Export(Later, Json2, Csv2, Error, Dir));
	TestEqual(TEXT("same json path"), Json2, JsonPath);
	FString JsonText2;
	FFileHelper::LoadFileToString(JsonText2, *Json2);
	TestEqual(TEXT("json updated"), ParseJson(JsonText2)->GetStringField(TEXT("generatedUtc")), Later.ToIso8601());
	TArray<FString> Leftovers;
	FM.FindFiles(Leftovers, *(Dir / TEXT("*.tmp")), true, false);
	TestEqual(TEXT("no .tmp files left"), Leftovers.Num(), 0);
	TArray<FString> All;
	FM.FindFiles(All, *(Dir / TEXT("*.*")), true, false);
	TestEqual(TEXT("exactly the two summary files"), All.Num(), 2);

	// --- A hostile project name: formula in the CSV, traversal in the file name, quotes in the JSON ---
	{
		FTAProjectData Hostile = MakeStaticTwinProject();
		Hostile.Name = TEXT("=HYPERLINK(\"http://example.invalid\",\"x\"),y");
		const FTAProjectMetrics HM = FTAProjectMetrics::Compute(Hostile);
		FString HJ, HC;
		TestTrue(TEXT("hostile name exports"), HM.Export(Now, HJ, HC, Error, Dir));
		TestEqual(TEXT("file stays in the export folder"), FPaths::GetPath(HJ), Dir);
		TestFalse(TEXT("no traversal in the path"), HJ.Contains(TEXT("..")));
		FString HCsv;
		FFileHelper::LoadFileToString(HCsv, *HC);
		TestTrue(TEXT("formula is guarded and quoted"), HCsv.Contains(TEXT("Project,Name,\"'=HYPERLINK(\"\"http://example.invalid\"\",\"\"x\"\"),y\",")));
		FString HJson;
		FFileHelper::LoadFileToString(HJson, *HJ);
		TestEqual(TEXT("JSON keeps the raw name"), ParseJson(HJson)->GetStringField(TEXT("project")), Hostile.Name);

		FTAProjectData Traversal = MakeStaticTwinProject();
		Traversal.Name = TEXT("../../evil");
		FString TJ, TC;
		TestTrue(TEXT("traversal name exports"), FTAProjectMetrics::Compute(Traversal).Export(Now, TJ, TC, Error, Dir));
		TestEqual(TEXT("traversal stays in the export folder"), FPaths::GetPath(TJ), Dir);
		TestTrue(TEXT("traversal file exists"), FM.FileExists(*TJ));
	}

	// --- No structure: the files still write, with "present": false ---
	{
		FTAProjectData Bare;
		Bare.Name = TEXT("Bare");
		FString BJ, BC;
		TestTrue(TEXT("bare project exports"), FTAProjectMetrics::Compute(Bare).Export(Now, BJ, BC, Error, Dir));
		FString BText;
		FFileHelper::LoadFileToString(BText, *BJ);
		TestFalse(TEXT("present false"), ParseJson(BText)->GetObjectField(TEXT("structure"))->GetBoolField(TEXT("present")));
		FString BCsv;
		FFileHelper::LoadFileToString(BCsv, *BC);
		TestTrue(TEXT("csv says no structure"), BCsv.Contains(TEXT("Structure,Present,no,")));
		// (Contains is case-insensitive, so match the whole "Structure,..." row, not the components' "gross floor area".)
		TestFalse(TEXT("csv has no structure rows"), BCsv.Contains(TEXT("Structure,Gross floor area")) || BCsv.Contains(TEXT("Structure,Floors,")));
		TestTrue(TEXT("components rows are still written"), BCsv.Contains(TEXT("Components,Total components,0,")));
	}

	// --- A folder that cannot be created reports an error and writes nothing ---
	{
		const FString Blocker = Dir / TEXT("blocker.txt");
		FFileHelper::SaveStringToFile(TEXT("x"), *Blocker);
		FString BadJson, BadCsv, BadError;
		const bool bOk = M.Export(Now, BadJson, BadCsv, BadError, Blocker / TEXT("sub"));
		TestFalse(TEXT("unwritable folder fails"), bOk);
		TestFalse(TEXT("an error message is given"), BadError.IsEmpty());
		TestTrue(TEXT("no paths are reported"), BadJson.IsEmpty() && BadCsv.IsEmpty());
	}

	FM.DeleteDirectory(*Dir, false, true);
	return true;
}

// ---------------------------------------------------------------------------------------------
// The panel: live values, bar chart, events, slide
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADashboardPanelLiveTest, "TwinArchitect.Dashboard.PanelLive",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADashboardPanelLiveTest::RunTest(const FString& Parameters)
{
	using namespace TADashboardTest;
	FTATestIsolation Isolation;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("World"), World)) { return false; }

	UTADashboardPanelWidget* Panel = CreateWidget<UTADashboardPanelWidget>(World, UTADashboardPanelWidget::StaticClass());
	if (!TestNotNull(TEXT("panel"), Panel)) { return false; }
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	GI->Init();
	World->SetGameInstance(GI);
	FGameInstanceGuard Guard(World, GI);
	UTAProjectSubsystem* PS = GI->GetSubsystem<UTAProjectSubsystem>();
	if (!TestNotNull(TEXT("project subsystem"), PS)) { return false; }
	PS->NewProject();
	TSharedRef<SWidget> Keep = Panel->TakeWidget(); // NativeConstruct binds OnProjectChanged

	// Starts closed and off screen.
	TestFalse(TEXT("closed at start"), Panel->IsPanelOpen());
	TestEqual(TEXT("collapsed at start"), Panel->GetVisibility(), ESlateVisibility::Collapsed);
	TA_NEAR("fully slid out", Panel->GetSlideAlpha(), 0.0, 0.0001);
	TA_NEAR("translated past the right edge", Panel->GetRenderTransform().Translation.X, UTADashboardPanelWidget::PanelWidth + 24.f, 0.01);
	TestEqual(TEXT("not computed while closed"), Panel->GetRefreshCount(), 0);

	// Opening: visible, computes, slides in over SlideSeconds.
	Panel->OpenPanel();
	TestTrue(TEXT("open"), Panel->IsPanelOpen());
	TestEqual(TEXT("visible"), Panel->GetVisibility(), ESlateVisibility::Visible);
	TestEqual(TEXT("computed on open"), Panel->GetRefreshCount(), 1);
	TestTrue(TEXT("sliding"), Panel->IsSliding());
	Panel->AdvanceSlide(UTADashboardPanelWidget::SlideSeconds * 0.5f);
	TA_NEAR("half way", Panel->GetSlideAlpha(), 0.5, 0.001);
	const double HalfX = Panel->GetRenderTransform().Translation.X;
	TestTrue(TEXT("half way is between out and in"), HalfX > 0.f && HalfX < UTADashboardPanelWidget::PanelWidth + 24.f);
	Panel->AdvanceSlide(1.f);
	TA_NEAR("fully in", Panel->GetSlideAlpha(), 1.0, 0.0001);
	TA_NEAR("no translation when in", Panel->GetRenderTransform().Translation.X, 0.0, 0.01);
	TestFalse(TEXT("slide finished"), Panel->IsSliding());

	// Empty project: empty states, no structure rows.
	TestTrue(TEXT("empty-structure text shown"), Panel->IsStructureEmptyStateVisible());
	TestFalse(TEXT("structure rows hidden"), Panel->IsStructureBodyVisible());
	TestTrue(TEXT("empty-components text shown"), Panel->IsComponentsEmptyStateVisible());
	TestEqual(TEXT("no bars"), Panel->GetBarCount(), 0);
	TestEqual(TEXT("no count rows"), Panel->GetCountRowCount(), 0);
	TestEqual(TEXT("0 components"), Panel->GetValueText(TEXT("components_total")), FString(TEXT("0")));
	TestEqual(TEXT("0 km"), Panel->GetValueText(TEXT("road_km")), FString(TEXT("0.00 km")));

	// The static twin arrives (event-driven: nothing calls RefreshNow).
	const int32 BeforeTwin = Panel->GetRefreshCount();
	PS->SetAiStructure(MakeStaticTwin());
	TestTrue(TEXT("structure event refreshed the panel"), Panel->GetRefreshCount() > BeforeTwin);
	TestTrue(TEXT("structure rows shown"), Panel->IsStructureBodyVisible());
	TestFalse(TEXT("empty-structure text hidden"), Panel->IsStructureEmptyStateVisible());
	TestEqual(TEXT("form"), Panel->GetValueText(TEXT("form")), FString(TEXT("Twin")));
	TestEqual(TEXT("towers"), Panel->GetValueText(TEXT("towers")), FString(TEXT("2")));
	TestEqual(TEXT("floors"), Panel->GetValueText(TEXT("floors")), FString(TEXT("18")));
	TestEqual(TEXT("height"), Panel->GetValueText(TEXT("height")), FString(TEXT("82.8 m")));
	TestEqual(TEXT("footprint"), Panel->GetValueText(TEXT("footprint")), FString(TEXT("24 × 22 m (528 m²)")));
	TestEqual(TEXT("GFA"), Panel->GetValueText(TEXT("gfa")), FString(TEXT("17,952 m²")));
	const FString CoreText = Panel->GetValueText(TEXT("core"));
	TestTrue(TEXT("core share about 12.2 / 12.3 %"), CoreText.StartsWith(TEXT("12.")) && CoreText.EndsWith(TEXT("2,199 m²")));

	// Bar chart: one bar per room type, the largest is full width, the others scale with their area.
	const FTAStructureMetrics& S = Panel->GetMetrics().Structure;
	TestEqual(TEXT("one bar per room type"), Panel->GetBarCount(), S.RoomAreas.Num());
	TestTrue(TEXT("at least lift, stair and one more"), Panel->GetBarCount() >= 3);
	if (Panel->GetBarCount() == S.RoomAreas.Num() && S.RoomAreas.Num() > 0)
	{
		TA_NEAR("largest bar is full width", Panel->GetBarFillWidth(0), UTADashboardPanelWidget::BarMaxWidth, 0.01);
		for (int32 i = 0; i < S.RoomAreas.Num(); ++i)
		{
			const double Want = FMath::Max(2.0, UTADashboardPanelWidget::BarMaxWidth * S.RoomAreas[i].AreaM2 / S.RoomAreas[0].AreaM2);
			TA_NEAR(*FString::Printf(TEXT("bar %d width tracks its area"), i), Panel->GetBarFillWidth(i), Want, 0.01);
			TestEqual(TEXT("bar label is the room type"), Panel->GetBarLabel(i), UTAFloorPlanGenerator::GetRoomTypeName(S.RoomAreas[i].Type));
			TestTrue(TEXT("bar value shows m2 and %"), Panel->GetBarValueText(i).Contains(TEXT("m²")) && Panel->GetBarValueText(i).EndsWith(TEXT("%")));
		}
	}

	// Three components arrive one by one.
	PS->AddComponent(MakeBuilding());
	TestEqual(TEXT("1 component"), Panel->GetValueText(TEXT("components_total")), FString(TEXT("1")));
	TestFalse(TEXT("empty-components text hidden"), Panel->IsComponentsEmptyStateVisible());
	const FTAPlacedComponent Road = MakeRoad();
	PS->AddComponent(Road);
	PS->AddComponent(MakePark());
	TestEqual(TEXT("3 components"), Panel->GetValueText(TEXT("components_total")), FString(TEXT("3")));
	TestEqual(TEXT("3 count rows (Building, Road, Garden / Park)"), Panel->GetCountRowCount(), 3);
	if (Panel->GetCountRowCount() == 3)
	{
		TestEqual(TEXT("row 0"), Panel->GetCountRowLabel(0), FString(TEXT("Building")));
		TestEqual(TEXT("row 1"), Panel->GetCountRowLabel(1), FString(TEXT("Road")));
		TestEqual(TEXT("row 2"), Panel->GetCountRowLabel(2), FString(TEXT("Garden / Park")));
		TestEqual(TEXT("row values"), Panel->GetCountRowValue(0) + Panel->GetCountRowValue(1) + Panel->GetCountRowValue(2), FString(TEXT("111")));
	}
	TestEqual(TEXT("road length"), Panel->GetValueText(TEXT("road_km")), FString(TEXT("1.56 km")));
	TestEqual(TEXT("park area"), Panel->GetValueText(TEXT("park_area")), FString(TEXT("10,039 m²")));
	TestEqual(TEXT("component floor area"), Panel->GetValueText(TEXT("component_gfa")), FString(TEXT("9,370 m²")));

	// Environment.
	FTAEnvironmentState Env;
	Env.TimeOfDayHours = 9.5f;
	Env.Weather = ETAWeather::Foggy;
	PS->SetEnvironment(Env);
	TestEqual(TEXT("time"), Panel->GetValueText(TEXT("time")), FString(TEXT("09:30")));
	TestEqual(TEXT("weather"), Panel->GetValueText(TEXT("weather")), FString(TEXT("Foggy")));

	// Rename shows in the header; changes that move no number do not recompute.
	PS->RenameProject(TEXT("Doha Twin"));
	const int32 AfterRename = Panel->GetRefreshCount();
	FTALayerState Layers = PS->GetProject().Layers;
	Layers.bPowerGrid = !Layers.bPowerGrid;
	PS->SetLayers(Layers);
	PS->SetLocation(P(25.31, 51.52));
	TestEqual(TEXT("layers / location do not recompute"), Panel->GetRefreshCount(), AfterRename);
	TestEqual(TEXT("metrics carry the new name"), Panel->GetMetrics().ProjectName, FString(TEXT("Doha Twin")));

	// Removing a component updates live.
	PS->RemoveComponent(Road.Id);
	TestEqual(TEXT("2 components"), Panel->GetValueText(TEXT("components_total")), FString(TEXT("2")));
	TestEqual(TEXT("road km back to 0"), Panel->GetValueText(TEXT("road_km")), FString(TEXT("0.00 km")));

	// Closing: slides out, then collapses. Changes while closed only mark it stale.
	Panel->ClosePanel();
	TestFalse(TEXT("closed"), Panel->IsPanelOpen());
	TestTrue(TEXT("sliding out"), Panel->IsSliding());
	Panel->AdvanceSlide(1.f);
	TestEqual(TEXT("collapsed after the slide"), Panel->GetVisibility(), ESlateVisibility::Collapsed);
	TA_NEAR("fully out", Panel->GetSlideAlpha(), 0.0, 0.0001);
	const int32 WhileOpen = Panel->GetRefreshCount();
	PS->AddComponent(MakePlaza());
	PS->ClearAiStructure();
	TestEqual(TEXT("closed panel does not recompute"), Panel->GetRefreshCount(), WhileOpen);
	TestTrue(TEXT("closed panel is stale"), Panel->IsStale());
	TestEqual(TEXT("it still shows the old count"), Panel->GetValueText(TEXT("components_total")), FString(TEXT("2")));
	Panel->OpenPanel();
	TestEqual(TEXT("reopening recomputes once"), Panel->GetRefreshCount(), WhileOpen + 1);
	TestFalse(TEXT("no longer stale"), Panel->IsStale());
	TestEqual(TEXT("now 3 components"), Panel->GetValueText(TEXT("components_total")), FString(TEXT("3")));
	TestTrue(TEXT("structure cleared -> empty state"), Panel->IsStructureEmptyStateVisible());

	// Toggle + the close button.
	Panel->TogglePanel();
	TestFalse(TEXT("toggle closes"), Panel->IsPanelOpen());
	Panel->TogglePanel();
	TestTrue(TEXT("toggle opens"), Panel->IsPanelOpen());
	if (TestNotNull(TEXT("close button"), Panel->GetCloseButton()))
	{
		Panel->GetCloseButton()->OnClicked.Broadcast();
		TestFalse(TEXT("close button closes"), Panel->IsPanelOpen());
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// The panel: Export summary button
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADashboardPanelExportTest, "TwinArchitect.Dashboard.PanelExport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADashboardPanelExportTest::RunTest(const FString& Parameters)
{
	using namespace TADashboardTest;
	FTATestIsolation Isolation;
	const FString Dir = TempDir(TEXT("PanelExport"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("World"), World)) { return false; }
	UTADashboardPanelWidget* Panel = CreateWidget<UTADashboardPanelWidget>(World, UTADashboardPanelWidget::StaticClass());
	if (!TestNotNull(TEXT("panel"), Panel)) { return false; }
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	GI->Init();
	World->SetGameInstance(GI);
	FGameInstanceGuard Guard(World, GI);
	UTAProjectSubsystem* PS = GI->GetSubsystem<UTAProjectSubsystem>();
	UTAToastSubsystem* Toasts = GI->GetSubsystem<UTAToastSubsystem>();
	if (!TestNotNull(TEXT("project"), PS) || !TestNotNull(TEXT("toasts"), Toasts)) { return false; }
	PS->NewProject();
	PS->RenameProject(TEXT("BT50 Demo"));
	PS->SetAiStructure(MakeStaticTwin());
	PS->AddComponent(MakeBuilding());
	PS->AddComponent(MakeRoad());
	PS->AddComponent(MakePark());
	TSharedRef<SWidget> Keep = Panel->TakeWidget();
	Panel->SetExportDirOverride(Dir);

	// Never opened: the export still reads the live project, not a stale panel.
	TestEqual(TEXT("panel never computed"), Panel->GetRefreshCount(), 0);
	if (!TestNotNull(TEXT("export button"), Panel->GetExportButton())) { return false; }
	Panel->GetExportButton()->OnClicked.Broadcast();
	TestEqual(TEXT("export computed fresh"), Panel->GetRefreshCount(), 1);
	TestTrue(TEXT("json written"), IFileManager::Get().FileExists(*(Dir / TEXT("Summary_BT50_Demo.json"))));
	TestTrue(TEXT("csv written"), IFileManager::Get().FileExists(*(Dir / TEXT("Summary_BT50_Demo.csv"))));
	TestEqual(TEXT("last json path"), Panel->GetLastExportJsonPath(), Dir / TEXT("Summary_BT50_Demo.json"));
	TestTrue(TEXT("status names the files"), Panel->GetExportStatusText().Contains(TEXT("Summary_BT50_Demo.json")) && Panel->GetExportStatusText().Contains(TEXT("Summary_BT50_Demo.csv")));
	FString JsonText;
	FFileHelper::LoadFileToString(JsonText, *Panel->GetLastExportJsonPath());
	const TSharedPtr<FJsonObject> Root = ParseJson(JsonText);
	if (TestTrue(TEXT("exported json parses"), Root.IsValid()))
	{
		TA_NEAR("exported GFA", Root->GetObjectField(TEXT("structure"))->GetNumberField(TEXT("gfaM2")), 17952.0, 0.006);
		TestEqual(TEXT("exported components"), static_cast<int32>(Root->GetObjectField(TEXT("components"))->GetNumberField(TEXT("total"))), 3);
	}
	if (TestEqual(TEXT("one toast"), Toasts->GetActiveToasts().Num(), 1))
	{
		TestTrue(TEXT("success toast"), Toasts->GetActiveToasts()[0].Kind == ETAToastKind::Success);
	}

	// A folder that cannot be created: the call fails, the status says so, an error toast shows.
	const FString Blocker = Dir / TEXT("blocker.txt");
	FFileHelper::SaveStringToFile(TEXT("x"), *Blocker);
	Panel->SetExportDirOverride(Blocker / TEXT("sub"));
	TestFalse(TEXT("export to an unwritable folder fails"), Panel->ExportSummary());
	TestTrue(TEXT("status says failed"), Panel->GetExportStatusText().StartsWith(TEXT("Export failed")));
	TestEqual(TEXT("last good path kept"), Panel->GetLastExportJsonPath(), Dir / TEXT("Summary_BT50_Demo.json"));
	if (TestEqual(TEXT("two toasts"), Toasts->GetActiveToasts().Num(), 2))
	{
		TestTrue(TEXT("error toast"), Toasts->GetActiveToasts()[1].Kind == ETAToastKind::Error);
	}

	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

// ---------------------------------------------------------------------------------------------
// HUD: the Dashboard button and how it shares the right side with the chat
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADashboardHudTest, "TwinArchitect.Dashboard.HudButton",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADashboardHudTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("World"), World)) { return false; }
	UTAHudWidget* Hud = CreateWidget<UTAHudWidget>(World, UTAHudWidget::StaticClass());
	if (!TestNotNull(TEXT("HUD"), Hud)) { return false; }
	Hud->TakeWidget();

	UButton* Button = Hud->GetDashboardButton();
	UTADashboardPanelWidget* Panel = Hud->GetDashboardPanel();
	if (!TestNotNull(TEXT("Dashboard button"), Button) || !TestNotNull(TEXT("Dashboard panel"), Panel)) { return false; }
	TestNotNull(TEXT("button is in the tree"), Button->GetParent());
	TestNotNull(TEXT("panel is in the tree"), Panel->GetParent());
	TestFalse(TEXT("panel starts closed"), Panel->IsPanelOpen());

	// Layout (VIDEO_SPEC): the button sits under the top-right, the panel is 360 px wide on the right under it.
	if (const UCanvasPanelSlot* ButtonSlot = Cast<UCanvasPanelSlot>(Button->Slot))
	{
		const FAnchors A = ButtonSlot->GetAnchors();
		TestTrue(TEXT("button anchored top-right"), A.Minimum.X == 1.f && A.Maximum.X == 1.f && A.Minimum.Y == 0.f && A.Maximum.Y == 0.f);
		TestTrue(TEXT("button is below the 52 px top bar"), ButtonSlot->GetOffsets().Top >= 52.f);
		TestTrue(TEXT("button is inside the screen (right margin)"), ButtonSlot->GetOffsets().Left + ButtonSlot->GetOffsets().Right <= 0.f);
	}
	else
	{
		AddError(TEXT("button is not in a canvas slot"));
	}
	if (const UCanvasPanelSlot* PanelSlot = Cast<UCanvasPanelSlot>(Panel->Slot))
	{
		const FAnchors A = PanelSlot->GetAnchors();
		const FMargin O = PanelSlot->GetOffsets();
		TestTrue(TEXT("panel anchored to the right edge, stretched vertically"), A.Minimum.X == 1.f && A.Maximum.X == 1.f && A.Minimum.Y == 0.f && A.Maximum.Y == 1.f);
		TA_NEAR("panel width is 360", O.Right, 360.0, 0.01);
		TestTrue(TEXT("panel right edge is inside the screen"), O.Left + O.Right <= 0.f);
		TestTrue(TEXT("panel starts below the dashboard button"), O.Top >= 92.f);
		TestTrue(TEXT("panel stops above the footer"), O.Bottom >= 28.f);
	}
	else
	{
		AddError(TEXT("panel is not in a canvas slot"));
	}

	// Click toggles.
	Button->OnClicked.Broadcast();
	TestTrue(TEXT("click opens"), Panel->IsPanelOpen());
	Panel->AdvanceSlide(1.f);
	Button->OnClicked.Broadcast();
	TestFalse(TEXT("second click closes"), Panel->IsPanelOpen());
	Panel->AdvanceSlide(1.f);

	// One right-hand panel at a time.
	UTAChatPanelWidget* Chat = Hud->GetChatPanel();
	if (TestNotNull(TEXT("chat"), Chat))
	{
		Hud->OnChatClicked();
		TestTrue(TEXT("chat open"), Chat->IsPanelOpen());
		Hud->OnDashboardClicked();
		TestTrue(TEXT("dashboard opens"), Panel->IsPanelOpen());
		TestFalse(TEXT("opening the dashboard closes the chat"), Chat->IsPanelOpen());
		Hud->OnChatClicked();
		TestTrue(TEXT("chat opens again"), Chat->IsPanelOpen());
		TestFalse(TEXT("opening the chat closes the dashboard"), Panel->IsPanelOpen());
		Hud->OnChatClicked();
		TestFalse(TEXT("closing the chat leaves the dashboard closed"), Panel->IsPanelOpen());
	}

	// Esc / opening the Console closes it too.
	Hud->OnDashboardClicked();
	TestTrue(TEXT("open again"), Panel->IsPanelOpen());
	Hud->CloseAllPopups();
	TestFalse(TEXT("CloseAllPopups closes the dashboard"), Panel->IsPanelOpen());
	return true;
}
