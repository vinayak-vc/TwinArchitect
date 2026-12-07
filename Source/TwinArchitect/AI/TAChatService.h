#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Interfaces/IHttpRequest.h"
#include "Core/TASettingsSubsystem.h"

class UGameInstance;
class FJsonObject;
struct FTAProjectData;

/** One chat message. History lives in memory only and is never logged or saved (BT-51). */
struct FTAChatTurn
{
	bool bUser = true;
	FString Text;
};

enum class ETAChatBackend : uint8
{
	None,
	ClaudeApi,
	OpenAi,
	MailSocket
};

/**
 * Incremental parser for the Messages API server-sent-event stream.
 * Works on raw UTF-8 bytes and only decodes complete lines, so a multi-byte
 * character split across network chunks is safe. One instance per request.
 */
class TWINARCHITECT_API FTAChatSseParser
{
public:
	/** Anthropic Messages events (default) or OpenAI Chat Completions chunks ("data: {choices:[{delta}]}" / "data: [DONE]"). */
	enum class EFormat : uint8 { Anthropic, OpenAi };
	explicit FTAChatSseParser(EFormat InFormat = EFormat::Anthropic) : Format(InFormat) {}

	/** Feeds bytes; appends any text deltas to OutText. */
	void Feed(const uint8* Data, int64 Len, FString& OutText);

	/** True once a message_stop event arrived. */
	bool IsDone() const { return bDone; }

	/** Set when the stream carried an error event. */
	const FString& GetError() const { return Error; }

private:
	void HandleLine(const FString& Line, FString& OutText);

	EFormat Format = EFormat::Anthropic;
	TArray<uint8> LineBuf;
	bool bDone = false;
	FString Error;
};

/**
 * Chat assistant backend (BT-51). Same chain as the AI builder:
 * Claude API (streaming) -> OpenAI API (streaming) -> MailSocket (app gateway, requestType "chat") -> "needs config".
 * Owned by the chat panel through a TSharedPtr; callbacks run on the game thread.
 */
class TWINARCHITECT_API FTAChatService : public TSharedFromThis<FTAChatService>
{
public:
	using FOnDelta = TFunction<void(const FString& Text)>;
	using FOnDone = TFunction<void(bool bOk, const FString& Error)>;

	explicit FTAChatService(UGameInstance* InGameInstance);
	~FTAChatService();

	static constexpr int32 MaxTurns = 20;
	static const TCHAR* NoConfigMessage;

	/** Which backend a send would use right now. */
	ETAChatBackend ResolveBackend() const;
	/**
	 * BT-58: chat follows the provider picked in Settings > AI, the same one the AI Builder uses.
	 * The selected provider must be set up (Claude / OpenAI key, or MailSocket app token + WebSocket URL); otherwise None,
	 * which shows the "needs config" message. "None" always gives None.
	 */
	static ETAChatBackend ResolveBackend(ETAAiProvider Selected, bool bHasClaudeKey, bool bHasOpenAiKey, bool bHasMailSocketToken, const FString& MailSocketWsUrl);

	/** Sends the conversation (last turn must be the user's). OnDelta may fire many times; OnDone fires once. */
	void Send(const TArray<FTAChatTurn>& History, FOnDelta OnDelta, FOnDone OnDone);
	void Cancel();
	bool IsBusy() const { return bBusy; }

	// ---- Pure helpers (unit-tested) ----

	/** Keeps the last MaxTurns turns, drops empty ones, merges same-role neighbours, starts with a user turn. */
	static TArray<FTAChatTurn> TrimHistory(const TArray<FTAChatTurn>& History, int32 InMaxTurns = MaxTurns);
	static FString BuildApiPayload(const FString& Model, const FString& Effort, const FString& System, const TArray<FTAChatTurn>& History);
	static FString BuildSystemPrompt(const FTAProjectData& Project);
	/** OpenAI Chat Completions streaming payload: system message + trimmed history, stream:true, no tools. */
	static FString BuildOpenAiPayload(const FString& Model, const FString& System, const TArray<FTAChatTurn>& History);
	/** The APP_REQUEST payload for a MailSocket chat: {context, messages:[{role, text}], instructions}. */
	static TSharedRef<FJsonObject> BuildMailSocketChatPayload(const FString& System, const TArray<FTAChatTurn>& History);
	/** Human-readable error for a non-200 API reply. Never includes request data. */
	static FString ExtractApiError(int32 Code, const FString& Body);
	static FString ExtractOpenAiError(int32 Code, const FString& Body);

private:
	struct FStreamState;

	void SendClaude(const TArray<FTAChatTurn>& History);
	void SendOpenAi(const TArray<FTAChatTurn>& History);
	void SendMailSocket(const TArray<FTAChatTurn>& History);
	void Finish(bool bOk, const FString& Error);
	bool TickDrain(float DeltaTime);
	void DrainPending();
	/** Stops waiting for the MailSocket request in flight (the gateway will not call back for it). */
	void AbandonMailSocket();

	TWeakObjectPtr<UGameInstance> GameInstance;
	FOnDelta OnDeltaCb;
	FOnDone OnDoneCb;
	bool bBusy = false;
	/** Bumped on every Send/Cancel so late callbacks from an older request are ignored. */
	uint32 Generation = 0;

	TSharedPtr<FStreamState, ESPMode::ThreadSafe> Stream;
	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> ActiveHttp;
	/** The MailSocket app-gateway request in flight, if any. */
	FString MailSocketRequestId;
	FTSTicker::FDelegateHandle DrainHandle;
};
