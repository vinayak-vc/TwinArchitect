#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetTree.h"
#include "Engine/World.h"
#include "Environment/TAEnvironmentService.h"
#include "Tests/AutomationEditorCommon.h"
#include "UI/TAHudWidget.h"
#include "UI/TAPanelEnvironment.h"

// BT-46 / card 43: Time of day + Weather sections.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAEnvPanelHelpersTest,
	"TwinArchitect.UI.TimeOfDayHelpers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAEnvPanelHelpersTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("00:00"), UTAPanelTimeOfDay::FormatHHMM(0.f), FString(TEXT("00:00")));
	TestEqual(TEXT("08:00"), UTAPanelTimeOfDay::FormatHHMM(8.f), FString(TEXT("08:00")));
	TestEqual(TEXT("18:30"), UTAPanelTimeOfDay::FormatHHMM(18.5f), FString(TEXT("18:30")));
	TestEqual(TEXT("24:00"), UTAPanelTimeOfDay::FormatHHMM(24.f), FString(TEXT("24:00")));
	TestEqual(TEXT("rounds to the minute"), UTAPanelTimeOfDay::FormatHHMM(13.9999f), FString(TEXT("14:00")));
	TestEqual(TEXT("clamps"), UTAPanelTimeOfDay::FormatHHMM(30.f), FString(TEXT("24:00")));

	TestEqual(TEXT("5-minute snap down"), UTAPanelTimeOfDay::SnapToStep(8.04f), 8.f, 1e-4f);
	TestEqual(TEXT("5-minute snap up"), UTAPanelTimeOfDay::SnapToStep(8.07f), 8.f + 5.f / 60.f, 1e-4f);
	TestEqual(TEXT("snap clamps"), UTAPanelTimeOfDay::SnapToStep(25.f), 24.f);

	ETATimePreset P;
	TestTrue(TEXT("15:00 is Afternoon"), UTAPanelTimeOfDay::PresetForHours(15.f, P) && P == ETATimePreset::Afternoon);
	TestTrue(TEXT("22:00 is Night"), UTAPanelTimeOfDay::PresetForHours(22.f, P) && P == ETATimePreset::Night);
	TestTrue(TEXT("18:30 is Evening"), UTAPanelTimeOfDay::PresetForHours(18.5f, P) && P == ETATimePreset::Evening);
	TestFalse(TEXT("15:05 is no preset"), UTAPanelTimeOfDay::PresetForHours(15.f + 5.f / 60.f, P));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAEnvPanelsTest,
	"TwinArchitect.UI.EnvironmentPanels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAEnvPanelsTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTAEnvironmentService* Env = World ? World->GetSubsystem<UTAEnvironmentService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Env))
	{
		return false;
	}
	Env->EnsureLightingRig();
	Env->SetTimeOfDay(18.5f);
	Env->SetWeather(ETAWeather::Cloudy, true);

	// Restored state is shown when the panels are created (project-load path).
	UTAPanelTimeOfDay* Time = CreateWidget<UTAPanelTimeOfDay>(World, UTAPanelTimeOfDay::StaticClass());
	UTAPanelWeather* Weather = CreateWidget<UTAPanelWeather>(World, UTAPanelWeather::StaticClass());
	if (!TestNotNull(TEXT("time panel"), Time) || !TestNotNull(TEXT("weather panel"), Weather))
	{
		return false;
	}
	// Keep the Slate widgets alive: dropping them runs NativeDestruct, which unbinds from the service.
	TSharedRef<SWidget> TimeSlate = Time->TakeWidget(); // RebuildWidget -> tree + NativeConstruct -> binding
	TSharedRef<SWidget> WeatherSlate = Weather->TakeWidget();
	ETATimePreset P;
	TestEqual(TEXT("restored label"), Time->GetTimeLabel(), FString(TEXT("18:30")));
	TestTrue(TEXT("restored preset Evening"), Time->GetActivePreset(P) && P == ETATimePreset::Evening);
	TestEqual(TEXT("restored weather"), Weather->GetActiveWeather(), ETAWeather::Cloudy);
	TestEqual(TEXT("5 weather tiles"), Weather->GetTileCount(), 5);

	// Preset click: highlighted at once, the clock animates, the slider follows the service events.
	Time->ClickPreset(ETATimePreset::Morning);
	TestTrue(TEXT("Morning lit during the animation"), Time->GetActivePreset(P) && P == ETATimePreset::Morning);
	Env->Tick(0.5f);
	TestTrue(TEXT("still Morning mid-animation"), Time->GetActivePreset(P) && P == ETATimePreset::Morning);
	Env->Tick(1.5f);
	TestEqual(TEXT("slider at 08:00"), Time->GetSliderHours(), 8.f, 1e-3f);
	TestEqual(TEXT("label 08:00"), Time->GetTimeLabel(), FString(TEXT("08:00")));
	TestTrue(TEXT("Morning stays lit"), Time->GetActivePreset(P) && P == ETATimePreset::Morning);

	// Dragging snaps to 5 minutes and deselects the preset...
	Time->DragSliderTo(9.02f);
	TestEqual(TEXT("service time snapped"), Env->GetTimeOfDay(), 9.f, 1e-3f);
	TestEqual(TEXT("label 09:00"), Time->GetTimeLabel(), FString(TEXT("09:00")));
	TestFalse(TEXT("no preset after drag"), Time->GetActivePreset(P));
	// ...unless it lands exactly on a preset time.
	Time->DragSliderTo(22.f);
	TestTrue(TEXT("drag onto 22:00 lights Night"), Time->GetActivePreset(P) && P == ETATimePreset::Night);
	// 00:00 for the dark scene in the video.
	Time->DragSliderTo(0.f);
	TestEqual(TEXT("label 00:00"), Time->GetTimeLabel(), FString(TEXT("00:00")));
	TestTrue(TEXT("dark at 00:00"), Env->GetNightAlpha() > 0.99f);

	// Weather click drives the service (2 s blend) and highlights one tile.
	Weather->ClickWeather(ETAWeather::Rainy);
	TestEqual(TEXT("service rainy"), Env->GetWeather(), ETAWeather::Rainy);
	TestTrue(TEXT("blending"), Env->IsWeatherBlending());
	TestEqual(TEXT("Rainy lit"), Weather->GetActiveWeather(), ETAWeather::Rainy);
	// Changes from elsewhere (console, project load) update the panel through the event.
	Env->SetWeather(ETAWeather::Foggy, true);
	TestEqual(TEXT("Foggy lit from the event"), Weather->GetActiveWeather(), ETAWeather::Foggy);

	// Both sections are mounted in the HUD accordion.
	UTAHudWidget* Hud = CreateWidget<UTAHudWidget>(World, UTAHudWidget::StaticClass());
	if (TestNotNull(TEXT("hud"), Hud))
	{
		TSharedRef<SWidget> HudSlate = Hud->TakeWidget();
		TestNotNull(TEXT("HUD has the Time of day panel"), Hud->GetPanelTimeOfDay());
		TestNotNull(TEXT("HUD has the Weather panel"), Hud->GetPanelWeather());
		if (Hud->GetPanelWeather())
		{
			TestEqual(TEXT("HUD weather panel shows the service state"), Hud->GetPanelWeather()->GetActiveWeather(), ETAWeather::Foggy);
		}
	}
	return true;
}
