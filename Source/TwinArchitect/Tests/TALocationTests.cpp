#include "Misc/AutomationTest.h"
#include "UI/TAPanelLocation.h"
#include "Camera/TAPlayerController.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTALocationValidationTest,
	"TwinArchitect.Feature.LocationValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTALocationValidationTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Doha valid"), UTAPanelLocation::ValidateLatLon(25.3060, 51.5216));
	TestTrue(TEXT("Bounds valid"), UTAPanelLocation::ValidateLatLon(-90.0, 180.0));
	TestFalse(TEXT("Lat > 90 invalid"), UTAPanelLocation::ValidateLatLon(90.1, 0.0));
	TestFalse(TEXT("Lat < -90 invalid"), UTAPanelLocation::ValidateLatLon(-90.1, 0.0));
	TestFalse(TEXT("Lon > 180 invalid"), UTAPanelLocation::ValidateLatLon(0.0, 180.1));
	TestFalse(TEXT("Lon < -180 invalid"), UTAPanelLocation::ValidateLatLon(0.0, -180.1));

	const FString Toast = UTAPanelLocation::FormatSiteToast(25.31740, 51.53198);
	TestTrue(TEXT("Toast has 5 decimals"), Toast.Contains(TEXT("25.31740, 51.53198")));

	TestTrue(TEXT("0px is click"), ATAPlayerController::IsClickWithoutDrag(FVector2D(100, 100), FVector2D(100, 100)));
	TestTrue(TEXT("4px is click"), ATAPlayerController::IsClickWithoutDrag(FVector2D(100, 100), FVector2D(103, 104)));
	TestFalse(TEXT("6px is drag"), ATAPlayerController::IsClickWithoutDrag(FVector2D(100, 100), FVector2D(106, 100)));
	return true;
}
