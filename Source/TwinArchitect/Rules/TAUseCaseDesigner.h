#pragma once

#include "CoreMinimal.h"
#include "Rules/TARuleActions.h"
#include "Rules/TARuleEngine.h"
#include "Rules/TARuleFeeds.h"
#include "Rules/TARuleTypes.h"
#include "Rules/TAUseCaseBlueprints.h"

/**
 * G2-02..G2-09 (BT-97..BT-104): the logic of the Use Case Designer, without any widget: what the Build tab edits (details form,
 * WHEN / IF / THEN flow, building-block palette, target KPIs, connected data, test and activity) and what the Deploy & Monitor tab
 * shows. The widgets bind to this; the tests drive it.
 *
 * The designer edits ONE working copy of a use case. Every edit marks it dirty; Commit() hands the copy to the engine (the
 * deployed snapshot is never touched by editing: "Changes not deployed - Redeploy").
 */

/** A source the rule uses, with the dot colour of the "Connected data" panel. */
enum class ETASourceState : uint8 { Live, Stale, Off };

struct TWINARCHITECT_API FTAConnectedSource
{
	FString SourceId;
	FString Name;
	FString Unit;
	/** "SYN" for a synthetic feed, "live" otherwise. */
	FString Tag;
	ETASourceState State = ETASourceState::Off;
	/** The trigger source (first), then the conditions' sources. */
	bool bIsTrigger = false;
};

/** One target-KPI tile: the declared target plus, where the app can measure it, the actual value. */
struct TWINARCHITECT_API FTAKpiTile
{
	FString Label;
	FString Target;
	FString Unit;
	bool bHasActual = false;
	FString Actual;
};

enum class ETAPaletteResult : uint8 { Applied, NeedsConfirm, Rejected };

class TWINARCHITECT_API FTAUseCaseDesigner
{
public:
	static constexpr int32 MaxNameLength = 80;
	static constexpr int32 MaxObjectiveLength = 500;
	static constexpr double StaleSeconds = 120.0;

	void SetEngine(const TSharedPtr<FTARuleEngine>& InEngine) { Engine = InEngine; }
	void SetFeeds(const TSharedPtr<FTAFeedHistory>& InFeeds) { Feeds = InFeeds; }
	void SetBlueprints(const TArray<FTABlueprint>& InBlueprints) { Blueprints = InBlueprints; }
	/** The clock used for stale checks (default UtcNow). */
	void SetClock(TFunction<FDateTime()> InClock) { Clock = MoveTemp(InClock); }

	// ---- which use case ----
	/** Opens an existing one (from the engine's list) for editing. False if unknown. */
	bool Open(const FGuid& UseCaseId);
	/** A blank Draft ("+ New"). */
	const FTAUseCaseDef& NewBlank(const FString& Name = TEXT("New use case"));
	/** A Draft made from a blueprint ("Create from blueprint"). */
	const FTAUseCaseDef& NewFromBlueprint(const FName& BlueprintId, const FString& DistrictId = FString());
	const FTAUseCaseDef& Get() const { return Work; }
	bool HasUseCase() const { return Work.Id.IsValid(); }
	bool IsDirty() const { return bDirty; }
	/** Writes the working copy into the engine (Upsert) and clears dirty. The owner then saves it into the project. */
	void Commit();
	/** The use cases for the dropdown, in the order of the engine. */
	TArray<FTAUseCaseDef> ListUseCases() const;

	// ---- header ----
	/** "Draft" or "Deployed" (Paused shows as Deployed with a note). */
	FString GetStatusChipText() const;
	bool CanDeploy(TArray<FString>& OutProblems) const;
	FString GetDeployTooltip() const;
	/** "Changes not deployed - Redeploy" when the edited copy differs from the deployed one. */
	bool NeedsRedeploy() const;

	// ---- details form (G2-03) ----
	void SetName(const FString& Name);
	void SetSector(const FString& Sector);
	void SetDeployTo(const FString& DistrictId);
	void SetObjective(const FString& Objective);
	static const TArray<FString>& GetSectors();
	/** The 7 rows, with LIVE badges from the engine's use cases. */
	struct FBlueprintRow { FName Id; FString Title; FString Sector; bool bLive = false; bool bHasInstance = false; };
	TArray<FBlueprintRow> GetBlueprintRows() const;

	// ---- WHEN / IF / THEN (G2-04) ----
	/** 1 trigger + conditions + actions ("7 blocks"). */
	int32 GetBlockCount() const;
	static FString GetBlockCaption(int32 Section /*0 WHEN, 1 IF, 2 THEN*/);
	void SetTriggerKind(ETARuleTriggerKind Kind);
	void SetTriggerSource(const FString& SourceId);
	void SetTriggerOperator(ETARuleOperator Op);
	void SetTriggerValue(double Value);
	void SetTriggerWindow(int32 Minutes);
	void SetSchedule(ETAScheduleKind Kind, int32 EveryMin, const FString& DailyAt);
	void SetSystemEvent(FName EventName);
	int32 AddCondition();
	bool RemoveCondition(int32 Index);
	bool SetCondition(int32 Index, const FTARuleCondition& Condition);
	/** Clicking the OR / AND separator. */
	void ToggleConditionLogic();
	/** "No conditions - the actions run whenever the trigger fires" when there are none. */
	FString GetConditionsEmptyState() const;
	int32 AddAction(ETARuleActionKind Kind);
	bool RemoveAction(int32 Index);
	/** Drag to reorder: moves the action at From so it ends up at To. */
	bool MoveAction(int32 From, int32 To);
	bool SetActionParam(int32 Index, const FString& Key, const FString& Value);
	void SetCooldown(int32 Minutes);
	/** Units are read-only: they follow the source. */
	void RefreshUnits();
	/** Fields that are empty / invalid, for the red outline: "trigger.source", "trigger.value", "condition.0.source", "condition.0.value", "actions". */
	TArray<FString> GetInvalidFields() const;

	// ---- palette (G2-05) ----
	/** A trigger tile REPLACES the trigger; if one is already configured the caller must confirm first (bConfirmed). */
	ETAPaletteResult ApplyPaletteTrigger(ETARuleTriggerKind Kind, bool bConfirmed);
	/** An action tile appends to THEN. */
	ETAPaletteResult ApplyPaletteAction(ETARuleActionKind Kind);
	/** Drop on the flow: inserts the action at the given position. */
	ETAPaletteResult DropPaletteAction(ETARuleActionKind Kind, int32 AtIndex);
	static const TArray<FTABlockDescriptor>& GetPaletteTriggers() { return FTARuleCatalogue::GetTriggers(); }
	static const TArray<FTABlockDescriptor>& GetPaletteActions() { return FTARuleCatalogue::GetActions(); }

	// ---- right column (G2-07) ----
	TArray<FTAKpiTile> GetKpiTiles() const;
	void SetKpi(int32 Index, const FTATargetKpi& Kpi);
	TArray<FTAConnectedSource> GetConnectedData() const;
	/** Counters of the use case (since deploy) and the activity lines "HH:MM:SS text". */
	int32 GetTriggersFired() const;
	int32 GetActionsRun() const;
	TArray<FString> GetLogLines(double LocalOffsetHours = 0.0) const;

	// ---- Test run and Deploy (G2-08) ----
	/** Edits are committed first, then the dry run starts. */
	void TestRun(bool bConditionsPass, bool bIncludeSimulation);
	/** Commit + engine Deploy. False with the problems when invalid. The caller shows the toast (DeployToast). */
	bool Deploy(TArray<FString>& OutProblems);
	void Undeploy();
	void RevertToDeployed();
	/** "<Name>" deployed to <District> - now monitoring */
	FString GetDeployToast(const FString& DistrictName) const;

private:
	FDateTime Now() const { return Clock ? Clock() : FDateTime::UtcNow(); }
	/** Every edit: dirty, and the engine's copy follows (the engine keeps RUNNING the deployed snapshot until Redeploy). */
	void Touch() { bDirty = true; Commit(); }
	void NormaliseName();

	TSharedPtr<FTARuleEngine> Engine;
	TSharedPtr<FTAFeedHistory> Feeds;
	TArray<FTABlueprint> Blueprints;
	TFunction<FDateTime()> Clock;
	FTAUseCaseDef Work;
	bool bDirty = false;
};

/** The Deploy & Monitor tab (G2-09): derived state, no widgets. */
struct TWINARCHITECT_API FTAMonitorCard
{
	FGuid UseCaseId;
	FString Name;
	FString DistrictId;
	ETAUseCaseLiveState State = ETAUseCaseLiveState::Monitoring;
	FString StateText;
	FDateTime LastFiredUtc;
	FString TriggerSourceId;
};

class TWINARCHITECT_API FTAMonitorModel
{
public:
	/** Deployed and paused use cases only. */
	static TArray<FTAMonitorCard> BuildCards(const FTARuleEngine& Engine);
	static FString StateText(ETAUseCaseLiveState State);
	/** "2 deployed - 1 triggered today - 3 open work orders" */
	static FString BuildHeader(const FTARuleEngine& Engine, const TArray<FTAWorkOrder>& Orders, const FDateTime& NowUtc);
	/** The last N fired triggers of a use case with their outcome ("conditions passed" / "conditions failed" / "ignored (cooldown)"). */
	struct FFiredEntry { FDateTime Utc; FString Text; FString Outcome; };
	static TArray<FFiredEntry> BuildTimeline(const FTARuleEngine& Engine, const FGuid& UseCaseId, int32 Max = 20);
	/** Open -> InProgress -> Done only. */
	static bool CanTransition(ETAWorkOrderStatus From, ETAWorkOrderStatus To);
	static bool Advance(FTAWorkOrder& Order, ETAWorkOrderStatus To);
	static int32 CountOpen(const TArray<FTAWorkOrder>& Orders);
};
