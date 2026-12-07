#include "Misc/AutomationTest.h"
#include "Components/TAComponentActor.h"
#include "Components/TAComponentMeshBuilder.h"
#include "Components/TAComponentService.h"
#include "Core/TAProjectSubsystem.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Tests/AutomationEditorCommon.h"

// BT-41 (card 36): line components — Road, Waterway, Pedestrian path as ground-following ribbons.

namespace TAComponentLineTestsPrivate
{
	static FBox MeshBounds(const UE::Geometry::FDynamicMesh3& Mesh)
	{
		FBox Box(ForceInit);
		for (int32 Vid : Mesh.VertexIndicesItr())
		{
			Box += FVector(Mesh.GetVertex(Vid));
		}
		return Box;
	}

	static int32 CountMaterial(const UE::Geometry::FDynamicMesh3& Mesh, int32 MaterialID)
	{
		const UE::Geometry::FDynamicMeshMaterialAttribute* Mat = Mesh.Attributes()->GetMaterialID();
		int32 Count = 0;
		for (int32 Tid : Mesh.TriangleIndicesItr())
		{
			Count += Mat->GetValue(Tid) == MaterialID ? 1 : 0;
		}
		return Count;
	}

	/** Every triangle faces up (positive Z normal): the ribbon is never folded or flipped. */
	static bool AllFacingUp(const UE::Geometry::FDynamicMesh3& Mesh)
	{
		for (int32 Tid : Mesh.TriangleIndicesItr())
		{
			FVector3d A, B, C;
			Mesh.GetTriVertices(Tid, A, B, C);
			const FVector3d N = (B - A).Cross(C - A);
			if (N.Z <= 0.0)
			{
				return false;
			}
		}
		return true;
	}

	static FVector TestGeoToWorld(const FTAGeoPoint& P)
	{
		constexpr double Lat0 = 25.30;
		constexpr double Lon0 = 51.52;
		const double X = (P.Lon - Lon0) * 111320.0 * FMath::Cos(FMath::DegreesToRadians(Lat0)) * 100.0;
		const double Y = -(P.Lat - Lat0) * 110540.0 * 100.0;
		return FVector(X, Y, P.Alt * 100.0);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAComponentLineMeshTest, "TwinArchitect.Components.LineMeshBuilder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAComponentLineMeshTest::RunTest(const FString& Parameters)
{
	using namespace TAComponentLineTestsPrivate;
	using Builder = FTAComponentMeshBuilder;

	// Widths and slider ranges from the card.
	TestEqual(TEXT("Road 8 m"), Builder::GetDefaultWidth(ETAComponentType::Road), 8.f);
	TestEqual(TEXT("Waterway 12 m"), Builder::GetDefaultWidth(ETAComponentType::Waterway), 12.f);
	TestEqual(TEXT("Path 3 m"), Builder::GetDefaultWidth(ETAComponentType::Pedestrian), 3.f);
	TestEqual(TEXT("Road max 30"), Builder::ClampWidth(ETAComponentType::Road, 99.f), 30.f);
	TestEqual(TEXT("Road min 4"), Builder::ClampWidth(ETAComponentType::Road, 1.f), 4.f);
	TestEqual(TEXT("Waterway max 60"), Builder::ClampWidth(ETAComponentType::Waterway, 99.f), 60.f);
	TestEqual(TEXT("Path range 1-8"), Builder::ClampWidth(ETAComponentType::Pedestrian, 0.2f), 1.f);
	TestEqual(TEXT("Path max 8"), Builder::ClampWidth(ETAComponentType::Pedestrian, 20.f), 8.f);

	// Resampling: a 23 m segment gets points at least every 5 m, ends kept.
	const TArray<FVector> Seg = { FVector(0, 0, 0), FVector(23, 0, 0) };
	const TArray<FVector> Res = Builder::ResamplePolyline(Seg, 5.f);
	TestEqual(TEXT("23 m -> 5 pieces -> 6 points"), Res.Num(), 6);
	TestTrue(TEXT("Start kept"), Res[0].Equals(Seg[0]));
	TestTrue(TEXT("End kept"), Res.Last().Equals(Seg[1]));

	// Straight 100 m road along +X.
	const TArray<FVector> Straight = Builder::ResamplePolyline({ FVector(0, 0, 0), FVector(100, 0, 0) }, 5.f);
	{
		const UE::Geometry::FDynamicMesh3 Road = Builder::BuildLineMesh(ETAComponentType::Road, Straight, 8.f);
		const FBox B = MeshBounds(Road);
		TestEqual(TEXT("Road is 8 m wide"), B.GetSize().Y, 800.0, 0.5);
		TestEqual(TEXT("Road is 100 m long"), B.GetSize().X, 10000.0, 0.5);
		TestEqual(TEXT("Asphalt 0.1 m above the ground"), B.Min.Z, 10.0, 0.01);
		TestEqual(TEXT("Kerb top 0.22 m"), B.Max.Z, 22.0, 0.01);
		// (100 + 6) / 9 = 11 dashes of 2 triangles per 3 m piece (dashes span 1 sample step at most twice).
		TestTrue(TEXT("Road has centre dashes"), CountMaterial(Road, Builder::MaterialMarking) >= 2 * 11);
		TestTrue(TEXT("Road has kerbs"), CountMaterial(Road, Builder::MaterialBorder) > 0);
		TestTrue(TEXT("Road faces up"), AllFacingUp(Road));

		const FBox Wide = MeshBounds(Builder::BuildLineMesh(ETAComponentType::Road, Straight, 50.f));
		TestEqual(TEXT("Width clamped to 30 m"), Wide.GetSize().Y, 3000.0, 0.5);

		const UE::Geometry::FDynamicMesh3 Water = Builder::BuildLineMesh(ETAComponentType::Waterway, Straight, 12.f);
		TestEqual(TEXT("Waterway 12 m + 2 x 1.5 m banks"), MeshBounds(Water).GetSize().Y, 1500.0, 0.5);
		TestEqual(TEXT("Waterway has no dashes"), CountMaterial(Water, Builder::MaterialMarking), 0);

		const UE::Geometry::FDynamicMesh3 Path = Builder::BuildLineMesh(ETAComponentType::Pedestrian, Straight, 3.f);
		TestEqual(TEXT("Path 3 m wide"), MeshBounds(Path).GetSize().Y, 300.0, 0.5);
		TestTrue(TEXT("Path has dotted edges"), CountMaterial(Path, Builder::MaterialBorder) >= 2 * 2 * 60);
	}

	// Mitre: at a 90-degree corner the outer edge point is sqrt(2) x half-width from the corner.
	{
		const TArray<FVector> Corner = { FVector(0, 0, 0), FVector(50, 0, 0), FVector(50, 50, 0) };
		const TArray<FVector2D> Off = Builder::ComputeMitreOffsets(Corner);
		TestEqual(TEXT("Right-angle mitre scale = sqrt(2)"), Off[1].Size(), FMath::Sqrt(2.0), 1e-6);
		// A hairpin (about 170 degrees) is clamped instead of spiking out.
		const TArray<FVector> Hairpin = { FVector(0, 0, 0), FVector(50, 0, 0), FVector(0, 5, 0) };
		const TArray<FVector2D> HOff = Builder::ComputeMitreOffsets(Hairpin);
		TestTrue(TEXT("Sharp mitre clamped"), HOff[1].Size() <= Builder::MaxMitreScale + 1e-6);
		const FBox HB = MeshBounds(Builder::BuildLineMesh(ETAComponentType::Road, Builder::ResamplePolyline(Hairpin, 5.f), 8.f));
		TestTrue(TEXT("No spike past the corner (<= 50 m + 2 x 4 m)"), HB.Max.X <= (50.0 + 2.0 * 4.0) * 100.0 + 1.0);
		TestTrue(TEXT("Corner road faces up"), AllFacingUp(Builder::BuildLineMesh(ETAComponentType::Road,
			Builder::ResamplePolyline(Corner, 5.f), 8.f)));
	}

	// Ground following: a ramp keeps the ribbon 0.1 m above each sample.
	{
		const TArray<FVector> Ramp = Builder::ResamplePolyline({ FVector(0, 0, 0), FVector(40, 0, 8) }, 5.f);
		const FBox RB = MeshBounds(Builder::BuildLineMesh(ETAComponentType::Waterway, Ramp, 12.f));
		TestEqual(TEXT("Ramp bottom 0.1 m"), RB.Min.Z, 10.0, 0.01);
		TestEqual(TEXT("Ramp top 8.1 m (+ bank)"), RB.Max.Z, 812.0, 0.01);
	}

	TestEqual(TEXT("One point is not a line"), Builder::BuildLineMesh(ETAComponentType::Road, { FVector(1, 1, 0) }, 8.f).TriangleCount(), 0);
	TestEqual(TEXT("Areas are not lines"), Builder::BuildLineMesh(ETAComponentType::Plaza, Straight, 8.f).TriangleCount(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAComponentLineServiceTest, "TwinArchitect.Components.LineService",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAComponentLineServiceTest::RunTest(const FString& Parameters)
{
	using namespace TAComponentLineTestsPrivate;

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
		FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation"), TEXT("TA_ComponentLine.tajson")));

	// ~200 m east, then ~55 m south.
	const TArray<FTAGeoPoint> RoadPts = { {25.3000, 51.5200, 0.0}, {25.3000, 51.5220, 0.0}, {25.2995, 51.5220, 0.0} };
	const FGuid RoadId = Service->CreateFromDraw(ETAComponentType::Road, RoadPts);
	TestTrue(TEXT("Road created"), RoadId.IsValid());
	if (Project->GetProject().Components.Num() == 1)
	{
		const FTAPlacedComponent& Stored = Project->GetProject().Components[0];
		TestEqual(TEXT("Road named"), Stored.Name, FString(TEXT("Road 1")));
		TestEqual(TEXT("Road default width stored"), Stored.Width, 8.f, 1e-4f);
		TestEqual(TEXT("Drawn points stored (not resampled)"), Stored.Points.Num(), 3);
	}
	ATAComponentActor* RoadActor = Service->FindActor(RoadId);
	float NarrowY = 0.f;
	if (TestNotNull(TEXT("Road actor"), RoadActor))
	{
		TestTrue(TEXT("Road meshed"), RoadActor->GetTriangleCount() > 0);
		NarrowY = RoadActor->GetComponentsBoundingBox(true).GetSize().Y;
	}

	TestTrue(TEXT("SetComponentWidth"), Service->SetComponentWidth(RoadId, 20.f));
	TestEqual(TEXT("Width stored"), Project->GetProject().Components[0].Width, 20.f, 1e-4f);
	if (ATAComponentActor* A = Service->FindActor(RoadId))
	{
		TestTrue(TEXT("Same actor after a width change"), A == RoadActor);
		// Only the east leg's far side grows the box in Y: (20 - 8) / 2 = 6 m.
		TestEqual(TEXT("Wider road remeshed"), A->GetComponentsBoundingBox(true).GetSize().Y, NarrowY + 600.0, 5.0);
	}
	TestTrue(TEXT("Width clamp"), Service->SetComponentWidth(RoadId, 500.f));
	TestEqual(TEXT("Width clamped to 30 m"), Project->GetProject().Components[0].Width, 30.f, 1e-4f);

	const FGuid WaterId = Service->CreateFromDraw(ETAComponentType::Waterway, { {25.3010, 51.5200, 0.0}, {25.3010, 51.5230, 0.0} });
	const FGuid PathId = Service->CreateFromDraw(ETAComponentType::Pedestrian, { {25.3020, 51.5200, 0.0}, {25.3020, 51.5210, 0.0} });
	TestTrue(TEXT("Waterway created"), WaterId.IsValid());
	TestTrue(TEXT("Path created"), PathId.IsValid());
	TestEqual(TEXT("3 line actors"), Service->GetActorCount(), 3);
	TestFalse(TEXT("Width on an area is refused"), Service->SetComponentWidth(FGuid::NewGuid(), 10.f));
	TestFalse(TEXT("One point is not a line"), Service->CreateFromDraw(ETAComponentType::Road, { {25.30, 51.52, 0.0} }).IsValid());

	// Save -> new -> load restores the lines with their widths.
	TestTrue(TEXT("SaveAs"), Project->SaveAs(TempPath));
	Project->NewProject();
	TestEqual(TEXT("Scene cleared"), Service->GetActorCount(), 0);
	TestTrue(TEXT("Load"), Project->Load(TempPath));
	TestEqual(TEXT("3 actors back"), Service->GetActorCount(), 3);
	if (ATAComponentActor* A = Service->FindActor(RoadId))
	{
		TestEqual(TEXT("Loaded width"), A->GetComponentData().Width, 30.f, 1e-4f);
		TestTrue(TEXT("Loaded road meshed"), A->GetTriangleCount() > 0);
	}
	else
	{
		AddError(TEXT("Road actor missing after load"));
	}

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
