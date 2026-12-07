#include "Misc/AutomationTest.h"
#include "Core/TAProjectSubsystem.h"
#include "Rules/TARuleActions.h"
#include "Rules/TARuleEngine.h"
#include "Rules/TARuleFeeds.h"
#include "Rules/TAUseCaseBlueprints.h"
#include "Rules/TAUseCaseDesigner.h"

// G2-02..G2-09 (BT-97..BT-104): the Use Case Designer's logic (no widgets): details form, WHEN / IF / THEN flow, palette, KPIs,
// connected data, test run, deploy lifecycle and the Deploy & Monitor derivations.

namespace TADesignerTestsPrivate
{
	class FNullSink : public ITARuleActionSink
	{
	public:
		int32 Alerts = 0, Orders = 0, Mails = 0, Sims = 0;
		void PostAlert(const FString&, const FString&, const FGuid&) override { ++Alerts; }
		void AddWorkOrder(const FTAWorkOrder&) override { ++Orders; }
		bool PostMailText(const FString&, const FString&) override { ++Mails; return true; }
		bool StartFloodSimulation(double) override { ++Sims; return true; }
		void PushDashboardStatus(const FGuid&, const FString&) override {}
		FString GetExportDir() const override { return FPaths::ProjectSavedDir() / TEXT("Automation/DesignerTest"); }
		FDateTime GetNowUtc() const override { return FDateTime(2026, 12, 6, 12, 0, 0); }
	};

	struct FDesignerFixture
	{
		TSharedRef<FTAFeedHistory> Feeds = MakeShared<FTAFeedHistory>();
		TSharedRef<FTARuleEngine> Engine = MakeShared<FTARuleEngine>();
		TSharedRef<FNullSink> Sink = MakeShared<FNullSink>();
		TSharedRef<FTAAdvisoryQueue> Advisories = MakeShared<FTAAdvisoryQueue>();
		FTAUseCaseDesigner Designer;
		FDateTime Now = FDateTime(2026, 12, 6, 12, 0, 0);

		FDesignerFixture()
		{
			Feeds->SetDefinitions(FTAFeeds::GetDefaults());
			Engine->SetDataSource(Feeds);
			Engine->SetClock([this]() { return Now; });
			Engine->SetActionSink(Sink);
			// Dry-run only in these tests, but the real handlers answer.
			for (const TSharedRef<ITARuleActionHandler>& H : FTARuleActionHandlers::MakeAll(Sink, Advisories)) { Engine->RegisterActionHandler(H); }
			Designer.SetEngine(Engine);
			Designer.SetFeeds(Feeds);
			Designer.SetBlueprints(FTABlueprintLibrary::LoadAll());
			Designer.SetClock([this]() { return Now; });
		}
		void Set(const TCHAR* Id, double V) { Feeds->Record(Id, Now, V); }
	};

	/** Builds the video's Flood Early Warning rule from scratch, only with designer calls. */
	static void BuildFloodFromScratch(FTAUseCaseDesigner& D)
	{
		D.NewBlank(TEXT("Flood Early Warning"));
		D.SetSector(TEXT("Public Safety"));
		D.SetDeployTo(TEXT("district:west-bay"));
		D.SetObjective(TEXT("Detect coastal surge early."));
		D.ApplyPaletteTrigger(ETARuleTriggerKind::SensorThreshold, false);
		D.SetTriggerSource(TEXT("wl_corniche"));
		D.SetTriggerOperator(ETARuleOperator::RisesAbove);
		D.SetTriggerValue(18.0);
		const int32 C0 = D.AddCondition();
		D.SetCondition(C0, { TEXT("tide_offshore"), ETARuleOperator::IsAbove, 1.8, 0.0, TEXT("") });
		const int32 C1 = D.AddCondition();
		D.SetCondition(C1, { TEXT("wx_forecast_rain"), ETARuleOperator::IsAbove, 60.0, 0.0, TEXT("") });
		D.ApplyPaletteAction(ETARuleActionKind::SendAlert);
		D.ApplyPaletteAction(ETARuleActionKind::RaiseWorkOrder);
		D.ApplyPaletteAction(ETARuleActionKind::NotifyTeam);
		D.ApplyPaletteAction(ETARuleActionKind::RunSimulation);
		D.SetKpi(0, { TEXT("Earlier warning"), TEXT("-45"), TEXT("min"), FName() });
	}
}

using namespace TADesignerTestsPrivate;

#define TA_DESIGNER_TEST(ClassName, Path) \
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(ClassName, Path, EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

TA_DESIGNER_TEST(FTADesignerFlowTest, "TwinArchitect.Designer.FlowEditing")
bool FTADesignerFlowTest::RunTest(const FString& Parameters)
{
	FDesignerFixture F;
	FTAUseCaseDesigner& D = F.Designer;
	BuildFloodFromScratch(D);
	TestEqual(TEXT("7 blocks: 1 trigger + 2 conditions + 4 actions"), D.GetBlockCount(), 7);
	TestEqual(TEXT("captions"), FTAUseCaseDesigner::GetBlockCaption(0), FString(TEXT("WHEN THIS HAPPENS")));
	TestEqual(TEXT("captions"), FTAUseCaseDesigner::GetBlockCaption(1), FString(TEXT("ONLY IF THESE HOLD")));
	TestEqual(TEXT("captions"), FTAUseCaseDesigner::GetBlockCaption(2), FString(TEXT("THEN DO THIS")));
	TestEqual(TEXT("units follow the source (read-only)"), D.Get().Trigger.Unit, FString(TEXT("cm")));
	TestEqual(TEXT("a condition's unit follows too"), D.Get().Conditions.Conditions[0].Unit, FString(TEXT("m")));
	TestTrue(TEXT("dirty"), D.IsDirty());
	TestTrue(TEXT("no invalid fields"), D.GetInvalidFields().Num() == 0);
	TestTrue(TEXT("no empty-state text with conditions"), D.GetConditionsEmptyState().IsEmpty());

	// OR / AND toggle
	TestEqual(TEXT("starts as OR"), D.Get().Conditions.Logic, ETAConditionLogic::Any);
	D.ToggleConditionLogic();
	TestEqual(TEXT("AND after a click"), D.Get().Conditions.Logic, ETAConditionLogic::All);
	D.ToggleConditionLogic();
	TestEqual(TEXT("OR again"), D.Get().Conditions.Logic, ETAConditionLogic::Any);

	// reorder (drag): move the last action to the front
	const ETARuleActionKind LastKind = D.Get().Actions.Last().Kind;
	TestTrue(TEXT("move"), D.MoveAction(3, 0));
	TestEqual(TEXT("it is first now"), D.Get().Actions[0].Kind, LastKind);
	TestEqual(TEXT("and the order is otherwise kept"), D.Get().Actions[1].Kind, ETARuleActionKind::SendAlert);
	TestFalse(TEXT("an out-of-range move is refused"), D.MoveAction(9, 0));
	TestEqual(TEXT("the count is unchanged"), D.Get().Actions.Num(), 4);

	// remove
	TestTrue(TEXT("remove a condition"), D.RemoveCondition(1));
	TestEqual(TEXT("6 blocks"), D.GetBlockCount(), 6);
	TestFalse(TEXT("removing a missing one fails"), D.RemoveCondition(5));
	TestTrue(TEXT("remove an action"), D.RemoveAction(0));
	TestEqual(TEXT("5 blocks"), D.GetBlockCount(), 5);
	D.RemoveCondition(0);
	TestEqual(TEXT("the empty-state text appears"), D.GetConditionsEmptyState(), FString(TEXT("No conditions - the actions run whenever the trigger fires")));

	// parameter rows depend on the trigger type
	D.SetTriggerKind(ETARuleTriggerKind::Schedule);
	D.SetSchedule(ETAScheduleKind::DailyAt, 15, TEXT("05:00"));
	TestEqual(TEXT("a schedule trigger"), D.Get().Trigger.Kind, ETARuleTriggerKind::Schedule);
	TestTrue(TEXT("with no sensor source"), D.Get().Trigger.SourceId.IsEmpty());
	D.SetTriggerKind(ETARuleTriggerKind::SystemEvent);
	D.SetSystemEvent(FName(TEXT("flood.sim.complete")));
	TestEqual(TEXT("an event trigger"), D.Get().Trigger.EventName, FName(TEXT("flood.sim.complete")));
	D.SetTriggerKind(ETARuleTriggerKind::Manual);
	TArray<FString> P;
	TestTrue(TEXT("a manual trigger needs no parameters"), D.CanDeploy(P));

	// action parameters: only the action's own keys; a team / crew is a NAME
	D.SetTriggerKind(ETARuleTriggerKind::SensorThreshold);
	const int32 N = D.AddAction(ETARuleActionKind::NotifyTeam);
	TestTrue(TEXT("a team name is accepted"), D.SetActionParam(N, TEXT("team"), TEXT("Drainage desk")));
	TestFalse(TEXT("an e-mail address is refused"), D.SetActionParam(N, TEXT("team"), TEXT("ops@example.org")));
	TestFalse(TEXT("a phone number is refused"), D.SetActionParam(N, TEXT("team"), TEXT("+97444123456")));
	TestFalse(TEXT("an unknown key is refused"), D.SetActionParam(N, TEXT("password"), TEXT("x")));
	TestEqual(TEXT("the team name stayed"), D.Get().Actions[N].Params.FindRef(TEXT("team")), FString(TEXT("Drainage desk")));
	TestFalse(TEXT("a missing action"), D.SetActionParam(99, TEXT("team"), TEXT("x")));
	return true;
}

TA_DESIGNER_TEST(FTADesignerFormTest, "TwinArchitect.Designer.DetailsAndValidation")
bool FTADesignerFormTest::RunTest(const FString& Parameters)
{
	FDesignerFixture F;
	FTAUseCaseDesigner& D = F.Designer;
	D.NewBlank(TEXT("x"));
	D.SetName(FString::ChrN(120, TEXT('a')));
	TestEqual(TEXT("the name stops at 80"), D.Get().Name.Len(), FTAUseCaseDesigner::MaxNameLength);
	D.SetObjective(FString::ChrN(900, TEXT('b')));
	TestEqual(TEXT("the objective stops at 500"), D.Get().Objective.Len(), FTAUseCaseDesigner::MaxObjectiveLength);
	TestTrue(TEXT("sectors include the card's four"), FTAUseCaseDesigner::GetSectors().Contains(TEXT("Public Safety")) && FTAUseCaseDesigner::GetSectors().Contains(TEXT("Energy & Utilities")));

	// Deploy is disabled with a tooltip while invalid.
	D.SetName(TEXT(""));
	TArray<FString> P;
	TestFalse(TEXT("an empty name cannot deploy"), D.CanDeploy(P));
	TestTrue(TEXT("the tooltip lists the problems"), D.GetDeployTooltip().Contains(TEXT("Name is required")) && D.GetDeployTooltip().Contains(TEXT("Choose a trigger source")));
	TestTrue(TEXT("the red-outline fields"), D.GetInvalidFields().Contains(TEXT("trigger.source")) && D.GetInvalidFields().Contains(TEXT("actions")));
	TestEqual(TEXT("a Draft chip"), D.GetStatusChipText(), FString(TEXT("Draft")));
	TArray<FString> Q;
	TestFalse(TEXT("deploying an invalid rule is refused"), D.Deploy(Q));
	TestTrue(TEXT("with the problems"), Q.Contains(TEXT("Name is required")));
	TestEqual(TEXT("and it stays a draft"), D.Get().Status, ETAUseCaseStatus::Draft);

	// Blueprint rows with LIVE badges.
	TArray<FTAUseCaseDesigner::FBlueprintRow> Rows = D.GetBlueprintRows();
	TestEqual(TEXT("7 blueprint rows"), Rows.Num(), 7);
	TestTrue(TEXT("none LIVE yet"), !Rows.ContainsByPredicate([](const FTAUseCaseDesigner::FBlueprintRow& R) { return R.bLive; }));
	const FTAUseCaseDef& FromBp = D.NewFromBlueprint(FName(TEXT("flood_early_warning")), TEXT("district:west-bay"));
	TestEqual(TEXT("created from the blueprint"), FromBp.Name, FString(TEXT("Flood Early Warning")));
	TestEqual(TEXT("with its 4 actions"), FromBp.Actions.Num(), 4);
	TestEqual(TEXT("a Draft"), FromBp.Status, ETAUseCaseStatus::Draft);
	Rows = D.GetBlueprintRows();
	TestTrue(TEXT("it has an instance but is not LIVE"), Rows[0].bHasInstance && !Rows[0].bLive);
	F.Set(TEXT("wl_corniche"), 6.0); F.Set(TEXT("tide_offshore"), 1.1); F.Set(TEXT("wx_forecast_rain"), 20.0);
	TestTrue(TEXT("deploys"), D.Deploy(P));
	TestEqual(TEXT("a Deployed chip"), D.GetStatusChipText(), FString(TEXT("Deployed")));
	TestTrue(TEXT("the blueprint is LIVE"), D.GetBlueprintRows()[0].bLive);
	TestEqual(TEXT("the toast"), D.GetDeployToast(TEXT("West Bay District - Doha")), FString(TEXT("\"Flood Early Warning\" deployed to West Bay District - Doha - now monitoring")));
	TestFalse(TEXT("nothing to redeploy yet"), D.NeedsRedeploy());
	D.SetTriggerValue(25.0);
	TestTrue(TEXT("an edit after deploy: 'Changes not deployed - Redeploy'"), D.NeedsRedeploy());
	D.RevertToDeployed();
	TestFalse(TEXT("revert clears it"), D.NeedsRedeploy());
	TestEqual(TEXT("and restores the value"), D.Get().Trigger.Value, 18.0);
	D.Undeploy();
	TestEqual(TEXT("undeployed"), D.GetStatusChipText(), FString(TEXT("Draft")));
	TestEqual(TEXT("not LIVE any more"), D.GetBlueprintRows()[0].bLive, false);

	// The dropdown lists the use cases; switching changes what is edited.
	D.NewBlank(TEXT("Second"));
	const TArray<FTAUseCaseDef> All = D.ListUseCases();
	TestEqual(TEXT("three use cases in the dropdown (the first draft, the blueprint one, the new one)"), All.Num(), 3);
	TestTrue(TEXT("open the blueprint one"), D.Open(All[1].Id));
	TestEqual(TEXT("the editor switched"), D.Get().Name, FString(TEXT("Flood Early Warning")));
	TestFalse(TEXT("opening an unknown one fails"), D.Open(FGuid::NewGuid()));
	return true;
}

TA_DESIGNER_TEST(FTADesignerPaletteTest, "TwinArchitect.Designer.Palette")
bool FTADesignerPaletteTest::RunTest(const FString& Parameters)
{
	FDesignerFixture F;
	FTAUseCaseDesigner& D = F.Designer;
	D.NewBlank(TEXT("Palette"));
	TestEqual(TEXT("the palette has 4 trigger types"), FTAUseCaseDesigner::GetPaletteTriggers().Num(), 4);
	TestEqual(TEXT("and 7 action types"), FTAUseCaseDesigner::GetPaletteActions().Num(), 7);
	for (const FTABlockDescriptor& A : FTAUseCaseDesigner::GetPaletteActions())
	{
		TestTrue(*FString::Printf(TEXT("%s: title, caption, tooltip"), *A.Title), !A.Title.IsEmpty() && !A.Caption.IsEmpty() && !A.Tooltip.IsEmpty());
		TestTrue(*FString::Printf(TEXT("%s: 'simulated in this version'"), *A.Title), A.bSimulated);
	}
	// Every action tile appends.
	for (const FTABlockDescriptor& A : FTAUseCaseDesigner::GetPaletteActions())
	{
		TestEqual(*FString::Printf(TEXT("%s appends"), *A.Title), D.ApplyPaletteAction(A.ActionKind), ETAPaletteResult::Applied);
	}
	TestEqual(TEXT("all 7 are in THEN"), D.Get().Actions.Num(), 7);
	TestTrue(TEXT("each starts with its default parameters"), D.Get().Actions[0].Params.Contains(TEXT("severity")));
	// A trigger tile replaces; no confirm while nothing is configured.
	TestEqual(TEXT("replacing an unconfigured trigger needs no confirm"), D.ApplyPaletteTrigger(ETARuleTriggerKind::Schedule, false), ETAPaletteResult::Applied);
	TestEqual(TEXT("a configured trigger asks first"), D.ApplyPaletteTrigger(ETARuleTriggerKind::SystemEvent, false), ETAPaletteResult::NeedsConfirm);
	TestEqual(TEXT("and was not changed"), D.Get().Trigger.Kind, ETARuleTriggerKind::Schedule);
	TestEqual(TEXT("with the confirmation it is replaced"), D.ApplyPaletteTrigger(ETARuleTriggerKind::SystemEvent, true), ETAPaletteResult::Applied);
	TestEqual(TEXT("now an event trigger"), D.Get().Trigger.Kind, ETARuleTriggerKind::SystemEvent);
	// Drop at a position.
	TestEqual(TEXT("a drop inserts"), D.DropPaletteAction(ETARuleActionKind::PublicAdvisory, 0), ETAPaletteResult::Applied);
	TestEqual(TEXT("at the front"), D.Get().Actions[0].Kind, ETARuleActionKind::PublicAdvisory);
	TestEqual(TEXT("a drop past the end appends"), D.DropPaletteAction(ETARuleActionKind::SendAlert, 99), ETAPaletteResult::Applied);
	TestEqual(TEXT("the last one"), D.Get().Actions.Last().Kind, ETARuleActionKind::SendAlert);
	return true;
}

TA_DESIGNER_TEST(FTADesignerRightColumnTest, "TwinArchitect.Designer.RightColumn")
bool FTADesignerRightColumnTest::RunTest(const FString& Parameters)
{
	FDesignerFixture F;
	FTAUseCaseDesigner& D = F.Designer;
	D.NewFromBlueprint(FName(TEXT("flood_early_warning")));
	// KPI tiles: 4 targets, labelled as targets; sensor uptime measured when the app can.
	TArray<FTAKpiTile> Tiles = D.GetKpiTiles();
	TestEqual(TEXT("4 KPI tiles"), Tiles.Num(), 4);
	TestEqual(TEXT("the first target"), Tiles[0].Label, FString(TEXT("Earlier warning")));
	TestEqual(TEXT("its value"), Tiles[0].Target, FString(TEXT("-45")));
	TestFalse(TEXT("a pure target has no actual"), Tiles[0].bHasActual);
	for (int32 I = 0; I < 30; ++I) { F.Now += FTimespan::FromSeconds(1); F.Set(TEXT("wl_corniche"), 6.0); }
	Tiles = D.GetKpiTiles();
	TestTrue(TEXT("sensor uptime is measured"), Tiles[2].bHasActual && Tiles[2].Actual.StartsWith(TEXT("100")));
	// KPI edit persists.
	D.SetKpi(0, { TEXT("Earlier warning"), TEXT("-60"), TEXT("min"), FName() });
	TestEqual(TEXT("an edited target"), D.GetKpiTiles()[0].Target, FString(TEXT("-60")));
	D.SetKpi(4, { TEXT("New KPI"), TEXT("5"), TEXT(""), FName() });
	TestEqual(TEXT("a fifth KPI can be added"), D.GetKpiTiles().Num(), 5);
	D.SetKpi(99, { TEXT("Nope"), TEXT("5"), TEXT(""), FName() });
	TestEqual(TEXT("a bad index changes nothing"), D.GetKpiTiles().Num(), 5);

	// Connected data: derived from the rule, with status dots.
	F.Set(TEXT("tide_offshore"), 1.1);
	TArray<FTAConnectedSource> Src = D.GetConnectedData();
	TestEqual(TEXT("three sources"), Src.Num(), 3);
	TestTrue(TEXT("the trigger source is first"), Src[0].bIsTrigger && Src[0].SourceId == TEXT("wl_corniche"));
	TestEqual(TEXT("live (fresh sample)"), Src[0].State, ETASourceState::Live);
	TestEqual(TEXT("SYN tag"), Src[0].Tag, FString(TEXT("SYN")));
	TestEqual(TEXT("a source that never reported is off"), Src[2].State, ETASourceState::Off);
	F.Now += FTimespan::FromSeconds(150);
	Src = D.GetConnectedData();
	TestEqual(TEXT("stale after 2 minutes"), Src[0].State, ETASourceState::Stale);
	F.Feeds->SetOnline(TEXT("wl_corniche"), false);
	TestEqual(TEXT("off when it stops answering"), D.GetConnectedData()[0].State, ETASourceState::Off);
	return true;
}

TA_DESIGNER_TEST(FTADesignerTestRunTest, "TwinArchitect.Designer.TestRunAndLog")
bool FTADesignerTestRunTest::RunTest(const FString& Parameters)
{
	FDesignerFixture F;
	FTAUseCaseDesigner& D = F.Designer;
	BuildFloodFromScratch(D);
	D.TestRun(true, false);
	TestEqual(TEXT("a dry run changes nothing outside"), F.Sink->Alerts + F.Sink->Orders + F.Sink->Mails + F.Sink->Sims, 0);
	const TArray<FString> Lines = D.GetLogLines();
	TestTrue(TEXT("the log has the test lines, marked TEST"), Lines.Num() >= 6 && Lines[0].Contains(TEXT("TEST")));
	TestTrue(TEXT("with timestamps HH:MM:SS"), Lines[0].Len() > 8 && Lines[0][2] == TEXT(':') && Lines[0][5] == TEXT(':'));
	TestEqual(TEXT("TRIGGERS FIRED counts deployed fires only"), D.GetTriggersFired(), 0);
	D.TestRun(false, false);
	TestTrue(TEXT("a failing-conditions run says so"), D.GetLogLines().ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("Conditions failed")); }));

	// The video rule deploys and round-trips through the project JSON.
	TArray<FString> P;
	F.Set(TEXT("wl_corniche"), 6.0); F.Set(TEXT("tide_offshore"), 1.1); F.Set(TEXT("wx_forecast_rain"), 20.0);
	TestTrue(TEXT("it deploys"), D.Deploy(P));
	FTAProjectData Data;
	Data.UseCases = F.Engine->GetUseCases();
	FString Json;
	UTAProjectSubsystem::SerializeProjectToJson(Data, Json);
	FTAProjectData Back;
	TestTrue(TEXT("the project round-trips"), UTAProjectSubsystem::DeserializeProjectFromJson(Json, Back));
	if (TestEqual(TEXT("one use case"), Back.UseCases.Num(), 1))
	{
		const FTAUseCaseDef& U = Back.UseCases[0];
		TestEqual(TEXT("status"), U.Status, ETAUseCaseStatus::Deployed);
		TestEqual(TEXT("4 actions"), U.Actions.Num(), 4);
		TestEqual(TEXT("2 conditions"), U.Conditions.Conditions.Num(), 2);
		TestEqual(TEXT("threshold"), U.Trigger.Value, 18.0);
		TestFalse(TEXT("a snapshot exists for Revert"), U.DeployedSnapshotJson.IsEmpty());
	}
	return true;
}

TA_DESIGNER_TEST(FTADesignerMonitorTest, "TwinArchitect.Designer.DeployAndMonitor")
bool FTADesignerMonitorTest::RunTest(const FString& Parameters)
{
	FDesignerFixture F;
	FTAUseCaseDesigner& D = F.Designer;
	D.NewFromBlueprint(FName(TEXT("flood_early_warning")), TEXT("district:west-bay"));
	F.Set(TEXT("wl_corniche"), 6.0); F.Set(TEXT("tide_offshore"), 1.1); F.Set(TEXT("wx_forecast_rain"), 20.0);
	TArray<FString> P;
	TestTrue(TEXT("deployed"), D.Deploy(P));
	const FGuid Id = D.Get().Id;
	F.Engine->Tick();

	TArray<FTAMonitorCard> Cards = FTAMonitorModel::BuildCards(*F.Engine);
	if (!TestEqual(TEXT("one card"), Cards.Num(), 1)) { return false; }
	TestEqual(TEXT("monitoring"), Cards[0].State, ETAUseCaseLiveState::Monitoring);
	TestEqual(TEXT("its text"), Cards[0].StateText, FString(TEXT("Monitoring")));
	TestEqual(TEXT("the trigger source drives the map pin"), Cards[0].TriggerSourceId, FString(TEXT("wl_corniche")));
	TArray<FTAWorkOrder> Orders;
	TestEqual(TEXT("header with nothing yet"), FTAMonitorModel::BuildHeader(*F.Engine, Orders, F.Now), FString(TEXT("1 deployed - 0 triggered today - 0 open work orders")));

	// Force a trigger: Triggered, then Cooling down; timeline and header.
	F.Now += FTimespan::FromSeconds(60);
	F.Set(TEXT("wl_corniche"), 19.0); F.Set(TEXT("tide_offshore"), 2.0);
	F.Engine->Tick();
	Cards = FTAMonitorModel::BuildCards(*F.Engine);
	TestEqual(TEXT("triggered"), Cards[0].State, ETAUseCaseLiveState::Triggered);
	TestTrue(TEXT("the last fired time is shown"), Cards[0].LastFiredUtc.GetTicks() != 0);
	F.Now += FTimespan::FromSeconds(120);
	TestEqual(TEXT("then cooling down"), F.Engine->GetLiveState(Id), ETAUseCaseLiveState::CoolingDown);
	const TArray<FTAMonitorModel::FFiredEntry> Timeline = FTAMonitorModel::BuildTimeline(*F.Engine, Id);
	TestEqual(TEXT("one entry"), Timeline.Num(), 1);
	TestEqual(TEXT("its outcome"), Timeline[0].Outcome, FString(TEXT("conditions passed")));
	Orders.Add(FTAWorkOrder());
	FTAWorkOrder Done;
	Done.Status = ETAWorkOrderStatus::Done;
	Orders.Add(Done);
	TestEqual(TEXT("header counts"), FTAMonitorModel::BuildHeader(*F.Engine, Orders, F.Now), FString(TEXT("1 deployed - 1 triggered today - 1 open work orders")));

	// Pause / resume.
	F.Engine->Pause(Id);
	TestEqual(TEXT("paused"), FTAMonitorModel::BuildCards(*F.Engine)[0].State, ETAUseCaseLiveState::Paused);
	F.Engine->Resume(Id);
	TestEqual(TEXT("resumed"), F.Engine->Find(Id)->Status, ETAUseCaseStatus::Deployed);

	// Work-order transitions: Open -> In progress -> Done only.
	FTAWorkOrder W;
	TestFalse(TEXT("Open -> Done is not allowed"), FTAMonitorModel::Advance(W, ETAWorkOrderStatus::Done));
	TestTrue(TEXT("Open -> In progress"), FTAMonitorModel::Advance(W, ETAWorkOrderStatus::InProgress));
	TestFalse(TEXT("back to Open is not allowed"), FTAMonitorModel::Advance(W, ETAWorkOrderStatus::Open));
	TestTrue(TEXT("In progress -> Done"), FTAMonitorModel::Advance(W, ETAWorkOrderStatus::Done));
	TestFalse(TEXT("Done stays Done"), FTAMonitorModel::Advance(W, ETAWorkOrderStatus::InProgress));
	return true;
}
