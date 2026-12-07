#include "Misc/AutomationTest.h"
#include "Components/TAComponentActor.h"
#include "Components/TAComponentMeshBuilder.h"
#include "Components/TAComponentService.h"
#include "Components/TAPointComponentLayer.h"
#include "Components/TAPointComponentParts.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Core/TAProjectSubsystem.h"
#include "Environment/TAEnvironmentService.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Tests/AutomationEditorCommon.h"

// BT-42 (card 37): point components — Trees, Vehicles, POI / Signs, Street Light (instanced, one entry per placement).

namespace TAComponentPointTestsPrivate
{
	/** Bounds of a part list: each BasicShape is a 100-unit box around its pivot. */
	static FBox PartsBounds(const TArray<FTAPointPart>& Parts)
	{
		FBox Box(ForceInit);
		for (const FTAPointPart& Part : Parts)
		{
			for (int32 c = 0; c < 8; ++c)
			{
				const FVector Corner((c & 1) ? 50.0 : -50.0, (c & 2) ? 50.0 : -50.0, (c & 4) ? 50.0 : -50.0);
				Box += Part.Local.TransformPosition(Corner);
			}
		}
		return Box;
	}

	static int32 CountSlot(const TArray<FTAPointPart>& Parts, ETAPointSlot Slot)
	{
		int32 N = 0;
		for (const FTAPointPart& Part : Parts)
		{
			N += Part.Slot == Slot ? 1 : 0;
		}
		return N;
	}

	/** Equirectangular stand-in for the ArcGIS mapping (no map in headless tests). */
	static FVector TestGeoToWorld(const FTAGeoPoint& P)
	{
		constexpr double Lat0 = 25.30;
		constexpr double Lon0 = 51.52;
		const double X = (P.Lon - Lon0) * 111320.0 * FMath::Cos(FMath::DegreesToRadians(Lat0)) * 100.0;
		const double Y = -(P.Lat - Lat0) * 110540.0 * 100.0;
		return FVector(X, Y, P.Alt * 100.0);
	}

	static FTAGeoPoint EastOf(double EastM)
	{
		return { 25.30, 51.52 + EastM / (111320.0 * FMath::Cos(FMath::DegreesToRadians(25.30))), 0.0 };
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAComponentPointPartsTest, "TwinArchitect.Components.PointParts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAComponentPointPartsTest::RunTest(const FString& Parameters)
{
	using namespace TAComponentPointTestsPrivate;
	using Parts = FTAPointComponentParts;

	TestTrue(TEXT("Trees is a point type"), Parts::IsPointType(ETAComponentType::Trees));
	TestTrue(TEXT("Vehicles is a point type"), Parts::IsPointType(ETAComponentType::Vehicles));
	TestTrue(TEXT("POI is a point type"), Parts::IsPointType(ETAComponentType::PoiSigns));
	TestTrue(TEXT("Street light is a point type"), Parts::IsPointType(ETAComponentType::StreetLight));
	TestFalse(TEXT("Building is not"), Parts::IsPointType(ETAComponentType::Building));
	TestFalse(TEXT("Road is not"), Parts::IsPointType(ETAComponentType::Road));

	// Every type stands on the ground (lowest point ~0) and has parts.
	for (const ETAComponentType Type : { ETAComponentType::Trees, ETAComponentType::Vehicles, ETAComponentType::PoiSigns,
		ETAComponentType::StreetLight })
	{
		for (int32 Seed = 0; Seed < 6; ++Seed)
		{
			const TArray<FTAPointPart> P = Parts::BuildParts(Type, Seed);
			const FBox B = PartsBounds(P);
			TestTrue(FString::Printf(TEXT("%s seed %d has parts"), *FTAComponentMeshBuilder::GetNamePrefix(Type), Seed), P.Num() > 0);
			TestEqual(FString::Printf(TEXT("%s seed %d on the ground"), *FTAComponentMeshBuilder::GetNamePrefix(Type), Seed),
				B.Min.Z, 0.0, 1.0);
		}
	}

	// Trees: trunk + canopy, seeded size within 0.8-1.2 of 7 m, deterministic.
	{
		const TArray<FTAPointPart> T = Parts::BuildParts(ETAComponentType::Trees, 42);
		TestEqual(TEXT("Tree = 2 parts"), T.Num(), 2);
		TestEqual(TEXT("Tree trunk"), CountSlot(T, ETAPointSlot::Secondary), 1);
		const double H = PartsBounds(T).Max.Z;
		TestTrue(TEXT("Tree height 5.6-8.4 m"), H >= 560.0 - 1.0 && H <= 840.0 + 1.0);
		TestEqual(TEXT("Tree deterministic"), PartsBounds(Parts::BuildParts(ETAComponentType::Trees, 42)).Max.Z, H, 1e-6);
		const float Y1 = Parts::GetPlacementYaw(ETAComponentType::Trees, 0.f, 7);
		TestEqual(TEXT("Tree yaw deterministic"), Parts::GetPlacementYaw(ETAComponentType::Trees, 0.f, 7), Y1, 1e-6f);
		TestFalse(TEXT("Tree yaw varies by seed"), FMath::IsNearlyEqual(Parts::GetPlacementYaw(ETAComponentType::Trees, 0.f, 8), Y1));
	}

	// Vehicles: 3 variants, car < van < bus, wheels, windows; yaw is exactly the stored yaw.
	{
		TArray<double> Lengths;
		for (int32 Seed = 0; Seed < Parts::VehicleVariantCount; ++Seed)
		{
			TestEqual(TEXT("Variant from seed"), Parts::GetVehicleVariant(Seed), Seed);
			const TArray<FTAPointPart> V = Parts::BuildParts(ETAComponentType::Vehicles, Seed);
			TestEqual(TEXT("4 wheels"), CountSlot(V, ETAPointSlot::Secondary), 4);
			TestTrue(TEXT("Windows"), CountSlot(V, ETAPointSlot::Glass) >= 1);
			Lengths.Add(PartsBounds(V).GetSize().X);
		}
		TestEqual(TEXT("Car ~4.5 m"), Lengths[0], 450.0, 5.0);
		TestTrue(TEXT("Van longer than car"), Lengths[1] > Lengths[0]);
		TestEqual(TEXT("Bus ~12 m"), Lengths[2], 1200.0, 5.0);
		TestTrue(TEXT("Vehicles are longer along X (yaw = heading)"),
			PartsBounds(Parts::BuildParts(ETAComponentType::Vehicles, 2)).GetSize().Y < 300.0);
		TestEqual(TEXT("Vehicle yaw = stored yaw"), Parts::GetPlacementYaw(ETAComponentType::Vehicles, 135.f, 9), 135.f, 1e-4f);
		TestFalse(TEXT("Palette varies"), Parts::GetVehicleColour(0).Equals(Parts::GetVehicleColour(3)));
	}

	// POI: post + pin, below its label. Street light: 8 m pole with an emissive head at the light position.
	{
		const TArray<FTAPointPart> Poi = Parts::BuildParts(ETAComponentType::PoiSigns, 1);
		TestTrue(TEXT("POI below its label"), PartsBounds(Poi).Max.Z < Parts::PoiLabelHeightCm);
		const TArray<FTAPointPart> L = Parts::BuildParts(ETAComponentType::StreetLight, 1);
		TestEqual(TEXT("One emissive head"), CountSlot(L, ETAPointSlot::Emissive), 1);
		TestEqual(TEXT("Pole ~8 m"), PartsBounds(L).Max.Z, 800.0, 5.0);
		for (const FTAPointPart& Part : L)
		{
			if (Part.Slot == ETAPointSlot::Emissive)
			{
				TestEqual(TEXT("Head at the arm end"), Part.Local.GetLocation().X, (double)Parts::LightArmReachCm, 1.0);
				TestTrue(TEXT("Light just below the head"), Part.Local.GetLocation().Z > Parts::LightHeightCm);
			}
		}
	}

	// Light budget: the nearest first, capped.
	{
		TArray<FVector> Pos;
		for (int32 i = 0; i < 100; ++i)
		{
			Pos.Add(FVector(i * 1000.0, 0.0, 0.0));
		}
		const TArray<int32> Near = Parts::SelectNearest(Pos, FVector(50 * 1000.0 + 10.0, 0.0, 0.0), Parts::MaxActiveLights);
		TestEqual(TEXT("Capped at 64"), Near.Num(), 64);
		TestEqual(TEXT("Nearest first"), Near[0], 50);
		TestTrue(TEXT("Farthest dropped"), !Near.Contains(99) && !Near.Contains(0));
		TestEqual(TEXT("Fewer than the cap -> all"), Parts::SelectNearest(Pos, FVector::ZeroVector, 200).Num(), 100);
		TestEqual(TEXT("Zero cap"), Parts::SelectNearest(Pos, FVector::ZeroVector, 0).Num(), 0);
	}

	TestTrue(TEXT("Tree default colour = garden canopy"), FTAComponentMeshBuilder::GetDefaultColour(ETAComponentType::Trees)
		.Equals(FLinearColor::FromSRGBColor(FColor(0x3E, 0x7D, 0x3A))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAComponentPointServiceTest, "TwinArchitect.Components.PointService",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAComponentPointServiceTest::RunTest(const FString& Parameters)
{
	using namespace TAComponentPointTestsPrivate;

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
		FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation"), TEXT("TA_ComponentPoint.tajson")));

	// One click = one placement; extra points are ignored.
	const FGuid TreeId = Service->CreateFromDraw(ETAComponentType::Trees, { EastOf(0.0), EastOf(30.0) });
	TestTrue(TEXT("Tree created"), TreeId.IsValid());
	TestFalse(TEXT("No point refused"), Service->CreateFromDraw(ETAComponentType::Trees, {}).IsValid());
	if (TestEqual(TEXT("One entry"), Project->GetProject().Components.Num(), 1))
	{
		const FTAPlacedComponent& Stored = Project->GetProject().Components[0];
		TestEqual(TEXT("Tree named"), Stored.Name, FString(TEXT("Tree 1")));
		TestEqual(TEXT("One point stored"), Stored.Points.Num(), 1);
	}
	TestEqual(TEXT("No per-placement actor"), Service->GetActorCount(), 0);
	ATAPointComponentLayer* Layer = Service->GetPointLayer();
	if (!TestNotNull(TEXT("Point layer"), Layer))
	{
		Service->SetGeoToWorldOverrideForTest(nullptr);
		Project->NewProject();
		World->SetGameInstance(nullptr);
		GI->Shutdown();
		return false;
	}
	TestEqual(TEXT("1 placement"), Layer->GetPlacementCount(), 1);
	TestEqual(TEXT("Tree = 2 instances"), Layer->GetInstanceCount(), 2);

	// Vehicle, POI (label = name, rename = label), rotate.
	const FGuid CarId = Service->CreateFromDraw(ETAComponentType::Vehicles, { EastOf(20.0) });
	const FGuid PoiId = Service->CreateFromDraw(ETAComponentType::PoiSigns, { EastOf(40.0) });
	TestTrue(TEXT("Vehicle created"), CarId.IsValid());
	TestTrue(TEXT("POI created"), PoiId.IsValid());
	TestEqual(TEXT("POI label = default name"), Layer->GetLabelText(PoiId), FString(TEXT("POI 1")));
	TestTrue(TEXT("Rename POI"), Service->RenameComponent(PoiId, TEXT("Main gate")));
	TestEqual(TEXT("Label follows the name"), Layer->GetLabelText(PoiId), FString(TEXT("Main gate")));
	TestTrue(TEXT("Rotate vehicle"), Service->SetComponentYaw(CarId, -90.f));
	TestEqual(TEXT("Yaw wrapped"), Project->GetProject().Components[1].YawDeg, 270.f, 1e-3f);
	TestFalse(TEXT("Unknown id"), Service->SetComponentYaw(FGuid::NewGuid(), 10.f));

	// Picking: an instance maps back to its component.
	{
		TArray<UHierarchicalInstancedStaticMeshComponent*> Hisms;
		Layer->GetComponents(Hisms);
		int32 Mapped = 0;
		for (UHierarchicalInstancedStaticMeshComponent* H : Hisms)
		{
			for (int32 i = 0; i < H->GetInstanceCount(); ++i)
			{
				FGuid Id;
				if (Service->FindPointComponentId(H, i, Id) && (Id == TreeId || Id == CarId || Id == PoiId))
				{
					++Mapped;
				}
			}
		}
		TestEqual(TEXT("Every instance maps to its component"), Mapped, Layer->GetInstanceCount());
		FGuid Dummy;
		TestFalse(TEXT("Foreign component maps to nothing"), Service->FindPointComponentId(nullptr, 0, Dummy));
	}

	// Hidden placements disappear; shown again they come back.
	TestTrue(TEXT("Hide tree"), Service->SetComponentVisible(TreeId, false));
	TestEqual(TEXT("Hidden tree skipped"), Layer->GetPlacementCount(), 2);
	TestTrue(TEXT("Show tree"), Service->SetComponentVisible(TreeId, true));
	TestEqual(TEXT("Tree back"), Layer->GetPlacementCount(), 3);

	// 200 trees + 70 lights in one batch: still a handful of draw batches.
	Service->BeginBatch();
	for (int32 i = 0; i < 200; ++i)
	{
		Service->CreateFromDraw(ETAComponentType::Trees, { EastOf(100.0 + i * 10.0) }, false);
	}
	for (int32 i = 0; i < 70; ++i)
	{
		Service->CreateFromDraw(ETAComponentType::StreetLight, { EastOf(-100.0 - i * 30.0) }, false);
	}
	TestEqual(TEXT("Batch defers the rebuild"), Layer->GetPlacementCount(), 3);
	Service->EndBatch();
	TestEqual(TEXT("273 placements"), Layer->GetPlacementCount(), 273);
	TestEqual(TEXT("273 project entries"), Project->GetProject().Components.Num(), 273);
	TestTrue(TEXT("Few draw batches"), Layer->GetUsedBatchCount() <= 12);
	TestEqual(TEXT("70 street lights"), Layer->GetStreetLightCount(), 70);

	// Lights: off by day; at night only the 64 nearest the camera; beyond that emissive only.
	Layer->SetViewLocationOverrideForTest(TestGeoToWorld(EastOf(-100.0)));
	Layer->SetNightAlpha(0.f);
	TestEqual(TEXT("No lights by day"), Layer->GetActiveLightCount(), 0);
	if (UTAEnvironmentService* Env = World->GetSubsystem<UTAEnvironmentService>())
	{
		Env->OnNightAlphaChanged.Broadcast(1.f); // card 41's signal
		TestEqual(TEXT("Night follows the environment"), Layer->GetNightAlpha(), 1.f, 1e-4f);
	}
	else
	{
		Layer->SetNightAlpha(1.f);
	}
	TestEqual(TEXT("64 lights at night"), Layer->GetActiveLightCount(), FTAPointComponentParts::MaxActiveLights);
	{
		const TArray<FVector> On = Layer->GetActiveLightPositions();
		const double FarX = TestGeoToWorld(EastOf(-100.0 - 69 * 30.0)).X;
		TestFalse(TEXT("Farthest light only glows"), On.ContainsByPredicate([FarX](const FVector& P) { return FMath::Abs(P.X - FarX) < 500.0; }));
	}

	// Save -> new -> load restores every placement and the POI label.
	TestTrue(TEXT("SaveAs"), Project->SaveAs(TempPath));
	Project->NewProject();
	TestEqual(TEXT("Scene cleared"), Layer->GetPlacementCount(), 0);
	TestEqual(TEXT("Lights cleared"), Layer->GetActiveLightCount(), 0);
	TestTrue(TEXT("Load"), Project->Load(TempPath));
	Layer = Service->GetPointLayer();
	if (TestNotNull(TEXT("Layer after load"), Layer))
	{
		TestEqual(TEXT("273 placements back"), Layer->GetPlacementCount(), 273);
		TestEqual(TEXT("Label restored"), Layer->GetLabelText(PoiId), FString(TEXT("Main gate")));
		TestTrue(TEXT("Remove POI"), Service->RemoveComponent(PoiId));
		TestEqual(TEXT("Label removed"), Layer->GetLabelCount(), 0);
		TestEqual(TEXT("272 placements"), Layer->GetPlacementCount(), 272);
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
