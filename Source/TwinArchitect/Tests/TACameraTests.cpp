#include "Misc/AutomationTest.h"
#include "Camera/TAMapPawn.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTACameraClampTest,
	"TwinArchitect.Camera.ClampAndZoom",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTACameraClampTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Pitch min clamp"), ATAMapPawn::ClampPitch(-120.f), -89.f);
	TestEqual(TEXT("Pitch max clamp"), ATAMapPawn::ClampPitch(10.f), -5.f);
	TestEqual(TEXT("Pitch mid"), ATAMapPawn::ClampPitch(-35.f), -35.f);

	TestEqual(TEXT("Distance min clamp"), ATAMapPawn::ClampDistance(5.f), 20.f);
	TestEqual(TEXT("Distance max clamp"), ATAMapPawn::ClampDistance(100000.f), 50000.f);

	TestTrue(TEXT("ZoomStep in reduces 30%"), FMath::IsNearlyEqual(ATAMapPawn::ComputeZoomStepDistance(1000.f, 1), 700.f, 0.1f));
	TestTrue(TEXT("ZoomStep out increases 30%"), FMath::IsNearlyEqual(ATAMapPawn::ComputeZoomStepDistance(1000.f, -1), 1300.f, 0.1f));

	TestTrue(TEXT("EaseInOutCubic(0)"), FMath::IsNearlyEqual(ATAMapPawn::EaseInOutCubic(0.f), 0.f, 1e-4f));
	TestTrue(TEXT("EaseInOutCubic(0.5)"), FMath::IsNearlyEqual(ATAMapPawn::EaseInOutCubic(0.5f), 0.5f, 1e-4f));
	TestTrue(TEXT("EaseInOutCubic(1)"), FMath::IsNearlyEqual(ATAMapPawn::EaseInOutCubic(1.f), 1.f, 1e-4f));
	return true;
}
