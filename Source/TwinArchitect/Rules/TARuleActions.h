#pragma once

#include "CoreMinimal.h"
#include "Rules/TARuleTypes.h"

/**
 * G2-06 (BT-101): the action handlers of the rule engine and the catalogue the Use Case Designer's palette is built from.
 *
 * v1 rule: NO real external system is contacted (no SMS, e-mail, ticketing, SCADA, public website). Every action is simulated in the
 * app and logged. The only outbound channel is the app's own MailSocket mailbox, as TEXT plus an absolute file path, and only
 * through ITARuleActionSink::PostMailText. Outputs that name real agencies carry "SIMULATION - not an official alert".
 */

/** A parameter of an action, for the expandable row in the designer. */
struct TWINARCHITECT_API FTAActionParam
{
	FString Key;
	FString Label;
	FString Default;
};

/** One entry of the palette (trigger or action). */
struct TWINARCHITECT_API FTABlockDescriptor
{
	FString Id;
	FString Title;
	FString Caption;
	/** A longer description for the tooltip. */
	FString Tooltip;
	bool bIsAction = false;
	ETARuleActionKind ActionKind = ETARuleActionKind::SendAlert;
	ETARuleTriggerKind TriggerKind = ETARuleTriggerKind::SensorThreshold;
	/** "Simulated in this version" (every action in v1). */
	bool bSimulated = false;
	TArray<FTAActionParam> Params;
};

struct TWINARCHITECT_API FTARuleCatalogue
{
	/** The 4 trigger types, in palette order. */
	static const TArray<FTABlockDescriptor>& GetTriggers();
	/** The 7 action types, in palette order. */
	static const TArray<FTABlockDescriptor>& GetActions();
	static const FTABlockDescriptor* FindAction(ETARuleActionKind Kind);
	static const FTABlockDescriptor* FindTrigger(ETARuleTriggerKind Kind);
	/** A new action with its parameters at their defaults. */
	static FTARuleAction MakeAction(ETARuleActionKind Kind);
	/** Replaces {sensor} {value} {district} {usecase} {time} in a template; unknown {words} stay as they are. */
	static FString ExpandTemplate(const FString& Template, const TMap<FString, FString>& Vars);
};

/** Where the handlers put their effects. The app implements it with the notification bell, the project, the mailbox, the flood model;
 *  tests implement it with fakes (and temp folders). */
class TWINARCHITECT_API ITARuleActionSink
{
public:
	virtual ~ITARuleActionSink() = default;
	virtual void PostAlert(const FString& Severity, const FString& Message, const FGuid& UseCaseId) = 0;
	virtual void AddWorkOrder(const FTAWorkOrder& Order) = 0;
	/** TEXT ONLY (MailSocket): a message and, optionally, the ABSOLUTE path of a file. Returns false if it could not be posted. */
	virtual bool PostMailText(const FString& Text, const FString& AbsoluteFilePath) = 0;
	/** Starts the G3 flood model with this rainfall; false if no simulation is available. */
	virtual bool StartFloodSimulation(double RainfallMm) = 0;
	virtual void PushDashboardStatus(const FGuid& UseCaseId, const FString& Status) = 0;
	/** Saved/Exports (tests: a temp folder). */
	virtual FString GetExportDir() const = 0;
	virtual FDateTime GetNowUtc() const = 0;
};

struct TWINARCHITECT_API FTARuleActionContext
{
	const FTAUseCaseDef* UseCase = nullptr;
	const FTARuleAction* Action = nullptr;
	/** "Water-level sensor rose above 18 cm (18.4 cm)". */
	FString TriggerSummary;
	/** Template variables: sensor, value, district. */
	TMap<FString, FString> Vars;
	/** Say what would be done; touch nothing. */
	bool bDryRun = false;
};

struct TWINARCHITECT_API FTARuleActionResult
{
	enum class EStatus : uint8 { Ok, Failed, Skipped };
	EStatus Status = EStatus::Ok;
	FString Message;
};

class TWINARCHITECT_API ITARuleActionHandler
{
public:
	virtual ~ITARuleActionHandler() = default;
	virtual ETARuleActionKind GetKind() const = 0;
	/** May be asynchronous, but OnDone must be called on the game thread (exactly once). */
	virtual void Execute(const FTARuleActionContext& Context, TFunction<void(FTARuleActionResult)> OnDone) = 0;
};

class FTAAdvisoryQueue;

/** The seven v1 handlers over a sink. The returned handlers keep the sink and the advisory queue alive. */
struct TWINARCHITECT_API FTARuleActionHandlers
{
	static TArray<TSharedRef<ITARuleActionHandler>> MakeAll(const TSharedRef<ITARuleActionSink>& Sink, const TSharedRef<FTAAdvisoryQueue>& Advisories);
	static constexpr const TCHAR* SimulationLabel = TEXT("SIMULATION - not an official alert");
	/** Letters, digits, '-' and '_' only, at most 40 characters: safe in a file name. */
	static FString SanitiseForFileName(const FString& Text);
};

/** The citizen-facing advisory drafts. NEVER published without an operator's Approve. */
class TWINARCHITECT_API FTAAdvisoryQueue
{
public:
	struct FDraft
	{
		FGuid Id;
		FGuid UseCaseId;
		FString Text;
		FString FilePath;
		bool bApproved = false;
	};

	const TArray<FDraft>& GetDrafts() const { return Drafts; }
	FGuid AddDraft(const FGuid& UseCaseId, const FString& Text, const FString& FilePath);
	/** Posts the draft (text + file path) through the sink and marks it approved. False if unknown, already approved, or the post failed. */
	bool Approve(const FGuid& DraftId, ITARuleActionSink& Sink);

private:
	TArray<FDraft> Drafts;
};
