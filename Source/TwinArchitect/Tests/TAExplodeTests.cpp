#include "Misc/AutomationTest.h"
#include "Building/TABuildingActor.h"
#include "Building/TABuildingService.h"
#include "Building/TAFloorComponent.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Geo/TAGeoSubsystem.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Tests/AutomationEditorCommon.h"

// BT-38 / card 31: explode / collapse floors + hide surroundings.

namespace TAExplodeTestUtil
{
	static UTAFloorComponent* FindFloor(ATABuildingActor* Actor, int32 Tower, int32 FloorIndex)
	{
		for (UTAFloorComponent* C : Actor->GetFloorComponents())
		{
			if (C && C->TowerIndex == Tower && C->FloorIndex == FloorIndex)
			{
				return C;
			}
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAExplodeMathTest,
	"TwinArchitect.Building.ExplodeMath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAExplodeMathTest::RunTest(const FString& Parameters)
{
	// ARCHITECTURE.md section 6: floor i rises i x 2.2 m.
	TestEqual(TEXT("ground floor never moves"), ATABuildingActor::ComputeExplodeOffsetCm(0, 1.f), 0.f);
	TestEqual(TEXT("floor 5 fully exploded"), ATABuildingActor::ComputeExplodeOffsetCm(5, 1.f), 1100.f);
	TestEqual(TEXT("floor 59 fully exploded"), ATABuildingActor::ComputeExplodeOffsetCm(59, 1.f), 12980.f);
	TestEqual(TEXT("half way"), ATABuildingActor::ComputeExplodeOffsetCm(10, 0.5f), 1100.f);
	TestEqual(TEXT("alpha clamps"), ATABuildingActor::ComputeExplodeOffsetCm(10, 3.f), 2200.f);
	TestEqual(TEXT("collapsed"), ATABuildingActor::ComputeExplodeOffsetCm(10, 0.f), 0.f);

	TestEqual(TEXT("ease 0"), ATABuildingActor::EaseExplode(0.f), 0.f);
	TestEqual(TEXT("ease 1"), ATABuildingActor::EaseExplode(1.f), 1.f);
	TestEqual(TEXT("ease is symmetric"), ATABuildingActor::EaseExplode(0.5f), 0.5f);
	TestTrue(TEXT("ease-in: slow start"), ATABuildingActor::EaseExplode(0.1f) < 0.1f);
	TestTrue(TEXT("ease-out: slow end"), ATABuildingActor::EaseExplode(0.9f) > 0.9f);

	// VIDEO_SPEC 01:10-01:50 button strings.
	TestEqual(TEXT("explode label"), UTABuildingService::GetExplodeButtonLabel(false), FString(TEXT("Explode floors")));
	TestEqual(TEXT("collapse label"), UTABuildingService::GetExplodeButtonLabel(true), FString(TEXT("Collapse floors")));
	TestEqual(TEXT("hide label"), UTABuildingService::GetSurroundingsButtonLabel(false), FString(TEXT("Hide surroundings")));
	TestEqual(TEXT("show label"), UTABuildingService::GetSurroundingsButtonLabel(true), FString(TEXT("Show surroundings")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAExplodeTest,
	"TwinArchitect.Building.Explode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAExplodeTest::RunTest(const FString& Parameters)
{
	using namespace TAExplodeTestUtil;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTABuildingService* Service = World ? World->GetSubsystem<UTABuildingService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Service))
	{
		return false;
	}

	// 60 floors: the card's performance case.
	FTABuildingInstance Inst;
	Inst.Id = FGuid::NewGuid();
	Inst.Spec.Form = ETABuildingForm::Box;
	Inst.Spec.Floors = 60;
	ATABuildingActor* Actor = Service->SpawnFromInstance(Inst, false);
	if (!TestNotNull(TEXT("building"), Actor))
	{
		return false;
	}
	UTAFloorComponent* F0 = FindFloor(Actor, 0, 0);
	UTAFloorComponent* F10 = FindFloor(Actor, 0, 10);
	UTAFloorComponent* F59 = FindFloor(Actor, 0, 59);
	if (!TestNotNull(TEXT("floor 0"), F0) || !TestNotNull(TEXT("floor 10"), F10) || !TestNotNull(TEXT("floor 59"), F59))
	{
		return false;
	}
	TestFalse(TEXT("starts collapsed"), Service->IsExploded());
	TestEqual(TEXT("floor 10 at rest"), F10->GetRelativeLocation().Z, 0.0, 0.01);
	TestFalse(TEXT("no tick while idle"), Actor->IsActorTickEnabled());

	{
		// Collapsed first: floors must be pickable at all (TAFloor channel).
		const FVector Mid = F10->Bounds.GetBox().GetCenter();
		FHitResult Hit;
		const bool bHit = World->LineTraceSingleByChannel(Hit, FVector(Mid.X - 100000.0, Mid.Y, Mid.Z), FVector(Mid.X + 100000.0, Mid.Y, Mid.Z), ECC_GameTraceChannel1);
		TestTrue(TEXT("collapsed floor 10 is pickable"), bHit && Hit.GetComponent() == F10);
	}

	int32 Updates = 0;
	Actor->OnExplodeUpdated.AddLambda([&Updates](float) { ++Updates; });
	int32 ViewChanges = 0;
	Service->OnBuildingViewChanged.AddLambda([&ViewChanges]() { ++ViewChanges; });

	// Explode: animated over 0.6 s with ease-in-out.
	Service->SetExploded(true);
	TestTrue(TEXT("exploded target"), Service->IsExploded());
	TestTrue(TEXT("animating"), Actor->IsExplodeAnimating());
	TestTrue(TEXT("ticks while animating"), Actor->IsActorTickEnabled());
	TestEqual(TEXT("view-changed fired"), ViewChanges, 1);
	Actor->Tick(0.3f); // half time -> smoothstep(0.5) = 0.5
	TestEqual(TEXT("floor 10 half way"), F10->GetRelativeLocation().Z, 1100.0, 1.0);
	TestEqual(TEXT("ground floor stays"), F0->GetRelativeLocation().Z, 0.0, 0.01);
	Actor->Tick(0.3f);
	TestEqual(TEXT("floor 10 = 10 x 2.2 m"), F10->GetRelativeLocation().Z, 2200.0, 0.01);
	TestEqual(TEXT("floor 59 = 59 x 2.2 m"), F59->GetRelativeLocation().Z, 12980.0, 0.01);
	TestFalse(TEXT("animation done"), Actor->IsExplodeAnimating());
	TestFalse(TEXT("tick off again"), Actor->IsActorTickEnabled());
	TestTrue(TEXT("updates broadcast each frame"), Updates >= 2);
	TestEqual(TEXT("overlay helper follows the floor"), Actor->GetFloorExplodeOffsetCm(10), 2200.f, 0.01f);
	TestTrue(TEXT("active instance remembers"), Service->GetActiveInstance().bExploded);

	// Selection keeps working while exploded: a horizontal trace through floor 10's exploded body hits floor 10.
	{
		const FBox B = F10->Bounds.GetBox();
		const FVector Mid = B.GetCenter();
		const FVector Start(Mid.X - 100000.0, Mid.Y, Mid.Z);
		const FVector End(Mid.X + 100000.0, Mid.Y, Mid.Z);
		FHitResult Hit;
		const bool bHit = World->LineTraceSingleByChannel(Hit, Start, End, ECC_GameTraceChannel1);
		TestTrue(TEXT("trace hits the exploded stack"), bHit);
		TestTrue(TEXT("trace hits floor 10, not a neighbour"), bHit && Hit.GetComponent() == F10);
	}

	// Collapse, reversed mid-way: no jump, it starts from the current height.
	Service->SetExploded(false);
	Actor->Tick(0.15f);
	const double MidZ = F10->GetRelativeLocation().Z;
	TestTrue(TEXT("collapsing"), MidZ < 2200.0 && MidZ > 0.0);
	Service->SetExploded(true); // change of mind
	TestEqual(TEXT("no jump on reverse"), F10->GetRelativeLocation().Z, MidZ, 0.01);
	Actor->Tick(1.f);
	TestEqual(TEXT("back to exploded"), F10->GetRelativeLocation().Z, 2200.0, 0.01);
	Service->SetExploded(false);
	Actor->Tick(1.f);
	TestEqual(TEXT("collapsed again"), F10->GetRelativeLocation().Z, 0.0, 0.01);
	TestEqual(TEXT("floor 59 collapsed"), F59->GetRelativeLocation().Z, 0.0, 0.01);

	// Project load path: an instance saved exploded is restored without animation.
	Inst.bExploded = true;
	ATABuildingActor* Restored = Service->SpawnFromInstance(Inst, false);
	if (TestNotNull(TEXT("restored building"), Restored))
	{
		UTAFloorComponent* R10 = FindFloor(Restored, 0, 10);
		TestTrue(TEXT("restored exploded"), Service->IsExploded());
		TestFalse(TEXT("restore does not animate"), Restored->IsExplodeAnimating());
		TestTrue(TEXT("restored floor 10 in place"), R10 && FMath::IsNearlyEqual(R10->GetRelativeLocation().Z, 2200.0, 0.01));
	}

	// Twin: each tower explodes by its own floor index.
	FTABuildingInstance Twin;
	Twin.Id = FGuid::NewGuid();
	Twin.Spec.Form = ETABuildingForm::Twin;
	Twin.Spec.Floors = 18;
	ATABuildingActor* TwinActor = Service->SpawnFromInstance(Twin, false);
	if (TestNotNull(TEXT("twin"), TwinActor))
	{
		TwinActor->SetExploded(true, false);
		UTAFloorComponent* A5 = FindFloor(TwinActor, 0, 5);
		UTAFloorComponent* B5 = FindFloor(TwinActor, 1, 5);
		TestTrue(TEXT("tower A floor 5"), A5 && FMath::IsNearlyEqual(A5->GetRelativeLocation().Z, 1100.0, 0.01));
		TestTrue(TEXT("tower B floor 5"), B5 && FMath::IsNearlyEqual(B5->GetRelativeLocation().Z, 1100.0, 0.01));
	}

	Service->Clear();
	TestFalse(TEXT("no building -> not exploded"), Service->IsExploded());
	Service->SetExploded(true); // no building: harmless no-op
	TestFalse(TEXT("explode without building is a no-op"), Service->IsExploded());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAHideSurroundingsTest,
	"TwinArchitect.Building.HideSurroundings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAHideSurroundingsTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTABuildingService* Service = World ? World->GetSubsystem<UTABuildingService>() : nullptr;
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("service"), Service) || !TestNotNull(TEXT("geo"), Geo))
	{
		return false;
	}
	// The Layers-panel defaults are set at BeginPlay, which a test map never runs.
	Geo->SetLayerVisible(ETALayer::Buildings3D, true);
	Geo->SetLayerVisible(ETALayer::Landmarks, true);
	Geo->SetLayerVisible(ETALayer::MyComponents, true);
	int32 ViewChanges = 0;
	Service->OnBuildingViewChanged.AddLambda([&ViewChanges]() { ++ViewChanges; });

	TestFalse(TEXT("visible by default"), Service->AreSurroundingsHidden());
	Service->ToggleSurroundingsHidden();
	TestTrue(TEXT("hidden"), Service->AreSurroundingsHidden());
	TestTrue(TEXT("geo override on"), Geo->AreSurroundingsHidden());
	TestEqual(TEXT("one view change"), ViewChanges, 1);
	// A temporary override: the Layers-panel toggles are untouched.
	TestTrue(TEXT("3D buildings toggle unchanged"), Geo->IsLayerVisible(ETALayer::Buildings3D));
	TestTrue(TEXT("landmarks toggle unchanged"), Geo->IsLayerVisible(ETALayer::Landmarks));
	TestTrue(TEXT("my components stay visible"), Geo->IsLayerVisible(ETALayer::MyComponents));

	Service->SetSurroundingsHidden(true); // already hidden
	TestEqual(TEXT("no duplicate event"), ViewChanges, 1);

	// A toggle flipped while hidden wins when the city is shown again.
	Geo->SetLayerVisible(ETALayer::Buildings3D, false);
	Service->SetSurroundingsHidden(false);
	TestFalse(TEXT("shown again"), Service->AreSurroundingsHidden());
	TestFalse(TEXT("3D buildings stay off (panel state)"), Geo->IsLayerVisible(ETALayer::Buildings3D));
	TestTrue(TEXT("landmarks back"), Geo->IsLayerVisible(ETALayer::Landmarks));
	Geo->SetLayerVisible(ETALayer::Buildings3D, true);

	// Cleared on project load.
	Service->SetSurroundingsHidden(true);
	Service->ResetTemporaryViewOverrides();
	TestFalse(TEXT("project load clears the override"), Service->AreSurroundingsHidden());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAExplodePersistenceTest,
	"TwinArchitect.Project.ExplodePersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAExplodePersistenceTest::RunTest(const FString& Parameters)
{
	auto MakeSub = []()
	{
		UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
		UTAProjectSubsystem* Sub = NewObject<UTAProjectSubsystem>(GI);
		Sub->NewProject();
		return Sub;
	};
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Automation") / FGuid::NewGuid().ToString();
	const FString Path = Dir / TEXT("explode.tajson");

	UTAProjectSubsystem* Writer = MakeSub();
	Writer->SetBuildingExploded(true); // no structure yet: no-op
	FTABuildingInstance Inst;
	Inst.Id = FGuid::NewGuid();
	Writer->SetAiStructure(Inst);

	TArray<ETAChangeKind> Kinds;
	Writer->OnProjectChanged.AddLambda([&Kinds](ETAChangeKind K) { Kinds.Add(K); });
	Writer->SetBuildingExploded(true);
	TestTrue(TEXT("stored"), Writer->GetProject().AiStructure.IsSet() && Writer->GetProject().AiStructure->bExploded);
	TestTrue(TEXT("dirty"), Writer->IsDirty());
	// BuildingView, never AiStructure: the building must not respawn on explode.
	TestEqual(TEXT("one change"), Kinds.Num(), 1);
	TestTrue(TEXT("kind is BuildingView"), Kinds.Num() == 1 && Kinds[0] == ETAChangeKind::BuildingView);
	Writer->SetBuildingExploded(true);
	TestEqual(TEXT("unchanged value -> no event"), Kinds.Num(), 1);

	if (!TestTrue(TEXT("save"), Writer->SaveAs(Path)))
	{
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		return false;
	}

	UTAProjectSubsystem* Reader = MakeSub();
	bool bLoadedFired = false;
	bool bLoadedBeforeKinds = false;
	int32 KindsSeen = 0;
	Reader->OnProjectChanged.AddLambda([&KindsSeen](ETAChangeKind) { ++KindsSeen; });
	Reader->OnProjectLoaded.AddLambda([&]() { bLoadedFired = true; bLoadedBeforeKinds = (KindsSeen == 0); });
	TestTrue(TEXT("load"), Reader->Load(Path));
	TestTrue(TEXT("OnProjectLoaded fired"), bLoadedFired);
	TestTrue(TEXT("OnProjectLoaded fires before the per-kind broadcasts"), bLoadedBeforeKinds);
	TestTrue(TEXT("bExploded round-trips"), Reader->GetProject().AiStructure.IsSet() && Reader->GetProject().AiStructure->bExploded);

	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}
