#include "AI/TAAppGateway.h"
#include "AI/TAMailSocketProvider.h"
#include "Core/TALog.h"
#include "Core/TASecretStore.h"
#include "Core/TASettingsSubsystem.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "IWebSocket.h"
#include "Misc/Guid.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "WebSocketsModule.h"

// NOTE: never log the token or a payload (BT-51). Only frame types, request ids, codes and states are logged.

namespace TAGateway
{
	using FCondensedWriterFactory = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>;

	static FString ToJson(const TSharedRef<FJsonObject>& Obj)
	{
		FString Out;
		FJsonSerializer::Serialize(Obj, FCondensedWriterFactory::Create(&Out));
		return Out;
	}

	/** Closes and releases a socket on the next tick: a close may be requested from inside one of its own callbacks. */
	static void ReleaseLater(TSharedPtr<IWebSocket> Old)
	{
		if (!Old.IsValid())
		{
			return;
		}
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Old](float) mutable
		{
			Old->OnConnected().Clear();
			Old->OnConnectionError().Clear();
			Old->OnClosed().Clear();
			Old->OnMessage().Clear();
			if (Old->IsConnected())
			{
				Old->Close();
			}
			Old.Reset();
			return false;
		}));
	}
}

// ---------------------------------------------------------------------------
// Pure helpers
// ---------------------------------------------------------------------------

FString UTAAppGatewaySubsystem::BuildAuthFrame(const FString& App, const FString& Token)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetStringField(TEXT("type"), TEXT("APP_AUTH"));
	Obj->SetStringField(TEXT("app"), App);
	Obj->SetStringField(TEXT("token"), Token);
	return TAGateway::ToJson(Obj);
}

FString UTAAppGatewaySubsystem::BuildRequestFrame(const FString& RequestId, const FString& RequestType, const TSharedPtr<FJsonValue>& Payload)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetStringField(TEXT("type"), TEXT("APP_REQUEST"));
	Obj->SetStringField(TEXT("requestId"), RequestId);
	Obj->SetStringField(TEXT("requestType"), RequestType.IsEmpty() ? FString(TEXT("chat")) : RequestType);
	Obj->SetField(TEXT("payload"), Payload.IsValid() ? Payload : MakeShared<FJsonValueNull>());
	return TAGateway::ToJson(Obj);
}

bool UTAAppGatewaySubsystem::ParseFrame(const FString& Text, FTAGatewayFrame& Out)
{
	Out = FTAGatewayFrame();
	TSharedPtr<FJsonObject> Obj;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Obj) || !Obj.IsValid())
	{
		return false;
	}
	if (!Obj->TryGetStringField(TEXT("type"), Out.Type) || Out.Type.IsEmpty())
	{
		return false;
	}
	Obj->TryGetStringField(TEXT("requestId"), Out.RequestId); // null on some APP_ERROR frames
	Obj->TryGetStringField(TEXT("state"), Out.State);
	Obj->TryGetStringField(TEXT("code"), Out.Code);
	Obj->TryGetStringField(TEXT("message"), Out.Message);
	Obj->TryGetStringField(TEXT("app"), Out.App);
	Out.Payload = Obj->TryGetField(TEXT("payload"));
	return true;
}

FString UTAAppGatewaySubsystem::DescribeError(const FString& Code, const FString& Message)
{
	if (Code == TEXT("NO_AGENT_AVAILABLE"))
	{
		return TEXT("The assistant is not available right now (no AI session picked up the request within 30 s). Try again.");
	}
	if (Code == TEXT("TIMEOUT"))
	{
		return TEXT("The assistant picked up the request but did not answer in time. Try again.");
	}
	if (Code == TEXT("RATE_LIMITED"))
	{
		return TEXT("Too many AI requests at once (MailSocket allows 10 a minute and 5 waiting). Wait a moment and try again.");
	}
	if (Code == TEXT("TOO_LARGE"))
	{
		return TEXT("The request is too large for MailSocket (the limit is 64 KB).");
	}
	if (Code == TEXT("UNAUTHORIZED"))
	{
		return TEXT("MailSocket rejected the app name or token (wrong, rotated or revoked). Check Settings > AI.");
	}
	if (Code == TEXT("BAD_REQUEST"))
	{
		return TEXT("MailSocket rejected the request as malformed.");
	}
	if (Code == TEXT("UNREACHABLE"))
	{
		return TEXT("MailSocket isn't reachable. Check that the broker is running and the WebSocket URL in Settings > AI.");
	}
	if (Code == TEXT("LOCAL_TIMEOUT"))
	{
		return TEXT("No answer from MailSocket in time. Try again.");
	}
	if (Code == TEXT("NOT_CONFIGURED"))
	{
		return TEXT("MailSocket needs a WebSocket URL, an app name and an app token in Settings > AI.");
	}
	// A code chosen by the AI through fail_app_request (for example OUT_OF_SCOPE): show its short message.
	const FString Trimmed = Message.TrimStartAndEnd().Left(300);
	if (Code.IsEmpty())
	{
		return Trimmed.IsEmpty() ? FString(TEXT("MailSocket ended the request without an answer.")) : Trimmed;
	}
	return Trimmed.IsEmpty()
		? FString::Printf(TEXT("The assistant could not answer (%s)."), *Code.Left(64))
		: FString::Printf(TEXT("The assistant could not answer (%s): %s"), *Code.Left(64), *Trimmed);
}

float UTAAppGatewaySubsystem::BackoffSec(int32 Attempt)
{
	if (Attempt <= 0) { return 1.f; }
	if (Attempt >= 5) { return 30.f; }
	return static_cast<float>(1 << Attempt); // 2, 4, 8, 16
}

bool UTAAppGatewaySubsystem::IsValidAppName(const FString& App)
{
	if (App.Len() < 2 || App.Len() > 32)
	{
		return false;
	}
	for (const TCHAR Ch : App)
	{
		const bool bOk = (Ch >= TEXT('a') && Ch <= TEXT('z')) || (Ch >= TEXT('0') && Ch <= TEXT('9')) || Ch == TEXT('-') || Ch == TEXT('_');
		if (!bOk)
		{
			return false;
		}
	}
	return true;
}

bool UTAAppGatewaySubsystem::IsValidRequestId(const FString& RequestId)
{
	return RequestId.Len() >= 1 && RequestId.Len() <= 128;
}

FString UTAAppGatewaySubsystem::MakeRequestId()
{
	return FString::Printf(TEXT("ta-%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower());
}

FString UTAAppGatewaySubsystem::PayloadToText(const TSharedPtr<FJsonValue>& Payload)
{
	if (!Payload.IsValid() || Payload->IsNull())
	{
		return FString();
	}
	if (Payload->Type == EJson::String)
	{
		return Payload->AsString();
	}
	FString Out;
	FJsonSerializer::Serialize(Payload, FString(), TAGateway::FCondensedWriterFactory::Create(&Out));
	return Out;
}

int32 UTAAppGatewaySubsystem::PayloadBytes(const TSharedPtr<FJsonValue>& Payload)
{
	FString Json;
	if (Payload.IsValid())
	{
		FJsonSerializer::Serialize(Payload, FString(), TAGateway::FCondensedWriterFactory::Create(&Json));
	}
	return FTCHARToUTF8(*Json).Length();
}

// ---------------------------------------------------------------------------
// Subsystem
// ---------------------------------------------------------------------------

void UTAAppGatewaySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency(UTASettingsSubsystem::StaticClass());
	Collection.InitializeDependency(UTASecretStore::StaticClass());
}

void UTAAppGatewaySubsystem::Deinitialize()
{
	if (TickHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
		TickHandle.Reset();
	}
	Pending.Empty(); // the game instance is going away: nobody is left to call back
	bKeepAlive = false;
	CloseSocket();
	Super::Deinitialize();
}

bool UTAAppGatewaySubsystem::ReadConfig(FString& OutWsUrl, FString& OutApp, FString& OutToken) const
{
	const UGameInstance* GI = GetGameInstance();
	const UTASettingsSubsystem* SettingsSub = GI ? GI->GetSubsystem<UTASettingsSubsystem>() : nullptr;
	const UTASecretStore* Secrets = GI ? GI->GetSubsystem<UTASecretStore>() : nullptr;
	if (!SettingsSub || !Secrets)
	{
		return false;
	}
	const FTASettingsData& Settings = SettingsSub->GetSettings();
	OutWsUrl = Settings.MailSocketWsUrl.TrimStartAndEnd();
	OutApp = Settings.MailSocketApp.TrimStartAndEnd();
	OutToken = Secrets->Get(ETASecretId::MailSocketToken);
	return !OutWsUrl.IsEmpty() && FTAMailSocketProvider::IsUrlAllowed(OutWsUrl) && IsValidAppName(OutApp) && !OutToken.IsEmpty();
}

bool UTAAppGatewaySubsystem::IsConfigured() const
{
	FString Url, App, Token;
	return ReadConfig(Url, App, Token);
}

int32 UTAAppGatewaySubsystem::LocalDeadlineSec() const
{
	const UGameInstance* GI = GetGameInstance();
	const UTASettingsSubsystem* SettingsSub = GI ? GI->GetSubsystem<UTASettingsSubsystem>() : nullptr;
	const int32 Configured = SettingsSub ? SettingsSub->GetSettings().MailSocketTimeoutSec : 180;
	return FMath::Clamp(Configured, MinLocalDeadlineSec, 900);
}

FString UTAAppGatewaySubsystem::SendRequest(const FString& RequestType, const TSharedPtr<FJsonValue>& Payload, FOnResult OnDone, const FString& RequestIdIn)
{
	const FString RequestId = IsValidRequestId(RequestIdIn) ? RequestIdIn : MakeRequestId();

	// Fails that are known up front still answer on the next tick, so callers never get a callback inside SendRequest.
	auto FailSoon = [this, RequestId, OnDone](const FString& Code)
	{
		FTAGatewayResult R;
		R.RequestId = RequestId;
		R.Code = Code;
		R.Message = DescribeError(Code, FString());
		TWeakObjectPtr<UTAAppGatewaySubsystem> Weak(this);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Weak, R, OnDone](float)
		{
			if (Weak.IsValid() && OnDone) { OnDone(R); }
			return false;
		}));
	};

	if (!IsConfigured())
	{
		FailSoon(TEXT("NOT_CONFIGURED"));
		return RequestId;
	}
	if (PayloadBytes(Payload) > MaxPayloadBytes)
	{
		FailSoon(TEXT("TOO_LARGE"));
		return RequestId;
	}

	FPending& P = Pending.FindOrAdd(RequestId);
	P.RequestType = RequestType;
	P.FrameText = BuildRequestFrame(RequestId, RequestType, Payload);
	P.OnDone = MoveTemp(OnDone);
	P.Deadline = FPlatformTime::Seconds() + LocalDeadlineSec();
	P.bReachedBroker = false;

	if (!TickHandle.IsValid())
	{
		TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UTAAppGatewaySubsystem::Tick), 0.5f);
	}

	bAuthRejected = false; // a new request is a new attempt (the user may have fixed the token)
	EnsureConnected();
	if (bAuthed && Socket.IsValid() && Socket->IsConnected())
	{
		Socket->Send(P.FrameText);
		P.bReachedBroker = true;
		UE_LOG(LogTwinArchitect, Log, TEXT("AppGateway: APP_REQUEST %s (%s) sent"), *RequestId, *RequestType);
	}
	return RequestId;
}

void UTAAppGatewaySubsystem::Abandon(const FString& RequestId)
{
	Pending.Remove(RequestId);
}

void UTAAppGatewaySubsystem::EnsureConnected()
{
	FString WsUrl, App, Token;
	if (!ReadConfig(WsUrl, App, Token))
	{
		return;
	}
	const FString Signature = WsUrl + TEXT("|") + App + TEXT("|") + Token;
	if (Socket.IsValid() && Signature == SocketSignature && (bConnecting || Socket->IsConnected()))
	{
		return;
	}
	if (Socket.IsValid() && Signature != SocketSignature)
	{
		UE_LOG(LogTwinArchitect, Log, TEXT("AppGateway: settings changed, reconnecting"));
		ConnectFailures = 0;
	}
	OpenSocket(WsUrl, App, Token);
	SocketSignature = Signature;
}

void UTAAppGatewaySubsystem::OpenSocket(const FString& WsUrl, const FString& App, const FString& Token)
{
	CloseSocket();
	if (!FModuleManager::Get().IsModuleLoaded(TEXT("WebSockets")))
	{
		FModuleManager::Get().LoadModule(TEXT("WebSockets"));
	}
	Socket = FWebSocketsModule::Get().CreateWebSocket(WsUrl);
	if (!Socket.IsValid())
	{
		HandleDisconnect(TEXT("could not create the socket"));
		return;
	}
	bConnecting = true;
	bAuthed = false;
	TWeakObjectPtr<UTAAppGatewaySubsystem> Weak(this);
	TWeakPtr<IWebSocket> WeakSocket = Socket;
	const FString AuthFrame = BuildAuthFrame(App, Token);

	Socket->OnConnected().AddLambda([Weak, WeakSocket, AuthFrame]()
	{
		UTAAppGatewaySubsystem* Self = Weak.Get();
		const TSharedPtr<IWebSocket> S = WeakSocket.Pin();
		if (!Self || !S.IsValid() || S != Self->Socket)
		{
			return;
		}
		S->Send(AuthFrame); // first frame, within 10 s of connecting
	});
	Socket->OnMessage().AddLambda([Weak, WeakSocket](const FString& Text)
	{
		UTAAppGatewaySubsystem* Self = Weak.Get();
		const TSharedPtr<IWebSocket> S = WeakSocket.Pin();
		if (Self && S.IsValid() && S == Self->Socket)
		{
			Self->HandleFrame(Text);
		}
	});
	Socket->OnConnectionError().AddLambda([Weak, WeakSocket](const FString& Error)
	{
		UTAAppGatewaySubsystem* Self = Weak.Get();
		const TSharedPtr<IWebSocket> S = WeakSocket.Pin();
		if (Self && S.IsValid() && S == Self->Socket)
		{
			Self->HandleDisconnect(Error);
		}
	});
	Socket->OnClosed().AddLambda([Weak, WeakSocket](int32 StatusCode, const FString& Reason, bool)
	{
		UTAAppGatewaySubsystem* Self = Weak.Get();
		const TSharedPtr<IWebSocket> S = WeakSocket.Pin();
		if (Self && S.IsValid() && S == Self->Socket)
		{
			Self->HandleDisconnect(FString::Printf(TEXT("closed (%d)"), StatusCode));
		}
	});
	Socket->Connect();
}

void UTAAppGatewaySubsystem::CloseSocket()
{
	bAuthed = false;
	bConnecting = false;
	TAGateway::ReleaseLater(MoveTemp(Socket));
	Socket.Reset();
}

void UTAAppGatewaySubsystem::HandleFrame(const FString& Text)
{
	FTAGatewayFrame F;
	if (!ParseFrame(Text, F))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("AppGateway: ignored a frame that is not gateway JSON"));
		return;
	}

	if (F.Type == TEXT("APP_AUTH_OK"))
	{
		bAuthed = true;
		bConnecting = false;
		bKeepAlive = true;
		ConnectFailures = 0;
		UE_LOG(LogTwinArchitect, Log, TEXT("AppGateway: authenticated as app '%s'"), *F.App);
		FlushPending();
		return;
	}
	if (F.Type == TEXT("APP_ACK"))
	{
		UE_LOG(LogTwinArchitect, Log, TEXT("AppGateway: APP_ACK %s (%s)"), *F.RequestId, *F.State);
		return;
	}
	if (F.Type == TEXT("APP_RESPONSE"))
	{
		FTAGatewayResult R;
		R.bOk = true;
		R.RequestId = F.RequestId;
		R.Payload = F.Payload;
		Complete(F.RequestId, MoveTemp(R));
		return;
	}
	if (F.Type == TEXT("APP_ERROR"))
	{
		UE_LOG(LogTwinArchitect, Log, TEXT("AppGateway: APP_ERROR %s %s"), F.RequestId.IsEmpty() ? TEXT("-") : *F.RequestId, *F.Code);
		if (F.Code == TEXT("UNAUTHORIZED"))
		{
			// Wrong / rotated / revoked token: the broker closes the socket. Do not hammer it with reconnects.
			bAuthRejected = true;
			bKeepAlive = false;
			FailAll(F.Code, F.Message, /*bOnlyUnsent=*/false);
			CloseSocket();
			return;
		}
		if (!F.RequestId.IsEmpty())
		{
			FTAGatewayResult R;
			R.RequestId = F.RequestId;
			R.Code = F.Code;
			R.Message = DescribeError(F.Code, F.Message);
			Complete(F.RequestId, MoveTemp(R));
		}
		return;
	}
	UE_LOG(LogTwinArchitect, Verbose, TEXT("AppGateway: ignored frame type %s"), *F.Type.Left(40));
}

void UTAAppGatewaySubsystem::FlushPending()
{
	if (!bAuthed || !Socket.IsValid())
	{
		return;
	}
	for (TPair<FString, FPending>& Pair : Pending)
	{
		// Same requestId as before: if the broker already has it, it answers from its registry instead of asking the AI twice.
		Socket->Send(Pair.Value.FrameText);
		UE_LOG(LogTwinArchitect, Log, TEXT("AppGateway: APP_REQUEST %s (%s) %s"), *Pair.Key, *Pair.Value.RequestType,
			Pair.Value.bReachedBroker ? TEXT("resent after reconnect") : TEXT("sent"));
		Pair.Value.bReachedBroker = true;
	}
}

void UTAAppGatewaySubsystem::HandleDisconnect(const FString& Why)
{
	const bool bWasAuthed = bAuthed;
	CloseSocket();
	if (bAuthRejected)
	{
		return;
	}
	if (!bWasAuthed)
	{
		++ConnectFailures;
	}
	UE_LOG(LogTwinArchitect, Log, TEXT("AppGateway: disconnected (%s), %d pending"), *Why.Left(200), Pending.Num());
	if (ConnectFailures >= MaxConnectFailuresBeforeGivingUp)
	{
		// Requests that never reached the broker cannot be answered: tell the user now instead of after the long deadline.
		FailAll(TEXT("UNREACHABLE"), FString(), /*bOnlyUnsent=*/true);
	}
	if (Pending.Num() > 0 || bKeepAlive)
	{
		NextReconnectAt = FPlatformTime::Seconds() + BackoffSec(FMath::Max(0, ConnectFailures - 1));
		if (!TickHandle.IsValid())
		{
			TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UTAAppGatewaySubsystem::Tick), 0.5f);
		}
	}
}

void UTAAppGatewaySubsystem::Complete(const FString& RequestId, FTAGatewayResult Result)
{
	FPending Done;
	if (!Pending.RemoveAndCopyValue(RequestId, Done))
	{
		return; // abandoned, already finished, or another instance's id
	}
	if (Result.RequestId.IsEmpty())
	{
		Result.RequestId = RequestId;
	}
	if (Done.OnDone)
	{
		Done.OnDone(Result);
	}
}

void UTAAppGatewaySubsystem::FailAll(const FString& Code, const FString& Message, bool bOnlyUnsent)
{
	TArray<FString> Ids;
	for (const TPair<FString, FPending>& Pair : Pending)
	{
		if (!bOnlyUnsent || !Pair.Value.bReachedBroker)
		{
			Ids.Add(Pair.Key);
		}
	}
	for (const FString& Id : Ids)
	{
		FTAGatewayResult R;
		R.RequestId = Id;
		R.Code = Code;
		R.Message = DescribeError(Code, Message);
		Complete(Id, MoveTemp(R));
	}
}

bool UTAAppGatewaySubsystem::Tick(float)
{
	const double Now = FPlatformTime::Seconds();

	TArray<FString> Expired;
	for (const TPair<FString, FPending>& Pair : Pending)
	{
		if (Now >= Pair.Value.Deadline)
		{
			Expired.Add(Pair.Key);
		}
	}
	for (const FString& Id : Expired)
	{
		FTAGatewayResult R;
		R.RequestId = Id;
		R.Code = TEXT("LOCAL_TIMEOUT");
		R.Message = DescribeError(R.Code, FString());
		Complete(Id, MoveTemp(R));
	}

	const bool bWantSocket = !bAuthRejected && (Pending.Num() > 0 || bKeepAlive);
	if (bWantSocket && !Socket.IsValid() && Now >= NextReconnectAt)
	{
		EnsureConnected();
	}

	if (!bWantSocket && !Socket.IsValid())
	{
		TickHandle.Reset();
		return false; // nothing to watch: stop until the next request
	}
	return true;
}

// ---------------------------------------------------------------------------
// Connection probe (Settings > AI "Test connection")
// ---------------------------------------------------------------------------

void UTAAppGatewaySubsystem::ProbeAuth(const FString& WsUrl, const FString& App, const FString& Token, float TimeoutSec,
	TFunction<void(bool bOk, const FString& Message)> OnDone)
{
	struct FProbe
	{
		TSharedPtr<IWebSocket> Socket;
		TFunction<void(bool, const FString&)> OnDone;
		bool bDone = false;
		FTSTicker::FDelegateHandle Timer;

		void Finish(bool bOk, const FString& Message)
		{
			if (bDone) { return; }
			bDone = true;
			if (Timer.IsValid())
			{
				FTSTicker::GetCoreTicker().RemoveTicker(Timer);
				Timer.Reset();
			}
			TAGateway::ReleaseLater(MoveTemp(Socket));
			Socket.Reset();
			UE_LOG(LogTwinArchitect, Log, TEXT("AI connection test [MailSocket] -> %s"), bOk ? TEXT("APP_AUTH_OK") : TEXT("failed"));
			if (OnDone) { OnDone(bOk, Message); }
			OnDone = nullptr;
		}
	};

	if (!FModuleManager::Get().IsModuleLoaded(TEXT("WebSockets")))
	{
		FModuleManager::Get().LoadModule(TEXT("WebSockets"));
	}
	TSharedRef<FProbe> Probe = MakeShared<FProbe>();
	Probe->OnDone = MoveTemp(OnDone);
	Probe->Socket = FWebSocketsModule::Get().CreateWebSocket(WsUrl);
	if (!Probe->Socket.IsValid())
	{
		Probe->Finish(false, DescribeError(TEXT("UNREACHABLE"), FString()));
		return;
	}
	const FString AuthFrame = BuildAuthFrame(App, Token);
	Probe->Socket->OnConnected().AddLambda([Probe, AuthFrame]()
	{
		if (!Probe->bDone && Probe->Socket.IsValid()) { Probe->Socket->Send(AuthFrame); }
	});
	Probe->Socket->OnMessage().AddLambda([Probe, App](const FString& Text)
	{
		FTAGatewayFrame F;
		if (!ParseFrame(Text, F)) { return; }
		if (F.Type == TEXT("APP_AUTH_OK"))
		{
			Probe->Finish(true, FString::Printf(TEXT("MailSocket connected as app '%s'"), *App));
		}
		else if (F.Type == TEXT("APP_ERROR"))
		{
			Probe->Finish(false, DescribeError(F.Code, F.Message));
		}
	});
	Probe->Socket->OnConnectionError().AddLambda([Probe](const FString&)
	{
		Probe->Finish(false, DescribeError(TEXT("UNREACHABLE"), FString()));
	});
	Probe->Socket->OnClosed().AddLambda([Probe](int32, const FString&, bool)
	{
		Probe->Finish(false, TEXT("MailSocket closed the connection before accepting the app. Check the app name and token."));
	});
	Probe->Timer = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Probe](float)
	{
		Probe->Timer.Reset(); // this ticker removes itself by returning false
		Probe->Finish(false, TEXT("MailSocket did not answer. Check that the broker is running and the WebSocket URL."));
		return false;
	}), TimeoutSec);
	Probe->Socket->Connect();
}
