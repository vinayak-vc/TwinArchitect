#include "Misc/AutomationTest.h"
#include "Geo/TAGeoSubsystem.h"
#include "Geo/TAMapActor.h"
#include "Camera/TAMapPawn.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAGeoRoundTripTest,
	"TwinArchitect.Geo.RoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAGeoRoundTripTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("Editor world created"), World))
	{
		return false;
	}

	ATAMapActor* MapActor = World->SpawnActor<ATAMapActor>();
	if (!TestNotNull(TEXT("ATAMapActor spawned"), MapActor))
	{
		return false;
	}
	MapActor->DispatchBeginPlay();

	UTAGeoSubsystem* GeoSub = World->GetSubsystem<UTAGeoSubsystem>();
	if (!TestNotNull(TEXT("UTAGeoSubsystem exists"), GeoSub))
	{
		return false;
	}

	const TArray<FTAGeoPoint> DohaPoints = {
		{ 25.3060, 51.5216, 0.0 },
		{ 25.3174, 51.5320, 15.0 },
		{ 25.2950, 51.5100, 42.5 }
	};

	for (const FTAGeoPoint& Pt : DohaPoints)
	{
		const FVector WorldPos = GeoSub->GeoToWorld(Pt);
		const FTAGeoPoint Back = GeoSub->WorldToGeo(WorldPos);
		const FVector WorldPos2 = GeoSub->GeoToWorld(Back);
		const double DistCm = FVector::Dist(WorldPos, WorldPos2);
		TestTrue(TEXT("RoundTrip within 0.5 m (50 cm)"), DistCm <= 50.0);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGeoColliderEnabledTest, "TwinArchitect.Geo.ColliderEnabled",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAGeoColliderEnabledTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("World created"), World))
	{
		return false;
	}

	ATAMapActor* MapActor = World->SpawnActor<ATAMapActor>();
	if (!TestNotNull(TEXT("ATAMapActor spawned"), MapActor))
	{
		return false;
	}
	MapActor->DispatchBeginPlay();

	UArcGISMapComponent* MapComp = MapActor->GetMapComponent();
	if (!TestNotNull(TEXT("MapComponent exists"), MapComp))
	{
		return false;
	}
	MapComp->SetAreMeshCollidersEnabled(true);

	TestTrue(TEXT("ArcGIS mesh colliders enabled"), MapComp->GetAreMeshCollidersEnabled());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAGeoSurroundingsTest,
	"TwinArchitect.Geo.SurroundingsHidden",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAGeoSurroundingsTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTAGeoSubsystem* GeoSub = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("UTAGeoSubsystem exists"), GeoSub))
	{
		return false;
	}

	GeoSub->SetLayerVisible(ETALayer::Buildings3D, true);
	GeoSub->SetLayerVisible(ETALayer::Landmarks, true);
	TestFalse(TEXT("Initially not hidden"), GeoSub->AreSurroundingsHidden());

	GeoSub->SetSurroundingsHidden(true);
	TestTrue(TEXT("Surroundings hidden"), GeoSub->AreSurroundingsHidden());

	GeoSub->SetSurroundingsHidden(false);
	TestFalse(TEXT("Surroundings restored"), GeoSub->AreSurroundingsHidden());
	TestTrue(TEXT("Buildings3D restored"), GeoSub->IsLayerVisible(ETALayer::Buildings3D));
	TestTrue(TEXT("Landmarks restored"), GeoSub->IsLayerVisible(ETALayer::Landmarks));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGeoLatLonValidationTest, "TwinArchitect.Geo.LatLonValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAGeoLatLonValidationTest::RunTest(const FString& Parameters)
{
	TestFalse(TEXT("Rejects Web Mercator meters"), UTAGeoSubsystem::IsValidLatLon(2914371.0, 5734167.0));
	TestFalse(TEXT("Rejects out-of-range lat"), UTAGeoSubsystem::IsValidLatLon(-91.0, 51.53));
	TestFalse(TEXT("Rejects out-of-range lon"), UTAGeoSubsystem::IsValidLatLon(25.29, 181.0));
	TestTrue(TEXT("Accepts Doha WGS84"), UTAGeoSubsystem::IsValidLatLon(25.29, 51.53));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGeoFrameBoundsWorldTest, "TwinArchitect.Geo.FrameBoundsWorld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAGeoFrameBoundsWorldTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("World created"), World))
	{
		return false;
	}

	ATAMapPawn* Pawn = World->SpawnActor<ATAMapPawn>();
	if (!TestNotNull(TEXT("ATAMapPawn spawned"), Pawn))
	{
		return false;
	}

	const FBox TestBounds(FVector(1000.f, 2000.f, 0.f), FVector(1200.f, 2200.f, 500.f));
	Pawn->FrameBounds(TestBounds);
	Pawn->Tick(2.0f);
	const FVector Target = Pawn->GetTargetWorld();
	TestTrue(TEXT("FrameBounds target X == 1100"), FMath::IsNearlyEqual(Target.X, 1100.0, 1.0));
	TestTrue(TEXT("FrameBounds target Y == 2100"), FMath::IsNearlyEqual(Target.Y, 2100.0, 1.0));
	return true;
}
