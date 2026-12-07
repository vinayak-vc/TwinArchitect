#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "Decide/TADecideModel.h"
#include "Twin/TATwinSimService.h"
#include "UI/TADecideDrawer.h"

// BT-85: the Decide step - view-model, severity colours, delivery status, the drawer's states and the service's open / close rules.

namespace TADecideStepTestsPrivate
{
	static FTAAgencyBrief Brief(const TCHAR* Id, const TCHAR* Name, ETABriefSeverity Sev, bool bDraft = false)
	{
		FTAAgencyBrief B;
		B.AgencyId = Id; B.AgencyName = Name; B.Severity = Sev; B.bDraftAgency = bDraft; B.Action = TEXT("Do the thing");
		B.RunLabel = TEXT("Doha - t+180 min of 180");
		B.Kpis = { { TEXT("BUILDINGS"), TEXT("370"), 370.0 }, { TEXT("PEAK DEPTH"), TEXT("2.6 m"), 2.6 }, { TEXT("X"), TEXT("1"), 1.0 } };
		return B;
	}

	static FTAInsightsModel Insights()
	{
		FTAInsightsModel M;
		M.bHasRun = true;
		M.Buildings.CentreValue = 370;
		M.Buildings.Slices = { { TEXT("< 0.3 m"), 36, FLinearColor::White }, { TEXT("0.3-0.8 m"), 76, FLinearColor::White }, { TEXT("0.8-1.5 m"), 82, FLinearColor::White }, { TEXT("> 1.5 m"), 176, FLinearColor::White } };
		M.Sensors.CentreValue = 5;
		M.Sensors.Slices = { { TEXT("Breached"), 2, FLinearColor::Red }, { TEXT("Online"), 3, FLinearColor::Green } };
		return M;
	}

	static FTASimSnapshot Snapshot()
	{
		FTASimSnapshot S;
		S.TimeMin = 180.f; S.DurationMin = 180.f; S.MaxDepthM = 2.6f; S.WetAreaHa = 341.f; S.ClosedLinks = 601;
		S.Reroutes.Rerouted = 347;
		S.Impact.RoadsClosedM = 31000.0; S.Impact.RoadsTotalM = 635000.0;
		return S;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADecideModelTest, "TwinArchitect.DecideStep.Model",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADecideModelTest::RunTest(const FString& Parameters)
{
	using namespace TADecideStepTestsPrivate;
	TestEqual(TEXT("critical is red"), FTADecideModelBuilder::SeverityColour(ETABriefSeverity::Critical), FLinearColor(0.78f, 0.13f, 0.23f, 1.f));
	TestTrue(TEXT("the four severities have four colours"), FTADecideModelBuilder::SeverityColour(ETABriefSeverity::Critical) != FTADecideModelBuilder::SeverityColour(ETABriefSeverity::High)
		&& FTADecideModelBuilder::SeverityColour(ETABriefSeverity::High) != FTADecideModelBuilder::SeverityColour(ETABriefSeverity::Medium)
		&& FTADecideModelBuilder::SeverityColour(ETABriefSeverity::Medium) != FTADecideModelBuilder::SeverityColour(ETABriefSeverity::Normal));
	const FLinearColor High = FTADecideModelBuilder::SeverityColour(ETABriefSeverity::High);
	TestTrue(TEXT("high is amber (red high, blue low)"), High.R > 0.8f && High.B < 0.4f);
	const FLinearColor Normal = FTADecideModelBuilder::SeverityColour(ETABriefSeverity::Normal);
	TestTrue(TEXT("normal is green"), Normal.G > Normal.R && Normal.G > Normal.B);

	TestEqual(TEXT("status words"), FTADecideModelBuilder::StatusLabel(ETADisseminateStatus::Queued), FString(TEXT("QUEUED")));
	TestEqual(TEXT("sending"), FTADecideModelBuilder::StatusLabel(ETADisseminateStatus::Sending), FString(TEXT("SENDING")));
	TestEqual(TEXT("sent"), FTADecideModelBuilder::StatusLabel(ETADisseminateStatus::Sent), FString(TEXT("SENT")));
	TestEqual(TEXT("failed"), FTADecideModelBuilder::StatusLabel(ETADisseminateStatus::Failed), FString(TEXT("FAILED")));
	TestEqual(TEXT("saved"), FTADecideModelBuilder::StatusLabel(ETADisseminateStatus::Saved), FString(TEXT("SAVED")));

	const TArray<FTAAgencyBrief> Briefs = { Brief(TEXT("civil_defense"), TEXT("Civil Defense"), ETABriefSeverity::Critical), Brief(TEXT("mme"), TEXT("MME (draft)"), ETABriefSeverity::Medium, true), Brief(TEXT("iccc"), TEXT("ICCC"), ETABriefSeverity::Normal) };
	FTADecideModel M = FTADecideModelBuilder::Build(Briefs, Insights(), Snapshot(), nullptr);
	TestTrue(TEXT("has a run"), M.bHasRun);
	TestEqual(TEXT("one card per brief"), M.Cards.Num(), 3);
	TestEqual(TEXT("in order"), M.Cards[0].AgencyId, FString(TEXT("civil_defense")));
	TestEqual(TEXT("severity label"), M.Cards[0].SeverityLabel, FString(TEXT("CRITICAL")));
	TestEqual(TEXT("severity colour on the card"), M.Cards[0].SeverityColour, FTADecideModelBuilder::SeverityColour(ETABriefSeverity::Critical));
	TestTrue(TEXT("draft flag carried"), M.Cards[1].bDraft && !M.Cards[0].bDraft);
	TestEqual(TEXT("three KPIs"), M.Cards[0].Kpis.Num(), 3);
	TestEqual(TEXT("nothing sent yet: READY"), M.Cards[0].StatusLabel, FString(TEXT("READY")));
	TestFalse(TEXT("no delivery yet"), M.bAnyDelivery);
	TestEqual(TEXT("run label from the briefs"), M.RunLabel, FString(TEXT("Doha - t+180 min of 180")));
	TestEqual(TEXT("the buildings breakdown comes through"), M.Buildings.CentreValue, 370);

	if (TestEqual(TEXT("four KPI bars"), M.Bars.Num(), 4))
	{
		TestEqual(TEXT("peak depth text"), M.Bars[0].ValueText, FString(TEXT("2.6 m")));
		TestEqual(TEXT("area text"), M.Bars[1].ValueText, FString(TEXT("341 ha")));
		TestEqual(TEXT("roads text"), M.Bars[2].ValueText, FString(TEXT("601 links · 347 reroutes")));
		TestEqual(TEXT("sensors text"), M.Bars[3].ValueText, FString(TEXT("2/5")));
		TestEqual(TEXT("sensors fraction"), M.Bars[3].Fraction, 0.4f, 0.001f);
		TestEqual(TEXT("peak fraction against 3 m"), M.Bars[0].Fraction, 2.6f / 3.f, 0.001f);
		for (const FTADecideKpiBar& B : M.Bars) { TestTrue(TEXT("fractions stay in 0..1"), B.Fraction >= 0.f && B.Fraction <= 1.f); }
	}
	FTASimSnapshot Huge = Snapshot();
	Huge.MaxDepthM = 9.f; Huge.WetAreaHa = 5000.f;
	const FTADecideModel Big = FTADecideModelBuilder::Build(Briefs, Insights(), Huge, nullptr);
	TestEqual(TEXT("a deeper flood than the scale clamps to 1"), Big.Bars[0].Fraction, 1.f);
	TestEqual(TEXT("so does a larger area"), Big.Bars[1].Fraction, 1.f);

	// Delivery status follows the sender.
	struct FPending { FString Id; TFunction<void(bool, const FString&)> Done; };
	TSharedRef<TArray<FPending>> Pending = MakeShared<TArray<FPending>>();
	TSharedRef<FTADisseminator> D = MakeShared<FTADisseminator>();
	TArray<FTADisseminateItem> Items;
	for (const FTAAgencyBrief& B : Briefs) { FTADisseminateItem It; It.AgencyId = B.AgencyId; It.AgencyName = B.AgencyName; It.Body = TEXT("t"); Items.Add(It); }
	D->Begin(Items, true, [Pending](const FString& Id, const FString&, TFunction<void(bool, const FString&)> Done) { Pending->Add({ Id, MoveTemp(Done) }); });
	M = FTADecideModelBuilder::Build(Briefs, Insights(), Snapshot(), &D.Get());
	TestTrue(TEXT("delivery started"), M.bAnyDelivery);
	TestEqual(TEXT("sending"), M.Cards[0].StatusLabel, FString(TEXT("SENDING")));
	(*Pending)[0].Done(true, FString());
	(*Pending)[1].Done(false, TEXT("HTTP 500"));
	M = FTADecideModelBuilder::Build(Briefs, Insights(), Snapshot(), &D.Get());
	TestEqual(TEXT("first agency sent"), M.Cards[0].StatusLabel, FString(TEXT("SENT")));
	TestTrue(TEXT("second one failed once and goes again: not yet FAILED"), M.Cards[1].StatusLabel == TEXT("SENDING") || M.Cards[1].StatusLabel == TEXT("QUEUED"));
	TestEqual(TEXT("third still sending"), M.Cards[2].StatusLabel, FString(TEXT("SENDING")));

	TestFalse(TEXT("no run: nothing to decide"), FTADecideModelBuilder::Build(Briefs, FTAInsightsModel(), Snapshot(), nullptr).bHasRun);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADecideDrawerTest, "TwinArchitect.DecideStep.Drawer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADecideDrawerTest::RunTest(const FString& Parameters)
{
	using namespace TADecideStepTestsPrivate;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTADecideDrawer* D = CreateWidget<UTADecideDrawer>(World, UTADecideDrawer::StaticClass());
	if (!TestNotNull(TEXT("drawer"), D)) { return false; }
	TSharedPtr<SWidget> Slate = D->TakeWidget();

	TestTrue(TEXT("the intro is the spec's"), FString(UTADecideDrawer::IntroText()).StartsWith(TEXT("Model to decision on one screen.")));
	TestTrue(TEXT("always labelled a simulation"), FString(UTADecideDrawer::SimulationLabel()).Contains(TEXT("SIMULATION")));

	D->SetModel(FTADecideModel());
	D->OpenDrawer();
	TestTrue(TEXT("no run: the empty state"), D->IsEmptyShown());

	const TArray<FTAAgencyBrief> Briefs = { Brief(TEXT("a"), TEXT("A"), ETABriefSeverity::Critical), Brief(TEXT("b"), TEXT("B"), ETABriefSeverity::High), Brief(TEXT("c"), TEXT("C"), ETABriefSeverity::Normal), Brief(TEXT("d"), TEXT("D"), ETABriefSeverity::Medium) };
	D->SetModel(FTADecideModelBuilder::Build(Briefs, Insights(), Snapshot(), nullptr));
	TestFalse(TEXT("a run: no empty state"), D->IsEmptyShown());
	TestEqual(TEXT("a card per agency"), D->GetCardCountShown(), 4);
	TestEqual(TEXT("four KPI bars"), D->GetBarCountShown(), 4);
	TestEqual(TEXT("cards read READY"), D->GetCardStatusShown(0), FString(TEXT("READY")));

	// The status pill updates when the model changes (an event).
	TSharedRef<FTADisseminator> Disseminator = MakeShared<FTADisseminator>();
	TArray<FTADisseminateItem> Items;
	for (const FTAAgencyBrief& B : Briefs) { FTADisseminateItem It; It.AgencyId = B.AgencyId; It.Body = TEXT("t"); Items.Add(It); }
	Disseminator->Begin(Items, true, [](const FString&, const FString&, TFunction<void(bool, const FString&)> Done) { Done(true, FString()); });
	D->SetModel(FTADecideModelBuilder::Build(Briefs, Insights(), Snapshot(), &Disseminator.Get()));
	TestEqual(TEXT("the pill now says SENT"), D->GetCardStatusShown(0), FString(TEXT("SENT")));
	TestEqual(TEXT("for every card"), D->GetCardStatusShown(3), FString(TEXT("SENT")));
	TestEqual(TEXT("still four cards"), D->GetCardCountShown(), 4);

	D->Advance(0.5f);
	TestEqual(TEXT("slid in"), D->GetSlideAlpha(), 1.f);
	bool bClosed = false;
	D->OnClosed = [&bClosed]() { bClosed = true; };
	D->CloseDrawer();
	TestTrue(TEXT("closing calls back"), bClosed && !D->IsDrawerOpen());
	D->ReleaseSlateResources(true);
	Slate.Reset();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADecideServiceTest2, "TwinArchitect.DecideStep.Service",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTADecideServiceTest2::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTATwinSimService* Sim = World ? World->GetSubsystem<UTATwinSimService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Sim)) { return false; }
	TestFalse(TEXT("no run: an empty decide model"), Sim->BuildDecideModel().bHasRun);

	Sim->SetHeadlessForTest([](double Lat, double Lon, double& Alt)
	{
		const double Bowl = 7.0 * FMath::Exp(-(FMath::Square((Lat - 25.3175) / 0.012) + FMath::Square((Lon - 51.52) / 0.012)));
		Alt = 20.0 + (Lat - 25.29) * 100.0 - Bowl;
		return true;
	});
	FString Error;
	if (!TestTrue(TEXT("start"), Sim->Start(&Error))) { AddError(Error); return false; }
	Sim->SeekTo(120.f);
	Sim->Play();
	TestTrue(TEXT("playing"), Sim->IsPlaying());

	Sim->OpenDecide();
	TestTrue(TEXT("decide is open"), Sim->IsDecideOpen());
	TestFalse(TEXT("the storm is paused where it stands"), Sim->IsPlaying());
	TestEqual(TEXT("at the same minute"), Sim->GetDriver().GetSnapshot().TimeMin, 120.f);
	FTADecideModel M = Sim->BuildDecideModel();
	TestTrue(TEXT("a model"), M.bHasRun);
	TestEqual(TEXT("six agency cards"), M.Cards.Num(), 6);
	TestEqual(TEXT("not delivered yet"), M.Cards[0].StatusLabel, FString(TEXT("READY")));

	// Disseminate: the cards turn SENT.
	TArray<FTAAgencyBrief> Briefs;
	if (!TestTrue(TEXT("briefs"), Sim->GenerateBriefs(Briefs, &Error))) { AddError(Error); return false; }
	TestTrue(TEXT("disseminate"), Sim->ExecuteDisseminate(Briefs, TEXT("decide-test"), true, [](const FString&, const FString&, TFunction<void(bool, const FString&)> Done) { Done(true, FString()); }, &Error));
	M = Sim->BuildDecideModel();
	TestTrue(TEXT("delivery is visible"), M.bAnyDelivery);
	for (const FTADecideCard& C : M.Cards) { TestEqual(*FString::Printf(TEXT("%s is SENT"), *C.AgencyId), C.StatusLabel, FString(TEXT("SENT"))); }
	IFileManager::Get().DeleteDirectory(*Sim->GetLastExportDir(), false, true);

	// Insights and Decide exclude each other; Esc / close / stop end Decide.
	Sim->OpenInsights();
	TestFalse(TEXT("opening insights closes decide"), Sim->IsDecideOpen());
	TestTrue(TEXT("insights open"), Sim->IsInsightsOpen());
	Sim->OpenDecide();
	TestFalse(TEXT("opening decide closes insights"), Sim->IsInsightsOpen());
	TestTrue(TEXT("decide open"), Sim->IsDecideOpen());
	Sim->ToggleDecide();
	TestFalse(TEXT("toggle closes"), Sim->IsDecideOpen());
	Sim->OpenDecide();
	Sim->Stop();
	TestFalse(TEXT("stopping the simulation closes decide"), Sim->IsDecideOpen());
	return true;
}
