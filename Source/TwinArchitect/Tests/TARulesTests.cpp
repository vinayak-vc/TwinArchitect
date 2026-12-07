#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rules/TARuleActions.h"
#include "Rules/TARuleEngine.h"
#include "Rules/TARuleEvaluator.h"
#include "Rules/TARuleFeeds.h"
#include "Rules/TAUseCaseBlueprints.h"

// G2-01 / G2-06 / G2-08 / G2-10 (BT-96, BT-101, BT-103, BT-105): the rule engine v2, its action handlers, the feeds and the blueprints.
// Everything runs headless: a fake clock, the history data source as the fake sensors, a fake sink (temp folder).

namespace TARulesTestsPrivate
{
	/** Records every effect of the action handlers. */
	class FFakeSink : public ITARuleActionSink
	{
	public:
		TArray<FString> Alerts;
		TArray<FTAWorkOrder> Orders;
		TArray<FString> Mails;
		TArray<FString> MailFiles;
		TArray<double> Simulations;
		TArray<FString> Dashboard;
		FString ExportDir;
		FDateTime Now = FDateTime(2026, 12, 6, 12, 0, 0);
		bool bMailOk = true;

		void PostAlert(const FString& Severity, const FString& Message, const FGuid&) override { Alerts.Add(Severity + TEXT(": ") + Message); }
		void AddWorkOrder(const FTAWorkOrder& O) override { Orders.Add(O); }
		bool PostMailText(const FString& Text, const FString& File) override { if (!bMailOk) { return false; } Mails.Add(Text); MailFiles.Add(File); return true; }
		bool StartFloodSimulation(double Mm) override { Simulations.Add(Mm); return true; }
		void PushDashboardStatus(const FGuid&, const FString& S) override { Dashboard.Add(S); }
		FString GetExportDir() const override { return ExportDir; }
		FDateTime GetNowUtc() const override { return Now; }
	};

	struct FFixture
	{
		TSharedRef<FTAFeedHistory> Feeds = MakeShared<FTAFeedHistory>();
		TSharedRef<FTARuleEngine> Engine = MakeShared<FTARuleEngine>();
		TSharedRef<FFakeSink> Sink = MakeShared<FFakeSink>();
		TSharedRef<FTAAdvisoryQueue> Advisories = MakeShared<FTAAdvisoryQueue>();
		FDateTime Now = FDateTime(2026, 12, 6, 12, 0, 0);
		FString Dir;

		FFixture(bool bRealHandlers = true)
		{
			Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / (TEXT("Rules_") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
			Sink->ExportDir = Dir;
			Feeds->SetDefinitions(FTAFeeds::GetDefaults());
			Engine->SetDataSource(Feeds);
			Engine->SetClock([this]() { return Now; });
			Engine->SetActionSink(Sink);
			if (bRealHandlers)
			{
				for (const TSharedRef<ITARuleActionHandler>& H : FTARuleActionHandlers::MakeAll(Sink, Advisories)) { Engine->RegisterActionHandler(H); }
			}
		}
		~FFixture() { IFileManager::Get().DeleteDirectory(*Dir, false, true); }

		void Set(const TCHAR* Id, double V) { Feeds->Record(Id, Now, V); Sink->Now = Now; }
		void Advance(double Seconds) { Now += FTimespan::FromSeconds(Seconds); Sink->Now = Now; }
		/** Sets values then runs one engine step. */
		void Step(const TCHAR* Id, double V, double Seconds = 1.0) { Advance(Seconds); Set(Id, V); Engine->Tick(); }

		FTAUseCaseDef AddUseCase(const FTAUseCaseDef& UC) { Engine->Upsert(UC); return UC; }
	};

	static FTAUseCaseDef MakeWaterRule(ETARuleActionKind A0 = ETARuleActionKind::SendAlert)
	{
		FTAUseCaseDef UC;
		UC.Id = FGuid::NewGuid();
		UC.Name = TEXT("Flood test");
		UC.DeployToDistrictId = TEXT("district:west-bay");
		UC.Trigger.Kind = ETARuleTriggerKind::SensorThreshold;
		UC.Trigger.SourceId = TEXT("wl_corniche");
		UC.Trigger.Operator = ETARuleOperator::RisesAbove;
		UC.Trigger.Value = 18.0;
		UC.Trigger.Unit = TEXT("cm");
		UC.Actions.Add(FTARuleCatalogue::MakeAction(A0));
		return UC;
	}

	static int32 Count(const FTARuleEngine& E, ETARuleActivityKind Kind, const FGuid& Id)
	{
		int32 N = 0;
		for (const FTARuleActivity& A : E.GetActivity()) { N += (A.Kind == Kind && A.UseCaseId == Id) ? 1 : 0; }
		return N;
	}

	static bool AnyDetail(const FTARuleEngine& E, ETARuleActivityKind Kind, const FString& Part)
	{
		return E.GetActivity().ContainsByPredicate([&](const FTARuleActivity& A) { return A.Kind == Kind && A.Detail.Contains(Part); });
	}

	/** A handler that answers as scripted. */
	class FScripted : public ITARuleActionHandler
	{
	public:
		enum class EMode { Ok, Fail, Never };
		FScripted(ETARuleActionKind K, EMode M, TArray<FString>* OrderLog) : Kind(K), Mode(M), Log(OrderLog) {}
		ETARuleActionKind GetKind() const override { return Kind; }
		void Execute(const FTARuleActionContext&, TFunction<void(FTARuleActionResult)> OnDone) override
		{
			Log->Add(FString::FromInt(static_cast<int32>(Kind)));
			if (Mode == EMode::Never) { Pending = OnDone; return; }
			OnDone({ Mode == EMode::Ok ? FTARuleActionResult::EStatus::Ok : FTARuleActionResult::EStatus::Failed, TEXT("scripted") });
		}
		ETARuleActionKind Kind;
		EMode Mode;
		TArray<FString>* Log;
		TFunction<void(FTARuleActionResult)> Pending;
	};
}

using namespace TARulesTestsPrivate;

#define TA_RULE_TEST(ClassName, Path) \
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(ClassName, Path, EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

// ---------------------------------------------------------------------------------------------
// The pure evaluator
// ---------------------------------------------------------------------------------------------

TA_RULE_TEST(FTARulesCompareTest, "TwinArchitect.Rules.CompareOperators")
bool FTARulesCompareTest::RunTest(const FString& Parameters)
{
	using Op = ETARuleOperator;
	TestFalse(TEXT("equal is not above"), FTARuleEvaluator::Compare(Op::IsAbove, 18.0, 18.0, 0.0));
	TestTrue(TEXT("just above"), FTARuleEvaluator::Compare(Op::IsAbove, 18.01, 18.0, 0.0));
	TestFalse(TEXT("equal is not below"), FTARuleEvaluator::Compare(Op::IsBelow, 18.0, 18.0, 0.0));
	TestTrue(TEXT("just below"), FTARuleEvaluator::Compare(Op::FallsBelow, 17.99, 18.0, 0.0));
	TestTrue(TEXT("rises above = above"), FTARuleEvaluator::Compare(Op::RisesAbove, 19.0, 18.0, 0.0));
	TestTrue(TEXT("equals"), FTARuleEvaluator::Compare(Op::Equals, 1.0, 1.0, 0.0));
	TestFalse(TEXT("not equal"), FTARuleEvaluator::Compare(Op::Equals, 1.0, 1.1, 0.0));
	TestTrue(TEXT("between includes the low bound"), FTARuleEvaluator::Compare(Op::Between, 5.0, 5.0, 10.0));
	TestTrue(TEXT("between includes the high bound"), FTARuleEvaluator::Compare(Op::Between, 10.0, 5.0, 10.0));
	TestFalse(TEXT("outside"), FTARuleEvaluator::Compare(Op::Between, 10.1, 5.0, 10.0));
	TestTrue(TEXT("a reversed range works"), FTARuleEvaluator::Compare(Op::Between, 7.0, 10.0, 5.0));
	TestFalse(TEXT("RiseInWindow is not a plain comparison"), FTARuleEvaluator::Compare(Op::RiseInWindow, 100.0, 1.0, 0.0));
	TestFalse(TEXT("NaN never compares"), FTARuleEvaluator::Compare(Op::IsAbove, NAN, 1.0, 0.0));
	TestFalse(TEXT("Inf threshold never compares"), FTARuleEvaluator::Compare(Op::IsAbove, 5.0, INFINITY, 0.0));
	TestEqual(TEXT("hysteresis is 2 % of the threshold"), FTARuleEvaluator::Hysteresis(100.0), 2.0, 1e-9);
	TestEqual(TEXT("at least 0.01"), FTARuleEvaluator::Hysteresis(0.0), 0.01, 1e-9);
	return true;
}

TA_RULE_TEST(FTARulesThresholdTest, "TwinArchitect.Rules.ThresholdEdge")
bool FTARulesThresholdTest::RunTest(const FString& Parameters)
{
	FFixture F(false);
	FTARuleTrigger T;
	T.SourceId = TEXT("wl_corniche");
	T.Operator = ETARuleOperator::RisesAbove;
	T.Value = 18.0;
	FTATriggerState S;
	auto Feed = [&](double V) { F.Advance(60); F.Set(TEXT("wl_corniche"), V); return FTARuleEvaluator::EvaluateThreshold(T, *F.Feeds, S); };

	TestEqual(TEXT("the first sample never fires (even above)"), Feed(30.0), ETATriggerEdge::None);
	TestEqual(TEXT("still above: quiet"), Feed(31.0), ETATriggerEdge::None);
	TestEqual(TEXT("goes back well below: re-armed, quiet"), Feed(5.0), ETATriggerEdge::None);
	TestEqual(TEXT("below the threshold: quiet"), Feed(17.0), ETATriggerEdge::None);
	TestEqual(TEXT("rises above: fires once"), Feed(18.4), ETATriggerEdge::Fired);
	TestEqual(TEXT("stays above: quiet"), Feed(19.0), ETATriggerEdge::None);
	TestEqual(TEXT("dips just under the threshold (inside the margin): still armed off"), Feed(17.9), ETATriggerEdge::None);
	TestEqual(TEXT("and back above: no flapping"), Feed(18.2), ETATriggerEdge::None);
	TestEqual(TEXT("clearly back below (18 - 2 %): re-arms"), Feed(17.0), ETATriggerEdge::None);
	TestEqual(TEXT("rises again: fires again"), Feed(18.5), ETATriggerEdge::Fired);

	// An offline or non-finite source is ignored.
	F.Feeds->SetOnline(TEXT("wl_corniche"), false);
	TestEqual(TEXT("offline: quiet"), Feed(99.0), ETATriggerEdge::None);
	F.Feeds->SetOnline(TEXT("wl_corniche"), true);
	return true;
}

TA_RULE_TEST(FTARulesCrossesTest, "TwinArchitect.Rules.CrossesBothWays")
bool FTARulesCrossesTest::RunTest(const FString& Parameters)
{
	FFixture F(false);
	FTARuleTrigger T;
	T.SourceId = TEXT("tide_offshore");
	T.Operator = ETARuleOperator::Crosses;
	T.Value = 10.0;
	FTATriggerState S;
	auto Feed = [&](double V) { F.Advance(60); F.Set(TEXT("tide_offshore"), V); return FTARuleEvaluator::EvaluateThreshold(T, *F.Feeds, S); };
	TestEqual(TEXT("first sample (below) initialises"), Feed(5.0), ETATriggerEdge::None);
	TestEqual(TEXT("up through the threshold fires"), Feed(12.0), ETATriggerEdge::Fired);
	TestEqual(TEXT("staying above is quiet"), Feed(12.1), ETATriggerEdge::None);
	TestEqual(TEXT("down through the threshold fires too"), Feed(9.5), ETATriggerEdge::Fired);
	TestEqual(TEXT("staying below is quiet"), Feed(9.0), ETATriggerEdge::None);

	// NoFireOnFirstSample for every operator.
	for (const ETARuleOperator Op : { ETARuleOperator::RisesAbove, ETARuleOperator::FallsBelow, ETARuleOperator::IsAbove, ETARuleOperator::IsBelow, ETARuleOperator::Equals, ETARuleOperator::Between, ETARuleOperator::Crosses })
	{
		FFixture G(false);
		FTARuleTrigger X;
		X.SourceId = TEXT("tide_offshore");
		X.Operator = Op;
		X.Value = 10.0;
		X.Value2 = 20.0;
		FTATriggerState St;
		G.Set(TEXT("tide_offshore"), 12.0); // satisfies Rises/Is above, Between; the first sample must still not fire
		TestEqual(*FString::Printf(TEXT("operator %d: the first sample never fires"), static_cast<int32>(Op)), FTARuleEvaluator::EvaluateThreshold(X, *G.Feeds, St), ETATriggerEdge::None);
	}
	return true;
}

TA_RULE_TEST(FTARulesWindowTest, "TwinArchitect.Rules.RiseInWindow")
bool FTARulesWindowTest::RunTest(const FString& Parameters)
{
	FTARuleTrigger T;
	T.SourceId = TEXT("wl_corniche");
	T.Operator = ETARuleOperator::RiseInWindow;
	T.Value = 18.0;
	T.WindowMin = 30;

	{	// +19 within 30 minutes fires
		FFixture F(false);
		FTATriggerState S;
		ETATriggerEdge Last = ETATriggerEdge::None;
		int32 Fired = 0;
		for (int32 Min = 0; Min < 40; ++Min)
		{
			F.Advance(60);
			F.Set(TEXT("wl_corniche"), Min < 35 ? 5.0 : 24.0);
			Last = FTARuleEvaluator::EvaluateThreshold(T, *F.Feeds, S);
			Fired += Last == ETATriggerEdge::Fired ? 1 : 0;
		}
		TestEqual(TEXT("a fast rise (+19 in the window) fires once"), Fired, 1);
	}
	{	// slow drift never fires
		FFixture F(false);
		FTATriggerState S;
		int32 Fired = 0;
		for (int32 Min = 0; Min < 120; ++Min)
		{
			F.Advance(60);
			F.Set(TEXT("wl_corniche"), 5.0 + Min * 0.1); // +3 in 30 min
			Fired += FTARuleEvaluator::EvaluateThreshold(T, *F.Feeds, S) == ETATriggerEdge::Fired ? 1 : 0;
		}
		TestEqual(TEXT("a slow drift does not fire"), Fired, 0);
	}
	{	// a window longer than the history uses the history that exists
		FFixture F(false);
		FTARuleTrigger Long = T;
		Long.WindowMin = 180;
		FTATriggerState S;
		F.Advance(60); F.Set(TEXT("wl_corniche"), 5.0);
		FTARuleEvaluator::EvaluateThreshold(Long, *F.Feeds, S);
		F.Advance(60); F.Set(TEXT("wl_corniche"), 30.0);
		TestEqual(TEXT("with only 2 minutes of history the rise still counts"), FTARuleEvaluator::EvaluateThreshold(Long, *F.Feeds, S), ETATriggerEdge::Fired);
	}
	return true;
}

TA_RULE_TEST(FTARulesScheduleTest, "TwinArchitect.Rules.Schedule")
bool FTARulesScheduleTest::RunTest(const FString& Parameters)
{
	{	// every 15 minutes
		FTARuleTrigger T;
		T.Kind = ETARuleTriggerKind::Schedule;
		T.ScheduleKind = ETAScheduleKind::EveryNMinutes;
		T.EveryMin = 15;
		FTATriggerState S;
		FDateTime Now(2026, 12, 6, 10, 0, 0);
		TestEqual(TEXT("first look baselines"), FTARuleEvaluator::EvaluateSchedule(T, Now, S), ETATriggerEdge::None);
		TestEqual(TEXT("14 min: quiet"), FTARuleEvaluator::EvaluateSchedule(T, Now + FTimespan::FromMinutes(14), S), ETATriggerEdge::None);
		TestEqual(TEXT("15 min: fires"), FTARuleEvaluator::EvaluateSchedule(T, Now + FTimespan::FromMinutes(15), S), ETATriggerEdge::Fired);
		TestEqual(TEXT("then quiet again"), FTARuleEvaluator::EvaluateSchedule(T, Now + FTimespan::FromMinutes(16), S), ETATriggerEdge::None);
		TestEqual(TEXT("a clock jump backwards re-baselines without firing"), FTARuleEvaluator::EvaluateSchedule(T, Now - FTimespan::FromHours(5), S), ETATriggerEdge::None);
	}
	{	// daily at 05:00, including a midnight rollover
		FTARuleTrigger T;
		T.Kind = ETARuleTriggerKind::Schedule;
		T.ScheduleKind = ETAScheduleKind::DailyAt;
		T.DailyAt = TEXT("05:00");
		FTATriggerState S;
		FDateTime Now(2026, 12, 6, 23, 50, 0);
		FTARuleEvaluator::EvaluateSchedule(T, Now, S);
		TestEqual(TEXT("00:10 next day: not yet"), FTARuleEvaluator::EvaluateSchedule(T, FDateTime(2026, 12, 7, 0, 10, 0), S), ETATriggerEdge::None);
		TestEqual(TEXT("04:59: not yet"), FTARuleEvaluator::EvaluateSchedule(T, FDateTime(2026, 12, 7, 4, 59, 0), S), ETATriggerEdge::None);
		TestEqual(TEXT("05:00: fires"), FTARuleEvaluator::EvaluateSchedule(T, FDateTime(2026, 12, 7, 5, 0, 0), S), ETATriggerEdge::Fired);
		TestEqual(TEXT("05:01: once only"), FTARuleEvaluator::EvaluateSchedule(T, FDateTime(2026, 12, 7, 5, 1, 0), S), ETATriggerEdge::None);
		// a gap that spans midnight and the time (the app was asleep)
		FTATriggerState S2;
		FTARuleEvaluator::EvaluateSchedule(T, FDateTime(2026, 12, 6, 23, 59, 0), S2);
		TestEqual(TEXT("one step over midnight and 05:00 still fires once"), FTARuleEvaluator::EvaluateSchedule(T, FDateTime(2026, 12, 7, 5, 30, 0), S2), ETATriggerEdge::Fired);
		int32 Minutes = 0;
		TestTrue(TEXT("HH:MM parses"), FTARuleEvaluator::ParseDailyAt(TEXT("5:07"), Minutes) && Minutes == 5 * 60 + 7);
		TestFalse(TEXT("25:00 does not"), FTARuleEvaluator::ParseDailyAt(TEXT("25:00"), Minutes));
		TestFalse(TEXT("text does not"), FTARuleEvaluator::ParseDailyAt(TEXT("noon"), Minutes));
	}
	return true;
}

TA_RULE_TEST(FTARulesConditionsTest, "TwinArchitect.Rules.ConditionsAnyAll")
bool FTARulesConditionsTest::RunTest(const FString& Parameters)
{
	FFixture F(false);
	F.Set(TEXT("tide_offshore"), 1.2);
	F.Set(TEXT("wx_forecast_rain"), 70.0);
	FTAConditionGroup G;
	G.Conditions.Add({ TEXT("tide_offshore"), ETARuleOperator::IsAbove, 1.8, 0.0, TEXT("m") });
	G.Conditions.Add({ TEXT("wx_forecast_rain"), ETARuleOperator::IsAbove, 60.0, 0.0, TEXT("% rain") });
	TArray<FString> Why;
	G.Logic = ETAConditionLogic::Any;
	TestTrue(TEXT("OR: the forecast alone is enough"), FTARuleEvaluator::EvaluateConditions(G, *F.Feeds, Why));
	TestEqual(TEXT("one explanation per row"), Why.Num(), 2);
	TestTrue(TEXT("the failing row is explained with its numbers"), Why[0].Contains(TEXT("Tide gauge 1.2 m")));
	G.Logic = ETAConditionLogic::All;
	Why.Reset();
	TestFalse(TEXT("AND: the tide fails it"), FTARuleEvaluator::EvaluateConditions(G, *F.Feeds, Why));
	F.Advance(1);
	F.Set(TEXT("tide_offshore"), 2.0);
	Why.Reset();
	TestTrue(TEXT("AND: both hold"), FTARuleEvaluator::EvaluateConditions(G, *F.Feeds, Why));
	TestTrue(TEXT("a passing row says '>'"), Why[0].Contains(TEXT(">")));
	// no conditions = pass; an offline source fails its row
	FTAConditionGroup Empty;
	TestTrue(TEXT("no conditions pass"), FTARuleEvaluator::EvaluateConditions(Empty, *F.Feeds, Why));
	F.Feeds->SetOnline(TEXT("tide_offshore"), false);
	Why.Reset();
	TestFalse(TEXT("an offline source fails an AND"), FTARuleEvaluator::EvaluateConditions(G, *F.Feeds, Why));
	TestTrue(TEXT("and says so"), Why[0].Contains(TEXT("offline")));
	return true;
}

TA_RULE_TEST(FTARulesProgressTest, "TwinArchitect.Rules.Progress")
bool FTARulesProgressTest::RunTest(const FString& Parameters)
{
	FFixture F(false);
	FTARuleTrigger T;
	T.SourceId = TEXT("wl_corniche");
	T.Operator = ETARuleOperator::RisesAbove;
	T.Value = 18.0;
	T.Unit = TEXT("cm");
	F.Set(TEXT("wl_corniche"), 9.0);
	FTATriggerProgress P = FTARuleEvaluator::GetProgress(T, *F.Feeds);
	TestEqual(TEXT("half way"), P.Fraction01, 0.5, 1e-6);
	TestFalse(TEXT("not breached"), P.bBreached);
	TestEqual(TEXT("text"), P.Text, FString(TEXT("9 / 18 cm")));
	F.Advance(60);
	F.Set(TEXT("wl_corniche"), 18.4);
	P = FTARuleEvaluator::GetProgress(T, *F.Feeds);
	TestTrue(TEXT("breached"), P.bBreached);
	TestEqual(TEXT("full"), P.Fraction01, 1.0, 1e-6);
	TestEqual(TEXT("text with decimals"), P.Text, FString(TEXT("18.4 / 18 cm")));

	T.Operator = ETARuleOperator::RiseInWindow;
	T.WindowMin = 30;
	P = FTARuleEvaluator::GetProgress(T, *F.Feeds);
	TestEqual(TEXT("the window text"), P.Text, FString(TEXT("+9.4 cm / 30 min")));
	T.Kind = ETARuleTriggerKind::Manual;
	TestTrue(TEXT("a manual trigger has no meter"), FTARuleEvaluator::GetProgress(T, *F.Feeds).Text.IsEmpty());
	return true;
}

// ---------------------------------------------------------------------------------------------
// The engine
// ---------------------------------------------------------------------------------------------

TA_RULE_TEST(FTARulesDeployTest, "TwinArchitect.Rules.DeployValidate")
bool FTARulesDeployTest::RunTest(const FString& Parameters)
{
	FFixture F(false);
	// The exact problem strings.
	FTAUseCaseDef Bad;
	Bad.Id = FGuid::NewGuid();
	Bad.Trigger.Value = NAN;
	Bad.Conditions.Conditions.Add(FTARuleCondition());
	Bad.Conditions.Conditions[0].Value = NAN;
	TArray<FString> P;
	TestFalse(TEXT("an empty rule is invalid"), FTARuleEngine::Validate(Bad, P, F.Feeds.ToSharedPtr().Get()));
	for (const TCHAR* Expect : { TEXT("Name is required"), TEXT("Choose a trigger source"), TEXT("Threshold value is missing"),
		TEXT("Condition 1: choose a source"), TEXT("Condition 1: value is missing"), TEXT("Add at least one action") })
	{
		TestTrue(*FString::Printf(TEXT("problem: %s"), Expect), P.Contains(Expect));
	}
	FTAUseCaseDef Win = MakeWaterRule();
	Win.Trigger.Operator = ETARuleOperator::RiseInWindow;
	Win.Trigger.WindowMin = 500;
	TestFalse(TEXT("a window out of range"), FTARuleEngine::Validate(Win, P, nullptr));
	TestTrue(TEXT("says why"), P.Contains(TEXT("Window must be 1–180 min")));
	FTAUseCaseDef Missing = MakeWaterRule();
	Missing.Trigger.SourceId = TEXT("no_such_sensor");
	TestFalse(TEXT("an unknown source"), FTARuleEngine::Validate(Missing, P, F.Feeds.ToSharedPtr().Get()));
	TestTrue(TEXT("says which"), P.Contains(TEXT("Source 'no_such_sensor' does not exist")));

	// Deploy: Version++, snapshot, status, activity, callback.
	FTAUseCaseDef UC = F.AddUseCase(MakeWaterRule());
	int32 Notified = 0;
	F.Engine->OnUseCaseChanged.AddLambda([&Notified](const FTAUseCaseDef&) { ++Notified; });
	TestTrue(TEXT("a valid rule deploys"), F.Engine->Deploy(UC.Id, P));
	const FTAUseCaseDef* D = F.Engine->Find(UC.Id);
	if (TestNotNull(TEXT("still there"), D))
	{
		TestEqual(TEXT("version 1"), D->Version, 1);
		TestEqual(TEXT("deployed"), D->Status, ETAUseCaseStatus::Deployed);
		TestFalse(TEXT("a snapshot was written"), D->DeployedSnapshotJson.IsEmpty());
		TestFalse(TEXT("the snapshot does not contain itself"), D->DeployedSnapshotJson.Contains(TEXT("deployedSnapshotJson\":\"{")));
	}
	TestTrue(TEXT("the deploy line says what is monitored"), AnyDetail(*F.Engine, ETARuleActivityKind::Deployed, TEXT("Deployed - now monitoring Water-level sensor")));
	TestEqual(TEXT("the owner was told to save it"), Notified, 1);
	TestTrue(TEXT("a redeploy bumps the version"), F.Engine->Deploy(UC.Id, P) && F.Engine->Find(UC.Id)->Version == 2);

	// An edit is not live until Redeploy, and can be reverted.
	FTAUseCaseDef Edited = *F.Engine->Find(UC.Id);
	Edited.Trigger.Value = 99.0;
	F.Engine->Upsert(Edited);
	TestTrue(TEXT("the edit shows as 'not deployed'"), F.Engine->HasUndeployedChanges(UC.Id));
	TestTrue(TEXT("revert restores the deployed rule"), F.Engine->RevertToDeployed(UC.Id) && F.Engine->Find(UC.Id)->Trigger.Value == 18.0);
	TestFalse(TEXT("and no changes are left"), F.Engine->HasUndeployedChanges(UC.Id));
	// Undeploy.
	F.Engine->Undeploy(UC.Id);
	TestEqual(TEXT("draft again"), F.Engine->Find(UC.Id)->Status, ETAUseCaseStatus::Draft);
	TestEqual(TEXT("not monitored"), F.Engine->GetLiveState(UC.Id), ETAUseCaseLiveState::NotDeployed);
	return true;
}

TA_RULE_TEST(FTARulesRunningTest, "TwinArchitect.Rules.EditsNotLiveUntilRedeploy")
bool FTARulesRunningTest::RunTest(const FString& Parameters)
{
	FFixture F;
	FTAUseCaseDef UC = F.AddUseCase(MakeWaterRule());
	TArray<FString> P;
	F.Set(TEXT("wl_corniche"), 5.0);
	TestTrue(TEXT("deployed"), F.Engine->Deploy(UC.Id, P));
	F.Engine->Tick(); // initialises with 5
	// Edit the threshold to 6 (the deployed rule stays at 18).
	FTAUseCaseDef Edited = *F.Engine->Find(UC.Id);
	Edited.Trigger.Value = 6.0;
	F.Engine->Upsert(Edited);
	F.Step(TEXT("wl_corniche"), 10.0);
	TestEqual(TEXT("10 cm does not fire the DEPLOYED 18 cm rule"), F.Engine->GetTriggersFired(UC.Id), 0);
	F.Step(TEXT("wl_corniche"), 19.0);
	TestEqual(TEXT("19 cm does"), F.Engine->GetTriggersFired(UC.Id), 1);
	return true;
}

TA_RULE_TEST(FTARulesCooldownTest, "TwinArchitect.Rules.Cooldown")
bool FTARulesCooldownTest::RunTest(const FString& Parameters)
{
	FFixture F;
	FTAUseCaseDef UC = MakeWaterRule();
	UC.CooldownMin = 10;
	F.AddUseCase(UC);
	TArray<FString> P;
	F.Set(TEXT("wl_corniche"), 5.0);
	TestTrue(TEXT("deployed"), F.Engine->Deploy(UC.Id, P));
	F.Engine->Tick();
	F.Step(TEXT("wl_corniche"), 20.0, 60);
	TestEqual(TEXT("fired once"), F.Engine->GetTriggersFired(UC.Id), 1);
	F.Step(TEXT("wl_corniche"), 5.0, 60);   // re-arm
	F.Step(TEXT("wl_corniche"), 20.0, 180); // crosses again 3 minutes after the first fire
	TestEqual(TEXT("still one: the second crossing was ignored"), F.Engine->GetTriggersFired(UC.Id), 1);
	TestTrue(TEXT("the log says cooldown with the minutes left"), AnyDetail(*F.Engine, ETARuleActivityKind::TriggerIgnored, TEXT("cooldown (")));
	TestEqual(TEXT("cooling down"), F.Engine->GetLiveState(UC.Id), ETAUseCaseLiveState::CoolingDown);
	F.Step(TEXT("wl_corniche"), 5.0, 60);   // re-arm
	F.Step(TEXT("wl_corniche"), 20.0, 600); // after the cooldown
	TestEqual(TEXT("fires again after the cooldown"), F.Engine->GetTriggersFired(UC.Id), 2);
	return true;
}

TA_RULE_TEST(FTARulesActionOrderTest, "TwinArchitect.Rules.ActionOrderAndFailure")
bool FTARulesActionOrderTest::RunTest(const FString& Parameters)
{
	TArray<FString> Order;
	{	// order is kept, a failure without stop-on-failure continues
		FFixture F(false);
		F.Engine->RegisterActionHandler(MakeShared<FScripted>(ETARuleActionKind::SendAlert, FScripted::EMode::Ok, &Order));
		F.Engine->RegisterActionHandler(MakeShared<FScripted>(ETARuleActionKind::RaiseWorkOrder, FScripted::EMode::Fail, &Order));
		F.Engine->RegisterActionHandler(MakeShared<FScripted>(ETARuleActionKind::NotifyTeam, FScripted::EMode::Ok, &Order));
		FTAUseCaseDef UC = MakeWaterRule();
		UC.Actions = { FTARuleCatalogue::MakeAction(ETARuleActionKind::SendAlert), FTARuleCatalogue::MakeAction(ETARuleActionKind::RaiseWorkOrder), FTARuleCatalogue::MakeAction(ETARuleActionKind::NotifyTeam) };
		F.AddUseCase(UC);
		F.Engine->RunTest(UC.Id, true, false);
		TestEqual(TEXT("all three ran in order"), FString::Join(Order, TEXT(",")),
			FString::Printf(TEXT("%d,%d,%d"), static_cast<int32>(ETARuleActionKind::SendAlert), static_cast<int32>(ETARuleActionKind::RaiseWorkOrder), static_cast<int32>(ETARuleActionKind::NotifyTeam)));
		TestEqual(TEXT("one failure logged"), Count(*F.Engine, ETARuleActivityKind::ActionFailed, UC.Id), 1);
		TestEqual(TEXT("two ok"), Count(*F.Engine, ETARuleActivityKind::ActionOk, UC.Id), 2);
	}
	{	// stop on failure halts the chain
		Order.Reset();
		FFixture F(false);
		F.Engine->RegisterActionHandler(MakeShared<FScripted>(ETARuleActionKind::SendAlert, FScripted::EMode::Ok, &Order));
		F.Engine->RegisterActionHandler(MakeShared<FScripted>(ETARuleActionKind::RaiseWorkOrder, FScripted::EMode::Fail, &Order));
		F.Engine->RegisterActionHandler(MakeShared<FScripted>(ETARuleActionKind::NotifyTeam, FScripted::EMode::Ok, &Order));
		FTAUseCaseDef UC = MakeWaterRule();
		UC.Actions = { FTARuleCatalogue::MakeAction(ETARuleActionKind::SendAlert), FTARuleCatalogue::MakeAction(ETARuleActionKind::RaiseWorkOrder), FTARuleCatalogue::MakeAction(ETARuleActionKind::NotifyTeam) };
		UC.Actions[1].bStopOnFailure = true;
		F.AddUseCase(UC);
		F.Engine->RunTest(UC.Id, true, false);
		TestEqual(TEXT("the third action never ran"), Order.Num(), 2);
		TestTrue(TEXT("the stop is logged"), AnyDetail(*F.Engine, ETARuleActivityKind::ActionSkipped, TEXT("Stopped")));
	}
	{	// the watchdog fails a handler that never answers and the chain continues
		Order.Reset();
		FFixture F(false);
		const TSharedRef<FScripted> Silent = MakeShared<FScripted>(ETARuleActionKind::SendAlert, FScripted::EMode::Never, &Order);
		F.Engine->RegisterActionHandler(Silent);
		F.Engine->RegisterActionHandler(MakeShared<FScripted>(ETARuleActionKind::NotifyTeam, FScripted::EMode::Ok, &Order));
		FTAUseCaseDef UC = MakeWaterRule();
		UC.Actions = { FTARuleCatalogue::MakeAction(ETARuleActionKind::SendAlert), FTARuleCatalogue::MakeAction(ETARuleActionKind::NotifyTeam) };
		F.AddUseCase(UC);
		F.Engine->RunTest(UC.Id, true, false);
		TestEqual(TEXT("waiting on the first"), Order.Num(), 1);
		F.Advance(30);
		F.Engine->Tick();
		TestEqual(TEXT("30 s: still waiting"), Order.Num(), 1);
		F.Advance(40);
		F.Engine->Tick();
		TestEqual(TEXT("70 s: the watchdog moved on"), Order.Num(), 2);
		TestTrue(TEXT("a timeout is logged"), AnyDetail(*F.Engine, ETARuleActivityKind::ActionFailed, TEXT("timeout")));
		// A late answer from the silent handler is ignored.
		const int32 Before = F.Engine->GetActivity().Num();
		if (Silent->Pending) { Silent->Pending({ FTARuleActionResult::EStatus::Ok, TEXT("late") }); }
		TestEqual(TEXT("a late answer changes nothing"), F.Engine->GetActivity().Num(), Before);
	}
	{	// no handler: skipped, the chain goes on
		FFixture F(false);
		F.Engine->RegisterActionHandler(MakeShared<FScripted>(ETARuleActionKind::NotifyTeam, FScripted::EMode::Ok, &Order));
		FTAUseCaseDef UC = MakeWaterRule();
		UC.Actions = { FTARuleCatalogue::MakeAction(ETARuleActionKind::SendAlert), FTARuleCatalogue::MakeAction(ETARuleActionKind::NotifyTeam) };
		F.AddUseCase(UC);
		F.Engine->RunTest(UC.Id, true, false);
		TestTrue(TEXT("no handler is logged as skipped"), AnyDetail(*F.Engine, ETARuleActivityKind::ActionSkipped, TEXT("no handler")));
		TestEqual(TEXT("the next one ran"), Count(*F.Engine, ETARuleActivityKind::ActionOk, UC.Id), 1);
	}
	return true;
}

TA_RULE_TEST(FTARulesResumeTest, "TwinArchitect.Rules.ResumeOnLoad")
bool FTARulesResumeTest::RunTest(const FString& Parameters)
{
	TArray<FTAUseCaseDef> Saved;
	{
		FFixture F;
		FTAUseCaseDef UC = F.AddUseCase(MakeWaterRule());
		TArray<FString> P;
		F.Set(TEXT("wl_corniche"), 5.0);
		TestTrue(TEXT("deployed"), F.Engine->Deploy(UC.Id, P));
		Saved = F.Engine->GetUseCases();
	}
	// "Reload the project": a fresh engine given the saved use cases.
	FFixture G;
	G.Set(TEXT("wl_corniche"), 5.0);
	G.Engine->LoadUseCases(Saved);
	TestTrue(TEXT("Resumed is logged"), AnyDetail(*G.Engine, ETARuleActivityKind::Resumed, TEXT("Resumed - now monitoring Water-level sensor")));
	G.Engine->Tick();
	G.Step(TEXT("wl_corniche"), 19.0);
	TestEqual(TEXT("and it fires after the reload"), G.Engine->GetTriggersFired(Saved[0].Id), 1);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Handlers and the headless Flood Early Warning
// ---------------------------------------------------------------------------------------------

TA_RULE_TEST(FTARulesFloodHeadlessTest, "TwinArchitect.Rules.FloodEarlyWarningHeadless")
bool FTARulesFloodHeadlessTest::RunTest(const FString& Parameters)
{
	const TArray<FTABlueprint> All = FTABlueprintLibrary::LoadAll();
	const FTABlueprint* Flood = All.FindByPredicate([](const FTABlueprint& B) { return B.Id == FName(TEXT("flood_early_warning")); });
	if (!TestNotNull(TEXT("the Flood Early Warning blueprint loads"), Flood)) { return false; }
	FFixture F;
	FTAUseCaseDef UC = FTABlueprintLibrary::Instantiate(*Flood);
	F.AddUseCase(UC);
	F.Set(TEXT("wl_corniche"), 6.0);
	F.Set(TEXT("tide_offshore"), 1.2);
	F.Set(TEXT("wx_forecast_rain"), 40.0);
	TArray<FString> P;
	TestTrue(TEXT("deploys"), F.Engine->Deploy(UC.Id, P));
	F.Engine->Tick();

	// The sea surges: the water-level sensor passes 18 cm, the tide gauge says 2.1 m.
	F.Advance(60); F.Set(TEXT("tide_offshore"), 2.1); F.Set(TEXT("wl_corniche"), 18.4); F.Engine->Tick();
	TestEqual(TEXT("one fire"), F.Engine->GetTriggersFired(UC.Id), 1);
	TestTrue(TEXT("the fire line reads as in the card"), AnyDetail(*F.Engine, ETARuleActivityKind::TriggerFired, TEXT("Trigger fired: Water-level sensor rose above 18 cm (18.4 cm)")));
	TestEqual(TEXT("conditions passed"), Count(*F.Engine, ETARuleActivityKind::ConditionsPassed, UC.Id), 1);
	TestEqual(TEXT("four actions ok"), Count(*F.Engine, ETARuleActivityKind::ActionOk, UC.Id), 4);
	TestEqual(TEXT("ACTIONS RUN counts them"), F.Engine->GetActionsRun(UC.Id), 4);
	TestEqual(TEXT("an alert reached the bell"), F.Sink->Alerts.Num(), 1);
	TestTrue(TEXT("with the simulation label"), F.Sink->Alerts[0].Contains(TEXT("SIMULATION - not an official alert")));
	TestTrue(TEXT("the alert text has the sensor and the value filled in"), F.Sink->Alerts[0].Contains(TEXT("Water-level sensor reached 18.4 cm")));
	TestEqual(TEXT("a work order was raised"), F.Sink->Orders.Num(), 1);
	TestEqual(TEXT("for the use case"), F.Sink->Orders[0].UseCaseId, UC.Id);
	TestEqual(TEXT("the flood model started with 150 mm"), F.Sink->Simulations.Num(), 1);
	TestEqual(TEXT("150"), F.Sink->Simulations[0], 150.0, 1e-9);
	TestEqual(TEXT("the team was told by file + message"), F.Sink->Mails.Num(), 1);
	TestTrue(TEXT("the file exists"), F.Sink->MailFiles.Num() == 1 && IFileManager::Get().FileExists(*F.Sink->MailFiles[0]));
	TestTrue(TEXT("and sits under Notifications"), F.Sink->MailFiles[0].Contains(TEXT("Notifications")));
	FString Body;
	FFileHelper::LoadFileToString(Body, *F.Sink->MailFiles[0]);
	TestTrue(TEXT("it carries the simulation label"), Body.Contains(TEXT("SIMULATION - not an official alert")));
	TestFalse(TEXT("it has no e-mail address"), Body.Contains(TEXT("@")));
	TestEqual(TEXT("monitoring shows Triggered"), F.Engine->GetLiveState(UC.Id), ETAUseCaseLiveState::Triggered);

	// The same surge with the conditions failing: no actions.
	FFixture G;
	FTAUseCaseDef UC2 = FTABlueprintLibrary::Instantiate(*Flood);
	G.AddUseCase(UC2);
	G.Set(TEXT("wl_corniche"), 6.0); G.Set(TEXT("tide_offshore"), 1.2); G.Set(TEXT("wx_forecast_rain"), 40.0);
	G.Engine->Deploy(UC2.Id, P);
	G.Engine->Tick();
	G.Advance(60); G.Set(TEXT("wl_corniche"), 18.4); G.Engine->Tick();
	TestEqual(TEXT("fired"), G.Engine->GetTriggersFired(UC2.Id), 1);
	TestEqual(TEXT("conditions failed"), Count(*G.Engine, ETARuleActivityKind::ConditionsFailed, UC2.Id), 1);
	TestTrue(TEXT("the failure names the numbers"), AnyDetail(*G.Engine, ETARuleActivityKind::ConditionsFailed, TEXT("Tide gauge 1.2 m")));
	TestEqual(TEXT("no actions ran"), G.Sink->Alerts.Num() + G.Sink->Orders.Num() + G.Sink->Mails.Num() + G.Sink->Simulations.Num(), 0);
	return true;
}

TA_RULE_TEST(FTARulesHandlersTest, "TwinArchitect.Rules.Handlers")
bool FTARulesHandlersTest::RunTest(const FString& Parameters)
{
	FFixture F;
	FTAUseCaseDef UC = MakeWaterRule();
	UC.Actions.Reset();
	for (const FTABlockDescriptor& D : FTARuleCatalogue::GetActions()) { UC.Actions.Add(FTARuleCatalogue::MakeAction(D.ActionKind)); }
	F.AddUseCase(UC);
	TestEqual(TEXT("seven actions in the catalogue"), UC.Actions.Num(), 7);
	TestEqual(TEXT("four triggers"), FTARuleCatalogue::GetTriggers().Num(), 4);
	for (const FTABlockDescriptor& D : FTARuleCatalogue::GetActions()) { TestTrue(*FString::Printf(TEXT("%s is flagged simulated"), *D.Title), D.bSimulated); }

	// A dry run touches nothing: no file, no message, no simulation, no work order, no alert.
	F.Engine->RunTest(UC.Id, true, false);
	TestEqual(TEXT("seven results in the dry run"), Count(*F.Engine, ETARuleActivityKind::ActionOk, UC.Id), 7);
	TestEqual(TEXT("no alert"), F.Sink->Alerts.Num(), 0);
	TestEqual(TEXT("no work order"), F.Sink->Orders.Num(), 0);
	TestEqual(TEXT("no message"), F.Sink->Mails.Num(), 0);
	TestEqual(TEXT("no simulation"), F.Sink->Simulations.Num(), 0);
	TestEqual(TEXT("no dashboard push"), F.Sink->Dashboard.Num(), 0);
	TestFalse(TEXT("no export folder"), IFileManager::Get().DirectoryExists(*F.Dir));
	TestEqual(TEXT("no advisory draft"), F.Advisories->GetDrafts().Num(), 0);
	TestTrue(TEXT("every dry-run line is marked would-do"), AnyDetail(*F.Engine, ETARuleActivityKind::ActionOk, TEXT("Would")));

	// Including the simulation: only that one is real.
	F.Engine->RunTest(UC.Id, true, true);
	TestEqual(TEXT("the simulation ran for real"), F.Sink->Simulations.Num(), 1);
	TestEqual(TEXT("and nothing else"), F.Sink->Alerts.Num() + F.Sink->Orders.Num() + F.Sink->Mails.Num(), 0);

	// A real run through the manual path: the public advisory is only DRAFTED.
	FTAUseCaseDef Adv = MakeWaterRule(ETARuleActionKind::PublicAdvisory);
	Adv.Trigger = FTARuleTrigger();
	Adv.Trigger.Kind = ETARuleTriggerKind::Manual;
	F.AddUseCase(Adv);
	TArray<FString> P;
	TestTrue(TEXT("a manual use case deploys"), F.Engine->Deploy(Adv.Id, P));
	F.Engine->FireManual(Adv.Id);
	TestEqual(TEXT("an advisory draft exists"), F.Advisories->GetDrafts().Num(), 1);
	TestEqual(TEXT("NOTHING was posted without approval"), F.Sink->Mails.Num(), 0);
	TestTrue(TEXT("the draft file is there"), IFileManager::Get().FileExists(*F.Advisories->GetDrafts()[0].FilePath));
	F.Sink->bMailOk = false;
	TestFalse(TEXT("a failed post leaves it unapproved"), F.Advisories->Approve(F.Advisories->GetDrafts()[0].Id, *F.Sink));
	F.Sink->bMailOk = true;
	TestTrue(TEXT("the operator approves"), F.Advisories->Approve(F.Advisories->GetDrafts()[0].Id, *F.Sink));
	TestEqual(TEXT("now one message"), F.Sink->Mails.Num(), 1);
	TestTrue(TEXT("with the label"), F.Sink->Mails[0].Contains(TEXT("SIMULATION - not an official alert")));
	TestFalse(TEXT("approving twice does not post twice"), F.Advisories->Approve(F.Advisories->GetDrafts()[0].Id, *F.Sink));
	TestEqual(TEXT("still one message"), F.Sink->Mails.Num(), 1);

	// Helpers.
	TMap<FString, FString> Vars;
	Vars.Add(TEXT("sensor"), TEXT("S1"));
	TestEqual(TEXT("template substitution leaves unknown words"), FTARuleCatalogue::ExpandTemplate(TEXT("{sensor} at {where}"), Vars), FString(TEXT("S1 at {where}")));
	TestEqual(TEXT("file names are safe"), FTARuleActionHandlers::SanitiseForFileName(TEXT("../../Ops duty!")), FString(TEXT("Ops_duty")));
	TestEqual(TEXT("an empty name gets a default"), FTARuleActionHandlers::SanitiseForFileName(TEXT("///")), FString(TEXT("team")));
	return true;
}

// ---------------------------------------------------------------------------------------------
// Feeds and blueprints
// ---------------------------------------------------------------------------------------------

TA_RULE_TEST(FTARulesFeedsTest, "TwinArchitect.Rules.Feeds")
bool FTARulesFeedsTest::RunTest(const FString& Parameters)
{
	const TArray<FTAFeedDef>& Defs = FTAFeeds::GetDefaults();
	TestTrue(TEXT("at least the 13 feeds the blueprints need"), Defs.Num() >= 13);
	TSet<FString> Ids;
	for (const FTAFeedDef& D : Defs)
	{
		TestTrue(*FString::Printf(TEXT("%s: unique id"), *D.Id), !Ids.Contains(D.Id));
		Ids.Add(D.Id);
		TestTrue(*FString::Printf(TEXT("%s: flagged SYN"), *D.Id), D.bSynthetic);
		TestTrue(*FString::Printf(TEXT("%s: a real place in West Bay"), *D.Id), D.Lat > 25.28 && D.Lat < 25.35 && D.Lon > 51.48 && D.Lon < 51.56);
		TestTrue(*FString::Printf(TEXT("%s: Brick class or none"), *D.Id), D.BrickClass.IsEmpty() || D.BrickClass.StartsWith(TEXT("brick:")));
		const FDateTime T(2026, 12, 6, 14, 0, 0);
		TestEqual(*FString::Printf(TEXT("%s: deterministic"), *D.Id), FTAFeeds::ValueAt(D, T, 1), FTAFeeds::ValueAt(D, T, 1), 0.0);
		TestTrue(*FString::Printf(TEXT("%s: finite and not negative"), *D.Id), FMath::IsFinite(FTAFeeds::ValueAt(D, T, 1)) && FTAFeeds::ValueAt(D, T, 1) >= 0.0);
	}
	TestTrue(TEXT("water level uses the Brick class"), FTAFeeds::Find(TEXT("wl_corniche"))->BrickClass == TEXT("brick:Water_Level_Sensor"));
	const FTAFeedDef* Peak = FTAFeeds::Find(TEXT("peak_window"));
	TestEqual(TEXT("the peak window is on at 15:00"), FTAFeeds::ValueAt(*Peak, FDateTime(2026, 12, 6, 15, 0, 0)), 1.0, 0.0);
	TestEqual(TEXT("and off at 03:00"), FTAFeeds::ValueAt(*Peak, FDateTime(2026, 12, 6, 3, 0, 0)), 0.0, 0.0);

	// History: latest, min in window, offline, uptime.
	FTAFeedHistory H;
	H.SetDefinitions(Defs);
	FDateTime T0(2026, 12, 6, 12, 0, 0);
	for (int32 I = 0; I < 10; ++I) { H.Record(TEXT("wl_corniche"), T0 + FTimespan::FromSeconds(I * 60), 10.0 + I); }
	FTARuleSourceSample S;
	TestTrue(TEXT("a latest sample"), H.GetLatest(TEXT("wl_corniche"), S) && S.Value == 19.0);
	double Min = 0.0;
	TestTrue(TEXT("min in a 3 minute window"), H.GetMinInWindow(TEXT("wl_corniche"), FTimespan::FromMinutes(3), Min) && Min == 16.0);
	TestTrue(TEXT("min in a window longer than the history"), H.GetMinInWindow(TEXT("wl_corniche"), FTimespan::FromMinutes(180), Min) && Min == 10.0);
	TestEqual(TEXT("uptime 100 % with a sample a minute"), H.GetOnlineRatio(TEXT("wl_corniche")), 1.0, 1e-9);
	H.Record(TEXT("wl_corniche"), T0 + FTimespan::FromMinutes(40), 30.0); // a 31 minute gap
	TestTrue(TEXT("a long gap lowers uptime"), H.GetOnlineRatio(TEXT("wl_corniche")) < 0.5);
	TestFalse(TEXT("an unknown source has no sample"), H.GetLatest(TEXT("nope"), S));
	TestFalse(TEXT("and is not a source"), H.HasSource(TEXT("nope")));
	H.Record(TEXT("wl_corniche"), T0, 1.0); // out of order: ignored
	TestTrue(TEXT("an out-of-order sample is ignored"), H.GetLatest(TEXT("wl_corniche"), S) && S.Value == 30.0);
	H.Record(TEXT("wl_corniche"), T0 + FTimespan::FromMinutes(41), NAN);
	TestTrue(TEXT("a NaN is ignored"), H.GetLatest(TEXT("wl_corniche"), S) && S.Value == 30.0);
	return true;
}

TA_RULE_TEST(FTARulesBlueprintsTest, "TwinArchitect.Rules.Blueprints")
bool FTARulesBlueprintsTest::RunTest(const FString& Parameters)
{
	const TArray<FTABlueprint> All = FTABlueprintLibrary::LoadAll();
	if (!TestEqual(TEXT("seven blueprints (run Tools/MakeUseCaseBlueprints.py)"), All.Num(), 7)) { return false; }
	TestEqual(TEXT("Flood Early Warning first"), All[0].Id, FName(TEXT("flood_early_warning")));
	TestEqual(TEXT("Waste Collection last"), All.Last().Id, FName(TEXT("waste_collection_optimisation")));
	const FTABlueprint& Flood = All[0];
	TestEqual(TEXT("flood: water level above 18 cm"), Flood.Template.Trigger.Value, 18.0);
	TestEqual(TEXT("flood: OR"), Flood.Template.Conditions.Logic, ETAConditionLogic::Any);
	TestEqual(TEXT("flood: two conditions"), Flood.Template.Conditions.Conditions.Num(), 2);
	TestEqual(TEXT("flood: four actions"), Flood.Template.Actions.Num(), 4);
	TestEqual(TEXT("flood: four target KPIs"), Flood.Template.TargetKpis.Num(), 4);

	TSet<FName> Ids;
	for (const FTABlueprint& B : All)
	{
		TestTrue(*FString::Printf(TEXT("%s: unique id"), *B.Id.ToString()), !Ids.Contains(B.Id));
		Ids.Add(B.Id);
		FFixture F;
		// Required feeds exist.
		for (const FString& Feed : B.RequiredFeeds) { TestTrue(*FString::Printf(TEXT("%s: feed %s exists"), *B.Id.ToString(), *Feed), FTAFeeds::Find(Feed) != nullptr); }
		// Valid against the rule schema (with the real feed list).
		FTAUseCaseDef UC = FTABlueprintLibrary::Instantiate(B, TEXT("district:west-bay"));
		TArray<FString> Problems;
		TestTrue(*FString::Printf(TEXT("%s: valid (%s)"), *B.Id.ToString(), *FString::Join(Problems, TEXT("; "))), FTARuleEngine::Validate(UC, Problems, F.Feeds.ToSharedPtr().Get()));
		TestEqual(TEXT("a Draft with a new id"), UC.Status, ETAUseCaseStatus::Draft);
		TestTrue(*FString::Printf(TEXT("%s: a sector"), *B.Id.ToString()), !UC.Sector.IsEmpty());
		TestTrue(*FString::Printf(TEXT("%s: an objective"), *B.Id.ToString()), !UC.Objective.IsEmpty());
		// No contact details in any parameter.
		for (const FTARuleAction& A : UC.Actions) { for (const TPair<FString, FString>& P : A.Params) { TestFalse(TEXT("no @ in a parameter"), P.Value.Contains(TEXT("@"))); } }
		// It can be test-run (dry run, no errors) and deployed.
		F.AddUseCase(UC);
		F.Engine->RunTest(UC.Id, true, false);
		TestEqual(*FString::Printf(TEXT("%s: the test run ran all actions with no failure"), *B.Id.ToString()), Count(*F.Engine, ETARuleActivityKind::ActionOk, UC.Id), UC.Actions.Num());
		TestEqual(*FString::Printf(TEXT("%s: no failed action"), *B.Id.ToString()), Count(*F.Engine, ETARuleActivityKind::ActionFailed, UC.Id), 0);
		TestTrue(*FString::Printf(TEXT("%s: deploys"), *B.Id.ToString()), F.Engine->Deploy(UC.Id, Problems));
		TestTrue(*FString::Printf(TEXT("%s: LIVE once deployed"), *B.Id.ToString()), FTABlueprintLibrary::IsLive(B.Id, F.Engine->GetUseCases()));
	}
	TestFalse(TEXT("an empty list has no LIVE"), FTABlueprintLibrary::IsLive(FName(TEXT("flood_early_warning")), TArray<FTAUseCaseDef>()));
	FTABlueprint Bad;
	FString Err;
	TestFalse(TEXT("a broken file is refused"), FTABlueprintLibrary::ParseBlueprint(TEXT("{\"name\":\"x\"}"), Bad, Err));
	TestFalse(TEXT("not json is refused"), FTABlueprintLibrary::ParseBlueprint(TEXT("nope"), Bad, Err));
	return true;
}

TA_RULE_TEST(FTARulesPerfTest, "TwinArchitect.Rules.TickBudget")
bool FTARulesPerfTest::RunTest(const FString& Parameters)
{
	// 7 deployed use cases x 3 sources: one engine step must stay far below a millisecond.
	FFixture F;
	const TArray<FTABlueprint> All = FTABlueprintLibrary::LoadAll();
	TArray<FString> P;
	for (const FTABlueprint& B : All)
	{
		FTAUseCaseDef UC = FTABlueprintLibrary::Instantiate(B);
		F.AddUseCase(UC);
		F.Engine->Deploy(UC.Id, P);
	}
	for (const FTAFeedDef& D : FTAFeeds::GetDefaults()) { F.Set(*D.Id, D.Baseline); }
	const double Start = FPlatformTime::Seconds();
	constexpr int32 Steps = 300;
	for (int32 I = 0; I < Steps; ++I)
	{
		F.Advance(1);
		for (const FTAFeedDef& D : FTAFeeds::GetDefaults()) { F.Set(*D.Id, FTAFeeds::ValueAt(D, F.Now, 1)); }
		F.Engine->Tick();
	}
	const double PerStepMs = (FPlatformTime::Seconds() - Start) * 1000.0 / Steps;
	AddInfo(FString::Printf(TEXT("Rule engine: %d deployed use cases, %.3f ms per step including recording %d feeds"), All.Num(), PerStepMs, FTAFeeds::GetDefaults().Num()));
	TestTrue(TEXT("a step is under 1 ms"), PerStepMs < 1.0);
	return true;
}
