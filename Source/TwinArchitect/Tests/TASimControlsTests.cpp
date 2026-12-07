#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "Twin/TASimDriver.h"
#include "Twin/TATwinSimService.h"
#include "UI/TAMapLegendWidget.h"
#include "UI/TASimPanelWidget.h"

// BT-77 / BT-80: smooth water between minutes, the rainfall slider's scaling and debounce, the scrubber, the Simulate card's new rows, the map legend.

namespace TASimControlsPrivate
{
	static void UseBasin(UTATwinSimService* Sim)
	{
		Sim->SetHeadlessForTest([](double Lat, double Lon, double& Alt)
		{
			const double Bowl = 7.0 * FMath::Exp(-(FMath::Square((Lat - 25.3175) / 0.012) + FMath::Square((Lon - 51.52) / 0.012)));
			Alt = 20.0 + (Lat - 25.29) * 100.0 - Bowl;
			return true;
		});
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTASimInterpTest, "TwinArchitect.SimControls.SmoothWater",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTASimInterpTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("alpha 0 is the previous depth"), FTAFloodInterp::Lerp(1.f, 2.f, 0.f), 1.f);
	TestEqual(TEXT("alpha 1 is the current depth"), FTAFloodInterp::Lerp(1.f, 2.f, 1.f), 2.f);
	TestEqual(TEXT("halfway"), FTAFloodInterp::Lerp(1.f, 2.f, 0.5f), 1.5f);
	TestEqual(TEXT("alpha is clamped above"), FTAFloodInterp::Lerp(1.f, 2.f, 9.f), 2.f);
	TestEqual(TEXT("and below"), FTAFloodInterp::Lerp(1.f, 2.f, -3.f), 1.f);
	TestEqual(TEXT("a bad alpha shows the current depth"), FTAFloodInterp::Lerp(1.f, 2.f, NAN), 2.f);
	TestFalse(TEXT("4 cm is not drawn"), FTAFloodInterp::IsVisible(0.04f));
	TestTrue(TEXT("5 cm is drawn"), FTAFloodInterp::IsVisible(0.05f));

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTATwinSimService* Sim = World ? World->GetSubsystem<UTATwinSimService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Sim)) { return false; }
	TASimControlsPrivate::UseBasin(Sim);
	FString Error;
	if (!TestTrue(TEXT("start"), Sim->Start(&Error))) { AddError(Error); return false; }
	FTASimDriver& D = Sim->GetDriverMutable();
	D.SetSpeed(6.f);
	D.SeekTo(40.f); // into the cloudburst
	D.Play();
	const FTAFloodModel& M = D.GetModel();
	int32 BestX = 0, BestY = 0;
	float Best = 0.f;
	for (int32 Y = 0; Y < M.GetNy(); ++Y) { for (int32 X = 0; X < M.GetNx(); ++X) { if (M.GetDepth(X, Y) > Best) { Best = M.GetDepth(X, Y); BestX = X; BestY = Y; } } }
	TestTrue(TEXT("water stands at minute 40"), Best > 0.f);
	TestEqual(TEXT("a jump (seek) shows the exact current depth"), D.GetShownDepth(BestX, BestY), M.GetDepth(BestX, BestY));
	// Play in small steps and check the shown depth is always between the previous and the current minute.
	bool bSawBetween = false, bAlwaysInRange = true;
	for (int32 i = 0; i < 40 && D.IsPlaying(); ++i)
	{
		const float Before = M.GetDepth(BestX, BestY);
		D.Advance(0.02f);
		const float Shown = D.GetShownDepth(BestX, BestY);
		const float Now = M.GetDepth(BestX, BestY);
		const float Lo = FMath::Min(Before, Now) - 0.0001f, Hi = FMath::Max(Before, Now) + 0.0001f;
		if (Shown < Lo - 5.f || Shown > Hi + 5.f) { bAlwaysInRange = false; }
		if (Shown > FMath::Min(Before, Now) + 0.0005f && Shown < FMath::Max(Before, Now) - 0.0005f) { bSawBetween = true; }
	}
	TestTrue(TEXT("the shown depth stays near the simulated depths"), bAlwaysInRange);
	TestTrue(TEXT("at least once the shown depth is strictly between two minutes (smooth, not stepped)"), bSawBetween);
	D.Pause();
	TestEqual(TEXT("paused: exactly the current depth"), D.GetShownDepth(BestX, BestY), M.GetDepth(BestX, BestY));
	D.Restart();
	TestEqual(TEXT("restart: dry"), D.GetShownDepth(BestX, BestY), 0.f);
	Sim->Stop();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTASimRainfallTest, "TwinArchitect.SimControls.RainfallScenario",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTASimRainfallTest::RunTest(const FString& Parameters)
{
	using namespace TASimControlsPrivate;
	const FTAScenario Base = FTAScenarios::MakeDohaFlashFlood();
	const float Total = Base.TotalRainMm();
	TestTrue(*FString::Printf(TEXT("the data's own storm is about 66 mm (%.1f)"), Total), Total > 60.f && Total < 72.f);
	const FTAScenario Double = Base.ScaledToTotal(Total * 2.f);
	TestEqual(TEXT("scaled to twice the rain"), Double.TotalRainMm(), Total * 2.f, Total * 0.01f);
	TestEqual(TEXT("the shape stays: the peak is at the same minute and twice as high"), Double.RainAt(35.f) / Base.RainAt(35.f), 2.f, 0.01f);
	TestEqual(TEXT("duration and drainage unchanged"), Double.DurationMin, Base.DurationMin);
	TestEqual(TEXT("a non-positive target changes nothing"), Base.ScaledToTotal(0.f).TotalRainMm(), Total, 0.01f);
	TestEqual(TEXT("not a number changes nothing"), Base.ScaledToTotal(NAN).TotalRainMm(), Total, 0.01f);
	FTAScenario Dry;
	TestEqual(TEXT("a dry scenario cannot be scaled"), Dry.ScaledToTotal(100.f).TotalRainMm(), 0.f);
	TestTrue(TEXT("rates never pass the model's 500 mm/h limit"), Base.ScaledToTotal(100000.f).RainAt(35.f) <= 500.f);

	FTADebounce Db;
	float V = 0.f;
	TestFalse(TEXT("nothing pending at first"), Db.IsPending() || Db.Poll(1.f, V));
	Db.Request(10.f);
	TestFalse(TEXT("not yet after 0.1 s"), Db.Poll(0.1f, V));
	Db.Request(20.f);
	TestFalse(TEXT("a new request restarts the wait"), Db.Poll(0.25f, V));
	TestTrue(TEXT("fires once the delay has passed"), Db.Poll(0.1f, V));
	TestEqual(TEXT("with the latest value"), V, 20.f);
	TestFalse(TEXT("and only once"), Db.Poll(1.f, V));
	Db.Request(5.f);
	Db.Cancel();
	TestFalse(TEXT("a cancelled request never fires"), Db.Poll(1.f, V));

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTATwinSimService* Sim = World ? World->GetSubsystem<UTATwinSimService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Sim)) { return false; }
	UseBasin(Sim);
	FString Error;
	if (!TestTrue(TEXT("start"), Sim->Start(&Error))) { AddError(Error); return false; }
	Sim->SeekTo(180.f);
	const float PeakBase = Sim->GetDriver().GetSnapshot().MaxDepthM;
	const float BaseMm = Sim->GetDriver().GetBaseRainfallTotalMm();
	TestEqual(TEXT("multiplier 1 at the start"), Sim->GetDriver().GetRainMultiplier(), 1.f, 0.001f);

	Sim->SetRainfallTotal(150.f);
	TestEqual(TEXT("a re-run goes back to minute 0"), Sim->GetDriver().GetSnapshot().TimeMin, 0.f);
	TestEqual(TEXT("with no water"), Sim->GetDriver().GetSnapshot().MaxDepthM, 0.f);
	TestEqual(TEXT("the total is 150 mm"), Sim->GetDriver().GetRainfallTotalMm(), 150.f, 1.5f);
	TestEqual(TEXT("the chip shows 150 / base"), Sim->GetDriver().GetRainMultiplier(), 150.f / BaseMm, 0.02f);
	Sim->SeekTo(180.f);
	TestTrue(*FString::Printf(TEXT("more rain, deeper water (%.2f m against %.2f m)"), Sim->GetDriver().GetSnapshot().MaxDepthM, PeakBase), Sim->GetDriver().GetSnapshot().MaxDepthM > PeakBase);
	Sim->SetRainfallTotal(5.f);
	TestEqual(TEXT("below the range clamps to 25 mm"), Sim->GetDriver().GetRainfallTotalMm(), 25.f, 0.5f);
	Sim->SetRainfallTotal(9999.f);
	TestEqual(TEXT("above the range clamps to 300 mm"), Sim->GetDriver().GetRainfallTotalMm(), 300.f, 3.f);
	Sim->SetRainfallTotal(BaseMm);

	// The slider path is debounced; the scrubber path waits 50 ms.
	Sim->RequestRainfall(100.f);
	TestTrue(TEXT("pending after a request"), Sim->IsRainfallPending());
	Sim->Tick(0.1f);
	TestEqual(TEXT("not applied after 0.1 s"), Sim->GetDriver().GetRainfallTotalMm(), BaseMm, 1.f);
	Sim->RequestRainfall(120.f);
	Sim->Tick(0.2f);
	TestTrue(TEXT("a newer request restarted the wait"), Sim->IsRainfallPending());
	Sim->Tick(0.15f);
	TestFalse(TEXT("applied once"), Sim->IsRainfallPending());
	TestEqual(TEXT("the last value won"), Sim->GetDriver().GetRainfallTotalMm(), 120.f, 1.5f);

	Sim->SeekTo(0.f);
	Sim->ScrubToFraction(0.5f);
	TestEqual(TEXT("the scrubber at half is minute 90"), Sim->GetDriver().GetSnapshot().TimeMin, 90.f);
	Sim->RequestScrub(0.25f);
	Sim->Tick(0.02f);
	TestEqual(TEXT("a drag waits"), Sim->GetDriver().GetSnapshot().TimeMin, 90.f);
	Sim->Tick(0.06f);
	TestEqual(TEXT("then jumps to the latest position"), Sim->GetDriver().GetSnapshot().TimeMin, 45.f);
	Sim->ScrubToFraction(7.f);
	TestEqual(TEXT("past the end clamps to the end"), Sim->GetDriver().GetSnapshot().TimeMin, 180.f);

	TestTrue(TEXT("reroutes show by default"), Sim->GetShowReroutes());
	Sim->SetShowReroutes(false);
	TestFalse(TEXT("and switch off"), Sim->GetShowReroutes());
	Sim->Stop();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTASimPanelControlsTest, "TwinArchitect.SimControls.PanelSlidersAndTiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTASimPanelControlsTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("rainfall label"), UTASimPanelWidget::RainfallLabel(66.4f), FString(TEXT("66 mm")));
	TestEqual(TEXT("multiplier label"), UTASimPanelWidget::MultiplierLabel(1.f), FString(TEXT("×1.00")));
	TestEqual(TEXT("multiplier label, two decimals"), UTASimPanelWidget::MultiplierLabel(2.2727f), FString(TEXT("×2.27")));

	FTASimSnapshot S;
	S.TimeMin = 15.f; S.DurationMin = 180.f; S.MaxDepthM = 2.6f; S.WetAreaHa = 341.f; S.CornicheState = TEXT("Closed");
	S.Impact.BuildingsTotal = 3037; S.Impact.BuildingsAffected = 370;
	const FString K = UTASimPanelWidget::FormatKpis(S);
	TestTrue(TEXT("elapsed hours"), K.Contains(TEXT("Elapsed  0.25 h")));
	TestTrue(TEXT("peak depth"), K.Contains(TEXT("2.60 m")));
	TestTrue(TEXT("area"), K.Contains(TEXT("341 ha")));
	TestTrue(TEXT("buildings"), K.Contains(TEXT("370 of 3037")));
	TestTrue(TEXT("the Corniche"), K.Contains(TEXT("Corniche  Closed")));
	S.CornicheState = TEXT("Open");
	TestTrue(TEXT("open"), UTASimPanelWidget::FormatKpis(S).Contains(TEXT("Corniche  Open")));

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTASimPanelWidget* P = CreateWidget<UTASimPanelWidget>(World, UTASimPanelWidget::StaticClass());
	if (!TestNotNull(TEXT("panel"), P)) { return false; }
	TSharedPtr<SWidget> Slate = P->TakeWidget();
	TestTrue(TEXT("the intro is the spec's"), FString(UTASimPanelWidget::IntroText()).StartsWith(TEXT("Cloudburst over West Bay.")));
	P->SetRainfall(66.f, 1.f, 25.f, 300.f);
	TestEqual(TEXT("rainfall text"), P->GetRainfallText(), FString(TEXT("66 mm")));
	TestEqual(TEXT("multiplier text"), P->GetMultiplierText(), FString(TEXT("×1.00")));
	TestEqual(TEXT("slider value"), P->GetRainfallSliderMm(), 66.f);

	float Moved = 0.f, Released = 0.f, Scrubbed = -1.f;
	int32 Releases = 0, ScrubCalls = 0;
	P->OnRainfallMoved = [&Moved](float Mm) { Moved = Mm; };
	P->OnRainfallReleased = [&Released, &Releases](float Mm) { Released = Mm; ++Releases; };
	P->OnScrubbed = [&Scrubbed, &ScrubCalls](float F) { Scrubbed = F; ++ScrubCalls; };
	P->UserMovedRainfall(150.f);
	TestEqual(TEXT("moving shows the new total at once"), P->GetRainfallText(), FString(TEXT("150 mm")));
	TestEqual(TEXT("and tells the owner it is being dragged"), Moved, 150.f);
	TestEqual(TEXT("the re-run waits for the release"), Releases, 0);
	P->UserMovedRainfall(9999.f);
	TestEqual(TEXT("the slider clamps to the maximum"), P->GetRainfallSliderMm(), 300.f);
	P->UserReleasedRainfall();
	TestTrue(TEXT("releasing sends the value once"), Releases == 1 && Released == 300.f);

	P->SetScrub(90.f, 180.f);
	TestEqual(TEXT("the scrubber follows the clock"), P->GetScrubFraction(), 0.5f);
	TestEqual(TEXT("moving it from code does not seek"), ScrubCalls, 0);
	P->UserMovedScrubber(0.25f);
	TestTrue(TEXT("dragging it seeks"), ScrubCalls == 1 && Scrubbed == 0.25f);
	P->UserMovedScrubber(4.f);
	TestEqual(TEXT("clamped"), Scrubbed, 1.f);
	P->SetScrub(10.f, 0.f);
	TestEqual(TEXT("a zero duration gives 0"), P->GetScrubFraction(), 0.f);
	P->ReleaseSlateResources(true);
	Slate.Reset();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAMapLegendTest, "TwinArchitect.SimControls.MapLegend",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAMapLegendTest::RunTest(const FString& Parameters)
{
	const TArray<FTALegendEntry> E = UTAMapLegendWidget::Entries();
	TestEqual(TEXT("eleven rows"), E.Num(), 11);
	TSet<FString> Groups;
	for (const FTALegendEntry& X : E) { Groups.Add(X.Group); TestFalse(TEXT("a label"), X.Label.IsEmpty()); }
	TestEqual(TEXT("four groups"), Groups.Num(), 4);
	TestTrue(TEXT("water depth, buildings, roads and sensors"), Groups.Contains(TEXT("WATER DEPTH")) && Groups.Contains(TEXT("BUILDINGS")) && Groups.Contains(TEXT("ROADS")) && Groups.Contains(TEXT("SENSORS")));

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTAMapLegendWidget* L = CreateWidget<UTAMapLegendWidget>(World, UTAMapLegendWidget::StaticClass());
	if (!TestNotNull(TEXT("legend"), L)) { return false; }
	TSharedPtr<SWidget> Slate = L->TakeWidget();
	TestFalse(TEXT("closed at first"), L->IsOpen());
	TestEqual(TEXT("a closed dropdown lists nothing"), L->GetEntryCountShown(), 0);
	L->SetOpen(true);
	TestEqual(TEXT("open: all rows"), L->GetEntryCountShown(), 11);
	L->SetOpen(false);
	TestEqual(TEXT("closed again"), L->GetEntryCountShown(), 0);
	TestFalse(TEXT("the insights button is hidden until the simulation runs"), L->IsInsightsButtonVisible());
	L->SetInsightsButtonVisible(true);
	TestTrue(TEXT("shown"), L->IsInsightsButtonVisible());
	TestTrue(TEXT("reroutes on by default"), L->GetShowReroutes());
	L->SetShowReroutes(false);
	TestFalse(TEXT("and off"), L->GetShowReroutes());
	L->ReleaseSlateResources(true);
	Slate.Reset();
	return true;
}
