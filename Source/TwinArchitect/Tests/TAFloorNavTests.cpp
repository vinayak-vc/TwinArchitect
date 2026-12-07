#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "Building/TABuildingActor.h"
#include "Building/TABuildingService.h"

// BT-130: walking the floors of the default twin building (floor list, step up / down, clamping).

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAFloorNavTest, "TwinArchitect.Building.FloorNavigation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAFloorNavTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTABuildingService* Svc = World ? World->GetSubsystem<UTABuildingService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Svc)) { return false; }
	TestEqual(TEXT("no building: no floors"), Svc->GetFloorCount(0), 0);
	TestEqual(TEXT("no building: stepping does nothing"), Svc->StepFloor(1), 0);

	FTABuildingInstance Inst;
	Inst.Id = FGuid::NewGuid();
	Inst.Spec.Form = ETABuildingForm::Twin;
	Inst.Spec.TowerCount = 2;
	Inst.Spec.Floors = 18;
	if (!TestNotNull(TEXT("twin"), Svc->SpawnFromInstance(Inst, false))) { return false; }
	TestEqual(TEXT("18 floors in tower 0"), Svc->GetFloorCount(0), 18);
	TestTrue(TEXT("tower 1 has floors too (the second tower of a twin is a little lower)"), Svc->GetFloorCount(1) > 8 && Svc->GetFloorCount(1) <= 18);
	TestEqual(TEXT("no tower 2"), Svc->GetFloorCount(2), 0);
	const TArray<FString> Labels = Svc->GetFloorLabels(0);
	TestEqual(TEXT("18 labels"), Labels.Num(), 18);
	TestEqual(TEXT("first label"), Labels[0], FString(TEXT("Floor 1")));
	TestEqual(TEXT("last label"), Labels[17], FString(TEXT("Floor 18")));

	TestEqual(TEXT("up with nothing selected picks floor 1"), Svc->StepFloor(1), 1);
	TestEqual(TEXT("selected floor 1"), Svc->GetSelectedFloor(), 1);
	TestEqual(TEXT("down at the bottom stays on 1"), Svc->StepFloor(-1), 1);
	TestEqual(TEXT("up goes to 2"), Svc->StepFloor(1), 2);
	for (int32 i = 0; i < 40; ++i) { Svc->StepFloor(1); }
	TestEqual(TEXT("up is clamped at the top floor"), Svc->GetSelectedFloor(), 18);
	TestEqual(TEXT("down comes back"), Svc->StepFloor(-1), 17);
	Svc->SelectFloor(1, 9);
	TestEqual(TEXT("stepping keeps the selected tower"), Svc->StepFloor(1), 10);
	TestEqual(TEXT("tower unchanged"), Svc->GetSelectedTower(), 1);
	Svc->ClearFloorSelection();
	TestEqual(TEXT("down with nothing selected picks the top floor"), Svc->StepFloor(-1), 18);
	return true;
}
