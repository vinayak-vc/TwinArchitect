#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "TAAppGateway.generated.h"

class FJsonValue;
class IWebSocket;

/**
 * One parsed frame from the MailSocket app gateway (MailSocketTactics Documentation/APP_GATEWAY.md section 2).
 * Payload is kept as a JSON value: the agent may answer with text or with any JSON.
 */
struct TWINARCHITECT_API FTAGatewayFrame
{
	FString Type;
	FString RequestId;
	FString State;
	FString Code;
	FString Message;
	FString App;
	TSharedPtr<FJsonValue> Payload;
};

/** The single outcome of one APP_REQUEST: an APP_RESPONSE (bOk) or an APP_ERROR / local failure (Code + Message). */
struct TWINARCHITECT_API FTAGatewayResult
{
	bool bOk = false;
	FString RequestId;
	TSharedPtr<FJsonValue> Payload;
	/** Gateway error code (UNAUTHORIZED, NO_AGENT_AVAILABLE, TIMEOUT, RATE_LIMITED, TOO_LARGE, BAD_REQUEST, an AI-chosen code)
	 *  or a local one (UNREACHABLE, LOCAL_TIMEOUT, NOT_CONFIGURED). Empty when bOk. */
	FString Code;
	/** Human-readable, safe to show in the UI. Never contains the token. */
	FString Message;
};

/**
 * MailSocket app gateway client (APP_GATEWAY_GUIDE.md section 2). One WebSocket per game instance, shared by the AI builder,
 * the chat assistant and the brief dissemination:
 *
 *   connect ws://127.0.0.1:8765 -> APP_AUTH {app, token} -> APP_AUTH_OK
 *   APP_REQUEST {requestId, requestType, payload} -> APP_ACK -> exactly one of APP_RESPONSE / APP_ERROR
 *
 * The socket stays open between questions and reconnects with backoff. A request that was already handed to the broker is sent
 * again with the SAME requestId after a reconnect, so the broker answers from its registry instead of asking the AI twice.
 * WebSocket ping/pong is answered by the engine's WebSockets module. The token is never logged; payloads are never logged.
 */
UCLASS()
class TWINARCHITECT_API UTAAppGatewaySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	using FOnResult = TFunction<void(const FTAGatewayResult&)>;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** App name, WebSocket URL (https/wss, or ws on localhost) and app token are all set. */
	bool IsConfigured() const;

	/**
	 * Queues one request. OnDone runs exactly once on the game thread (never synchronously inside this call), unless Abandon is
	 * called first. RequestId: pass the previous id to retry the same question; empty makes a new one. Returns the id used.
	 */
	FString SendRequest(const FString& RequestType, const TSharedPtr<FJsonValue>& Payload, FOnResult OnDone, const FString& RequestId = FString());

	/** Stops waiting for a request locally (the broker has no cancel frame). OnDone will not run. */
	void Abandon(const FString& RequestId);

	bool IsAuthenticated() const { return bAuthed; }
	int32 NumPending() const { return Pending.Num(); }

	/**
	 * Settings > AI "Test connection": opens a separate short-lived socket, sends APP_AUTH with the given values and reports
	 * APP_AUTH_OK (ok) or the failure. Nothing else is sent. OnDone runs once on the game thread.
	 */
	static void ProbeAuth(const FString& WsUrl, const FString& App, const FString& Token, float TimeoutSec,
		TFunction<void(bool bOk, const FString& Message)> OnDone);

	// ---- Pure helpers (unit-tested) ----

	static FString BuildAuthFrame(const FString& App, const FString& Token);
	static FString BuildRequestFrame(const FString& RequestId, const FString& RequestType, const TSharedPtr<FJsonValue>& Payload);
	static bool ParseFrame(const FString& Text, FTAGatewayFrame& Out);
	/** One-line UI text for a gateway or local error code. AI-chosen codes show the AI's message (trimmed). */
	static FString DescribeError(const FString& Code, const FString& Message);
	/** Reconnect delay for the Nth consecutive failure (0-based): 1, 2, 4, 8, 16, then 30 s. */
	static float BackoffSec(int32 Attempt);
	/** Gateway naming rule: 2-32 characters, lowercase letters, digits, '-' and '_'. */
	static bool IsValidAppName(const FString& App);
	/** 1-128 characters. */
	static bool IsValidRequestId(const FString& RequestId);
	static FString MakeRequestId();
	/** A string payload as is; any other JSON serialized. Empty for null. */
	static FString PayloadToText(const TSharedPtr<FJsonValue>& Payload);
	/** UTF-8 size of the serialized payload. */
	static int32 PayloadBytes(const TSharedPtr<FJsonValue>& Payload);

	static constexpr int32 MaxPayloadBytes = 64 * 1024;
	/** Broker side: 30 s to be picked up + 120 s to be answered. The local safety deadline is never shorter than this. */
	static constexpr int32 MinLocalDeadlineSec = 160;
	/** Consecutive failed connects before requests that never reached the broker fail as UNREACHABLE. */
	static constexpr int32 MaxConnectFailuresBeforeGivingUp = 3;

private:
	struct FPending
	{
		FString RequestType;
		FString FrameText;
		FOnResult OnDone;
		double Deadline = 0.0;
		/** True once the frame was sent on an authenticated socket: the broker may hold it, so it is resent, never dropped. */
		bool bReachedBroker = false;
	};

	void EnsureConnected();
	void OpenSocket(const FString& WsUrl, const FString& App, const FString& Token);
	void CloseSocket();
	void HandleFrame(const FString& Text);
	void HandleDisconnect(const FString& Why);
	void FlushPending();
	void Complete(const FString& RequestId, FTAGatewayResult Result);
	void FailAll(const FString& Code, const FString& Message, bool bOnlyUnsent);
	bool Tick(float DeltaTime);
	int32 LocalDeadlineSec() const;
	bool ReadConfig(FString& OutWsUrl, FString& OutApp, FString& OutToken) const;

	TMap<FString, FPending> Pending;
	TSharedPtr<IWebSocket> Socket;
	/** The url|app|token the open socket was made with; a change in Settings reconnects. Kept in memory only. */
	FString SocketSignature;
	bool bAuthed = false;
	bool bConnecting = false;
	/** The broker answered UNAUTHORIZED: no automatic reconnect until the next SendRequest (the user may fix the token). */
	bool bAuthRejected = false;
	/** Authenticated at least once: keep the socket open between questions. */
	bool bKeepAlive = false;
	int32 ConnectFailures = 0;
	double NextReconnectAt = 0.0;
	FTSTicker::FDelegateHandle TickHandle;
};
