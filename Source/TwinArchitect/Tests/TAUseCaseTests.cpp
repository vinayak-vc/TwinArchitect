#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Twin/TASensorPinActor.h"
#include "Twin/TAUseCaseFlow.h"
#include "Twin/TAUseCaseService.h"
#include "UI/TAStepCardWidget.h"

// BT-70 / BT-71 / BT-73: the flood use-case wizard - showcase sensors, live values, the watch meter, step gating, saved state, pins and the card.

namespace TAUseCaseTestsPrivate
{
	static TArray<FTAWizardSensor> Showcase()
	{
		FTATwinDataset Data;
		FString Error;
		FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), Data, Error);
		return FTALiveFeed::PickShowcase(FTASensorRegistry::MakeDefault(Data));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAUseCaseShowcaseTest, "TwinArchitect.UseCase.ShowcaseSensors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAUseCaseShowcaseTest::RunTest(const FString& Parameters)
{
	using namespace TAUseCaseTestsPrivate;
	const TArray<FTAWizardSensor> S = Showcase();
	if (!TestEqual(TEXT("five sensors"), S.Num(), FTALiveFeed::ShowcaseCount)) { return false; }
	TSet<FString> Ids;
	for (const FTAWizardSensor& W : S) { Ids.Add(W.Id); TestFalse(TEXT("a name"), W.Name.IsEmpty()); TestFalse(TEXT("a unit"), W.Unit.IsEmpty()); TestFalse(TEXT("an objective phrase"), W.ObjectivePhrase.IsEmpty()); }
	TestEqual(TEXT("unique ids"), Ids.Num(), 5);
	for (int32 i = 0; i < 3; ++i)
	{
		TestTrue(TEXT("the first three are water-level sensors named after a real place"), S[i].Type == ETASensorType::WaterLevel && S[i].Name.StartsWith(TEXT("Water level @ ")) && S[i].Unit == TEXT("cm"));
	}
	TestTrue(TEXT("then two rain gauges"), S[3].Type == ETASensorType::RainGauge && S[4].Type == ETASensorType::RainGauge && S[3].Unit == TEXT("mm/h"));
	TestTrue(TEXT("sensor colours differ by type"), S[0].Colour != S[3].Colour);
	const TArray<FTAWizardSensor> Again = Showcase();
	TestEqual(TEXT("the same picks every time"), Again[0].Id, S[0].Id);
	TestEqual(TEXT("an empty registry gives none"), FTALiveFeed::PickShowcase(FTASensorRegistry()).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAUseCaseLiveFeedTest, "TwinArchitect.UseCase.LiveFeed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAUseCaseLiveFeedTest::RunTest(const FString& Parameters)
{
	const FTAScenario Storm = FTAScenarios::MakeDohaFlashFlood();
	TestEqual(TEXT("the dry base level"), FTALiveFeed::WaterLevelCm(Storm, 0.f, 0.f), 6.f);
	TestEqual(TEXT("negative time is the base"), FTALiveFeed::WaterLevelCm(Storm, -5.f, 0.f), 6.f);
	TestEqual(TEXT("a sensor's bias is added"), FTALiveFeed::WaterLevelCm(Storm, 0.f, 3.f), 9.f);
	TestEqual(TEXT("not a number is the base"), FTALiveFeed::WaterLevelCm(Storm, NAN, 0.f), 6.f);
	TestTrue(TEXT("at the wizard's start the level is still within half a cm of the base (a little drizzle)"), FTALiveFeed::WaterLevelCm(Storm, FTALiveFeed::StartMinute, 0.f) < 6.5f);
	float Prev = 0.f;
	for (float T = 0.f; T <= 70.f; T += 5.f) // through the cloudburst; the trailing-hour rain falls off after it
	{
		const float L = FTALiveFeed::WaterLevelCm(Storm, T, 0.f);
		TestTrue(*FString::Printf(TEXT("the level never falls while it rains (t=%.0f)"), T), L + 0.001f >= Prev);
		Prev = L;
	}
	// The cloudburst raises the level by more than the default 18 cm within 30 minutes, the early drizzle does not.
	TestTrue(TEXT("a calm half hour: under 18 cm"), FTALiveFeed::WaterLevelCm(Storm, 30.f, 0.f) - FTALiveFeed::WaterLevelCm(Storm, 0.f, 0.f) < 18.f);
	TestTrue(TEXT("the peak half hour: over 18 cm"), FTALiveFeed::WaterLevelCm(Storm, 60.f, 0.f) - FTALiveFeed::WaterLevelCm(Storm, 30.f, 0.f) > 18.f);
	TestEqual(TEXT("deterministic"), FTALiveFeed::WaterLevelCm(Storm, 47.f, 1.5f), FTALiveFeed::WaterLevelCm(Storm, 47.f, 1.5f));

	FTAWizardSensor Rain; Rain.Type = ETASensorType::RainGauge; Rain.Unit = TEXT("mm/h");
	TestEqual(TEXT("a rain gauge reads the scenario"), FTALiveFeed::Value(Rain, Storm, 40.f), Storm.RainAt(40.f));
	TestEqual(TEXT("formatted with its unit"), FTALiveFeed::FormatValue(Rain, 12.34f), FString(TEXT("12.3 mm/h")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAUseCaseMeterTest, "TwinArchitect.UseCase.WatchMeter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAUseCaseMeterTest::RunTest(const FString& Parameters)
{
	FTAWatchMeter M;
	FString E;
	TestEqual(TEXT("default threshold"), M.GetThreshold(), 18.f);
	TestEqual(TEXT("default window"), M.GetWindow(), 30.f);
	TestFalse(TEXT("zero threshold refused"), M.SetThreshold(0.f, 30.f, &E));
	TestTrue(TEXT("with its message"), E.Contains(TEXT("greater than 0")));
	TestFalse(TEXT("negative refused"), M.SetThreshold(-4.f, 30.f));
	TestFalse(TEXT("window 0 refused"), M.SetThreshold(18.f, 0.f, &E));
	TestTrue(TEXT("with its message"), E.Contains(TEXT("1-180")));
	TestFalse(TEXT("window 181 refused"), M.SetThreshold(18.f, 181.f));
	TestFalse(TEXT("NaN refused"), M.SetThreshold(NAN, 30.f));
	TestEqual(TEXT("nothing changed by the refusals"), M.GetThreshold(), 18.f);

	TestTrue(TEXT("disarmed at first"), M.GetState() == ETAWatchState::Disarmed);
	M.Feed(0.f, 6.f);
	TestEqual(TEXT("a disarmed meter ignores readings"), M.GetRiseCm(), 0.f);
	M.SetArmed(true);
	TestTrue(TEXT("watching once armed"), M.GetState() == ETAWatchState::Watching);
	M.Feed(0.f, 6.f);
	TestEqual(TEXT("one reading is no rise"), M.GetRiseCm(), 0.f);
	M.Feed(10.f, 12.f);
	TestEqual(TEXT("a 6 cm rise"), M.GetRiseCm(), 6.f);
	TestEqual(TEXT("a third of the way"), M.GetFraction(), 6.f / 18.f, 0.001f);
	TestTrue(TEXT("still watching"), M.GetState() == ETAWatchState::Watching);
	M.Feed(20.f, 25.f);
	TestTrue(TEXT("a 19 cm rise in 20 minutes breaches"), M.GetState() == ETAWatchState::Breached);
	TestEqual(TEXT("the meter is full"), M.GetFraction(), 1.f);
	M.Feed(30.f, 8.f);
	TestTrue(TEXT("it stays breached when the water falls (latched)"), M.GetState() == ETAWatchState::Breached);
	M.Feed(5.f, 99.f);
	TestTrue(TEXT("a reading from the past is ignored"), M.GetRiseCm() < 99.f);
	M.Reset();
	TestTrue(TEXT("reset clears the latch"), M.GetState() == ETAWatchState::Watching && M.GetRiseCm() == 0.f);

	// A slow rise never reaches the threshold inside the window.
	for (int32 T = 0; T <= 120; T += 5) { M.Feed(static_cast<float>(T), 6.f + 0.2f * T); }
	TestTrue(*FString::Printf(TEXT("0.2 cm a minute is 6 cm per half hour: no breach (rise %.1f)"), M.GetRiseCm()), M.GetState() == ETAWatchState::Watching && M.GetRiseCm() < 18.f);

	// A new threshold starts the watch afresh; disarming clears the readings.
	TestTrue(TEXT("a new threshold"), M.SetThreshold(25.f, 45.f));
	TestTrue(TEXT("restarts the watch"), M.GetRiseCm() == 0.f && M.GetThreshold() == 25.f && M.GetWindow() == 45.f);
	M.SetArmed(false);
	TestTrue(TEXT("disarmed again"), M.GetState() == ETAWatchState::Disarmed);

	TestEqual(TEXT("threshold text"), FTAWatchMeter::FormatThreshold(18.f, 30.f), FString(TEXT("≥ 18 cm in 30 min")));
	TestEqual(TEXT("progress over 10 is whole"), FTAWatchMeter::FormatProgress(13.2f, 30.f), FString(TEXT("+13 cm / 30 min")));
	TestEqual(TEXT("progress under 10 has a decimal"), FTAWatchMeter::FormatProgress(4.34f, 30.f), FString(TEXT("+4.3 cm / 30 min")));
	TestTrue(TEXT("three status texts, all different"), FTAWatchMeter::StatusText(ETAWatchState::Disarmed) != FTAWatchMeter::StatusText(ETAWatchState::Watching) && FTAWatchMeter::StatusText(ETAWatchState::Watching) != FTAWatchMeter::StatusText(ETAWatchState::Breached));
	TestTrue(TEXT("the status words are the spec's"), FTAWatchMeter::StatusText(ETAWatchState::Watching).Contains(TEXT("watching the live gauge")) && FTAWatchMeter::StatusText(ETAWatchState::Breached).Contains(TEXT("ready to run")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAUseCaseFlowTest, "TwinArchitect.UseCase.StepFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAUseCaseFlowTest::RunTest(const FString& Parameters)
{
	FTAUseCaseFlow F;
	TestTrue(TEXT("starts at Build"), F.Step == ETAFlowStep::Build);
	TestTrue(TEXT("Build can always advance"), F.CanAdvance());
	TestTrue(TEXT("advance to sensors"), F.Advance() && F.Step == ETAFlowStep::ViewSensors);
	TestFalse(TEXT("cannot leave View sensors with none on"), F.CanAdvance());
	TestFalse(TEXT("and Advance refuses"), F.Advance());
	TestTrue(TEXT("still on View sensors"), F.Step == ETAFlowStep::ViewSensors);
	TestEqual(TEXT("counter with none"), F.CounterText(5), FString(TEXT("IOT SENSORS 0/5")));
	F.EnabledSensors.Add(1);
	F.EnabledSensors.Add(3);
	TestEqual(TEXT("counter with two"), F.CounterText(5), FString(TEXT("IOT SENSORS 2/5")));
	TestTrue(TEXT("with a sensor on it can advance"), F.CanAdvance() && F.Advance());
	TestTrue(TEXT("now Configure"), F.Step == ETAFlowStep::Configure);
	TestFalse(TEXT("Configure waits for the breach"), F.CanAdvance());
	F.bBreached = true;
	TestTrue(TEXT("after the breach it advances"), F.Advance() && F.Step == ETAFlowStep::Simulate);
	TestTrue(TEXT("Simulate then Decide"), F.Advance() && F.Step == ETAFlowStep::Decide);
	TestFalse(TEXT("Decide is the end"), F.CanAdvance() || F.Advance());
	F.Back();
	TestTrue(TEXT("back goes one step"), F.Step == ETAFlowStep::Simulate);
	F.GoTo(ETAFlowStep::Build);
	F.Back();
	TestTrue(TEXT("back from Build stays"), F.Step == ETAFlowStep::Build);
	TestEqual(TEXT("Build CTA"), FString(FTAUseCaseFlow::CtaLabel(ETAFlowStep::Build)), FString(TEXT("View IoT sensors →")));
	TestEqual(TEXT("sensors CTA"), FString(FTAUseCaseFlow::CtaLabel(ETAFlowStep::ViewSensors)), FString(TEXT("Configure use case →")));
	TestEqual(TEXT("configure CTA"), FString(FTAUseCaseFlow::CtaLabel(ETAFlowStep::Configure)), FString(TEXT("Run simulation →")));
	TestTrue(TEXT("Build text is the spec's"), FString(FTAUseCaseFlow::StepText(ETAFlowStep::Build)).Contains(TEXT("live ArcGIS scene of West Bay")));
	TestTrue(TEXT("sensor text says simulated"), FString(FTAUseCaseFlow::StepText(ETAFlowStep::ViewSensors)).Contains(TEXT("simulated")));

	// Saved state round trip in a temp folder.
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Temp") / (TEXT("TAUseCase_") + FGuid::NewGuid().ToString());
	FTAUseCaseFlow S;
	S.Step = ETAFlowStep::Configure;
	S.EnabledSensors = { 0, 2 };
	S.WatchedSensor = 2;
	S.ThresholdCm = 25.f;
	S.WindowMin = 45.f;
	S.bBreached = true;
	TestTrue(TEXT("saves"), S.Save(TEXT("proj-1"), Dir));
	FTAUseCaseFlow L;
	if (TestTrue(TEXT("loads"), FTAUseCaseFlow::Load(TEXT("proj-1"), L, Dir)))
	{
		TestTrue(TEXT("the step is resumed"), L.Step == ETAFlowStep::Configure);
		TestTrue(TEXT("the sensors that were on are on"), L.EnabledSensors.Num() == 2 && L.EnabledSensors.Contains(0) && L.EnabledSensors.Contains(2));
		TestEqual(TEXT("the watched sensor"), L.WatchedSensor, 2);
		TestTrue(TEXT("the trigger"), L.ThresholdCm == 25.f && L.WindowMin == 45.f);
		TestFalse(TEXT("the breach is not saved: the watch starts again"), L.bBreached);
	}
	S.Step = ETAFlowStep::Decide;
	S.Save(TEXT("proj-1"), Dir);
	FTAUseCaseFlow L2;
	FTAUseCaseFlow::Load(TEXT("proj-1"), L2, Dir);
	TestTrue(TEXT("a saved Decide resumes at Configure (there is no run to resume)"), L2.Step == ETAFlowStep::Configure);
	TestFalse(TEXT("another project has no state"), FTAUseCaseFlow::HasUseCase(TEXT("proj-2"), Dir));
	TestTrue(TEXT("marking a project"), FTAUseCaseFlow::MarkProject(TEXT("proj-2"), Dir) && FTAUseCaseFlow::HasUseCase(TEXT("proj-2"), Dir));
	FString Id;
	FTAUseCaseFlow Bad;
	TestFalse(TEXT("garbage"), FTAUseCaseFlow::FromJson(TEXT("nope"), Id, Bad));
	TestFalse(TEXT("another use case"), FTAUseCaseFlow::FromJson(TEXT("{\"useCase\":\"other\"}"), Id, Bad));
	TestTrue(TEXT("an invalid saved trigger falls back to the default"), FTAUseCaseFlow::FromJson(TEXT("{\"useCase\":\"flood_resilience\",\"thresholdCm\":-5,\"windowMin\":999}"), Id, Bad) && Bad.ThresholdCm == 18.f && Bad.WindowMin == 30.f);
	TestTrue(TEXT("a project id cannot climb out of the folder"), FTAUseCaseFlow::GetStatePath(TEXT("../../evil")).StartsWith(FTAUseCaseFlow::GetStateDir()));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAUseCasePinMathTest, "TwinArchitect.UseCase.PinMath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAUseCasePinMathTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("the pulse ring starts at full size"), ATASensorPinActor::SpawnRingScale(0.f), 1.f);
	TestEqual(TEXT("and doubles halfway"), ATASensorPinActor::SpawnRingScale(0.3f), 2.f, 0.001f);
	TestEqual(TEXT("it is gone after 0.6 s"), ATASensorPinActor::SpawnRingScale(0.6f), 0.f);
	TestEqual(TEXT("and before the start"), ATASensorPinActor::SpawnRingScale(-0.1f), 0.f);
	float Lo = 9.f, Hi = 0.f;
	for (float T = 0.f; T <= 2.f; T += 0.05f) { const float S = ATASensorPinActor::BreachPulseScale(T); Lo = FMath::Min(Lo, S); Hi = FMath::Max(Hi, S); }
	TestTrue(TEXT("the breach pulse stays between 1 and 1.25"), Lo >= 0.999f && Hi <= 1.251f && Hi > 1.2f);
	TestTrue(TEXT("the breach colour is red"), ATASensorPinActor::BreachColour().R > 0.7f && ATASensorPinActor::BreachColour().G < 0.2f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAUseCaseServiceTest, "TwinArchitect.UseCase.ServiceWizard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAUseCaseServiceTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTAUseCaseService* Svc = World ? World->GetSubsystem<UTAUseCaseService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Svc)) { return false; }
	Svc->SetHeadlessForTest();
	FString Error;
	if (!TestTrue(TEXT("opens"), Svc->Open(FString::Printf(TEXT("test-%s"), *FGuid::NewGuid().ToString()), &Error))) { AddError(Error); return false; }
	TestEqual(TEXT("five sensors"), Svc->GetSensors().Num(), 5);
	TestTrue(TEXT("starts at Build"), Svc->GetFlow().Step == ETAFlowStep::Build);
	TestTrue(TEXT("Build advances"), Svc->Advance());
	TestFalse(TEXT("sensors step blocks with none on"), Svc->Advance());
	FTAStepCardModel M = Svc->BuildCardModel();
	TestEqual(TEXT("five rows"), M.Sensors.Num(), 5);
	TestFalse(TEXT("the CTA is disabled"), M.bCtaEnabled);
	TestEqual(TEXT("counter"), M.CounterText, FString(TEXT("IOT SENSORS 0/5")));
	TestEqual(TEXT("off sensors show a dash"), M.Sensors[0].ValueText, FString(TEXT("–")));

	// Switch sensors on and off.
	Svc->SetSensorEnabled(3, true); // a rain gauge
	TestEqual(TEXT("a pin per sensor that is on"), Svc->GetPinCount(), 1);
	M = Svc->BuildCardModel();
	TestTrue(TEXT("the row shows a live value now"), M.Sensors[3].bOn && M.Sensors[3].ValueText.Contains(TEXT("mm/h")));
	TestEqual(TEXT("counter 1/5"), M.CounterText, FString(TEXT("IOT SENSORS 1/5")));
	TestTrue(TEXT("the CTA enables with one sensor on"), M.bCtaEnabled);
	Svc->SetSensorEnabled(3, true);
	TestEqual(TEXT("switching on twice does nothing more"), Svc->GetPinCount(), 1);
	Svc->ToggleSensor(3);
	TestEqual(TEXT("switching off removes the pin"), Svc->GetPinCount(), 0);
	Svc->SetSensorEnabled(99, true);
	TestEqual(TEXT("a bad index is ignored"), Svc->GetPinCount(), 0);

	// A rain gauge alone does not arm the watch; a water-level sensor does.
	Svc->SetSensorEnabled(3, true);
	TestTrue(TEXT("a rain gauge does not arm the trigger"), Svc->GetMeter().GetState() == ETAWatchState::Disarmed);
	Svc->SetSensorEnabled(0, true);
	TestTrue(TEXT("a water-level sensor arms it"), Svc->GetMeter().GetState() == ETAWatchState::Watching);
	TestTrue(TEXT("on to Configure"), Svc->Advance() && Svc->GetFlow().Step == ETAFlowStep::Configure);
	M = Svc->BuildCardModel();
	TestFalse(TEXT("Run is disabled until the breach"), M.bCtaEnabled);
	TestTrue(TEXT("the watch status"), M.StatusText.Contains(TEXT("watching the live gauge")));
	TestEqual(TEXT("the threshold chip"), M.ThresholdText, FString(TEXT("≥ 18 cm in 30 min")));
	if (TestEqual(TEXT("three water-level options"), M.WatchOptions.Num(), 3))
	{
		TestTrue(TEXT("the one that is on is selectable and selected"), M.WatchOptions[0].bSelectable && M.WatchOptions[0].bSelected);
		TestTrue(TEXT("the others are shown as (off)"), !M.WatchOptions[1].bSelectable && M.WatchOptions[1].Label.EndsWith(TEXT("(off)")));
	}
	TestFalse(TEXT("Advance refuses before the breach"), Svc->Advance());

	// Run the live clock: the storm builds and the trigger breaches.
	Svc->SetDemoSpeed(30.f);
	TestEqual(TEXT("speed snaps to an allowed value"), Svc->GetDemoSpeed(), 30.f);
	Svc->SetDemoSpeed(7.f);
	TestEqual(TEXT("7 snaps to 10"), Svc->GetDemoSpeed(), 10.f);
	Svc->SetDemoSpeed(60.f);
	for (int32 i = 0; i < 12 && Svc->GetMeter().GetState() != ETAWatchState::Breached; ++i) { Svc->TickLive(1.f); }
	TestTrue(*FString::Printf(TEXT("the trigger breaches in the cloudburst (minute %.0f)"), Svc->GetLiveMinute()), Svc->GetMeter().GetState() == ETAWatchState::Breached);
	TestTrue(TEXT("the flow knows"), Svc->GetFlow().bBreached);
	M = Svc->BuildCardModel();
	TestTrue(TEXT("Run is enabled"), M.bCtaEnabled && M.StatusText.Contains(TEXT("ready to run")));
	TestEqual(TEXT("the meter is full"), M.MeterFraction, 1.f);

	// Editing the trigger: invalid is refused with a reason; valid resets the watch.
	TestFalse(TEXT("a zero threshold is refused with text"), Svc->ApplyThreshold(0.f, 30.f).IsEmpty());
	TestTrue(TEXT("and nothing changed"), Svc->GetMeter().GetThreshold() == 18.f && Svc->GetFlow().bBreached);
	TestTrue(TEXT("a valid edit is accepted"), Svc->ApplyThreshold(25.f, 45.f).IsEmpty());
	TestTrue(TEXT("it resets the latch and the meter"), !Svc->GetFlow().bBreached && Svc->GetMeter().GetState() == ETAWatchState::Watching && Svc->GetMeter().GetRiseCm() == 0.f);
	TestEqual(TEXT("the chip follows"), Svc->BuildCardModel().ThresholdText, FString(TEXT("≥ 25 cm in 45 min")));
	TestFalse(TEXT("Run is disabled again"), Svc->BuildCardModel().bCtaEnabled);

	// Switching the watched sensor off disarms; reset puts the wizard back.
	Svc->SetSensorEnabled(0, false);
	TestTrue(TEXT("no water-level sensor on: disarmed"), Svc->GetMeter().GetState() == ETAWatchState::Disarmed);
	TestTrue(TEXT("and the status says what to do"), Svc->BuildCardModel().StatusText.Contains(TEXT("Switch on the watched sensor")));
	Svc->ResetFlow();
	TestTrue(TEXT("reset: Build, nothing on, no pins"), Svc->GetFlow().Step == ETAFlowStep::Build && Svc->GetFlow().EnabledSensors.Num() == 0 && Svc->GetPinCount() == 0);
	TestEqual(TEXT("and the clock is back at its start"), Svc->GetLiveMinute(), FTALiveFeed::StartMinute);
	TestTrue(TEXT("status line is honest"), Svc->DescribeStatus().Contains(TEXT("simulated")));
	Svc->Close();
	TestFalse(TEXT("closes"), Svc->IsOpen());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAUseCaseCardTest, "TwinArchitect.UseCase.StepCard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAUseCaseCardTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTAStepCardWidget* C = CreateWidget<UTAStepCardWidget>(World, UTAStepCardWidget::StaticClass());
	if (!TestNotNull(TEXT("card"), C)) { return false; }
	TSharedPtr<SWidget> Slate = C->TakeWidget();

	FTAStepCardModel M;
	M.Step = ETAFlowStep::ViewSensors;
	M.Title = TEXT("View sensors");
	M.Text = TEXT("text");
	M.CounterText = TEXT("IOT SENSORS 1/5");
	M.CtaLabel = TEXT("Configure use case →");
	M.bCtaEnabled = false;
	for (int32 i = 0; i < 5; ++i) { M.Sensors.Add({ FString::Printf(TEXT("S%d"), i), i == 1 ? TEXT("3.2 cm") : TEXT("–"), i == 1, FLinearColor::White }); }
	C->SetModel(M);
	C->ShowCard();
	TestEqual(TEXT("title"), C->GetTitleShown(), FString(TEXT("View sensors")));
	TestEqual(TEXT("five sensor rows"), C->GetSensorRowsShown(), 5);
	TestEqual(TEXT("counter"), C->GetCounterShown(), FString(TEXT("IOT SENSORS 1/5")));
	TestFalse(TEXT("CTA disabled"), C->IsCtaEnabledShown());
	M.bCtaEnabled = true;
	C->SetModel(M);
	TestTrue(TEXT("CTA enabled after the model changes"), C->IsCtaEnabledShown());

	C->SetMinimised(true);
	TestTrue(TEXT("minimised"), C->IsMinimised());
	TestEqual(TEXT("a minimised card shows no rows"), C->GetSensorRowsShown(), 0);
	C->SetMinimised(false);
	TestEqual(TEXT("expanded again"), C->GetSensorRowsShown(), 5);

	// Configure: watch options and the inline editor.
	FTAStepCardModel Cfg;
	Cfg.Step = ETAFlowStep::Configure;
	Cfg.Title = TEXT("Configure");
	Cfg.ThresholdText = TEXT("≥ 18 cm in 30 min");
	Cfg.StatusText = FTAWatchMeter::StatusText(ETAWatchState::Watching);
	Cfg.WatchOptions = { { TEXT("A"), true, true }, { TEXT("B (off)"), false, false } };
	Cfg.CtaLabel = TEXT("Run simulation →");
	C->SetModel(Cfg);
	TestEqual(TEXT("two watch options"), C->GetWatchOptionsShown(), 2);
	TestEqual(TEXT("status shown"), C->GetStatusShown(), Cfg.StatusText);
	int32 Calls = 0;
	float GotV = 0.f, GotW = 0.f;
	C->OnApplyThreshold = [&](float V, float W) { ++Calls; GotV = V; GotW = W; return V <= 0.f ? FString(TEXT("Threshold must be greater than 0")) : FString(); };
	TestFalse(TEXT("text that is not a number is refused"), C->ApplyEditorValues(TEXT("abc"), TEXT("30")).IsEmpty());
	TestEqual(TEXT("without calling the service"), Calls, 0);
	TestTrue(TEXT("the service's refusal is shown"), C->ApplyEditorValues(TEXT("0"), TEXT("30")).Contains(TEXT("greater than 0")) && C->GetEditorErrorShown().Contains(TEXT("greater than 0")));
	TestTrue(TEXT("a good edit passes the numbers on"), C->ApplyEditorValues(TEXT("25"), TEXT("45")).IsEmpty() && GotV == 25.f && GotW == 45.f);

	bool bClosed = false;
	C->OnClose = [&bClosed]() { bClosed = true; };
	C->HideCard();
	TestTrue(TEXT("closing calls back"), bClosed && !C->IsShowing());
	C->ReleaseSlateResources(true);
	Slate.Reset();
	return true;
}
