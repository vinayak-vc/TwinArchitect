#pragma once

#include "CoreMinimal.h"
#include "Decide/TAAgencyInsight.h"

class UGameInstance;

/**
 * G3 disseminate (BT-89), the testable half: turns briefs into files and into mailbox text messages.
 * Owner decision: the MailSocket mailbox carries TEXT only. Each agency gets a short summary plus the absolute path of its brief
 * file; no attachments, no JSON in the body. Nothing here talks to a real agency: only the app's own mailbox project.
 */
struct TWINARCHITECT_API FTABriefExport
{
	static FString BriefToJson(const FTAAgencyBrief& Brief);
	static FString BriefToMarkdown(const FTAAgencyBrief& Brief);
	static FString SummaryCsv(const TArray<FTAAgencyBrief>& Briefs);
	static FString RunJson(const TArray<FTAAgencyBrief>& Briefs, const FString& RunId, const FString& RunLabel);

	/** Lower-case letters, digits and '-' only; never empty. */
	static FString Slug(const FString& Text);
	/** Only letters, digits, '-' and '_' survive (a run id ends up in a folder name and in a message). */
	static FString SafeRunId(const FString& RunId);
	/** <Saved>/Exports/Flood_<slug>_<runId>. */
	static FString MakeRunDir(const FString& ProjectName, const FString& RunId);

	/** Writes a text file atomically (temp name, then rename). */
	static bool AtomicWrite(const FString& Path, const FString& Text);
	/** Writes <id>.json, <id>.md per brief plus summary.csv and run.json into Dir. OutJsonPaths gets agencyId -> absolute json path. */
	static bool WriteRunFiles(const FString& Dir, const TArray<FTAAgencyBrief>& Briefs, const FString& RunId, const FString& RunLabel,
		TMap<FString, FString>& OutJsonPaths, FString& OutError);

	/** The plain-text mailbox message for one agency (see BT-89). Contains no secret. */
	static FString BuildMessage(const FTAAgencyBrief& Brief, const FString& JsonPath, const FString& MdPath);
};

enum class ETADisseminateStatus : uint8
{
	Queued,
	Writing,
	Sending,
	Sent,
	/** Files written, nothing sent (no mailbox configured). */
	Saved,
	Failed
};

struct TWINARCHITECT_API FTADisseminateItem
{
	FString AgencyId;
	FString AgencyName;
	FString Body;
	ETADisseminateStatus Status = ETADisseminateStatus::Queued;
	FString Detail;
	int32 Attempts = 0;
};

/**
 * Sends the messages: at most MaxParallel at once, a timeout and one retry each (the sender does the timeout; this does the
 * rest). Pure state machine around an injected send function, so it is tested without a network.
 */
class TWINARCHITECT_API FTADisseminator : public TSharedFromThis<FTADisseminator>
{
public:
	/** The MailSocket app gateway allows 5 waiting requests per app; keep one free for the chat / AI builder. */
	static constexpr int32 MaxParallel = 4;
	static constexpr int32 MaxAttempts = 2;

	/** Sends one message; calls Done(true, "") or Done(false, reason) exactly once, later. */
	using FSendFn = TFunction<void(const FString& AgencyId, const FString& Body, TFunction<void(bool, const FString&)> Done)>;

	/** Queues one item per brief (messages already built). bMailboxConfigured false: items finish as Saved. */
	void Begin(const TArray<FTADisseminateItem>& InItems, bool bMailboxConfigured, FSendFn InSend);
	/** Sends again only the failed ones. */
	void RetryFailed();

	const TArray<FTADisseminateItem>& GetItems() const { return Items; }
	int32 CountWithStatus(ETADisseminateStatus Status) const;
	int32 InFlight() const { return Flying; }
	int32 PeakInFlight() const { return Peak; }
	bool IsFinished() const;

	TFunction<void()> OnChanged;

	/**
	 * The real sender: one APP_REQUEST (requestType "agency-brief", payload = the message) on the MailSocket app gateway.
	 * Sent = the AI session answered it (APP_RESPONSE); any APP_ERROR (NO_AGENT_AVAILABLE, RATE_LIMITED ...) is a failure.
	 */
	static FSendFn MakeGatewaySender(UGameInstance* GameInstance);
	/** Gateway usable: WebSocket URL allowed, app name and app token set. */
	static bool IsMailboxConfigured(UGameInstance* GameInstance);

private:
	void Pump();
	void Changed() { if (OnChanged) { OnChanged(); } }

	TArray<FTADisseminateItem> Items;
	FSendFn Send;
	int32 Flying = 0;
	int32 Peak = 0;
};
