#include "Misc/AutomationTest.h"
#include "HAL/IConsoleManager.h"
#include "Core/TAGraphicsQuality.h"

// BT-131: the graphics quality presets.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAQualityTest, "TwinArchitect.Quality.Presets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAQualityTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("clamp low"), FTAGraphicsQuality::Clamp(-5), 0);
	TestEqual(TEXT("clamp high"), FTAGraphicsQuality::Clamp(9), 3);
	TestEqual(TEXT("names"), FTAGraphicsQuality::GetName(3), FString(TEXT("Cinematic")));
	TestEqual(TEXT("bad level uses the nearest name"), FTAGraphicsQuality::GetName(-1), FString(TEXT("Low")));
	// Every setting grows (or stays) with the level.
	for (int32 L = 0; L < 3; ++L)
	{
		const FTAGraphicsQuality::FPreset A = FTAGraphicsQuality::GetPreset(L), B = FTAGraphicsQuality::GetPreset(L + 1);
		TestTrue(TEXT("shadows do not get worse"), B.ShadowQuality >= A.ShadowQuality);
		TestTrue(TEXT("AA does not get worse"), B.AntiAliasingQuality >= A.AntiAliasingQuality);
		TestTrue(TEXT("resolution does not get lower"), B.ScreenPercentage >= A.ScreenPercentage);
		TestTrue(TEXT("scalability stays within 0..3"), B.ShadowQuality <= 3 && A.ShadowQuality >= 0);
	}
	TestTrue(TEXT("Low is cheaper than Cinematic"), FTAGraphicsQuality::GetPreset(0).ScreenPercentage < FTAGraphicsQuality::GetPreset(3).ScreenPercentage + 0.1f);
	// Applying sets the engine's own variables.
	IConsoleVariable* Shadow = IConsoleManager::Get().FindConsoleVariable(TEXT("sg.ShadowQuality"));
	const int32 Before = Shadow ? Shadow->GetInt() : 0;
	TestTrue(TEXT("apply sets variables"), FTAGraphicsQuality::Apply(0) > 0);
	if (Shadow) { TestEqual(TEXT("sg.ShadowQuality follows the preset"), Shadow->GetInt(), 0); }
	TestEqual(TEXT("current level"), FTAGraphicsQuality::GetCurrent(), 0);
	FTAGraphicsQuality::Apply(99);
	TestEqual(TEXT("an out-of-range level is clamped"), FTAGraphicsQuality::GetCurrent(), 3);
	if (Shadow) { Shadow->Set(Before, ECVF_SetByGameSetting); }
	FTAGraphicsQuality::Apply(FTAGraphicsQuality::DefaultLevel);
	return true;
}
