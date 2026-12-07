#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "UI/TAGuideBar.h"

// BT-132: the guided toolbar, the status line and the first-run tour.

namespace TAGuideTestsPrivate
{
	/** The tour flag lives in the user's ini: tests save it and put it back. */
	struct FTourFlagGuard
	{
		bool bWas = FTATourState::IsDone();
		~FTourFlagGuard() { FTATourState::SetDone(bWas); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGuideTablesTest, "TwinArchitect.Guide.Tables", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAGuideTablesTest::RunTest(const FString& Parameters)
{
	const TArray<FTAGuide::FEntry>& E = FTAGuide::Entries();
	TestEqual(TEXT("five buttons: Build, Add, Look, Time and weather, Share"), E.Num(), 5);
	TSet<FString> Labels;
	for (const FTAGuide::FEntry& Entry : E)
	{
		TestFalse(TEXT("a label"), Entry.Label.IsEmpty());
		TestFalse(TEXT("a caption in plain words"), Entry.Caption.IsEmpty());
		TestFalse(TEXT("a tooltip"), Entry.Tooltip.IsEmpty());
		TestFalse(TEXT("labels are unique"), Labels.Contains(Entry.Label));
		Labels.Add(Entry.Label);
	}
	TestEqual(TEXT("Build opens the AI builder"), FTAGuide::SectionFor(ETAGuideAction::Build), ETAAccordionSection::AiBuilder);
	TestEqual(TEXT("Add opens Components"), FTAGuide::SectionFor(ETAGuideAction::Add), ETAAccordionSection::Components);
	TestEqual(TEXT("Look opens the facade section"), FTAGuide::SectionFor(ETAGuideAction::Look), ETAAccordionSection::FacadeMaterial);
	TestEqual(TEXT("Time and weather opens Time of day"), FTAGuide::SectionFor(ETAGuideAction::TimeWeather), ETAAccordionSection::TimeOfDay);
	TestEqual(TEXT("Share opens no section (it captures the view)"), FTAGuide::SectionFor(ETAGuideAction::Share), ETAAccordionSection::None);
	TestEqual(TEXT("the tour has the four steps of the card"), FTAGuide::TourSteps().Num(), 4);
	for (const FTAGuide::FTourStep& Step : FTAGuide::TourSteps())
	{
		TestFalse(TEXT("a step has a title"), Step.Title.IsEmpty());
		TestTrue(TEXT("a step explains itself in a sentence"), Step.Text.Len() > 30);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTATourStateTest, "TwinArchitect.Guide.TourState", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTATourStateTest::RunTest(const FString& Parameters)
{
	FTATourState T;
	TestFalse(TEXT("idle before it starts"), T.IsActive());
	T.Next();
	TestFalse(TEXT("Next does nothing while idle"), T.IsActive() || T.IsFinished());
	T.Start();
	TestTrue(TEXT("active"), T.IsActive());
	TestEqual(TEXT("step 1"), T.GetIndex(), 0);
	T.Back();
	TestEqual(TEXT("Back stops at step 1"), T.GetIndex(), 0);
	T.Next(); T.Next();
	TestEqual(TEXT("step 3"), T.GetIndex(), 2);
	T.Back();
	TestEqual(TEXT("Back goes to step 2"), T.GetIndex(), 1);
	T.Next(); T.Next();
	TestEqual(TEXT("step 4 is the last"), T.GetIndex(), 3);
	T.Next();
	TestFalse(TEXT("Next after the last step ends the tour"), T.IsActive());
	TestTrue(TEXT("and it counts as finished"), T.IsFinished());
	T.Start();
	TestTrue(TEXT("it can be started again (Show again)"), T.IsActive() && T.GetIndex() == 0 && !T.IsFinished());
	T.Skip();
	TestFalse(TEXT("Skip closes it"), T.IsActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGuideWidgetsTest, "TwinArchitect.Guide.Widgets", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAGuideWidgetsTest::RunTest(const FString& Parameters)
{
	TAGuideTestsPrivate::FTourFlagGuard Guard;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }

	UTAGuideBar* Bar = CreateWidget<UTAGuideBar>(World, UTAGuideBar::StaticClass());
	if (!TestNotNull(TEXT("bar"), Bar)) { return false; }
	Bar->SetContextWorld(World);
	TArray<ETAGuideAction> Pressed;
	FTAHintState State;
	Bar->OnAction = [&Pressed](ETAGuideAction A) { Pressed.Add(A); };
	Bar->StateProvider = [&State]() { return State; };
	bool bHidden = false;
	Bar->ShouldHide = [&bHidden]() { return bHidden; };
	Bar->TakeWidget();
	TestEqual(TEXT("five buttons built"), Bar->GetButtonCount(), 5);
	TestFalse(TEXT("the status line is never empty"), Bar->GetHint().IsEmpty());
	const FString Idle = Bar->GetHint();
	State.bDrawing = true;
	Bar->RefreshHint();
	TestTrue(TEXT("the status line follows the state (drawing)"), Bar->GetHint() != Idle && Bar->GetHint().Contains(TEXT("Enter")));
	State.bDrawing = false;
	Bar->RefreshHint();
	TestEqual(TEXT("and returns to the idle hint"), Bar->GetHint(), Idle);
	Bar->Press(ETAGuideAction::Look);
	Bar->Press(ETAGuideAction::Share);
	TestEqual(TEXT("pressing reaches the owner's callback"), Pressed.Num(), 2);
	TestTrue(TEXT("with the right actions"), Pressed[0] == ETAGuideAction::Look && Pressed[1] == ETAGuideAction::Share);
	// The bar can be hidden and brought back (without touching the user's saved choice here).
	Bar->SetCollapsed(true, false);
	TestTrue(TEXT("collapsed"), Bar->IsCollapsed());
	Bar->Press(ETAGuideAction::Look);
	TestEqual(TEXT("the buttons still work through code while hidden"), Pressed.Last(), ETAGuideAction::Look);
	Bar->SetCollapsed(false, false);
	TestFalse(TEXT("expanded again"), Bar->IsCollapsed());
	Bar->SetCollapsed(false, false);
	TestFalse(TEXT("setting the same state twice is harmless"), Bar->IsCollapsed());
	bHidden = true;
	Bar->RefreshHint();
	TestEqual(TEXT("the bar hides in showcase mode"), Bar->GetVisibility(), ESlateVisibility::Collapsed);
	bHidden = false;
	Bar->RefreshHint();
	TestTrue(TEXT("and comes back"), Bar->GetVisibility() != ESlateVisibility::Collapsed);

	UTATourOverlay* Tour = CreateWidget<UTATourOverlay>(World, UTATourOverlay::StaticClass());
	if (!TestNotNull(TEXT("tour"), Tour)) { return false; }
	Tour->SetContextWorld(World);
	Tour->TakeWidget();
	FTATourState::SetDone(false);
	TestFalse(TEXT("hidden until started"), Tour->IsShowing());
	int32 Closed = 0;
	Tour->OnClosed = [&Closed]() { ++Closed; };
	Tour->StartTour();
	TestTrue(TEXT("showing"), Tour->IsShowing());
	TestEqual(TEXT("step 1 is Pick a place"), Tour->GetTitleShown(), FString(TEXT("Pick a place")));
	Tour->NextStep();
	TestEqual(TEXT("step 2"), Tour->GetStepIndex(), 1);
	Tour->BackStep();
	TestEqual(TEXT("back to step 1"), Tour->GetStepIndex(), 0);
	Tour->NextStep(); Tour->NextStep(); Tour->NextStep();
	TestEqual(TEXT("step 4"), Tour->GetStepIndex(), 3);
	TestFalse(TEXT("not marked seen before the end"), FTATourState::IsDone());
	Tour->NextStep();
	TestFalse(TEXT("finishing hides it"), Tour->IsShowing());
	TestTrue(TEXT("and remembers it was seen"), FTATourState::IsDone());
	TestEqual(TEXT("the owner is told once"), Closed, 1);
	FTATourState::SetDone(false);
	Tour->StartTour();
	Tour->SkipTour();
	TestFalse(TEXT("Skip hides it"), Tour->IsShowing());
	TestTrue(TEXT("and also remembers (no nagging)"), FTATourState::IsDone());
	TestEqual(TEXT("the owner is told again"), Closed, 2);
	return true;
}
