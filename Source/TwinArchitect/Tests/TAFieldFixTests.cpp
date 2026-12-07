#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetTree.h"
#include "Camera/TAMapPawn.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "UI/TAColorPickerWidget.h"
#include "UI/TADashboardPanelWidget.h"
#include "UI/TAPanelEnvironment.h"

// Fixes from the owner's 2026-12-05 03:26 recording: a click never pans the map, Time of day / Weather tiles fit their panel.
// (The MailSocket reply polling fix was replaced by the app gateway: TwinArchitect.AI.AppGatewayFrames.)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAFieldFixPanThresholdTest, "TwinArchitect.Fix.PanThreshold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAFieldFixPanThresholdTest::RunTest(const FString& Parameters)
{
	const FVector2D Press(400.0, 300.0);
	TestFalse(TEXT("no movement is not a drag"), ATAMapPawn::HasDraggedPastThreshold(Press, Press));
	TestFalse(TEXT("2 px of jitter is not a drag"), ATAMapPawn::HasDraggedPastThreshold(Press, Press + FVector2D(2.0, 1.0)));
	TestFalse(TEXT("5 px is not a drag"), ATAMapPawn::HasDraggedPastThreshold(Press, Press + FVector2D(5.0, 0.0)));
	TestTrue(TEXT("6 px is a drag"), ATAMapPawn::HasDraggedPastThreshold(Press, Press + FVector2D(6.0, 0.0)));
	TestTrue(TEXT("a diagonal 5 x 5 px (7.1) is a drag"), ATAMapPawn::HasDraggedPastThreshold(Press, Press + FVector2D(5.0, 5.0)));
	TestTrue(TEXT("a long drag is a drag"), ATAMapPawn::HasDraggedPastThreshold(Press, Press + FVector2D(-120.0, 80.0)));
	TestTrue(TEXT("the pan threshold is the same size as the click threshold used for placing (5-6 px)"), ATAMapPawn::PanDragThresholdPx >= 5.f && ATAMapPawn::PanDragThresholdPx <= 8.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAFieldFixTileGridTest, "TwinArchitect.Fix.EnvironmentTileGrids",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAFieldFixTileGridTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTAPanelTimeOfDay* Time = CreateWidget<UTAPanelTimeOfDay>(World, UTAPanelTimeOfDay::StaticClass());
	UTAPanelWeather* Weather = CreateWidget<UTAPanelWeather>(World, UTAPanelWeather::StaticClass());
	if (!TestTrue(TEXT("panels"), Time && Weather)) { return false; }
	TSharedRef<SWidget> KeepA = Time->TakeWidget();
	TSharedRef<SWidget> KeepB = Weather->TakeWidget();

	auto MaxColumn = [](UWidgetTree* Tree, int32& OutTiles)
	{
		int32 MaxCol = -1;
		OutTiles = 0;
		Tree->ForEachWidget([&](UWidget* W)
		{
			if (const UUniformGridSlot* GS = Cast<UUniformGridSlot>(W->Slot))
			{
				++OutTiles;
				MaxCol = FMath::Max(MaxCol, GS->GetColumn());
			}
		});
		return MaxCol;
	};
	int32 TimeTiles = 0, WeatherTiles = 0;
	TestEqual(TEXT("Time of day has 2 columns (4 columns of tiles overlapped in a 300 px panel)"), MaxColumn(Time->WidgetTree, TimeTiles) + 1, 2);
	TestEqual(TEXT("Time of day has 4 tiles"), TimeTiles, 4);
	TestEqual(TEXT("Weather has 2 columns"), MaxColumn(Weather->WidgetTree, WeatherTiles) + 1, 2);
	TestEqual(TEXT("Weather has 5 tiles"), WeatherTiles, 5);

	// The dashboard rows have room for their values next to the bars.
	const float Need = 72.f + 4.f + UTADashboardPanelWidget::BarMaxWidth + 8.f + 110.f + 24.f + 16.f; // label + gaps + bar + value + card padding + scrollbar
	TestTrue(*FString::Printf(TEXT("dashboard panel (%.0f) fits label + bar + value (%.0f)"), UTADashboardPanelWidget::PanelWidth, Need), UTADashboardPanelWidget::PanelWidth >= Need);
	return true;
}

// "The colour picker did not open at all": its widget tree was built after the Slate widget had been made from an empty tree.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAFieldFixColourPickerTreeTest, "TwinArchitect.Fix.ColourPickerTreeBeforeSlate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAFieldFixColourPickerTreeTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTAColorPickerWidget* Picker = CreateWidget<UTAColorPickerWidget>(World, UTAColorPickerWidget::StaticClass());
	if (!TestNotNull(TEXT("picker"), Picker)) { return false; }
	TestTrue(TEXT("a fresh picker has no tree yet"), Picker->WidgetTree && Picker->WidgetTree->RootWidget == nullptr);
	// UMG calls RebuildWidget to make the Slate widget: the tree has to exist by the time it returns.
	TSharedPtr<SWidget> Slate = Picker->RebuildWidget();
	TestNotNull(TEXT("the tree exists as soon as the Slate widget is made"), Picker->WidgetTree->RootWidget.Get());
	TestTrue(TEXT("the Slate widget is not the empty placeholder (it has children)"), Slate.IsValid() && Slate->GetChildren() && Slate->GetChildren()->Num() > 0);
	// Opening shows it with the colour in place.
	Picker->OpenFor(FLinearColor(0.2f, 0.4f, 0.6f), [](const FLinearColor&) {});
	TestTrue(TEXT("opened = visible"), Picker->GetVisibility() == ESlateVisibility::Visible);
	// Let go of everything that points at the world so the next test can build its own (the world leak check is strict).
	Picker->ClosePicker();
	Picker->ReleaseSlateResources(true);
	Slate.Reset();
	return true;
}
