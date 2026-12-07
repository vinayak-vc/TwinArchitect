#include "Misc/AutomationTest.h"
#include "Algo/Reverse.h"
#include "Components/TAComponentActor.h"
#include "Components/TAComponentMeshBuilder.h"
#include "Components/TAComponentService.h"
#include "Components/DynamicMeshComponent.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Paths.h"
#include "Tests/AutomationEditorCommon.h"

// BT-40 (card 35): area components — Building (extruded), Garden / Park (slab + trees), Plaza (slab + kerb).

namespace TAComponentAreaTestsPrivate
{
	// 40 m x 30 m L-shape (concave), counter-clockwise, area 40*30 - 20*15 = 900 m2.
	static TArray<FVector2D> MakeLShape()
	{
		return { {0, 0}, {40, 0}, {40, 15}, {20, 15}, {20, 30}, {0, 30} };
	}

	static FBox MeshBounds(const UE::Geometry::FDynamicMesh3& Mesh)
	{
		FBox Box(ForceInit);
		for (int32 Vid : Mesh.VertexIndicesItr())
		{
			Box += FVector(Mesh.GetVertex(Vid));
		}
		return Box;
	}

	// Simple local projection for the headless test world (no ArcGIS map): 1e-4 deg ~ 11 m.
	static FVector TestGeoToWorld(const FTAGeoPoint& P)
	{
		constexpr double Lat0 = 25.30;
		constexpr double Lon0 = 51.52;
		const double X = (P.Lon - Lon0) * 111320.0 * FMath::Cos(FMath::DegreesToRadians(Lat0)) * 100.0;
		const double Y = -(P.Lat - Lat0) * 110540.0 * 100.0;
		return FVector(X, Y, P.Alt * 100.0);
	}

	// ~40 m x ~44 m rectangle near Doha.
	static TArray<FTAGeoPoint> MakeGeoRect(double Lat, double Lon)
	{
		return { {Lat, Lon, 0.0}, {Lat, Lon + 0.0004, 0.0}, {Lat + 0.0004, Lon + 0.0004, 0.0}, {Lat + 0.0004, Lon, 0.0} };
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAComponentMeshBuilderTest, "TwinArchitect.Components.AreaMeshBuilder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAComponentMeshBuilderTest::RunTest(const FString& Parameters)
{
	using namespace TAComponentAreaTestsPrivate;
	using Builder = FTAComponentMeshBuilder;

	const TArray<FVector2D> L = MakeLShape();
	TestEqual(TEXT("L-shape area"), Builder::SignedAreaM2(L), 900.0, 1e-6);

	// Clockwise input is made counter-clockwise; a closing duplicate vertex is dropped.
	TArray<FVector2D> Cw = L;
	Algo::Reverse(Cw);
	const FVector2D First = Cw[0];
	Cw.Add(First);
	Builder::Sanitize(Cw);
	TestEqual(TEXT("Sanitize drops the closing vertex"), Cw.Num(), 6);
	TestTrue(TEXT("Sanitize makes it counter-clockwise"), Builder::SignedAreaM2(Cw) > 0.0);

	TArray<UE::Geometry::FIndex3i> CapTris;
	TestTrue(TEXT("L-shape cap triangulates"), Builder::TriangulateCap(L, CapTris));
	TestEqual(TEXT("L-shape cap has n-2 triangles"), CapTris.Num(), L.Num() - 2);

	TestFalse(TEXT("Two points are not an area"), Builder::IsValidArea({ {0, 0}, {10, 0} }));
	TestFalse(TEXT("Collinear points are not an area"), Builder::IsValidArea({ {0, 0}, {10, 0}, {20, 0} }));

	// Building: concave extrude, ear-clipped caps (n-2 each) + 2 per side.
	{
		const UE::Geometry::FDynamicMesh3 Mesh = Builder::BuildAreaMesh(ETAComponentType::Building, L, 30.f);
		const int32 N = L.Num();
		TestEqual(TEXT("Building triangles = 2 caps + sides"), Mesh.TriangleCount(), 2 * (N - 2) + 2 * N);
		const FBox B = MeshBounds(Mesh);
		TestEqual(TEXT("Building base at 0"), B.Min.Z, 0.0, 0.01);
		TestEqual(TEXT("Building top at 30 m"), B.Max.Z, 3000.0, 0.01);
		TestEqual(TEXT("Building width 40 m"), B.GetSize().X, 4000.0, 0.01);

		// The cap must not cover the L's notch (a fan would): no top triangle centroid outside the outline.
		bool bAllInside = true;
		for (int32 Tid : Mesh.TriangleIndicesItr())
		{
			FVector3d A, Bv, C;
			Mesh.GetTriVertices(Tid, A, Bv, C);
			if (FMath::IsNearlyEqual(A.Z, 3000.0) && FMath::IsNearlyEqual(Bv.Z, 3000.0) && FMath::IsNearlyEqual(C.Z, 3000.0))
			{
				const FVector2D Centroid((A.X + Bv.X + C.X) / 300.0, (A.Y + Bv.Y + C.Y) / 300.0);
				bAllInside &= Builder::IsPointInPolygon(Centroid, L);
			}
		}
		TestTrue(TEXT("Concave roof stays inside the outline"), bAllInside);

		const FBox Tall = MeshBounds(Builder::BuildAreaMesh(ETAComponentType::Building, L, 1000.f));
		TestEqual(TEXT("Height clamps to 300 m"), Tall.Max.Z, 30000.0, 0.01);
		const FBox Low = MeshBounds(Builder::BuildAreaMesh(ETAComponentType::Building, L, 0.5f));
		TestEqual(TEXT("Height clamps to 3 m"), Low.Max.Z, 300.0, 0.01);
	}

	// Garden and plaza slabs.
	{
		const FBox G = MeshBounds(Builder::BuildAreaMesh(ETAComponentType::GardenPark, L, 30.f));
		TestEqual(TEXT("Garden slab 0.2 m"), G.Max.Z, 20.0, 0.01);
		const UE::Geometry::FDynamicMesh3 Plaza = Builder::BuildAreaMesh(ETAComponentType::Plaza, L, 30.f);
		const int32 N = L.Num();
		const int32 SlabTris = 2 * (N - 2) + 2 * N;
		const int32 BorderTris = N * (2 * 2 + 2 * 4); // one 4-gon strip per edge
		TestEqual(TEXT("Plaza = slab + kerb strips"), Plaza.TriangleCount(), SlabTris + BorderTris);
		TestEqual(TEXT("Plaza kerb stands above the 0.15 m paving"), MeshBounds(Plaza).Max.Z, 18.0, 0.01);
		TestEqual(TEXT("Roads are not area meshes"), Builder::BuildAreaMesh(ETAComponentType::Road, L, 30.f).TriangleCount(), 0);
	}

	// Trees: ~1 per 60 m2, inside the outline, deterministic per seed.
	{
		TestEqual(TEXT("900 m2 -> 15 trees"), Builder::ComputeGardenTreeCount(900.0), 15);
		TestEqual(TEXT("Tiny garden still gets 1 tree"), Builder::ComputeGardenTreeCount(10.0), 1);
		const TArray<FVector2D> A = Builder::ScatterPointsInPolygon(L, 15, 42);
		const TArray<FVector2D> B = Builder::ScatterPointsInPolygon(L, 15, 42);
		TestEqual(TEXT("15 trees placed"), A.Num(), 15);
		TestTrue(TEXT("Same seed, same trees"), A == B);
		bool bInside = true;
		for (const FVector2D& P : A)
		{
			bInside &= Builder::IsPointInPolygon(P, L);
		}
		TestTrue(TEXT("Every tree is inside the outline"), bInside);
	}

	// Auto names: per type, one above the highest existing number.
	{
		TArray<FTAPlacedComponent> Existing;
		TestEqual(TEXT("First building"), Builder::MakeAutoName(ETAComponentType::Building, Existing), FString(TEXT("Building 1")));
		FTAPlacedComponent B3;
		B3.Type = ETAComponentType::Building;
		B3.Name = TEXT("Building 3");
		FTAPlacedComponent Renamed;
		Renamed.Type = ETAComponentType::Building;
		Renamed.Name = TEXT("HQ tower");
		Existing = { B3, Renamed };
		TestEqual(TEXT("Next after Building 3"), Builder::MakeAutoName(ETAComponentType::Building, Existing), FString(TEXT("Building 4")));
		TestEqual(TEXT("Gardens count separately"), Builder::MakeAutoName(ETAComponentType::GardenPark, Existing), FString(TEXT("Garden 1")));
	}

	const FColor BuildingSrgb = Builder::GetDefaultColour(ETAComponentType::Building).ToFColorSRGB();
	TestTrue(TEXT("Default building colour is #c9a227"), BuildingSrgb == FColor(0xC9, 0xA2, 0x27));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAComponentAreaServiceTest, "TwinArchitect.Components.AreaService",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAComponentAreaServiceTest::RunTest(const FString& Parameters)
{
	using namespace TAComponentAreaTestsPrivate;

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTAComponentService* Service = World ? World->GetSubsystem<UTAComponentService>() : nullptr;
	if (!TestNotNull(TEXT("World + component service"), Service))
	{
		return false;
	}
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	GI->Init();
	World->SetGameInstance(GI);
	UTAProjectSubsystem* Project = GI->GetSubsystem<UTAProjectSubsystem>();
	if (!TestNotNull(TEXT("Project subsystem"), Project))
	{
		World->SetGameInstance(nullptr);
		GI->Shutdown();
		return false;
	}
	Project->NewProject();
	Service->SetGeoToWorldOverrideForTest(&TestGeoToWorld);

	const FString TempPath = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation"), TEXT("TA_ComponentArea.tajson")));

	// Building from a drawing: stored in the project, actor spawned, named, coloured, 30 m tall.
	const FGuid BuildingId = Service->CreateFromDraw(ETAComponentType::Building, MakeGeoRect(25.3000, 51.5200));
	TestTrue(TEXT("Building created"), BuildingId.IsValid());
	TestEqual(TEXT("One component in the project"), Project->GetProject().Components.Num(), 1);
	TestTrue(TEXT("Project dirty"), Project->IsDirty());
	if (Project->GetProject().Components.Num() == 1)
	{
		const FTAPlacedComponent& Stored = Project->GetProject().Components[0];
		TestEqual(TEXT("Auto name"), Stored.Name, FString(TEXT("Building 1")));
		TestEqual(TEXT("Default height 30 m"), Stored.Height, 30.f, 1e-4f);
		TestEqual(TEXT("Points stored"), Stored.Points.Num(), 4);
	}
	ATAComponentActor* BuildingActor = Service->FindActor(BuildingId);
	if (TestNotNull(TEXT("Building actor spawned"), BuildingActor))
	{
		TestTrue(TEXT("Building has a mesh"), BuildingActor->GetTriangleCount() > 0);
		const FBox Box = BuildingActor->GetComponentsBoundingBox(true);
		TestEqual(TEXT("Building actor is 30 m tall"), Box.GetSize().Z, 3000.0, 1.0);
		TestEqual(TEXT("Building ~40 m wide"), Box.GetSize().X, 0.0004 * 111320.0 * FMath::Cos(FMath::DegreesToRadians(25.30)) * 100.0, 5.0);
		TestTrue(TEXT("Picking channel blocks"),
			BuildingActor->GetMeshComponent()->GetCollisionResponseToChannel(TA_COMPONENT_TRACE_CHANNEL) == ECR_Block);
	}

	// Row controls edit the project and the actor follows.
	TestTrue(TEXT("SetComponentHeight"), Service->SetComponentHeight(BuildingId, 500.f));
	TestEqual(TEXT("Height clamped to 300 m in the project"), Project->GetProject().Components[0].Height, 300.f, 1e-4f);
	if (ATAComponentActor* A = Service->FindActor(BuildingId))
	{
		TestTrue(TEXT("Same actor after a height change"), A == BuildingActor);
		TestEqual(TEXT("Actor remeshed to 300 m"), A->GetComponentsBoundingBox(true).GetSize().Z, 30000.0, 1.0);
	}
	TestTrue(TEXT("SetComponentOpacity"), Service->SetComponentOpacity(BuildingId, 0.5f));
	if (ATAComponentActor* A = Service->FindActor(BuildingId))
	{
		float Opacity = -1.f;
		if (UMaterialInstanceDynamic* MID = A->GetMainMaterial())
		{
			MID->GetScalarParameterValue(FName(TEXT("Opacity")), Opacity);
			TestEqual(TEXT("Material opacity 0.5"), Opacity, 0.5f, 1e-4f);
		}
		else
		{
			AddWarning(TEXT("M_TA_Facade not loaded; material checks skipped."));
		}
	}
	TestTrue(TEXT("SetComponentVisible(false)"), Service->SetComponentVisible(BuildingId, false));
	if (ATAComponentActor* A = Service->FindActor(BuildingId))
	{
		TestTrue(TEXT("Hidden actor"), A->IsHidden());
	}
	Service->SetComponentVisible(BuildingId, true);
	TestTrue(TEXT("Rename"), Service->RenameComponent(BuildingId, TEXT("  HQ  ")));
	TestEqual(TEXT("Renamed (trimmed)"), Project->GetProject().Components[0].Name, FString(TEXT("HQ")));
	TestFalse(TEXT("Empty rename refused"), Service->RenameComponent(BuildingId, TEXT("   ")));

	// Garden with trees, plaza with a kerb.
	const FGuid GardenId = Service->CreateFromDraw(ETAComponentType::GardenPark, MakeGeoRect(25.3010, 51.5200));
	const FGuid PlazaId = Service->CreateFromDraw(ETAComponentType::Plaza, MakeGeoRect(25.3020, 51.5200));
	TestEqual(TEXT("3 actors"), Service->GetActorCount(), 3);
	if (ATAComponentActor* Garden = Service->FindActor(GardenId))
	{
		// ~40.2 m x 44.2 m = ~1778 m2 -> ~30 trees.
		TestTrue(TEXT("Garden has ~1 tree per 60 m2"), Garden->GetTreeCount() >= 25 && Garden->GetTreeCount() <= 35);
		TestEqual(TEXT("Garden named"), Garden->GetComponentData().Name, FString(TEXT("Garden 1")));
	}
	if (ATAComponentActor* Plaza = Service->FindActor(PlazaId))
	{
		TestEqual(TEXT("Plaza slab + kerb is 0.18 m"), Plaza->GetComponentsBoundingBox(true).GetSize().Z, 18.0, 0.5);
		TestEqual(TEXT("Plaza has no trees"), Plaza->GetTreeCount(), 0);
	}

	// Bad outlines are refused without touching the project (point types are covered by the point tests).
	TestFalse(TEXT("No points refused"), Service->CreateFromDraw(ETAComponentType::Trees, {}).IsValid());
	TestFalse(TEXT("Two points refused"), Service->CreateFromDraw(ETAComponentType::Building, { {25.30, 51.52, 0.0}, {25.31, 51.52, 0.0} }).IsValid());
	TestFalse(TEXT("Web Mercator metres refused"), Service->CreateFromDraw(ETAComponentType::Building,
		{ {2914371.0, 5734167.0, 0.0}, {2914381.0, 5734167.0, 0.0}, {2914381.0, 5734177.0, 0.0} }).IsValid());
	TestEqual(TEXT("Still 3 components"), Project->GetProject().Components.Num(), 3);

	// Save -> new project -> load: actors are rebuilt from the project with the same ids and values.
	TestTrue(TEXT("SaveAs"), Project->SaveAs(TempPath));
	Project->NewProject();
	TestEqual(TEXT("New project clears the scene"), Service->GetActorCount(), 0);
	TestTrue(TEXT("Load"), Project->Load(TempPath));
	TestEqual(TEXT("Load restores 3 actors"), Service->GetActorCount(), 3);
	if (ATAComponentActor* A = Service->FindActor(BuildingId))
	{
		TestEqual(TEXT("Loaded name"), A->GetComponentData().Name, FString(TEXT("HQ")));
		TestEqual(TEXT("Loaded height 300 m"), A->GetComponentsBoundingBox(true).GetSize().Z, 30000.0, 1.0);
		TestEqual(TEXT("Loaded opacity"), A->GetComponentData().Opacity, 0.5f, 1e-4f);
	}
	else
	{
		AddError(TEXT("Building actor missing after load"));
	}
	if (ATAComponentActor* Garden = Service->FindActor(GardenId))
	{
		TestTrue(TEXT("Garden trees restored"), Garden->GetTreeCount() > 0);
	}

	// Delete removes both the entry and the actor.
	TestTrue(TEXT("Remove plaza"), Service->RemoveComponent(PlazaId));
	TestNull(TEXT("Plaza actor gone"), Service->FindActor(PlazaId));
	TestEqual(TEXT("2 components left"), Project->GetProject().Components.Num(), 2);
	TestFalse(TEXT("Unknown id"), Service->SetComponentOpacity(FGuid::NewGuid(), 0.3f));

	IFileManager::Get().Delete(*TempPath, false, true, true);
	IFileManager::Get().Delete(*UTAProjectSubsystem::GetAutosavePathFor(TempPath), false, true, true);
	for (int32 i = 1; i <= UTAProjectSubsystem::MaxBackups; ++i)
	{
		IFileManager::Get().Delete(*UTAProjectSubsystem::GetBackupPath(TempPath, i), false, true, true);
	}
	Service->SetGeoToWorldOverrideForTest(nullptr);
	Project->NewProject();
	World->SetGameInstance(nullptr);
	GI->Shutdown();
	return true;
}
