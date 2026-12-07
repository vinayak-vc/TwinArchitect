#pragma once

#include "CoreMinimal.h"
#include "Rules/TARuleActions.h"
#include "Rules/TARuleEvaluator.h"
#include "Rules/TARuleTypes.h"

/**
 * G2-01 / G2-08 (BT-96, BT-103): the runtime of DEPLOYED use cases: triggers (threshold / schedule / system event / manual),
 * condition groups, ordered action execution through pluggable handlers, a cooldown per use case, an activity log, the deploy
 * lifecycle (Deploy / Undeploy / Pause / Resume / Revert) and the dry-run "Test run".
 *
 * Plain class (no UObject): the app owns one (UTARuleSubsystem), tests build their own with a fake data source and clock. Game thread
 * only. The engine never does network I/O: only handlers do (see TARuleActions.h).
 */
enum class ETARuleActivityKind : uint8
{
	Loaded, Deployed, Resumed, TriggerFired, TriggerIgnored, ConditionsPassed, ConditionsFailed,
	ActionOk, ActionFailed, ActionSkipped, Undeployed, Test, Paused
};

struct TWINARCHITECT_API FTARuleActivity
{
	FDateTime Utc;
	FGuid UseCaseId;
	ETARuleActivityKind Kind = ETARuleActivityKind::Loaded;
	FString Detail;
	bool bTest = false;
};

/** What the Deploy & Monitor tab shows for a deployed use case. */
enum class ETAUseCaseLiveState : uint8 { NotDeployed, Monitoring, Triggered, CoolingDown, Paused };

class TWINARCHITECT_API FTARuleEngine
{
public:
	static constexpr int32 MaxActivity = 500;
	static constexpr double ActionWatchdogSeconds = 60.0;

	// ---- wiring ----
	void SetDataSource(TSharedPtr<ITARuleDataSource> InSource) { Data = InSource; }
	/** UTC clock; default FDateTime::UtcNow. */
	void SetClock(TFunction<FDateTime()> InClock) { Clock = MoveTemp(InClock); }
	/** Project local time = UTC + this many hours (UTAEnvironmentService::TimezoneForLongitude). */
	void SetLocalOffsetHours(double Hours) { LocalOffsetHours = Hours; }
	void SetActionSink(TSharedPtr<ITARuleActionSink> InSink) { Sink = InSink; }
	void RegisterActionHandler(const TSharedRef<ITARuleActionHandler>& Handler);
	/** District display name for {district} (the deploy-to district's name). */
	void SetDistrictNameResolver(TFunction<FString(const FString&)> Resolver) { DistrictName = MoveTemp(Resolver); }

	// ---- use cases ----
	/** Replaces the engine's working copy (project load); deployed ones are re-armed and log "Resumed" (paused ones stay paused). */
	void LoadUseCases(const TArray<FTAUseCaseDef>& InUseCases);
	const TArray<FTAUseCaseDef>& GetUseCases() const { return UseCases; }
	const FTAUseCaseDef* Find(const FGuid& Id) const;
	/** Editing (the designer): replaces or adds. Never changes the deployed snapshot. */
	void Upsert(const FTAUseCaseDef& UseCase);

	/** Fired whenever the engine changes a use case (Deploy, Undeploy, Pause, Resume, Revert): the owner saves it into the project. */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnUseCaseChanged, const FTAUseCaseDef&);
	FOnUseCaseChanged OnUseCaseChanged;

	/** The exact problem strings of G2-01 ("Name is required", ...). Empty = deployable. */
	static bool Validate(const FTAUseCaseDef& UseCase, TArray<FString>& OutProblems, const ITARuleDataSource* Data = nullptr);
	bool Validate(const FGuid& UseCaseId, TArray<FString>& OutProblems) const;

	// ---- lifecycle ----
	/** Validates, snapshots (Version++), sets Deployed, baselines the trigger, logs "Deployed - now monitoring <source>". */
	bool Deploy(const FGuid& UseCaseId, TArray<FString>& OutProblems);
	void Undeploy(const FGuid& UseCaseId);
	void Pause(const FGuid& UseCaseId);
	void Resume(const FGuid& UseCaseId);
	/** Restores the snapshot of the last deploy over the edited copy (stays Deployed). False if there is none. */
	bool RevertToDeployed(const FGuid& UseCaseId);
	/** True when the edited copy differs from what was deployed ("Changes not deployed - Redeploy"). */
	bool HasUndeployedChanges(const FGuid& UseCaseId) const;
	/** True when a deployed use case's edited copy differs from its snapshot (Status and DeployedUtc are not edits). */
	static bool DiffersFromSnapshot(const FTAUseCaseDef& UseCase);

	// ---- triggers ----
	/** One polling step: threshold and schedule triggers of every deployed, not paused use case. Call about once a second. */
	void Tick();
	void FireManual(const FGuid& UseCaseId);
	void RaiseSystemEvent(FName EventName, const FString& Detail);
	/** Dry run: the trigger "fires", conditions are forced to pass / fail, actions run with bDryRun (RunSimulation only if included). */
	void RunTest(const FGuid& UseCaseId, bool bConditionsPass, bool bIncludeSimulation);

	// ---- observing ----
	FTATriggerProgress GetProgress(const FGuid& UseCaseId) const;
	ETAUseCaseLiveState GetLiveState(const FGuid& UseCaseId) const;
	const TArray<FTARuleActivity>& GetActivity() const { return Activity; }
	TArray<FTARuleActivity> GetActivityFor(const FGuid& UseCaseId, bool bIncludeTests = true) const;
	int32 GetTriggersFired(const FGuid& UseCaseId) const;
	int32 GetActionsRun(const FGuid& UseCaseId) const;
	void ClearActivity() { Activity.Reset(); }
	/** "HH:MM:SS <kind> <detail>" lines, project local time. */
	FString ExportActivityText(const FGuid& UseCaseId) const;
	static FString KindName(ETARuleActivityKind Kind);

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnActivity, const FTARuleActivity&);
	FOnActivity OnActivity;
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnFired, const FGuid&, bool /*bConditionsPassed*/);
	FOnFired OnFired;

private:
	struct FRuntime
	{
		FTATriggerState Trigger;
		int32 Fired = 0;
		int32 ActionsRun = 0;
		int32 TestFired = 0;
		int32 TestActionsRun = 0;
		FDateTime LastFireUtc;
		FDateTime LastOfflineLogUtc;
		bool bTriggeredRecently = false;
	};
	struct FRun
	{
		FGuid UseCaseId;
		TArray<FTARuleAction> Actions;
		int32 Index = 0;
		FDateTime StartedUtc;
		bool bDryRun = false;
		bool bTest = false;
		bool bIncludeSimulation = false;
		FString TriggerSummary;
		TMap<FString, FString> Vars;
		bool bPending = false;
		int32 Token = 0;
	};

	FDateTime NowUtc() const { return Clock ? Clock() : FDateTime::UtcNow(); }
	FDateTime NowLocal() const { return NowUtc() + FTimespan::FromHours(LocalOffsetHours); }
	void Log(const FGuid& Id, ETARuleActivityKind Kind, const FString& Detail, bool bTest = false);
	FTAUseCaseDef* FindMutable(const FGuid& Id);
	/** The definition that is RUNNING: the deployed snapshot (edits are not live until Redeploy), else the working copy. */
	const FTAUseCaseDef* FindRunning(const FGuid& Id) const;
	FRuntime& Runtime(const FGuid& Id) { return Runtimes.FindOrAdd(Id); }
	void ResetTrigger(const FGuid& Id);
	FString SourceName(const FString& SourceId) const;
	void HandleFire(const FGuid& Id, const FString& TriggerSummary, bool bTest, bool bForcePass, bool bIncludeSimulation, bool bDryRun);
	FString BuildTriggerSummary(const FTAUseCaseDef& UC) const;
	TMap<FString, FString> BuildVars(const FTAUseCaseDef& UC) const;
	void RunNext(int32 Token);
	void OnActionDone(int32 Token, int32 ActionIndex, const FTARuleActionResult& Result);
	void FinishRun(int32 Token);
	void Notify(const FTAUseCaseDef& UC) { OnUseCaseChanged.Broadcast(UC); }

	TSharedPtr<ITARuleDataSource> Data;
	TSharedPtr<ITARuleActionSink> Sink;
	TFunction<FDateTime()> Clock;
	TFunction<FString(const FString&)> DistrictName;
	double LocalOffsetHours = 0.0;
	TArray<FTAUseCaseDef> UseCases;
	TMap<FGuid, FRuntime> Runtimes;
	TMap<FGuid, FTAUseCaseDef> Running;
	TMap<uint8, TSharedPtr<ITARuleActionHandler>> Handlers;
	TArray<FTARuleActivity> Activity;
	TArray<FRun> Runs;
	int32 NextToken = 1;
};
