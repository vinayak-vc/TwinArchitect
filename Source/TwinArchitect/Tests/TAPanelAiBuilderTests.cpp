#include "Misc/AutomationTest.h"
#include "UI/TAPanelAiBuilder.h"
#include "Blueprint/UserWidget.h"
#include "Building/TABuildingActor.h"
#include "Building/TABuildingService.h"
#include "Building/TAFloorComponent.h"
#include "Components/EditableTextBox.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAPanelAiBuilderTest,
	"TwinArchitect.UI.AiBuilder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAPanelAiBuilderTest::RunTest(const FString& Parameters)
{
	const FString Chip = UTAPanelAiBuilder::FormatResultChip(ETABuildingForm::Twin, 18, 83.4f);
	TestTrue(TEXT("Chip has 18 fl"), Chip.Contains(TEXT("18 fl")));
	TestTrue(TEXT("Chip has 83 m"), Chip.Contains(TEXT("83 m")));

	FString LongStr;
	for (int32 i = 0; i < 1200; ++i) { LongStr.AppendChar(TEXT('a')); }
	TestEqual(TEXT("Prompt clamped to 1000"), UTAPanelAiBuilder::ClampPromptText(LongStr).Len(), 1000);

	UTAPanelAiBuilder* Bare = NewObject<UTAPanelAiBuilder>();
	Bare->SelectForm(ETABuildingForm::Twin);
	TestEqual(TEXT("Selected form updated"), Bare->GetSelectedForm(), ETABuildingForm::Twin);
	return true;
}

namespace TAFloorSyncTestUtil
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

	static float Data(const UTAFloorComponent* C, int32 Index)
	{
		const TArray<float>& D = C->GetCustomPrimitiveData().Data;
		return D.IsValidIndex(Index) ? D[Index] : 0.f;
	}
}

// BT-6: floor selection ↔ FLOOR field sync with a real widget tree and a spawned twin, plus the highlight slots.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAFloorSelectionSyncTest,
	"TwinArchitect.Building.FloorSelectionSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAFloorSelectionSyncTest::RunTest(const FString& Parameters)
{
	using namespace TAFloorSyncTestUtil;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTABuildingService* Service = World ? World->GetSubsystem<UTABuildingService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Service)) { return false; }

	FTABuildingInstance Inst;
	Inst.Id = FGuid::NewGuid();
	Inst.Spec.Form = ETABuildingForm::Twin;
	Inst.Spec.TowerCount = 2;
	Inst.Spec.Floors = 18;
	ATABuildingActor* Actor = Service->SpawnFromInstance(Inst, false);
	if (!TestNotNull(TEXT("twin spawned"), Actor)) { return false; }

	// --- Highlight slots: SelectFloor is 1-based and lights exactly FloorIndex n-1 ---
	Service->SelectFloor(0, 3);
	UTAFloorComponent* F2 = FindFloor(Actor, 0, 2);
	UTAFloorComponent* F3 = FindFloor(Actor, 0, 3);
	UTAFloorComponent* F0 = FindFloor(Actor, 0, 0);
	if (!TestNotNull(TEXT("floor idx 2"), F2) || !TestNotNull(TEXT("floor idx 3"), F3) || !TestNotNull(TEXT("floor idx 0"), F0)) { return false; }
	TestEqual(TEXT("(0,3) lights FloorIndex 2"), Data(F2, UTAFloorComponent::SelectedDataIndex), 1.f);
	TestEqual(TEXT("(0,3) does not light FloorIndex 3"), Data(F3, UTAFloorComponent::SelectedDataIndex), 0.f);
	int32 Lit = 0;
	for (UTAFloorComponent* C : Actor->GetFloorComponents()) { if (C && Data(C, UTAFloorComponent::SelectedDataIndex) > 0.5f) { ++Lit; } }
	TestEqual(TEXT("exactly one floor lit"), Lit, 1);
	Service->SelectFloor(0, 1);
	TestEqual(TEXT("(0,1) lights FloorIndex 0"), Data(F0, UTAFloorComponent::SelectedDataIndex), 1.f);
	TestEqual(TEXT("(0,1) clears FloorIndex 2"), Data(F2, UTAFloorComponent::SelectedDataIndex), 0.f);

	// Hover on/off over the SELECTED floor must not clear the selection.
	F0->SetHoveredHighlight(true);
	TestEqual(TEXT("hover sets slot 1"), Data(F0, UTAFloorComponent::HoveredDataIndex), 1.f);
	F0->SetHoveredHighlight(false);
	TestEqual(TEXT("unhover clears slot 1"), Data(F0, UTAFloorComponent::HoveredDataIndex), 0.f);
	TestEqual(TEXT("selection survives hover"), Data(F0, UTAFloorComponent::SelectedDataIndex), 1.f);

	// --- Panel with a real widget tree, bound to the service ---
	UTAPanelAiBuilder* Panel = CreateWidget<UTAPanelAiBuilder>(World, UTAPanelAiBuilder::StaticClass());
	if (!TestNotNull(TEXT("panel"), Panel)) { return false; }
	TSharedRef<SWidget> Keep = Panel->TakeWidget();
	if (!TestNotNull(TEXT("floor field"), Panel->GetFloorInput()) || !TestNotNull(TEXT("floor label"), Panel->GetFloorLabelText()))
	{
		return false;
	}

	Service->SelectFloor(1, 5);
	TestEqual(TEXT("field shows 5"), Panel->GetFloorInput()->GetText().ToString(), FString(TEXT("5")));
	TestEqual(TEXT("label shows Tower B · Floor 5"), Panel->GetFloorLabelText()->GetText().ToString(), FString(TEXT("Tower B · Floor 5")));

	// Commit "7" through the field's real delegate.
	Panel->GetFloorInput()->SetText(FText::FromString(TEXT("7")));
	Panel->GetFloorInput()->OnTextCommitted.Broadcast(FText::FromString(TEXT("7")), ETextCommit::OnEnter);
	TestEqual(TEXT("commit 7 keeps tower B"), Service->GetSelectedTower(), 1);
	TestEqual(TEXT("commit 7 selects floor 7"), Service->GetSelectedFloor(), 7);
	UTAFloorComponent* B6 = FindFloor(Actor, 1, 6);
	if (TestNotNull(TEXT("tower B idx 6"), B6))
	{
		TestEqual(TEXT("tower B FloorIndex 6 lit"), Data(B6, UTAFloorComponent::SelectedDataIndex), 1.f);
	}

	Service->SelectFloor(0, 2);
	TestEqual(TEXT("label follows tower A"), Panel->GetFloorLabelText()->GetText().ToString(), FString(TEXT("Tower A · Floor 2")));

	Panel->RemoveFromParent();
	Actor->Destroy();
	return true;
}
