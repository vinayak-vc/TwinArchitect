#include "Misc/AutomationTest.h"
#include "Components/TAComponentService.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "UI/TAContextBar.h"

// BT-137: the context bar next to a selected component.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAContextBarRulesTest, "TwinArchitect.ContextBar.Rules", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAContextBarRulesTest::RunTest(const FString& Parameters)
{
	// Which actions each type gets.
	const ETAComponentType Types[] = { ETAComponentType::Building, ETAComponentType::Road, ETAComponentType::Waterway, ETAComponentType::Pedestrian, ETAComponentType::GardenPark,
		ETAComponentType::Plaza, ETAComponentType::Trees, ETAComponentType::Vehicles, ETAComponentType::PoiSigns, ETAComponentType::StreetLight, ETAComponentType::Model };
	for (const ETAComponentType T : Types)
	{
		const TArray<ETAContextAction> A = FTAContextBar::ActionsFor(T);
		TestTrue(TEXT("every type can move, rotate and be deleted"), A.Contains(ETAContextAction::Move) && A.Contains(ETAContextAction::Rotate) && A.Contains(ETAContextAction::Delete));
		TestEqual(TEXT("Move comes first, Delete last"), A[0] == ETAContextAction::Move && A.Last() == ETAContextAction::Delete, true);
		const bool bModel = T == ETAComponentType::Model;
		TestEqual(TEXT("only a model scales"), A.Contains(ETAContextAction::ScaleUp) && A.Contains(ETAContextAction::ScaleDown), bModel);
		TestEqual(TEXT("only a non-model has a colour"), A.Contains(ETAContextAction::Colour), !bModel);
	}
	for (int32 I = 0; I < 6; ++I)
	{
		const FTAContextBar::FEntry& E = FTAContextBar::EntryFor(static_cast<ETAContextAction>(I));
		TestTrue(TEXT("each entry has a label and a tooltip"), !E.Label.IsEmpty() && !E.Tooltip.IsEmpty());
		TestTrue(TEXT("and the entry matches its action"), E.Action == static_cast<ETAContextAction>(I));
	}

	// Model scale steps stay inside the limits and are reversible within a step.
	TestTrue(TEXT("up is bigger"), FTAContextBar::StepScale(1.f, true) > 1.f);
	TestTrue(TEXT("down is smaller"), FTAContextBar::StepScale(1.f, false) < 1.f);
	TestTrue(TEXT("up then down returns"), FMath::IsNearlyEqual(FTAContextBar::StepScale(FTAContextBar::StepScale(2.f, true), false), 2.f, 1e-4f));
	TestEqual(TEXT("never above the maximum"), FTAContextBar::StepScale(UTAComponentService::MaxModelScale, true), UTAComponentService::MaxModelScale);
	TestEqual(TEXT("never below the minimum"), FTAContextBar::StepScale(UTAComponentService::MinModelScale, false), UTAComponentService::MinModelScale);
	TestTrue(TEXT("a bad scale (0, negative, NaN) is treated as 1"), FTAContextBar::StepScale(0.f, true) > 1.f && FTAContextBar::StepScale(-3.f, true) > 1.f
		&& FTAContextBar::StepScale(std::numeric_limits<float>::quiet_NaN(), true) > 1.f);

	// The bar stays on screen and clear of the left panel, the top bar and the guide bar.
	const FVector2D Viewport(1920.0, 1080.0), Bar(450.0, 44.0);
	const FVector2D Mid = FTAContextBar::ClampPosition(FVector2D(960.0, 500.0), Bar, Viewport);
	TestTrue(TEXT("centred over the anchor and above it"), FMath::IsNearlyEqual(Mid.X, 960.0 - 225.0, 0.01) && Mid.Y < 500.0);
	const FVector2D Left = FTAContextBar::ClampPosition(FVector2D(0.0, 500.0), Bar, Viewport);
	TestTrue(TEXT("not over the left panel"), Left.X >= FTAContextBar::LeftReserve);
	const FVector2D Right = FTAContextBar::ClampPosition(FVector2D(5000.0, 500.0), Bar, Viewport);
	TestTrue(TEXT("not past the right edge"), Right.X + Bar.X <= Viewport.X);
	const FVector2D Top = FTAContextBar::ClampPosition(FVector2D(960.0, -300.0), Bar, Viewport);
	TestTrue(TEXT("not under the top bar"), Top.Y >= FTAContextBar::TopReserve);
	const FVector2D Bottom = FTAContextBar::ClampPosition(FVector2D(960.0, 5000.0), Bar, Viewport);
	TestTrue(TEXT("not over the guide bar"), Bottom.Y + Bar.Y <= Viewport.Y - FTAContextBar::BottomReserve + 0.01);
	const FVector2D Tiny = FTAContextBar::ClampPosition(FVector2D(100.0, 100.0), Bar, FVector2D(300.0, 200.0));
	TestTrue(TEXT("a tiny window does not produce NaN or negative sizes"), FMath::IsFinite(Tiny.X) && FMath::IsFinite(Tiny.Y));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAContextBarWidgetTest, "TwinArchitect.ContextBar.Widget", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAContextBarWidgetTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTAContextBar* Bar = CreateWidget<UTAContextBar>(World, UTAContextBar::StaticClass());
	if (!TestNotNull(TEXT("bar"), Bar)) { return false; }
	Bar->SetContextWorld(World);
	FTAContextSelection Sel;
	bool bHidden = false;
	TArray<ETAContextAction> Pressed;
	Bar->SelectionProvider = [&Sel]() { return Sel; };
	Bar->ShouldHide = [&bHidden]() { return bHidden; };
	Bar->OnAction = [&Pressed](ETAContextAction A) { Pressed.Add(A); };
	Bar->TakeWidget();

	Bar->Refresh();
	TestFalse(TEXT("hidden with nothing selected"), Bar->IsBarShown());
	Sel.bSelected = true; Sel.Type = ETAComponentType::Trees; Sel.ScreenAnchor = FVector2D(800.0, 400.0);
	Bar->Refresh();
	TestTrue(TEXT("shown when something is selected"), Bar->IsBarShown());
	TestEqual(TEXT("a tree has Move, Rotate, Colour, Delete"), Bar->GetActionsShown().Num(), 4);
	const FVector2D PosA = Bar->GetPosition();
	Sel.ScreenAnchor = FVector2D(1000.0, 500.0);
	Bar->Refresh();
	TestTrue(TEXT("the bar follows the selection on screen"), Bar->GetPosition() != PosA);
	Sel.Type = ETAComponentType::Model;
	Bar->Refresh();
	TestEqual(TEXT("a model has Move, Rotate, Smaller, Bigger, Delete (no colour)"), Bar->GetActionsShown().Num(), 5);
	TestTrue(TEXT("and the buttons were rebuilt for it"), Bar->GetActionsShown().Contains(ETAContextAction::ScaleUp) && !Bar->GetActionsShown().Contains(ETAContextAction::Colour));
	Bar->Press(ETAContextAction::ScaleUp);
	Bar->Press(ETAContextAction::Delete);
	TestEqual(TEXT("pressing reaches the owner's callback"), Pressed.Num(), 2);
	Sel.bBusy = true;
	Bar->Refresh();
	TestFalse(TEXT("steps aside while a Move / Rotate preview runs"), Bar->IsBarShown());
	Sel.bBusy = false;
	bHidden = true;
	Bar->Refresh();
	TestFalse(TEXT("hidden in showcase mode"), Bar->IsBarShown());
	bHidden = false;
	Bar->Refresh();
	TestTrue(TEXT("and back"), Bar->IsBarShown());
	Sel.bSelected = false;
	Bar->Refresh();
	TestFalse(TEXT("hidden when the selection is cleared (Esc or an empty click)"), Bar->IsBarShown());
	return true;
}
