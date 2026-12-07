#include "Misc/AutomationTest.h"
#include "AI/TAStaticTwinProvider.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/VerticalBox.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "UI/TAChatPanelWidget.h"

// BT-51: with no AI configured, sending shows the no-config row (one Settings button, one
// "Build the default twin" button) and the button builds the static twin spec.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAChatPanelNoConfigTest,
	"TwinArchitect.Chat.PanelNoConfigBuildsDefaultTwin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAChatPanelNoConfigTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }

	UTAChatPanelWidget* Panel = CreateWidget<UTAChatPanelWidget>(World, UTAChatPanelWidget::StaticClass());
	if (!TestNotNull(TEXT("panel"), Panel)) { return false; }
	TSharedRef<SWidget> Keep = Panel->TakeWidget();

	// No-config row holds each button exactly once.
	UVerticalBox* Row = Cast<UVerticalBox>(Panel->WidgetTree->FindWidget(TEXT("ChatNoConfig")));
	if (!TestNotNull(TEXT("no-config row"), Row)) { return false; }
	int32 SettingsCount = 0;
	int32 DefaultCount = 0;
	for (UWidget* Child : Row->GetAllChildren())
	{
		if (Child && Child->GetFName() == TEXT("ChatOpenSettings")) { ++SettingsCount; }
		if (Child && Child->GetFName() == TEXT("ChatBuildDefaultTwin")) { ++DefaultCount; }
	}
	TestEqual(TEXT("Settings button added once"), SettingsCount, 1);
	TestEqual(TEXT("Build default twin button added once"), DefaultCount, 1);
	TestEqual(TEXT("row has text + 2 buttons"), Row->GetChildrenCount(), 3);

	// The editor test world has no game instance -> no secrets -> no backend.
	TestFalse(TEXT("row hidden before sending"), Panel->IsNoConfigVisible());
	Panel->SendUserMessage(TEXT("hello"));
	TestTrue(TEXT("no-config row shown"), Panel->IsNoConfigVisible());

	// Click "Build the default twin" through the button's real delegate.
	UButton* BuildBtn = Cast<UButton>(Panel->WidgetTree->FindWidget(TEXT("ChatBuildDefaultTwin")));
	if (!TestNotNull(TEXT("build default button"), BuildBtn)) { return false; }
	BuildBtn->OnClicked.Broadcast();

	const TOptional<FTABuildingInstance>& Built = Panel->GetLastDefaultTwin();
	if (TestTrue(TEXT("default twin requested"), Built.IsSet()))
	{
		const FTABuildingSpec Expected = UTAStaticTwinProvider::GetFixedSpec();
		TestEqual(TEXT("static form"), Built->Spec.Form, Expected.Form);
		TestEqual(TEXT("static 18 floors"), Built->Spec.Floors, Expected.Floors);
		TestEqual(TEXT("static towers"), Built->Spec.TowerCount, Expected.TowerCount);
		TestTrue(TEXT("fresh id"), Built->Id.IsValid());
	}
	TestFalse(TEXT("row hidden after build"), Panel->IsNoConfigVisible());
	const TArray<FTAChatTurn>& History = Panel->GetHistory();
	if (TestEqual(TEXT("user turn + assistant note"), History.Num(), 2))
	{
		TestFalse(TEXT("note is assistant"), History[1].bUser);
		TestTrue(TEXT("note mentions 18-storey"), History[1].Text.Contains(TEXT("18-storey")));
	}

	const FTABuildingInstance Pure = UTAChatPanelWidget::MakeDefaultTwinInstance(FTAGeoPoint());
	TestEqual(TEXT("pure helper uses static spec"), Pure.Spec.Floors, 18);
	Panel->RemoveFromParent();
	return true;
}
