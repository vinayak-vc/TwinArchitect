#include "Misc/AutomationTest.h"
#include "Components/DynamicMeshComponent.h"
#include "Engine/World.h"
#include "Geo/TAAttributionService.h"
#include "Building/TAFloorPlanOverlay.h"
#include "Geo/TACityLayersActor.h"
#include "Geo/TAGeoJsonLoader.h"
#include "Geo/TAGeoSubsystem.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Tests/AutomationEditorCommon.h"

namespace TACityLayersTestUtil
{
	static constexpr double Lat0 = 25.3060;
	static constexpr double Lon0 = 51.5216;

	static FVector GeoToWorld(const FTAGeoPoint& P)
	{
		return FVector((P.Lon - Lon0) * 111320.0 * FMath::Cos(FMath::DegreesToRadians(Lat0)) * 100.0, -(P.Lat - Lat0) * 110540.0 * 100.0, 0.0);
	}

	static bool LoadLayer(ETALayer Layer, TArray<FTAGeoJsonFeature>& Out, FString& Error)
	{
		FString Json;
		const FString Path = FPaths::ProjectContentDir() / TEXT("Data/Layers") / UTAGeoSubsystem::GetLayerFileName(Layer);
		return FFileHelper::LoadFileToString(Json, *Path) && UTAGeoJsonLoader::ParseGeoJson(Json, Out, Error);
	}
}

// BT-12: the bundled sample layers parse, sit around the default location, build road ribbons / markers on the
// shared CPD material, follow layer visibility and road colour, and are credited in the attribution line.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTACityLayersTest,
	"TwinArchitect.Geo.CityLayers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTACityLayersTest::RunTest(const FString& Parameters)
{
	using namespace TACityLayersTestUtil;

	// --- Sample data ---
	TMap<ETALayer, TArray<FTAGeoJsonFeature>> Data;
	const TPair<ETALayer, int32> Expected[] = {
		{ ETALayer::RoadNetwork, 19 }, { ETALayer::TrafficSignals, 25 }, { ETALayer::StreetLights, 290 }, { ETALayer::PowerGrid, 3 } };
	for (const TPair<ETALayer, int32>& E : Expected)
	{
		TArray<FTAGeoJsonFeature> Features;
		FString Error;
		TestTrue(*FString::Printf(TEXT("%s parses"), *UTAGeoSubsystem::GetLayerFileName(E.Key)), LoadLayer(E.Key, Features, Error));
		TestEqual(*FString::Printf(TEXT("%s feature count"), *UTAGeoSubsystem::GetLayerFileName(E.Key)), Features.Num(), E.Value);
		int32 Far = 0;
		for (const FTAGeoJsonFeature& F : Features)
		{
			for (const FTAGeoPoint& P : F.Points)
			{
				if (FMath::Abs(P.Lat - Lat0) > 0.02 || FMath::Abs(P.Lon - Lon0) > 0.02) { ++Far; }
			}
		}
		TestEqual(TEXT("all points within ~2 km of the default location"), Far, 0);
		Data.Add(E.Key, MoveTemp(Features));
	}

	// --- Meshes ---
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("geo"), Geo)) { return false; }
	ATACityLayersActor* Layers = World->SpawnActor<ATACityLayersActor>();
	if (!TestNotNull(TEXT("layers actor"), Layers)) { return false; }

	int32 ExpectedRoadTris = 0;
	for (const FTAGeoJsonFeature& F : Data[ETALayer::RoadNetwork]) { ExpectedRoadTris += 2 * (F.Points.Num() - 1); }
	TestEqual(TEXT("road ribbons: 2 triangles per segment"), Layers->BuildLayer(ETALayer::RoadNetwork, Data[ETALayer::RoadNetwork], &GeoToWorld), ExpectedRoadTris);
	TestEqual(TEXT("signals: one 12-triangle post each"), Layers->BuildLayer(ETALayer::TrafficSignals, Data[ETALayer::TrafficSignals], &GeoToWorld), 25 * 12);
	TestEqual(TEXT("lights: one post each"), Layers->BuildLayer(ETALayer::StreetLights, Data[ETALayer::StreetLights], &GeoToWorld), 290 * 12);
	TestTrue(TEXT("power lines built"), Layers->BuildLayer(ETALayer::PowerGrid, Data[ETALayer::PowerGrid], &GeoToWorld) > 0);
	TestEqual(TEXT("mesh holds the road triangles"), Layers->GetTriangleCount(ETALayer::RoadNetwork), ExpectedRoadTris);

	UDynamicMeshComponent* Roads = Layers->GetLayerMesh(ETALayer::RoadNetwork);
	if (TestNotNull(TEXT("road mesh"), Roads))
	{
		TestEqual(TEXT("roads use the shared CPD material"), Roads->GetMaterial(0), ATAFloorPlanOverlay::GetRoomTileMaterial());
		const FBox Box = Roads->GetMesh() ? FBox(Roads->GetMesh()->GetBounds(true).Min, Roads->GetMesh()->GetBounds(true).Max) : FBox(ForceInit);
		TestTrue(TEXT("road grid spans ~1.3 km"), Box.GetSize().X > 120000.0 && Box.GetSize().X < 180000.0);

		// Visibility + colour follow the geo subsystem.
		Layers->BindToGeo(Geo);
		Geo->SetLayerVisible(ETALayer::RoadNetwork, false);
		TestFalse(TEXT("roads hidden with the toggle"), Roads->IsVisible());
		Geo->SetLayerVisible(ETALayer::RoadNetwork, true);
		TestTrue(TEXT("roads shown with the toggle"), Roads->IsVisible());
		const FLinearColor Blue = UTAGeoSubsystem::GetRoadColorSwatches()[1];
		Geo->SetRoadColor(Blue);
		const TArray<float>& D = Roads->GetCustomPrimitiveData().Data;
		TestTrue(TEXT("SetRoadColor recolours the ribbons"), D.Num() >= 3 && FMath::IsNearlyEqual(D[0], Blue.R) && FMath::IsNearlyEqual(D[1], Blue.G) && FMath::IsNearlyEqual(D[2], Blue.B));
		Geo->SetLayerVisible(ETALayer::StreetLights, false);
		TestFalse(TEXT("lights hidden with their toggle"), Layers->GetLayerMesh(ETALayer::StreetLights)->IsVisible());
	}

	// --- Subsystem callback (the LoadLayerAsync callback used to be nullptr) ---
	Geo->HandleLayerLoaded(ETALayer::RoadNetwork, true, Data[ETALayer::RoadNetwork], FString());
	TestEqual(TEXT("subsystem keeps the loaded roads"), Geo->GetLayerFeatureCount(ETALayer::RoadNetwork), 19);
	Geo->HandleLayerLoaded(ETALayer::PowerGrid, false, {}, TEXT("test failure"));
	TestEqual(TEXT("failed load stores nothing"), Geo->GetLayerFeatureCount(ETALayer::PowerGrid), 0);
	TestFalse(TEXT("no map yet -> build deferred, no crash"), Geo->TryBuildCityLayers());

	// --- Attribution ---
	FTALayerState State;
	State.bRoadNetwork = false;
	TestFalse(TEXT("no sample credit with city layers off"), UTAAttributionService::BuildAttributionText(State).Contains(UTAAttributionService::GetSampleLayersAttribution()));
	State.bRoadNetwork = true;
	TestTrue(TEXT("sample credit with roads on"), UTAAttributionService::BuildAttributionText(State).Contains(UTAAttributionService::GetSampleLayersAttribution()));

	Layers->Destroy();
	return true;
}
