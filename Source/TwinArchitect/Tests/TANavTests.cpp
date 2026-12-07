#include "Misc/AutomationTest.h"
#include "Camera/TAMapPawn.h"
#include "UI/TAHudWidget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTANavButtonsTest,
	"TwinArchitect.Feature.NavButtons",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTANavButtonsTest::RunTest(const FString& Parameters)
{
	const FDateTime FixedTime(2026, 12, 4, 10, 30, 45);
	const FString Path = UTAHudWidget::FormatScreenshotPath(TEXT("Doha Tower"), FixedTime);
	TestTrue(TEXT("Screenshot path format"), Path.EndsWith(TEXT("TwinArchitect_Doha_Tower_20261204-103045.png")));

	ATAMapPawn* Pawn = NewObject<ATAMapPawn>();
	TestFalse(TEXT("Starts in orbit mode"), Pawn->IsPedestrianMode());
	Pawn->TogglePedestrianMode();
	TestTrue(TEXT("Toggles to pedestrian mode"), Pawn->IsPedestrianMode());
	Pawn->TogglePedestrianMode();
	TestFalse(TEXT("Toggles back to orbit mode"), Pawn->IsPedestrianMode());
	return true;
}
