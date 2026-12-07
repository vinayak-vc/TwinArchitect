#include "Rules/TARuleEngine.h"

#include "Core/TALog.h"

#include "JsonObjectConverter.h"

namespace TARuleEnginePrivate
{
	static FString SnapshotOf(FTAUseCaseDef UC)
	{
		UC.DeployedSnapshotJson.Reset(); // never nest the snapshot inside itself
		FString Json;
		FJsonObjectConverter::UStructToJsonObjectString(UC, Json, 0, 0, 0, nullptr, false);
		return Json;
	}

	static FString Num(double V)
	{
		FString S = FString::Printf(TEXT("%.2f"), V);
		while (S.EndsWith(TEXT("0")) && S.Contains(TEXT("."))) { S.LeftChopInline(1); }
		if (S.EndsWith(TEXT("."))) { S.LeftChopInline(1); }
		return S;
	}
}

FString FTARuleEngine::KindName(ETARuleActivityKind Kind)
{
	switch (Kind)
	{
	case ETARuleActivityKind::Loaded: return TEXT("Loaded");
	case ETARuleActivityKind::Deployed: return TEXT("Deployed");
	case ETARuleActivityKind::Resumed: return TEXT("Resumed");
	case ETARuleActivityKind::TriggerFired: return TEXT("TriggerFired");
	case ETARuleActivityKind::TriggerIgnored: return TEXT("TriggerIgnored");
	case ETARuleActivityKind::ConditionsPassed: return TEXT("ConditionsPassed");
	case ETARuleActivityKind::ConditionsFailed: return TEXT("ConditionsFailed");
	case ETARuleActivityKind::ActionOk: return TEXT("ActionOk");
	case ETARuleActivityKind::ActionFailed: return TEXT("ActionFailed");
	case ETARuleActivityKind::ActionSkipped: return TEXT("ActionSkipped");
	case ETARuleActivityKind::Undeployed: return TEXT("Undeployed");
	case ETARuleActivityKind::Test: return TEXT("Test");
	case ETARuleActivityKind::Paused: return TEXT("Paused");
	}
	return TEXT("");
}

void FTARuleEngine::RegisterActionHandler(const TSharedRef<ITARuleActionHandler>& Handler)
{
	Handlers.Add(static_cast<uint8>(Handler->GetKind()), Handler);
}

const FTAUseCaseDef* FTARuleEngine::Find(const FGuid& Id) const
{
	return UseCases.FindByPredicate([&Id](const FTAUseCaseDef& U) { return U.Id == Id; });
}

FTAUseCaseDef* FTARuleEngine::FindMutable(const FGuid& Id)
{
	return UseCases.FindByPredicate([&Id](const FTAUseCaseDef& U) { return U.Id == Id; });
}

void FTARuleEngine::Upsert(const FTAUseCaseDef& UseCase)
{
	if (FTAUseCaseDef* E = FindMutable(UseCase.Id))
	{
		*E = UseCase;
	}
	else
	{
		UseCases.Add(UseCase);
	}
}

void FTARuleEngine::Log(const FGuid& Id, ETARuleActivityKind Kind, const FString& Detail, bool bTest)
{
	FTARuleActivity A;
	A.Utc = NowUtc();
	A.UseCaseId = Id;
	A.Kind = Kind;
	A.Detail = Detail;
	A.bTest = bTest;
	Activity.Add(A);
	if (Activity.Num() > MaxActivity)
	{
		Activity.RemoveAt(0, Activity.Num() - MaxActivity, EAllowShrinking::No);
	}
	OnActivity.Broadcast(A);
}

FString FTARuleEngine::SourceName(const FString& SourceId) const
{
	return Data.IsValid() ? Data->GetDisplayName(SourceId) : SourceId;
}

void FTARuleEngine::ResetTrigger(const FGuid& Id)
{
	FRuntime& R = Runtime(Id);
	const FDateTime LastFire = R.Trigger.LastFireUtc;
	R.Trigger = FTATriggerState();
	R.Trigger.LastFireUtc = LastFire; // a redeploy does not skip the cooldown
	R.Trigger.LastScheduleUtc = NowLocal();
}

// ---- validation ----

bool FTARuleEngine::Validate(const FTAUseCaseDef& UC, TArray<FString>& Out, const ITARuleDataSource* Data)
{
	Out.Reset();
	if (UC.Name.TrimStartAndEnd().IsEmpty())
	{
		Out.Add(TEXT("Name is required"));
	}
	const FTARuleTrigger& T = UC.Trigger;
	switch (T.Kind)
	{
	case ETARuleTriggerKind::SensorThreshold:
		if (T.SourceId.IsEmpty())
		{
			Out.Add(TEXT("Choose a trigger source"));
		}
		else if (Data && !Data->HasSource(T.SourceId))
		{
			Out.Add(FString::Printf(TEXT("Source '%s' does not exist"), *T.SourceId));
		}
		if (!FMath::IsFinite(T.Value) || (T.Operator == ETARuleOperator::Between && !FMath::IsFinite(T.Value2)))
		{
			Out.Add(TEXT("Threshold value is missing"));
		}
		if (T.Operator == ETARuleOperator::RiseInWindow && (T.WindowMin < 1 || T.WindowMin > 180))
		{
			Out.Add(TEXT("Window must be 1–180 min"));
		}
		break;
	case ETARuleTriggerKind::Schedule:
	{
		int32 Minutes = 0;
		if (T.ScheduleKind == ETAScheduleKind::EveryNMinutes && T.EveryMin < 1)
		{
			Out.Add(TEXT("Schedule interval must be at least 1 minute"));
		}
		if (T.ScheduleKind == ETAScheduleKind::DailyAt && !FTARuleEvaluator::ParseDailyAt(T.DailyAt, Minutes))
		{
			Out.Add(TEXT("Schedule time must be HH:MM"));
		}
		break;
	}
	case ETARuleTriggerKind::SystemEvent:
		if (T.EventName.IsNone())
		{
			Out.Add(TEXT("Choose a system event"));
		}
		break;
	case ETARuleTriggerKind::Manual:
		break;
	}
	for (int32 I = 0; I < UC.Conditions.Conditions.Num(); ++I)
	{
		const FTARuleCondition& C = UC.Conditions.Conditions[I];
		if (C.SourceId.IsEmpty())
		{
			Out.Add(FString::Printf(TEXT("Condition %d: choose a source"), I + 1));
		}
		else if (Data && !Data->HasSource(C.SourceId))
		{
			Out.Add(FString::Printf(TEXT("Source '%s' does not exist"), *C.SourceId));
		}
		if (!FMath::IsFinite(C.Value) || (C.Operator == ETARuleOperator::Between && !FMath::IsFinite(C.Value2)))
		{
			Out.Add(FString::Printf(TEXT("Condition %d: value is missing"), I + 1));
		}
	}
	if (UC.Actions.Num() == 0)
	{
		Out.Add(TEXT("Add at least one action"));
	}
	return Out.Num() == 0;
}

bool FTARuleEngine::Validate(const FGuid& Id, TArray<FString>& Out) const
{
	const FTAUseCaseDef* UC = Find(Id);
	if (!UC)
	{
		Out = { TEXT("Use case not found") };
		return false;
	}
	return Validate(*UC, Out, Data.Get());
}

// ---- lifecycle ----

void FTARuleEngine::LoadUseCases(const TArray<FTAUseCaseDef>& In)
{
	UseCases = In;
	Runtimes.Reset();
	Runs.Reset();
	Running.Reset();
	for (const FTAUseCaseDef& UC : UseCases)
	{
		if (UC.Status != ETAUseCaseStatus::Draft && !UC.DeployedSnapshotJson.IsEmpty())
		{
			FTAUseCaseDef Snap;
			if (FJsonObjectConverter::JsonObjectStringToUStruct(UC.DeployedSnapshotJson, &Snap, 0, 0))
			{
				Snap.Id = UC.Id;
				Snap.Status = UC.Status;
				Snap.DeployedSnapshotJson = UC.DeployedSnapshotJson;
				Running.Add(UC.Id, Snap);
			}
		}
		if (UC.Status == ETAUseCaseStatus::Deployed)
		{
			ResetTrigger(UC.Id);
			Log(UC.Id, ETARuleActivityKind::Resumed, FString::Printf(TEXT("Resumed - now monitoring %s"),
				UC.Trigger.Kind == ETARuleTriggerKind::SensorThreshold ? *SourceName(UC.Trigger.SourceId) : TEXT("its trigger")));
		}
	}
}

bool FTARuleEngine::Deploy(const FGuid& Id, TArray<FString>& OutProblems)
{
	FTAUseCaseDef* UC = FindMutable(Id);
	if (!UC)
	{
		OutProblems = { TEXT("Use case not found") };
		return false;
	}
	if (!Validate(*UC, OutProblems, Data.Get()))
	{
		return false;
	}
	UC->Version += 1;
	UC->Status = ETAUseCaseStatus::Deployed;
	UC->DeployedUtc = NowUtc();
	UC->DeployedSnapshotJson = TARuleEnginePrivate::SnapshotOf(*UC);
	Running.Add(Id, *UC);
	ResetTrigger(Id);
	FString What;
	switch (UC->Trigger.Kind)
	{
	case ETARuleTriggerKind::SensorThreshold: What = SourceName(UC->Trigger.SourceId); break;
	case ETARuleTriggerKind::Schedule: What = TEXT("its schedule"); break;
	case ETARuleTriggerKind::SystemEvent: What = FString::Printf(TEXT("event %s"), *UC->Trigger.EventName.ToString()); break;
	case ETARuleTriggerKind::Manual: What = TEXT("operator requests"); break;
	}
	Log(Id, ETARuleActivityKind::Deployed, FString::Printf(TEXT("Deployed - now monitoring %s"), *What));
	Notify(*UC);
	return true;
}

void FTARuleEngine::Undeploy(const FGuid& Id)
{
	if (FTAUseCaseDef* UC = FindMutable(Id))
	{
		if (UC->Status == ETAUseCaseStatus::Draft) { return; }
		UC->Status = ETAUseCaseStatus::Draft;
		Running.Remove(Id);
		Runs.RemoveAll([&Id](const FRun& R) { return R.UseCaseId == Id; });
		Log(Id, ETARuleActivityKind::Undeployed, TEXT("Undeployed"));
		Notify(*UC);
	}
}

void FTARuleEngine::Pause(const FGuid& Id)
{
	if (FTAUseCaseDef* UC = FindMutable(Id))
	{
		if (UC->Status != ETAUseCaseStatus::Deployed) { return; }
		UC->Status = ETAUseCaseStatus::Paused;
		Log(Id, ETARuleActivityKind::Paused, TEXT("Paused"));
		Notify(*UC);
	}
}

void FTARuleEngine::Resume(const FGuid& Id)
{
	if (FTAUseCaseDef* UC = FindMutable(Id))
	{
		if (UC->Status != ETAUseCaseStatus::Paused) { return; }
		UC->Status = ETAUseCaseStatus::Deployed;
		ResetTrigger(Id);
		Log(Id, ETARuleActivityKind::Resumed, TEXT("Resumed"));
		Notify(*UC);
	}
}

bool FTARuleEngine::RevertToDeployed(const FGuid& Id)
{
	FTAUseCaseDef* UC = FindMutable(Id);
	if (!UC || UC->DeployedSnapshotJson.IsEmpty())
	{
		return false;
	}
	FTAUseCaseDef Restored;
	if (!FJsonObjectConverter::JsonObjectStringToUStruct(UC->DeployedSnapshotJson, &Restored, 0, 0))
	{
		return false;
	}
	Restored.Id = UC->Id;
	Restored.Status = UC->Status;
	Restored.DeployedSnapshotJson = UC->DeployedSnapshotJson;
	*UC = Restored;
	Notify(*UC);
	return true;
}

bool FTARuleEngine::DiffersFromSnapshot(const FTAUseCaseDef& UC)
{
	if (UC.DeployedSnapshotJson.IsEmpty() || UC.Status == ETAUseCaseStatus::Draft)
	{
		return false;
	}
	FTAUseCaseDef Now = UC;
	Now.Status = ETAUseCaseStatus::Deployed; // paused vs running is not an edit
	return TARuleEnginePrivate::SnapshotOf(Now) != UC.DeployedSnapshotJson;
}

bool FTARuleEngine::HasUndeployedChanges(const FGuid& Id) const
{
	const FTAUseCaseDef* UC = Find(Id);
	return UC && DiffersFromSnapshot(*UC);
}

const FTAUseCaseDef* FTARuleEngine::FindRunning(const FGuid& Id) const
{
	if (const FTAUseCaseDef* R = Running.Find(Id)) { return R; }
	return Find(Id);
}

// ---- firing ----

FString FTARuleEngine::BuildTriggerSummary(const FTAUseCaseDef& UC) const
{
	using namespace TARuleEnginePrivate;
	const FTARuleTrigger& T = UC.Trigger;
	switch (T.Kind)
	{
	case ETARuleTriggerKind::SensorThreshold:
	{
		FTARuleSourceSample S;
		const FString Unit = T.Unit.IsEmpty() && Data.IsValid() ? Data->GetUnit(T.SourceId) : T.Unit;
		const FString U = Unit.IsEmpty() ? FString() : TEXT(" ") + Unit;
		FString Now;
		if (Data.IsValid() && Data->GetLatest(T.SourceId, S) && S.bValid)
		{
			Now = FString::Printf(TEXT(" (%s%s)"), *Num(S.Value), *U);
		}
		return FString::Printf(TEXT("%s %s %s%s%s"), *SourceName(T.SourceId), *FTARuleEvaluator::DescribeOperator(T.Operator), *Num(T.Value), *U, *Now);
	}
	case ETARuleTriggerKind::Schedule: return TEXT("Scheduled run");
	case ETARuleTriggerKind::SystemEvent: return FString::Printf(TEXT("System event %s"), *T.EventName.ToString());
	case ETARuleTriggerKind::Manual: return TEXT("Manual trigger");
	}
	return FString();
}

TMap<FString, FString> FTARuleEngine::BuildVars(const FTAUseCaseDef& UC) const
{
	using namespace TARuleEnginePrivate;
	TMap<FString, FString> V;
	V.Add(TEXT("sensor"), UC.Trigger.Kind == ETARuleTriggerKind::SensorThreshold ? SourceName(UC.Trigger.SourceId) : UC.Name);
	FTARuleSourceSample S;
	if (Data.IsValid() && UC.Trigger.Kind == ETARuleTriggerKind::SensorThreshold && Data->GetLatest(UC.Trigger.SourceId, S) && S.bValid)
	{
		const FString Unit = UC.Trigger.Unit.IsEmpty() ? Data->GetUnit(UC.Trigger.SourceId) : UC.Trigger.Unit;
		V.Add(TEXT("value"), Unit.IsEmpty() ? Num(S.Value) : Num(S.Value) + TEXT(" ") + Unit);
	}
	else
	{
		V.Add(TEXT("value"), TEXT(""));
	}
	V.Add(TEXT("district"), DistrictName ? DistrictName(UC.DeployToDistrictId) : UC.DeployToDistrictId);
	V.Add(TEXT("usecase"), UC.Name);
	V.Add(TEXT("time"), NowLocal().ToString(TEXT("%H:%M")));
	return V;
}

void FTARuleEngine::HandleFire(const FGuid& Id, const FString& TriggerSummary, bool bTest, bool bForcePass, bool bIncludeSimulation, bool bDryRun)
{
	const FTAUseCaseDef* UC = bTest ? Find(Id) : FindRunning(Id);
	if (!UC)
	{
		return;
	}
	FRuntime& Rt = Runtime(Id);
	const FDateTime Now = NowUtc();
	if (!bTest)
	{
		int32 Left = 0;
		if (FTARuleEvaluator::IsInCooldown(*UC, Rt.Trigger, Now, Left))
		{
			Log(Id, ETARuleActivityKind::TriggerIgnored, FString::Printf(TEXT("Trigger ignored - cooldown (%d min left)"), Left));
			return;
		}
		Rt.Fired += 1;
		Rt.Trigger.LastFireUtc = Now;
		Rt.LastFireUtc = Now;
	}
	else
	{
		Rt.TestFired += 1;
	}
	Log(Id, ETARuleActivityKind::TriggerFired, FString::Printf(TEXT("Trigger fired: %s"), *TriggerSummary), bTest);

	bool bPass = true;
	TArray<FString> Explain;
	if (bTest)
	{
		bPass = bForcePass;
		Explain.Add(bForcePass ? TEXT("conditions forced to pass (test)") : TEXT("conditions forced to fail (test)"));
	}
	else if (Data.IsValid())
	{
		bPass = FTARuleEvaluator::EvaluateConditions(UC->Conditions, *Data, Explain);
	}
	if (UC->Conditions.Conditions.Num() == 0 && !bTest)
	{
		Explain.Add(TEXT("no conditions"));
	}
	Log(Id, bPass ? ETARuleActivityKind::ConditionsPassed : ETARuleActivityKind::ConditionsFailed,
		FString::Printf(TEXT("Conditions %s (%s)"), bPass ? TEXT("passed") : TEXT("failed"), *FString::Join(Explain, TEXT("; "))), bTest);
	OnFired.Broadcast(Id, bPass);
	if (!bPass)
	{
		return;
	}
	FRun Run;
	Run.UseCaseId = Id;
	Run.Actions = UC->Actions;
	Run.StartedUtc = Now;
	Run.bDryRun = bDryRun;
	Run.bTest = bTest;
	Run.bIncludeSimulation = bIncludeSimulation;
	Run.TriggerSummary = TriggerSummary;
	Run.Vars = BuildVars(*UC);
	Run.Token = NextToken++;
	const int32 Token = Run.Token;
	Runs.Add(MoveTemp(Run));
	RunNext(Token);
}

void FTARuleEngine::FinishRun(int32 Token)
{
	Runs.RemoveAll([Token](const FRun& R) { return R.Token == Token; });
}

void FTARuleEngine::RunNext(int32 Token)
{
	for (;;)
	{
		const int32 Idx = Runs.IndexOfByPredicate([Token](const FRun& R) { return R.Token == Token; });
		if (Idx == INDEX_NONE)
		{
			return;
		}
		FRun& R = Runs[Idx];
		if (R.Index >= R.Actions.Num())
		{
			Runs.RemoveAt(Idx);
			return;
		}
		const FTAUseCaseDef* UC = R.bTest ? Find(R.UseCaseId) : FindRunning(R.UseCaseId);
		const FTARuleAction Action = R.Actions[R.Index];
		const FTABlockDescriptor* Desc = FTARuleCatalogue::FindAction(Action.Kind);
		const FString Title = Desc ? Desc->Title : TEXT("Action");
		const TSharedPtr<ITARuleActionHandler>* Handler = Handlers.Find(static_cast<uint8>(Action.Kind));
		if (!UC || !Handler || !Handler->IsValid())
		{
			Log(R.UseCaseId, ETARuleActivityKind::ActionSkipped, FString::Printf(TEXT("Action skipped: %s (no handler)"), *Title), R.bTest);
			R.Index += 1;
			continue;
		}
		FTARuleActionContext Ctx;
		Ctx.UseCase = UC;
		Ctx.Action = &Action;
		Ctx.TriggerSummary = R.TriggerSummary;
		Ctx.Vars = R.Vars;
		Ctx.bDryRun = R.bDryRun && !(Action.Kind == ETARuleActionKind::RunSimulation && R.bIncludeSimulation);
		R.bPending = true;
		R.StartedUtc = NowUtc();
		const int32 ActionIndex = R.Index;
		TSharedRef<bool> bCalled = MakeShared<bool>(false);
		(*Handler)->Execute(Ctx, [this, Token, ActionIndex, bCalled](FTARuleActionResult Result)
		{
			if (*bCalled) { return; } // exactly once
			*bCalled = true;
			OnActionDone(Token, ActionIndex, Result);
		});
		return; // OnActionDone continues the chain (possibly already, if the handler was synchronous)
	}
}

void FTARuleEngine::OnActionDone(int32 Token, int32 ActionIndex, const FTARuleActionResult& Result)
{
	const int32 Idx = Runs.IndexOfByPredicate([Token](const FRun& R) { return R.Token == Token; });
	if (Idx == INDEX_NONE || Runs[Idx].Index != ActionIndex || !Runs[Idx].bPending)
	{
		return; // a late answer after the watchdog moved on, or the run was cancelled
	}
	FRun& R = Runs[Idx];
	R.bPending = false;
	const FRuntime& Rt = Runtime(R.UseCaseId);
	(void)Rt;
	FRuntime& Counters = Runtime(R.UseCaseId);
	if (R.bTest) { Counters.TestActionsRun += 1; } else { Counters.ActionsRun += 1; }
	const FTARuleAction& Action = R.Actions[ActionIndex];
	switch (Result.Status)
	{
	case FTARuleActionResult::EStatus::Ok:
		Log(R.UseCaseId, ETARuleActivityKind::ActionOk, FString::Printf(TEXT("Action ok: %s"), *Result.Message), R.bTest);
		break;
	case FTARuleActionResult::EStatus::Failed:
		Log(R.UseCaseId, ETARuleActivityKind::ActionFailed, FString::Printf(TEXT("Action failed: %s"), *Result.Message), R.bTest);
		break;
	case FTARuleActionResult::EStatus::Skipped:
		Log(R.UseCaseId, ETARuleActivityKind::ActionSkipped, FString::Printf(TEXT("Action skipped: %s"), *Result.Message), R.bTest);
		break;
	}
	if (Result.Status == FTARuleActionResult::EStatus::Failed && Action.bStopOnFailure)
	{
		Log(R.UseCaseId, ETARuleActivityKind::ActionSkipped, TEXT("Stopped: an action failed and stop-on-failure is set"), R.bTest);
		Runs.RemoveAt(Idx);
		return;
	}
	R.Index += 1;
	RunNext(Token);
}

// ---- polling ----

void FTARuleEngine::Tick()
{
	const FDateTime Now = NowUtc();
	// Watchdog: a handler that never calls back is failed after 60 s and the chain continues.
	{
		TArray<TPair<int32, int32>> Stuck;
		for (const FRun& R : Runs)
		{
			if (R.bPending && (Now - R.StartedUtc).GetTotalSeconds() > ActionWatchdogSeconds)
			{
				Stuck.Add(TPair<int32, int32>(R.Token, R.Index));
			}
		}
		for (const TPair<int32, int32>& S : Stuck)
		{
			OnActionDone(S.Key, S.Value, { FTARuleActionResult::EStatus::Failed, TEXT("timeout (no answer within 60 s)") });
		}
	}

	if (!Data.IsValid())
	{
		return;
	}
	const TArray<FGuid> Ids = [this]() { TArray<FGuid> Out; for (const FTAUseCaseDef& U : UseCases) { if (U.Status == ETAUseCaseStatus::Deployed) { Out.Add(U.Id); } } return Out; }();
	for (const FGuid& Id : Ids)
	{
		const FTAUseCaseDef* UC = FindRunning(Id);
		const FTAUseCaseDef* Live = Find(Id);
		if (!UC || !Live || Live->Status != ETAUseCaseStatus::Deployed)
		{
			continue;
		}
		FRuntime& Rt = Runtime(Id);
		ETATriggerEdge Edge = ETATriggerEdge::None;
		if (UC->Trigger.Kind == ETARuleTriggerKind::SensorThreshold)
		{
			if (!Data->HasSource(UC->Trigger.SourceId))
			{
				if (Rt.LastOfflineLogUtc.GetTicks() == 0 || (Now - Rt.LastOfflineLogUtc).GetTotalSeconds() >= 60.0)
				{
					Rt.LastOfflineLogUtc = Now;
					Log(Id, ETARuleActivityKind::TriggerIgnored, FString::Printf(TEXT("Source '%s' no longer exists: trigger disarmed"), *UC->Trigger.SourceId));
				}
				continue;
			}
			FTARuleSourceSample S;
			if (!Data->GetLatest(UC->Trigger.SourceId, S) || !S.bValid)
			{
				if (Rt.LastOfflineLogUtc.GetTicks() == 0 || (Now - Rt.LastOfflineLogUtc).GetTotalSeconds() >= 60.0)
				{
					Rt.LastOfflineLogUtc = Now;
					Log(Id, ETARuleActivityKind::TriggerIgnored, FString::Printf(TEXT("Source offline: %s"), *SourceName(UC->Trigger.SourceId)));
				}
				continue;
			}
			Edge = FTARuleEvaluator::EvaluateThreshold(UC->Trigger, *Data, Rt.Trigger);
		}
		else if (UC->Trigger.Kind == ETARuleTriggerKind::Schedule)
		{
			Edge = FTARuleEvaluator::EvaluateSchedule(UC->Trigger, NowLocal(), Rt.Trigger);
		}
		if (Edge == ETATriggerEdge::Fired)
		{
			HandleFire(Id, BuildTriggerSummary(*UC), false, false, false, false);
		}
	}
}

void FTARuleEngine::FireManual(const FGuid& Id)
{
	const FTAUseCaseDef* UC = FindRunning(Id);
	const FTAUseCaseDef* Live = Find(Id);
	if (UC && Live && Live->Status == ETAUseCaseStatus::Deployed && UC->Trigger.Kind == ETARuleTriggerKind::Manual)
	{
		HandleFire(Id, BuildTriggerSummary(*UC), false, false, false, false);
	}
}

void FTARuleEngine::RaiseSystemEvent(FName EventName, const FString& Detail)
{
	TArray<FGuid> Hit;
	for (const FTAUseCaseDef& Live : UseCases)
	{
		const FTAUseCaseDef* UC = FindRunning(Live.Id);
		if (UC && Live.Status == ETAUseCaseStatus::Deployed && UC->Trigger.Kind == ETARuleTriggerKind::SystemEvent && UC->Trigger.EventName == EventName)
		{
			Hit.Add(Live.Id);
		}
	}
	for (const FGuid& Id : Hit)
	{
		if (const FTAUseCaseDef* UC = FindRunning(Id))
		{
			HandleFire(Id, Detail.IsEmpty() ? BuildTriggerSummary(*UC) : FString::Printf(TEXT("System event %s: %s"), *EventName.ToString(), *Detail), false, false, false, false);
		}
	}
}

void FTARuleEngine::RunTest(const FGuid& Id, bool bConditionsPass, bool bIncludeSimulation)
{
	const FTAUseCaseDef* UC = Find(Id);
	if (!UC)
	{
		return;
	}
	FRuntime& Rt = Runtime(Id);
	Rt.TestFired = 0;
	Rt.TestActionsRun = 0;
	Log(Id, ETARuleActivityKind::Test, FString::Printf(TEXT("Test run started (dry run, conditions %s)"), bConditionsPass ? TEXT("pass") : TEXT("fail")), true);
	HandleFire(Id, FString::Printf(TEXT("%s (simulated reading)"), *BuildTriggerSummary(*UC)), true, bConditionsPass, bIncludeSimulation, true);
}

// ---- observing ----

FTATriggerProgress FTARuleEngine::GetProgress(const FGuid& Id) const
{
	const FTAUseCaseDef* UC = FindRunning(Id);
	return (UC && Data.IsValid()) ? FTARuleEvaluator::GetProgress(UC->Trigger, *Data) : FTATriggerProgress();
}

ETAUseCaseLiveState FTARuleEngine::GetLiveState(const FGuid& Id) const
{
	const FTAUseCaseDef* UC = Find(Id);
	if (!UC || UC->Status == ETAUseCaseStatus::Draft) { return ETAUseCaseLiveState::NotDeployed; }
	if (UC->Status == ETAUseCaseStatus::Paused) { return ETAUseCaseLiveState::Paused; }
	const FRuntime* Rt = Runtimes.Find(Id);
	if (!Rt || Rt->Trigger.LastFireUtc.GetTicks() == 0) { return ETAUseCaseLiveState::Monitoring; }
	const FDateTime Now = NowUtc();
	if ((Now - Rt->Trigger.LastFireUtc).GetTotalSeconds() < 60.0) { return ETAUseCaseLiveState::Triggered; }
	int32 Left = 0;
	return FTARuleEvaluator::IsInCooldown(*UC, Rt->Trigger, Now, Left) ? ETAUseCaseLiveState::CoolingDown : ETAUseCaseLiveState::Monitoring;
}

TArray<FTARuleActivity> FTARuleEngine::GetActivityFor(const FGuid& Id, bool bIncludeTests) const
{
	TArray<FTARuleActivity> Out;
	for (const FTARuleActivity& A : Activity)
	{
		if (A.UseCaseId == Id && (bIncludeTests || !A.bTest)) { Out.Add(A); }
	}
	return Out;
}

int32 FTARuleEngine::GetTriggersFired(const FGuid& Id) const
{
	const FRuntime* Rt = Runtimes.Find(Id);
	return Rt ? Rt->Fired : 0;
}

int32 FTARuleEngine::GetActionsRun(const FGuid& Id) const
{
	const FRuntime* Rt = Runtimes.Find(Id);
	return Rt ? Rt->ActionsRun : 0;
}

FString FTARuleEngine::ExportActivityText(const FGuid& Id) const
{
	FString Out;
	for (const FTARuleActivity& A : GetActivityFor(Id, true))
	{
		const FDateTime Local = A.Utc + FTimespan::FromHours(LocalOffsetHours);
		Out += FString::Printf(TEXT("%s %s%s %s\n"), *Local.ToString(TEXT("%H:%M:%S")), A.bTest ? TEXT("TEST ") : TEXT(""), *KindName(A.Kind), *A.Detail);
	}
	return Out;
}
