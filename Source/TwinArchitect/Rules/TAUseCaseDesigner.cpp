#include "Rules/TAUseCaseDesigner.h"

namespace TADesignerPrivate
{
	static FTARuleTrigger DefaultTrigger(ETARuleTriggerKind Kind)
	{
		FTARuleTrigger T;
		T.Kind = Kind;
		return T;
	}

	/** True when a text looks like an e-mail address or a phone number (7+ digits in a row): never stored in a project file. */
	static bool LooksLikeContactDetail(const FString& Text)
	{
		if (Text.Contains(TEXT("@"))) { return true; }
		int32 Run = 0;
		for (const TCHAR C : Text)
		{
			Run = FChar::IsDigit(C) ? Run + 1 : 0;
			if (Run >= 7) { return true; }
		}
		return false;
	}

	static FString TrimLeft(const FString& In, int32 Max)
	{
		return In.Len() > Max ? In.Left(Max) : In;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Which use case
// ---------------------------------------------------------------------------------------------------------------------

bool FTAUseCaseDesigner::Open(const FGuid& UseCaseId)
{
	if (!Engine.IsValid()) { return false; }
	const FTAUseCaseDef* UC = Engine->Find(UseCaseId);
	if (!UC) { return false; }
	Work = *UC;
	bDirty = false;
	return true;
}

const FTAUseCaseDef& FTAUseCaseDesigner::NewBlank(const FString& Name)
{
	Work = FTAUseCaseDef();
	Work.Id = FGuid::NewGuid();
	Work.Name = TADesignerPrivate::TrimLeft(Name, MaxNameLength);
	Work.Sector = GetSectors()[0];
	Work.DeployToDistrictId = TEXT("district:west-bay"); // the demo district; the district list is not wired yet
	Touch();
	return Work;
}

const FTAUseCaseDef& FTAUseCaseDesigner::NewFromBlueprint(const FName& BlueprintId, const FString& DistrictId)
{
	const FTABlueprint* B = Blueprints.FindByPredicate([&BlueprintId](const FTABlueprint& X) { return X.Id == BlueprintId; });
	if (!B)
	{
		return NewBlank();
	}
	Work = FTABlueprintLibrary::Instantiate(*B, DistrictId);
	RefreshUnits();
	Touch();
	return Work;
}

void FTAUseCaseDesigner::Commit()
{
	if (Engine.IsValid() && Work.Id.IsValid())
	{
		Engine->Upsert(Work);
	}
}

TArray<FTAUseCaseDef> FTAUseCaseDesigner::ListUseCases() const
{
	return Engine.IsValid() ? Engine->GetUseCases() : TArray<FTAUseCaseDef>();
}

// ---------------------------------------------------------------------------------------------------------------------
// Header
// ---------------------------------------------------------------------------------------------------------------------

FString FTAUseCaseDesigner::GetStatusChipText() const
{
	return Work.Status == ETAUseCaseStatus::Draft ? TEXT("Draft") : TEXT("Deployed");
}

bool FTAUseCaseDesigner::CanDeploy(TArray<FString>& OutProblems) const
{
	return FTARuleEngine::Validate(Work, OutProblems, Feeds.Get());
}

FString FTAUseCaseDesigner::GetDeployTooltip() const
{
	TArray<FString> Problems;
	return CanDeploy(Problems) ? FString(TEXT("Deploy to start monitoring")) : FString::Join(Problems, TEXT("\n"));
}

bool FTAUseCaseDesigner::NeedsRedeploy() const
{
	return Work.Status != ETAUseCaseStatus::Draft && FTARuleEngine::DiffersFromSnapshot(Work);
}

// ---------------------------------------------------------------------------------------------------------------------
// Details form
// ---------------------------------------------------------------------------------------------------------------------

void FTAUseCaseDesigner::SetName(const FString& Name) { Work.Name = TADesignerPrivate::TrimLeft(Name, MaxNameLength); Touch(); }
void FTAUseCaseDesigner::SetSector(const FString& Sector) { Work.Sector = Sector; Touch(); }
void FTAUseCaseDesigner::SetDeployTo(const FString& DistrictId) { Work.DeployToDistrictId = DistrictId; Touch(); }
void FTAUseCaseDesigner::SetObjective(const FString& Objective) { Work.Objective = TADesignerPrivate::TrimLeft(Objective, MaxObjectiveLength); Touch(); }

const TArray<FString>& FTAUseCaseDesigner::GetSectors()
{
	static const TArray<FString> Sectors = { TEXT("Public Safety"), TEXT("Transportation"), TEXT("Energy & Utilities"), TEXT("Environment"),
		TEXT("Health"), TEXT("Smart Buildings"), TEXT("Other") };
	return Sectors;
}

TArray<FTAUseCaseDesigner::FBlueprintRow> FTAUseCaseDesigner::GetBlueprintRows() const
{
	TArray<FBlueprintRow> Rows;
	const TArray<FTAUseCaseDef> UseCases = ListUseCases();
	for (const FTABlueprint& B : Blueprints)
	{
		FBlueprintRow R;
		R.Id = B.Id;
		R.Title = B.Title;
		R.Sector = B.Sector;
		R.bLive = FTABlueprintLibrary::IsLive(B.Id, UseCases);
		R.bHasInstance = FTABlueprintLibrary::FindInstance(B.Id, UseCases) != nullptr;
		Rows.Add(R);
	}
	return Rows;
}

// ---------------------------------------------------------------------------------------------------------------------
// WHEN / IF / THEN
// ---------------------------------------------------------------------------------------------------------------------

int32 FTAUseCaseDesigner::GetBlockCount() const
{
	return 1 + Work.Conditions.Conditions.Num() + Work.Actions.Num();
}

FString FTAUseCaseDesigner::GetBlockCaption(int32 Section)
{
	switch (Section)
	{
	case 0: return TEXT("WHEN THIS HAPPENS");
	case 1: return TEXT("ONLY IF THESE HOLD");
	default: return TEXT("THEN DO THIS");
	}
}

void FTAUseCaseDesigner::SetTriggerKind(ETARuleTriggerKind Kind)
{
	Work.Trigger = TADesignerPrivate::DefaultTrigger(Kind);
	Touch();
}

void FTAUseCaseDesigner::SetTriggerSource(const FString& SourceId)
{
	Work.Trigger.SourceId = SourceId;
	if (Feeds.IsValid() && Feeds->HasSource(SourceId)) { Work.Trigger.Unit = Feeds->GetUnit(SourceId); }
	Touch();
}

void FTAUseCaseDesigner::SetTriggerOperator(ETARuleOperator Op) { Work.Trigger.Operator = Op; Touch(); }
void FTAUseCaseDesigner::SetTriggerValue(double Value) { Work.Trigger.Value = Value; Touch(); }
void FTAUseCaseDesigner::SetTriggerWindow(int32 Minutes) { Work.Trigger.WindowMin = Minutes; Touch(); }

void FTAUseCaseDesigner::SetSchedule(ETAScheduleKind Kind, int32 EveryMin, const FString& DailyAt)
{
	Work.Trigger.ScheduleKind = Kind;
	Work.Trigger.EveryMin = EveryMin;
	Work.Trigger.DailyAt = DailyAt;
	Touch();
}

void FTAUseCaseDesigner::SetSystemEvent(FName EventName) { Work.Trigger.EventName = EventName; Touch(); }

int32 FTAUseCaseDesigner::AddCondition()
{
	Work.Conditions.Conditions.AddDefaulted();
	Touch();
	return Work.Conditions.Conditions.Num() - 1;
}

bool FTAUseCaseDesigner::RemoveCondition(int32 Index)
{
	if (!Work.Conditions.Conditions.IsValidIndex(Index)) { return false; }
	Work.Conditions.Conditions.RemoveAt(Index);
	Touch();
	return true;
}

bool FTAUseCaseDesigner::SetCondition(int32 Index, const FTARuleCondition& Condition)
{
	if (!Work.Conditions.Conditions.IsValidIndex(Index)) { return false; }
	FTARuleCondition C = Condition;
	if (Feeds.IsValid() && Feeds->HasSource(C.SourceId)) { C.Unit = Feeds->GetUnit(C.SourceId); } // units are read-only
	Work.Conditions.Conditions[Index] = C;
	Touch();
	return true;
}

void FTAUseCaseDesigner::ToggleConditionLogic()
{
	Work.Conditions.Logic = Work.Conditions.Logic == ETAConditionLogic::Any ? ETAConditionLogic::All : ETAConditionLogic::Any;
	Touch();
}

FString FTAUseCaseDesigner::GetConditionsEmptyState() const
{
	return Work.Conditions.Conditions.Num() == 0 ? FString(TEXT("No conditions - the actions run whenever the trigger fires")) : FString();
}

int32 FTAUseCaseDesigner::AddAction(ETARuleActionKind Kind)
{
	Work.Actions.Add(FTARuleCatalogue::MakeAction(Kind));
	Touch();
	return Work.Actions.Num() - 1;
}

bool FTAUseCaseDesigner::RemoveAction(int32 Index)
{
	if (!Work.Actions.IsValidIndex(Index)) { return false; }
	Work.Actions.RemoveAt(Index);
	Touch();
	return true;
}

bool FTAUseCaseDesigner::MoveAction(int32 From, int32 To)
{
	if (!Work.Actions.IsValidIndex(From) || !Work.Actions.IsValidIndex(To)) { return false; }
	if (From == To) { return true; }
	const FTARuleAction A = Work.Actions[From];
	Work.Actions.RemoveAt(From);
	Work.Actions.Insert(A, To);
	Touch();
	return true;
}

bool FTAUseCaseDesigner::SetActionParam(int32 Index, const FString& Key, const FString& Value)
{
	if (!Work.Actions.IsValidIndex(Index)) { return false; }
	FTARuleAction& A = Work.Actions[Index];
	const FTABlockDescriptor* D = FTARuleCatalogue::FindAction(A.Kind);
	if (!D || !D->Params.ContainsByPredicate([&Key](const FTAActionParam& P) { return P.Key == Key; })) { return false; }
	// A team or a crew is a NAME: contact details never go into a project file.
	if ((Key == TEXT("team") || Key == TEXT("crew")) && TADesignerPrivate::LooksLikeContactDetail(Value)) { return false; }
	A.Params.Add(Key, Value.Left(300));
	Touch();
	return true;
}

void FTAUseCaseDesigner::SetCooldown(int32 Minutes) { Work.CooldownMin = FMath::Clamp(Minutes, 0, 1440); Touch(); }

void FTAUseCaseDesigner::RefreshUnits()
{
	if (!Feeds.IsValid()) { return; }
	if (Feeds->HasSource(Work.Trigger.SourceId)) { Work.Trigger.Unit = Feeds->GetUnit(Work.Trigger.SourceId); }
	for (FTARuleCondition& C : Work.Conditions.Conditions)
	{
		if (Feeds->HasSource(C.SourceId)) { C.Unit = Feeds->GetUnit(C.SourceId); }
	}
}

TArray<FString> FTAUseCaseDesigner::GetInvalidFields() const
{
	TArray<FString> Out;
	if (Work.Trigger.Kind == ETARuleTriggerKind::SensorThreshold)
	{
		if (Work.Trigger.SourceId.IsEmpty()) { Out.Add(TEXT("trigger.source")); }
		if (!FMath::IsFinite(Work.Trigger.Value)) { Out.Add(TEXT("trigger.value")); }
	}
	for (int32 I = 0; I < Work.Conditions.Conditions.Num(); ++I)
	{
		if (Work.Conditions.Conditions[I].SourceId.IsEmpty()) { Out.Add(FString::Printf(TEXT("condition.%d.source"), I)); }
		if (!FMath::IsFinite(Work.Conditions.Conditions[I].Value)) { Out.Add(FString::Printf(TEXT("condition.%d.value"), I)); }
	}
	if (Work.Actions.Num() == 0) { Out.Add(TEXT("actions")); }
	return Out;
}

// ---------------------------------------------------------------------------------------------------------------------
// Palette
// ---------------------------------------------------------------------------------------------------------------------

ETAPaletteResult FTAUseCaseDesigner::ApplyPaletteTrigger(ETARuleTriggerKind Kind, bool bConfirmed)
{
	const bool bConfigured = !Work.Trigger.SourceId.IsEmpty() || !Work.Trigger.EventName.IsNone()
		|| Work.Trigger.Kind == ETARuleTriggerKind::Schedule || Work.Trigger.Kind == ETARuleTriggerKind::Manual;
	if (bConfigured && !bConfirmed)
	{
		return ETAPaletteResult::NeedsConfirm;
	}
	SetTriggerKind(Kind);
	return ETAPaletteResult::Applied;
}

ETAPaletteResult FTAUseCaseDesigner::ApplyPaletteAction(ETARuleActionKind Kind)
{
	if (!FTARuleCatalogue::FindAction(Kind)) { return ETAPaletteResult::Rejected; }
	AddAction(Kind);
	return ETAPaletteResult::Applied;
}

ETAPaletteResult FTAUseCaseDesigner::DropPaletteAction(ETARuleActionKind Kind, int32 AtIndex)
{
	if (!FTARuleCatalogue::FindAction(Kind)) { return ETAPaletteResult::Rejected; }
	Work.Actions.Insert(FTARuleCatalogue::MakeAction(Kind), FMath::Clamp(AtIndex, 0, Work.Actions.Num()));
	Touch();
	return ETAPaletteResult::Applied;
}

// ---------------------------------------------------------------------------------------------------------------------
// Right column
// ---------------------------------------------------------------------------------------------------------------------

TArray<FTAKpiTile> FTAUseCaseDesigner::GetKpiTiles() const
{
	TArray<FTAKpiTile> Tiles;
	for (const FTATargetKpi& K : Work.TargetKpis)
	{
		FTAKpiTile T;
		T.Label = K.Label;
		T.Target = K.Target;
		T.Unit = K.Unit;
		if (K.MeasureKey == FName(TEXT("sensorUptime")) && Feeds.IsValid() && !Work.Trigger.SourceId.IsEmpty())
		{
			const double Ratio = Feeds->GetOnlineRatio(Work.Trigger.SourceId);
			T.bHasActual = true;
			T.Actual = FString::Printf(TEXT("%.1f %%"), Ratio * 100.0);
		}
		else if (K.MeasureKey == FName(TEXT("agenciesAlerted")) && Engine.IsValid())
		{
			TSet<FString> Teams;
			for (const FTARuleActivity& A : Engine->GetActivityFor(Work.Id, false))
			{
				if (A.Kind == ETARuleActivityKind::ActionOk && A.Detail.Contains(TEXT("Notify team"))) { Teams.Add(A.Detail); }
			}
			T.bHasActual = true;
			T.Actual = FString::FromInt(Teams.Num());
		}
		Tiles.Add(T);
	}
	return Tiles;
}

void FTAUseCaseDesigner::SetKpi(int32 Index, const FTATargetKpi& Kpi)
{
	if (Index == Work.TargetKpis.Num())
	{
		Work.TargetKpis.Add(Kpi);
	}
	else if (Work.TargetKpis.IsValidIndex(Index))
	{
		Work.TargetKpis[Index] = Kpi;
	}
	else
	{
		return;
	}
	Touch();
}

TArray<FTAConnectedSource> FTAUseCaseDesigner::GetConnectedData() const
{
	TArray<FTAConnectedSource> Out;
	TSet<FString> Seen;
	auto AddSource = [&](const FString& Id, bool bTrigger)
	{
		if (Id.IsEmpty() || Seen.Contains(Id)) { return; }
		Seen.Add(Id);
		FTAConnectedSource S;
		S.SourceId = Id;
		S.bIsTrigger = bTrigger;
		S.Name = Feeds.IsValid() ? Feeds->GetDisplayName(Id) : Id;
		S.Unit = Feeds.IsValid() ? Feeds->GetUnit(Id) : FString();
		S.Tag = (!Feeds.IsValid() || Feeds->IsSynthetic(Id)) ? TEXT("SYN") : TEXT("live");
		FTARuleSourceSample Sample;
		if (Feeds.IsValid() && Feeds->GetLatest(Id, Sample) && Sample.bValid)
		{
			S.State = (Now() - Sample.Time).GetTotalSeconds() > StaleSeconds ? ETASourceState::Stale : ETASourceState::Live;
		}
		Out.Add(S);
	};
	if (Work.Trigger.Kind == ETARuleTriggerKind::SensorThreshold) { AddSource(Work.Trigger.SourceId, true); }
	for (const FTARuleCondition& C : Work.Conditions.Conditions) { AddSource(C.SourceId, false); }
	return Out;
}

int32 FTAUseCaseDesigner::GetTriggersFired() const { return Engine.IsValid() ? Engine->GetTriggersFired(Work.Id) : 0; }
int32 FTAUseCaseDesigner::GetActionsRun() const { return Engine.IsValid() ? Engine->GetActionsRun(Work.Id) : 0; }

TArray<FString> FTAUseCaseDesigner::GetLogLines(double LocalOffsetHours) const
{
	TArray<FString> Lines;
	if (!Engine.IsValid()) { return Lines; }
	for (const FTARuleActivity& A : Engine->GetActivityFor(Work.Id, true))
	{
		const FDateTime Local = A.Utc + FTimespan::FromHours(LocalOffsetHours);
		Lines.Add(FString::Printf(TEXT("%s %s%s"), *Local.ToString(TEXT("%H:%M:%S")), A.bTest ? TEXT("TEST ") : TEXT(""), *A.Detail));
	}
	return Lines;
}

// ---------------------------------------------------------------------------------------------------------------------
// Test run and Deploy
// ---------------------------------------------------------------------------------------------------------------------

void FTAUseCaseDesigner::TestRun(bool bConditionsPass, bool bIncludeSimulation)
{
	if (!Engine.IsValid() || !Work.Id.IsValid()) { return; }
	Commit();
	Engine->RunTest(Work.Id, bConditionsPass, bIncludeSimulation);
}

bool FTAUseCaseDesigner::Deploy(TArray<FString>& OutProblems)
{
	if (!Engine.IsValid() || !Work.Id.IsValid())
	{
		OutProblems = { TEXT("No use case is open") };
		return false;
	}
	RefreshUnits();
	Commit();
	if (!Engine->Deploy(Work.Id, OutProblems))
	{
		return false;
	}
	Open(Work.Id); // the engine changed Status / Version / snapshot
	return true;
}

void FTAUseCaseDesigner::Undeploy()
{
	if (!Engine.IsValid() || !Work.Id.IsValid()) { return; }
	Commit();
	Engine->Undeploy(Work.Id);
	Open(Work.Id);
}

void FTAUseCaseDesigner::RevertToDeployed()
{
	if (!Engine.IsValid() || !Work.Id.IsValid()) { return; }
	Commit();
	if (Engine->RevertToDeployed(Work.Id)) { Open(Work.Id); }
}

FString FTAUseCaseDesigner::GetDeployToast(const FString& DistrictName) const
{
	return FString::Printf(TEXT("\"%s\" deployed to %s - now monitoring"), *Work.Name, *DistrictName);
}

// ---------------------------------------------------------------------------------------------------------------------
// Deploy & Monitor
// ---------------------------------------------------------------------------------------------------------------------

FString FTAMonitorModel::StateText(ETAUseCaseLiveState State)
{
	switch (State)
	{
	case ETAUseCaseLiveState::Monitoring: return TEXT("Monitoring");
	case ETAUseCaseLiveState::Triggered: return TEXT("Triggered");
	case ETAUseCaseLiveState::CoolingDown: return TEXT("Cooling down");
	case ETAUseCaseLiveState::Paused: return TEXT("Paused");
	default: return TEXT("Not deployed");
	}
}

TArray<FTAMonitorCard> FTAMonitorModel::BuildCards(const FTARuleEngine& Engine)
{
	TArray<FTAMonitorCard> Cards;
	for (const FTAUseCaseDef& UC : Engine.GetUseCases())
	{
		if (UC.Status == ETAUseCaseStatus::Draft) { continue; }
		FTAMonitorCard C;
		C.UseCaseId = UC.Id;
		C.Name = UC.Name;
		C.DistrictId = UC.DeployToDistrictId;
		C.State = Engine.GetLiveState(UC.Id);
		C.StateText = StateText(C.State);
		C.TriggerSourceId = UC.Trigger.SourceId;
		for (const FTARuleActivity& A : Engine.GetActivityFor(UC.Id, false))
		{
			if (A.Kind == ETARuleActivityKind::TriggerFired) { C.LastFiredUtc = A.Utc; }
		}
		Cards.Add(C);
	}
	return Cards;
}

FString FTAMonitorModel::BuildHeader(const FTARuleEngine& Engine, const TArray<FTAWorkOrder>& Orders, const FDateTime& NowUtc)
{
	int32 Deployed = 0;
	for (const FTAUseCaseDef& UC : Engine.GetUseCases())
	{
		Deployed += UC.Status != ETAUseCaseStatus::Draft ? 1 : 0;
	}
	int32 TriggeredToday = 0;
	for (const FTARuleActivity& A : Engine.GetActivity())
	{
		if (A.Kind == ETARuleActivityKind::TriggerFired && !A.bTest && A.Utc.GetDate() == NowUtc.GetDate()) { ++TriggeredToday; }
	}
	return FString::Printf(TEXT("%d deployed - %d triggered today - %d open work orders"), Deployed, TriggeredToday, CountOpen(Orders));
}

TArray<FTAMonitorModel::FFiredEntry> FTAMonitorModel::BuildTimeline(const FTARuleEngine& Engine, const FGuid& UseCaseId, int32 Max)
{
	TArray<FFiredEntry> Chrono;
	const TArray<FTARuleActivity> Log = Engine.GetActivityFor(UseCaseId, false);
	for (int32 I = 0; I < Log.Num(); ++I)
	{
		const FTARuleActivity& A = Log[I];
		if (A.Kind == ETARuleActivityKind::TriggerFired)
		{
			FFiredEntry E;
			E.Utc = A.Utc;
			E.Text = A.Detail;
			E.Outcome = TEXT("pending");
			if (Log.IsValidIndex(I + 1))
			{
				if (Log[I + 1].Kind == ETARuleActivityKind::ConditionsPassed) { E.Outcome = TEXT("conditions passed"); }
				else if (Log[I + 1].Kind == ETARuleActivityKind::ConditionsFailed) { E.Outcome = TEXT("conditions failed"); }
			}
			Chrono.Add(E);
		}
		else if (A.Kind == ETARuleActivityKind::TriggerIgnored && A.Detail.Contains(TEXT("cooldown")))
		{
			FFiredEntry E;
			E.Utc = A.Utc;
			E.Text = A.Detail;
			E.Outcome = TEXT("ignored (cooldown)");
			Chrono.Add(E);
		}
	}
	TArray<FFiredEntry> Newest;
	for (int32 I = Chrono.Num() - 1; I >= 0 && Newest.Num() < Max; --I) { Newest.Add(Chrono[I]); }
	return Newest;
}

bool FTAMonitorModel::CanTransition(ETAWorkOrderStatus From, ETAWorkOrderStatus To)
{
	return (From == ETAWorkOrderStatus::Open && To == ETAWorkOrderStatus::InProgress)
		|| (From == ETAWorkOrderStatus::InProgress && To == ETAWorkOrderStatus::Done);
}

bool FTAMonitorModel::Advance(FTAWorkOrder& Order, ETAWorkOrderStatus To)
{
	if (!CanTransition(Order.Status, To)) { return false; }
	Order.Status = To;
	return true;
}

int32 FTAMonitorModel::CountOpen(const TArray<FTAWorkOrder>& Orders)
{
	int32 N = 0;
	for (const FTAWorkOrder& O : Orders) { N += O.Status != ETAWorkOrderStatus::Done ? 1 : 0; }
	return N;
}
