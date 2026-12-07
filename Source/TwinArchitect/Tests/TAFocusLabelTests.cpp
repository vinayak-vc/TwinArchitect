#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "Twin/TADepthLabels.h"
#include "Twin/TAFocusActor.h"
#include "Twin/TATwinSimService.h"
#include "UI/TADepthLabelWidget.h"

// BT-81 / BT-88: depth labels (declutter, pooling) and focus (framing, single focus, clearing).

namespace TAFocusTestsPrivate
{
	static FTADepthLabelCandidate Cand(const TCHAR* Id, float X, float Y, float Depth, float Dist = 500.f, bool bOn = true)
	{
		FTADepthLabelCandidate C;
		C.Id = Id; C.Screen = FVector2D(X, Y); C.DepthM = Depth; C.DistanceM = Dist; C.bOnScreen = bOn;
		return C;
	}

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADepthLabelDeclutterTest, "TwinArchitect.Labels.Declutter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADepthLabelDeclutterTest::RunTest(const FString& Parameters)
{
	using namespace TAFocusTestsPrivate;
	TestEqual(TEXT("one decimal"), FTADepthLabels::FormatDepth(1.24f), FString(TEXT("1.2 m")));
	TestEqual(TEXT("rounds"), FTADepthLabels::FormatDepth(0.96f), FString(TEXT("1.0 m")));
	TestEqual(TEXT("never negative"), FTADepthLabels::FormatDepth(-3.f), FString(TEXT("0.0 m")));

	// Deepest first; an overlapping shallower one is dropped; a far-apart one stays.
	TArray<FTADepthLabelCandidate> C = { Cand(TEXT("a"), 100, 100, 0.5f), Cand(TEXT("b"), 110, 105, 2.0f), Cand(TEXT("c"), 400, 400, 0.3f) };
	TArray<FTADepthLabelPlaced> P = FTADepthLabels::Declutter(C);
	if (TestEqual(TEXT("two survive"), P.Num(), 2))
	{
		TestEqual(TEXT("the deepest is first"), P[0].Id, FString(TEXT("b")));
		TestEqual(TEXT("its text"), P[0].Text, FString(TEXT("2.0 m")));
		TestEqual(TEXT("the overlapped one lost to the deeper"), P[1].Id, FString(TEXT("c")));
	}
	// Exactly one pill apart does not overlap.
	P = FTADepthLabels::Declutter({ Cand(TEXT("a"), 0, 0, 1.f), Cand(TEXT("b"), FTADepthLabels::PillWidthPx, 0, 0.9f) });
	TestEqual(TEXT("touching pills are both kept"), P.Num(), 2);
	P = FTADepthLabels::Declutter({ Cand(TEXT("a"), 0, 0, 1.f), Cand(TEXT("b"), 0, FTADepthLabels::PillHeightPx - 1, 0.9f) });
	TestEqual(TEXT("overlapping vertically: one"), P.Num(), 1);

	// Excluded: off screen, too far, too shallow, not finite.
	P = FTADepthLabels::Declutter({ Cand(TEXT("off"), 0, 0, 1.f, 100.f, false), Cand(TEXT("far"), 300, 0, 1.f, FTADepthLabels::MaxDistanceM + 1.f),
		Cand(TEXT("dry"), 600, 0, 0.01f), Cand(TEXT("nan"), 900, 0, NAN), Cand(TEXT("ok"), 1200, 0, 0.4f) });
	if (TestEqual(TEXT("only the usable one"), P.Num(), 1)) { TestEqual(TEXT("it is the right one"), P[0].Id, FString(TEXT("ok"))); }
	TestEqual(TEXT("at exactly 6 km a label still shows"), FTADepthLabels::Declutter({ Cand(TEXT("edge"), 0, 0, 1.f, FTADepthLabels::MaxDistanceM) }).Num(), 1);

	// At most 60, whatever is asked; a smaller limit is respected.
	TArray<FTADepthLabelCandidate> Many;
	for (int32 i = 0; i < 200; ++i) { Many.Add(Cand(*FString::Printf(TEXT("m%03d"), i), (i % 20) * 100.f, (i / 20) * 100.f, 0.1f + i * 0.01f)); }
	TestEqual(TEXT("capped at 60"), FTADepthLabels::Declutter(Many).Num(), FTADepthLabels::MaxLabels);
	TestEqual(TEXT("asking for more still gives 60"), FTADepthLabels::Declutter(Many, 500).Num(), FTADepthLabels::MaxLabels);
	TestEqual(TEXT("a smaller limit"), FTADepthLabels::Declutter(Many, 5).Num(), 5);
	TestEqual(TEXT("the deepest of 200 is first"), FTADepthLabels::Declutter(Many)[0].Id, FString(TEXT("m199")));

	// Ties are stable (by id), whatever the input order.
	const TArray<FTADepthLabelPlaced> T1 = FTADepthLabels::Declutter({ Cand(TEXT("x"), 0, 0, 1.f), Cand(TEXT("y"), 0, 5, 1.f) });
	const TArray<FTADepthLabelPlaced> T2 = FTADepthLabels::Declutter({ Cand(TEXT("y"), 0, 5, 1.f), Cand(TEXT("x"), 0, 0, 1.f) });
	TestTrue(TEXT("same winner both ways"), T1.Num() == 1 && T2.Num() == 1 && T1[0].Id == T2[0].Id);
	TestEqual(TEXT("nothing in, nothing out"), FTADepthLabels::Declutter({}).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAFocusMathTest, "TwinArchitect.Focus.FramingAndPulse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAFocusMathTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("a tiny object is framed from the minimum distance"), FTAFocusFraming::DistanceFor(5.f, 5.f, 3.f), FTAFocusFraming::MinDistanceM);
	TestTrue(TEXT("a bigger area is framed from further"), FTAFocusFraming::DistanceFor(300.f, 200.f, 0.f) > FTAFocusFraming::DistanceFor(60.f, 40.f, 0.f));
	TestTrue(TEXT("a taller building needs more"), FTAFocusFraming::DistanceFor(60.f, 40.f, 150.f) > FTAFocusFraming::DistanceFor(60.f, 40.f, 10.f));
	TestEqual(TEXT("a huge area is clamped"), FTAFocusFraming::DistanceFor(50000.f, 50000.f, 0.f), FTAFocusFraming::MaxDistanceM);
	TestEqual(TEXT("bad numbers are treated as zero"), FTAFocusFraming::DistanceFor(NAN, -5.f, NAN), FTAFocusFraming::MinDistanceM);
	TestEqual(TEXT("the pitch is the spec's -35"), FTAFocusFraming::PitchDeg, -35.f);

	TestEqual(TEXT("pulse starts at normal width"), ATAFocusActor::PulseWidthFactor(0.f), 1.f);
	TestEqual(TEXT("doubles halfway"), ATAFocusActor::PulseWidthFactor(0.75f), 2.f, 0.001f);
	TestEqual(TEXT("back to normal at 1.5 s"), ATAFocusActor::PulseWidthFactor(1.5f), 1.f);
	TestEqual(TEXT("and stays normal"), ATAFocusActor::PulseWidthFactor(9.f), 1.f);
	TestEqual(TEXT("before the start is normal"), ATAFocusActor::PulseWidthFactor(-1.f), 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADepthLabelWidgetTest, "TwinArchitect.Labels.Widget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADepthLabelWidgetTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTADepthLabelWidget* W = CreateWidget<UTADepthLabelWidget>(World, UTADepthLabelWidget::StaticClass());
	if (!TestNotNull(TEXT("widget"), W)) { return false; }
	TSharedPtr<SWidget> Slate = W->TakeWidget();
	TestEqual(TEXT("a pool of 60 pills, made once"), W->GetPoolSize(), FTADepthLabels::MaxLabels);
	TestEqual(TEXT("none shown at first"), W->GetVisibleCount(), 0);

	W->Present({ { TEXT("a"), FVector2D(100, 100), TEXT("1.2 m") }, { TEXT("b"), FVector2D(300, 100), TEXT("0.4 m") } });
	TestEqual(TEXT("two shown"), W->GetVisibleCount(), 2);
	TestEqual(TEXT("pill text"), W->GetPillText(0), FString(TEXT("1.2 m")));
	W->Present({ { TEXT("a"), FVector2D(100, 100), TEXT("1.3 m") } });
	TestEqual(TEXT("fewer labels: the rest hide"), W->GetVisibleCount(), 1);
	TestEqual(TEXT("and the text updates in place"), W->GetPillText(0), FString(TEXT("1.3 m")));
	TestEqual(TEXT("the pool did not grow"), W->GetPoolSize(), FTADepthLabels::MaxLabels);

	TArray<FTADepthLabelPlaced> Many;
	for (int32 i = 0; i < 100; ++i) { Many.Add({ FString::FromInt(i), FVector2D(i * 60.f, 0), TEXT("1.0 m") }); }
	W->Present(Many);
	TestEqual(TEXT("more than the pool: clamped"), W->GetVisibleCount(), FTADepthLabels::MaxLabels);

	W->SetFocusLabel(TEXT("Building #196"), FVector2D(200, 200), true);
	TestTrue(TEXT("focus label shown"), W->IsFocusLabelVisible());
	TestEqual(TEXT("its text"), W->GetFocusText(), FString(TEXT("Building #196")));
	W->SetFocusLabel(TEXT("Building #196"), FVector2D(200, 200), false);
	TestFalse(TEXT("focus label hidden when off screen"), W->IsFocusLabelVisible());
	W->SetFocusLabel(FString(), FVector2D::ZeroVector, true);
	TestFalse(TEXT("an empty focus label never shows"), W->IsFocusLabelVisible());
	W->HideAll();
	TestEqual(TEXT("hide all"), W->GetVisibleCount(), 0);
	W->ReleaseSlateResources(true);
	Slate.Reset();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAFocusServiceTest, "TwinArchitect.Focus.ServiceState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAFocusServiceTest::RunTest(const FString& Parameters)
{
	using namespace TAFocusTestsPrivate;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTATwinSimService* Sim = World ? World->GetSubsystem<UTATwinSimService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Sim)) { return false; }
	FString Error;
	TestFalse(TEXT("no focus before the simulation is ready"), Sim->FocusBuilding(TEXT("x"), &Error));
	TestFalse(TEXT("with a reason"), Error.IsEmpty());

	UseBasin(Sim);
	if (!TestTrue(TEXT("start"), Sim->Start(&Error))) { AddError(Error); return false; }
	Sim->SeekTo(Sim->GetDriver().GetScenario().DurationMin);
	TestFalse(TEXT("labels off by default"), Sim->AreDepthLabelsOn());
	TestEqual(TEXT("so no label candidates"), Sim->GetLabelCandidateCount(), 0);

	const FTAInsightsModel M = Sim->BuildInsightsModel();
	TestTrue(TEXT("the basin floods buildings"), M.Buildings.CentreValue > 0);
	Sim->SetDepthLabels(true);
	TestTrue(TEXT("labels on"), Sim->AreDepthLabelsOn());
	TestEqual(TEXT("one candidate per flooded building"), Sim->GetLabelCandidateCount(), M.Buildings.CentreValue);

	// With an insights building filter, only that set is a candidate (and labels are wanted even when the toggle is off).
	int32 Slice = INDEX_NONE;
	for (int32 i = 0; i < 4; ++i) { if (M.Buildings.Slices[i].Count > 0) { Slice = i; break; } }
	if (TestTrue(TEXT("a non-empty band"), Slice != INDEX_NONE))
	{
		Sim->SetInsightsTab(ETAInsightsTab::Buildings);
		Sim->SelectInsightsSlice(Slice);
		TestEqual(TEXT("only the filtered set is labelled"), Sim->GetLabelCandidateCount(), M.Buildings.Slices[Slice].Count);
		Sim->SetDepthLabels(false);
		TestEqual(TEXT("toggle off but filter on: the set is still labelled"), Sim->GetLabelCandidateCount(), M.Buildings.Slices[Slice].Count);
		Sim->ClearInsightsFilter();
		TestEqual(TEXT("filter cleared and toggle off: none"), Sim->GetLabelCandidateCount(), 0);
	}

	// Focus: one at a time.
	const FTATwinDataset* Data = Sim->GetDriver().GetData();
	TestFalse(TEXT("no focus at first"), Sim->HasFocus());
	if (!TestTrue(TEXT("focus a building"), Sim->FocusBuilding(Data->Buildings[0].Id, &Error))) { AddError(Error); return false; }
	TestTrue(TEXT("focused"), Sim->HasFocus());
	TestEqual(TEXT("focus id"), Sim->GetFocusId(), Data->Buildings[0].Id);
	TestTrue(TEXT("its label names it"), Sim->GetFocusLabel().Contains(Data->Buildings[0].Id) || (!Data->Buildings[0].Name.IsEmpty() && Sim->GetFocusLabel() == Data->Buildings[0].Name));

	const FTATwinFacility& Fac = Data->Facilities[0];
	TestTrue(TEXT("focus a facility replaces it"), Sim->FocusFacility(Fac.Id, &Error));
	TestEqual(TEXT("the label is the real name"), Sim->GetFocusLabel(), Fac.Name);
	TestEqual(TEXT("only one focus at a time"), Sim->GetFocusId(), Fac.Id);

	TestFalse(TEXT("an unknown id fails"), Sim->FocusFacility(TEXT("no-such-facility"), &Error));
	TestEqual(TEXT("and the previous focus stays"), Sim->GetFocusId(), Fac.Id);
	TestFalse(TEXT("an unknown building fails"), Sim->FocusBuilding(TEXT("no-such-building"), &Error));
	TestFalse(TEXT("an unknown sensor fails"), Sim->FocusSensor(TEXT("no-such-sensor"), &Error));
	TestFalse(TEXT("a bad link index fails"), Sim->FocusLink(-1, &Error));
	TestFalse(TEXT("a huge link index fails"), Sim->FocusLink(Sim->GetDriver().GetGraph().GetLinkCount(), &Error));

	const TArray<FTASensor>& Sensors = Sim->GetDriver().GetSensors().GetSensors();
	if (TestTrue(TEXT("there are sensors"), Sensors.Num() > 0))
	{
		TestTrue(TEXT("focus a sensor"), Sim->FocusSensor(Sensors[0].Id, &Error));
		TestEqual(TEXT("its name"), Sim->GetFocusLabel(), Sensors[0].Name);
	}
	TestTrue(TEXT("focus a road link"), Sim->FocusLink(0, &Error));
	TestTrue(TEXT("the link label says link"), Sim->GetFocusLabel().Contains(TEXT("link")) || Sim->GetFocusLabel().Contains(TEXT("#0")));

	Sim->ClearFocus();
	TestFalse(TEXT("cleared"), Sim->HasFocus());
	TestTrue(TEXT("nothing left of the label"), Sim->GetFocusLabel().IsEmpty());
	Sim->ClearFocus(); // harmless twice

	Sim->FocusFacility(Fac.Id);
	Sim->Stop();
	TestFalse(TEXT("stopping the simulation clears the focus"), Sim->HasFocus());
	return true;
}
