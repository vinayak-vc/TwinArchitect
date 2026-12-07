#include "Misc/AutomationTest.h"
#include "Building/TABuildingActor.h"
#include "Building/TABuildingService.h"
#include "Components/TAComponentService.h"
#include "Components/TATerrainField.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Geo/TAGeoSubsystem.h"
#include "Tests/AutomationEditorCommon.h"

// Owner request (after the Round 2 PIE): the AI tower hides the city's own (Esri OpenStreetMap) building under it, the way a
// drawn Building does. The tower's ground outline is one source of "hide the building here" footprints next to the Building
// components; the city hides the union.

namespace TATowerTestsPrivate
{
	constexpr double Lat0 = 25.30;
	constexpr double Lon0 = 51.52;
	constexpr double MetresPerDegLat = 110540.0;

	static double MetresPerDegLon() { return 111320.0 * FMath::Cos(FMath::DegreesToRadians(Lat0)); }

	/** The test map: east = +X, north = -Y (UE is left-handed), altitude in metres -> Z in cm. */
	static FVector TestGeoToWorld(const FTAGeoPoint& P)
	{
		return FVector((P.Lon - Lon0) * MetresPerDegLon() * 100.0, -(P.Lat - Lat0) * MetresPerDegLat * 100.0, P.Alt * 100.0);
	}

	static FTAGeoPoint GeoAt(double EastM, double NorthM)
	{
		return { Lat0 + NorthM / MetresPerDegLat, Lon0 + EastM / MetresPerDegLon(), 0.0 };
	}

	static FTAGeoFrame TestFrame()
	{
		return FTAGeoFrame::Make(GeoAt(0, 0), [](const FTAGeoPoint& P, FVector& Out) { Out = TestGeoToWorld(P); return true; });
	}

	static FVector2D Extent(const TArray<FVector2D>& Poly)
	{
		FVector2D Min(1e18, 1e18), Max(-1e18, -1e18);
		for (const FVector2D& P : Poly)
		{
			Min.X = FMath::Min(Min.X, P.X); Min.Y = FMath::Min(Min.Y, P.Y);
			Max.X = FMath::Max(Max.X, P.X); Max.Y = FMath::Max(Max.Y, P.Y);
		}
		return Max - Min;
	}

	static void Bounds(const TArray<FTAGeoPoint>& Ring, double& MinLat, double& MaxLat, double& MinLon, double& MaxLon)
	{
		MinLat = MinLon = 1e18;
		MaxLat = MaxLon = -1e18;
		for (const FTAGeoPoint& P : Ring)
		{
			MinLat = FMath::Min(MinLat, P.Lat); MaxLat = FMath::Max(MaxLat, P.Lat);
			MinLon = FMath::Min(MinLon, P.Lon); MaxLon = FMath::Max(MaxLon, P.Lon);
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Pure: the tower's ground outline
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTATowerGroundFootprintTest, "TwinArchitect.Tower.GroundFootprint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTATowerGroundFootprintTest::RunTest(const FString& Parameters)
{
	using namespace TATowerTestsPrivate;
	FTABuildingSpec Spec; // the defaults: Twin, 32 x 28 m towers, podium x1.45, 6 m between the towers

	// A Twin: both towers stand on ONE podium, 2 x 32 + 6 = 70 m wide before the podium scale.
	TArray<FVector2D> Twin = UTABuildingService::ComputeGroundFootprintM(Spec);
	TestEqual(TEXT("a rectangle"), Twin.Num(), 4);
	TestEqual(TEXT("Twin: shared podium width"), Extent(Twin).X, (2 * 32.0 + 6.0) * 1.45, 1e-3);
	TestEqual(TEXT("Twin: podium depth"), Extent(Twin).Y, 28.0 * 1.45, 1e-3);
	FVector2D Centre(0, 0);
	for (const FVector2D& P : Twin) { Centre += P / Twin.Num(); }
	TestTrue(TEXT("centred on the building's origin"), Centre.IsNearlyZero(1e-6));

	// One tower: its own podium.
	Spec.Form = ETABuildingForm::Taper;
	TArray<FVector2D> Taper = UTABuildingService::ComputeGroundFootprintM(Spec);
	TestEqual(TEXT("Taper: podium width"), Extent(Taper).X, 32.0 * 1.45, 1e-3);
	TestEqual(TEXT("Taper: podium depth"), Extent(Taper).Y, 28.0 * 1.45, 1e-3);

	// No podium: the base itself.
	Spec.PodiumFloors = 0;
	TestEqual(TEXT("no podium: base width"), Extent(UTABuildingService::ComputeGroundFootprintM(Spec)).X, 32.0, 1e-3);
	TestEqual(TEXT("no podium: base depth"), Extent(UTABuildingService::ComputeGroundFootprintM(Spec)).Y, 28.0, 1e-3);
	// ... and a twisting one sweeps the circumscribed square.
	Spec.Form = ETABuildingForm::Twist;
	const double Side = FMath::Sqrt(32.0 * 32.0 + 28.0 * 28.0);
	TestEqual(TEXT("twist without a podium: circumscribed square"), Extent(UTABuildingService::ComputeGroundFootprintM(Spec)).X, Side, 1e-3);
	TestEqual(TEXT("twist without a podium: square"), Extent(UTABuildingService::ComputeGroundFootprintM(Spec)).Y, Side, 1e-3);

	// A podium scale below 1 never makes the outline smaller than the tower.
	Spec = FTABuildingSpec();
	Spec.Form = ETABuildingForm::Round;
	Spec.PodiumScale = 0.4f;
	TestEqual(TEXT("scale < 1 is lifted to 1"), Extent(UTABuildingService::ComputeGroundFootprintM(Spec)).X, 32.0, 1e-3);

	// Every form: the outline always covers the tower's own base rectangle.
	const UEnum* Forms = StaticEnum<ETABuildingForm>();
	if (TestNotNull(TEXT("form enum"), Forms))
	{
		for (int32 I = 0; I < Forms->NumEnums() - 1; ++I)
		{
			FTABuildingSpec S;
			S.Form = static_cast<ETABuildingForm>(Forms->GetValueByIndex(I));
			for (const int32 PodiumFloors : { 0, 3 })
			{
				S.PodiumFloors = PodiumFloors;
				const FVector2D E = Extent(UTABuildingService::ComputeGroundFootprintM(S));
				TestTrue(*FString::Printf(TEXT("form %d, podium %d: covers the base"), I, PodiumFloors), E.X >= S.FootprintWidth - 1e-3 && E.Y >= S.FootprintDepth - 1e-3);
			}
		}
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Pure: the outline as lat/lon corners
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTATowerFootprintRingTest, "TwinArchitect.Tower.FootprintRing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTATowerFootprintRingTest::RunTest(const FString& Parameters)
{
	using namespace TATowerTestsPrivate;
	const FTABuildingSpec Spec;
	const FTAGeoFrame Frame = TestFrame();
	if (!TestTrue(TEXT("the test frame is valid"), Frame.bValid)) { return false; }

	// The tower stands at world (0, 0): its ring is the outline around that place.
	const TArray<FTAGeoPoint> Ring = UTABuildingService::ComputeFootprintRing(Spec, FVector2D(0, 0), Frame);
	if (!TestEqual(TEXT("four corners"), Ring.Num(), 4)) { return false; }
	double MinLat, MaxLat, MinLon, MaxLon;
	Bounds(Ring, MinLat, MaxLat, MinLon, MaxLon);
	TestEqual(TEXT("width in metres (east - west)"), (MaxLon - MinLon) * MetresPerDegLon(), (2 * 32.0 + 6.0) * 1.45, 0.01);
	TestEqual(TEXT("depth in metres (north - south)"), (MaxLat - MinLat) * MetresPerDegLat, 28.0 * 1.45, 0.01);
	TestEqual(TEXT("centred on the site (lat)"), (MinLat + MaxLat) / 2, Lat0, 1e-8);
	TestEqual(TEXT("centred on the site (lon)"), (MinLon + MaxLon) / 2, Lon0, 1e-8);

	// Standing somewhere else: the ring moves with it (200 m east, 100 m north = world +20000, -10000 cm).
	const TArray<FTAGeoPoint> Moved = UTABuildingService::ComputeFootprintRing(Spec, FVector2D(20000.0, -10000.0), Frame);
	double MLat0, MLat1, MLon0, MLon1;
	Bounds(Moved, MLat0, MLat1, MLon0, MLon1);
	TestEqual(TEXT("moved east"), (MLon0 + MLon1) / 2, GeoAt(200, 100).Lon, 1e-8);
	TestEqual(TEXT("moved north"), (MLat0 + MLat1) / 2, GeoAt(200, 100).Lat, 1e-8);

	// Nothing for a frame that is not valid (the map is not ready), a NaN site, or a corner that is not a real place.
	TestEqual(TEXT("an invalid frame gives no ring"), UTABuildingService::ComputeFootprintRing(Spec, FVector2D(0, 0), FTAGeoFrame()).Num(), 0);
	TestEqual(TEXT("a NaN site gives no ring"), UTABuildingService::ComputeFootprintRing(Spec, FVector2D(std::numeric_limits<double>::quiet_NaN(), 0), Frame).Num(), 0);
	TestEqual(TEXT("a site off the planet gives no ring"), UTABuildingService::ComputeFootprintRing(Spec, FVector2D(0, -1.0e12), Frame).Num(), 0);
	return true;
}

// ---------------------------------------------------------------------------------------------
// The city's list of footprints to hide: several sources, one union
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAFootprintSourcesTest, "TwinArchitect.Tower.FootprintSources",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAFootprintSourcesTest::RunTest(const FString& Parameters)
{
	using namespace TATowerTestsPrivate;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("geo subsystem"), Geo)) { return false; }

	auto Ring = [](double East, double North) -> TArray<FTAGeoPoint>
	{
		return { GeoAt(East, North), GeoAt(East + 10, North), GeoAt(East + 10, North + 10), GeoAt(East, North + 10) };
	};
	const FName A = UTAGeoSubsystem::ComponentsFootprintSource();
	const FName B = UTAGeoSubsystem::TowerFootprintSource();
	TestTrue(TEXT("two different sources"), A != B);
	TestEqual(TEXT("nothing at the start"), Geo->GetRequestedFootprints().Num(), 0);

	Geo->SetFootprintSource(B, { Ring(0, 0) });
	TestEqual(TEXT("the tower alone"), Geo->GetRequestedFootprints().Num(), 1);
	Geo->SetFootprintSource(A, { Ring(100, 0), Ring(200, 0) });
	TestEqual(TEXT("the tower and two Buildings: the union"), Geo->GetRequestedFootprints().Num(), 3);
	TestEqual(TEXT("each source keeps its own"), Geo->GetSourceFootprints(A).Num(), 2);
	TestEqual(TEXT("the tower's one"), Geo->GetSourceFootprints(B).Num(), 1);
	const TArray<TArray<FTAGeoPoint>> Merged = Geo->GetRequestedFootprints();

	// Writing a source again with the same rings changes nothing; the legacy call is the "Components" source.
	Geo->SetHiddenBuildingFootprints({ Ring(100, 0), Ring(200, 0) });
	TestEqual(TEXT("same Buildings again: same union"), Geo->GetRequestedFootprints().Num(), 3);
	TestEqual(TEXT("and the tower is untouched by it"), Geo->GetSourceFootprints(B).Num(), 1);
	Geo->SetHiddenBuildingFootprints({ Ring(100, 0) });
	TestEqual(TEXT("fewer Buildings: the tower stays"), Geo->GetRequestedFootprints().Num(), 2);

	// An empty list removes a source.
	Geo->SetFootprintSource(B, {});
	TestEqual(TEXT("no tower: only the Building"), Geo->GetRequestedFootprints().Num(), 1);
	TestEqual(TEXT("the tower source is gone"), Geo->GetSourceFootprints(B).Num(), 0);
	Geo->SetHiddenBuildingFootprints({});
	TestEqual(TEXT("everything removed"), Geo->GetRequestedFootprints().Num(), 0);

	// The union does not depend on the order the sources were written in.
	Geo->SetFootprintSource(A, { Ring(100, 0), Ring(200, 0) });
	Geo->SetFootprintSource(B, { Ring(0, 0) });
	const TArray<TArray<FTAGeoPoint>> Again = Geo->GetRequestedFootprints();
	TestEqual(TEXT("same size"), Again.Num(), Merged.Num());
	bool bSame = Again.Num() == Merged.Num();
	for (int32 I = 0; bSame && I < Again.Num(); ++I)
	{
		bSame = Again[I].Num() == Merged[I].Num() && Again[I][0].Lon == Merged[I][0].Lon && Again[I][0].Lat == Merged[I][0].Lat;
	}
	TestTrue(TEXT("and the same order"), bSame);
	Geo->SetFootprintSource(A, {});
	Geo->SetFootprintSource(B, {});
	return true;
}

// ---------------------------------------------------------------------------------------------
// In the scene: spawning, replacing and clearing the tower
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTATowerHidesCityBuildingTest, "TwinArchitect.Tower.HidesCityBuilding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTATowerHidesCityBuildingTest::RunTest(const FString& Parameters)
{
	using namespace TATowerTestsPrivate;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTABuildingService* Tower = World ? World->GetSubsystem<UTABuildingService>() : nullptr;
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	UTAComponentService* Components = World ? World->GetSubsystem<UTAComponentService>() : nullptr;
	if (!TestNotNull(TEXT("building service"), Tower) || !TestNotNull(TEXT("geo subsystem"), Geo) || !TestNotNull(TEXT("component service"), Components))
	{
		return false;
	}
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	GI->Init();
	World->SetGameInstance(GI);
	UTAProjectSubsystem* Project = GI->GetSubsystem<UTAProjectSubsystem>();
	if (!TestNotNull(TEXT("project"), Project))
	{
		World->SetGameInstance(nullptr);
		GI->Shutdown();
		return false;
	}
	Project->NewProject();
	Geo->SetGeoToWorldOverrideForTest(&TestGeoToWorld);
	Components->SetGeoToWorldOverrideForTest(&TestGeoToWorld);
	const FName TowerSource = UTAGeoSubsystem::TowerFootprintSource();
	TestEqual(TEXT("no tower: nothing to hide"), Geo->GetSourceFootprints(TowerSource).Num(), 0);

	// 1. A tower is built: its outline is hidden in the city.
	FTABuildingInstance Instance;
	Instance.Id = FGuid::NewGuid();
	Instance.Site = GeoAt(0, 0);
	Instance.Spec.Form = ETABuildingForm::Twin;
	TestNotNull(TEXT("the tower spawned"), Tower->SpawnFromInstance(Instance, /*bAnimate=*/false));
	TArray<TArray<FTAGeoPoint>> Rings = Geo->GetSourceFootprints(TowerSource);
	if (TestEqual(TEXT("one ring for the tower"), Rings.Num(), 1) && TestEqual(TEXT("with four corners"), Rings[0].Num(), 4))
	{
		double MinLat, MaxLat, MinLon, MaxLon;
		Bounds(Rings[0], MinLat, MaxLat, MinLon, MaxLon);
		TestEqual(TEXT("as wide as the Twin podium"), (MaxLon - MinLon) * MetresPerDegLon(), (2 * 32.0 + 6.0) * 1.45, 0.05);
		TestEqual(TEXT("as deep as the podium"), (MaxLat - MinLat) * MetresPerDegLat, 28.0 * 1.45, 0.05);
		TestEqual(TEXT("around the site"), (MinLon + MaxLon) / 2, Instance.Site.Lon, 1e-7);
	}

	// 2. A drawn Building and the tower together: both are hidden.
	Components->CreateFromDraw(ETAComponentType::Building, { GeoAt(300, 0), GeoAt(340, 0), GeoAt(340, 30), GeoAt(300, 30) }, false);
	TestEqual(TEXT("the Building and the tower"), Geo->GetRequestedFootprints().Num(), 2);

	// 3. A different tower replaces the old outline (a Taper has no shared podium).
	Instance.Id = FGuid::NewGuid();
	Instance.Spec.Form = ETABuildingForm::Taper;
	Tower->SpawnFromInstance(Instance, false);
	Rings = Geo->GetSourceFootprints(TowerSource);
	if (TestEqual(TEXT("still one ring for the tower"), Rings.Num(), 1))
	{
		double MinLat, MaxLat, MinLon, MaxLon;
		Bounds(Rings[0], MinLat, MaxLat, MinLon, MaxLon);
		TestEqual(TEXT("now one podium wide"), (MaxLon - MinLon) * MetresPerDegLon(), 32.0 * 1.45, 0.05);
	}
	TestEqual(TEXT("the Building's ring is still there"), Geo->GetRequestedFootprints().Num(), 2);

	// 4. The tower is cleared: the city's building under it is back; the drawn Building still hides its own.
	Tower->Clear();
	TestEqual(TEXT("no tower footprint after Clear"), Geo->GetSourceFootprints(TowerSource).Num(), 0);
	TestEqual(TEXT("the Building still hides its own"), Geo->GetRequestedFootprints().Num(), 1);

	// 5. Without a usable map (the mapping returns nothing sensible) no ring is published, and nothing breaks.
	Geo->SetGeoToWorldOverrideForTest([](const FTAGeoPoint&) { return FVector::ZeroVector; });
	Instance.Id = FGuid::NewGuid();
	Tower->SpawnFromInstance(Instance, false);
	TestEqual(TEXT("a map that is not ready publishes no tower footprint"), Geo->GetSourceFootprints(TowerSource).Num(), 0);

	Tower->Clear();
	Project->NewProject();
	Geo->SetGeoToWorldOverrideForTest(nullptr);
	Components->SetGeoToWorldOverrideForTest(nullptr);
	World->SetGameInstance(nullptr);
	GI->Shutdown();
	return true;
}
