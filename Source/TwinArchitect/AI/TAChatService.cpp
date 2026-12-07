#include "AI/TAChatService.h"
#include "AI/TAAppGateway.h"
#include "AI/TAOpenAiProvider.h"
#include "AI/TAMailSocketProvider.h"
#include "Core/TALog.h"
#include "Core/TAProjectSubsystem.h"
#include "Core/TAProjectTypes.h"
#include "Core/TASecretStore.h"
#include "Core/TASettingsSubsystem.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/ScopeLock.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

// NOTE: chat text (user or assistant) is never written to the log (BT-51). Only status codes are logged.

const TCHAR* FTAChatService::NoConfigMessage = TEXT("Chat needs an AI provider. Pick Claude, OpenAI or MailSocket in Settings > AI and add its key.");

namespace TAChat
{
	static constexpr int32 MaxRawErrorBytes = 8192;

	static FString ToJson(const TSharedRef<FJsonObject>& Obj)
	{
		FString Out;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Obj, Writer);
		return Out;
	}

	static FString Utf8ToString(const TArray<uint8>& Bytes)
	{
		if (Bytes.Num() == 0)
		{
			return FString();
		}
		FUTF8ToTCHAR Conv(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), Bytes.Num());
		return FString(Conv.Length(), Conv.Get());
	}
}

// ---------------------------------------------------------------------------
// SSE parser
// ---------------------------------------------------------------------------

void FTAChatSseParser::Feed(const uint8* Data, int64 Len, FString& OutText)
{
	for (int64 i = 0; i < Len; ++i)
	{
		const uint8 B = Data[i];
		if (B == '\n')
		{
			if (LineBuf.Num() > 0 && LineBuf.Last() == '\r')
			{
				LineBuf.Pop(EAllowShrinking::No);
			}
			HandleLine(TAChat::Utf8ToString(LineBuf), OutText);
			LineBuf.Reset();
		}
		else
		{
			LineBuf.Add(B);
		}
	}
}

void FTAChatSseParser::HandleLine(const FString& Line, FString& OutText)
{
	if (!Line.StartsWith(TEXT("data:")))
	{
		return; // "event:" lines, comments and blank separators carry nothing we need
	}
	if (Format == EFormat::OpenAi)
	{
		FString Delta;
		bool bLineDone = false;
		if (FTAOpenAiProvider::ParseSseDelta(Line, Delta, bLineDone))
		{
			OutText += Delta;
			bDone = bDone || bLineDone;
			return;
		}
		// Not a choices chunk: an in-stream {"error":{...}} object is the only other thing worth reporting.
		TSharedPtr<FJsonObject> ErrObj;
		TSharedRef<TJsonReader<>> ErrReader = TJsonReaderFactory<>::Create(Line.Mid(5).TrimStart());
		const TSharedPtr<FJsonObject>* Err = nullptr;
		if (FJsonSerializer::Deserialize(ErrReader, ErrObj) && ErrObj.IsValid() && ErrObj->TryGetObjectField(TEXT("error"), Err) && Err)
		{
			Error = (*Err)->GetStringField(TEXT("message"));
			if (Error.IsEmpty()) { Error = TEXT("stream error"); }
		}
		return;
	}
	const FString Json = Line.Mid(5).TrimStart();
	TSharedPtr<FJsonObject> Obj;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid())
	{
		return;
	}
	const FString Type = Obj->GetStringField(TEXT("type"));
	if (Type == TEXT("content_block_delta"))
	{
		const TSharedPtr<FJsonObject>* Delta = nullptr;
		if (Obj->TryGetObjectField(TEXT("delta"), Delta) && Delta && (*Delta)->GetStringField(TEXT("type")) == TEXT("text_delta"))
		{
			OutText += (*Delta)->GetStringField(TEXT("text"));
		}
	}
	else if (Type == TEXT("message_stop"))
	{
		bDone = true;
	}
	else if (Type == TEXT("error"))
	{
		const TSharedPtr<FJsonObject>* Err = nullptr;
		Error = (Obj->TryGetObjectField(TEXT("error"), Err) && Err) ? (*Err)->GetStringField(TEXT("message")) : TEXT("stream error");
		if (Error.IsEmpty())
		{
			Error = TEXT("stream error");
		}
	}
}

// ---------------------------------------------------------------------------
// Service
// ---------------------------------------------------------------------------

struct FTAChatService::FStreamState
{
	FCriticalSection Lock;
	FTAChatSseParser Parser;
	FString Pending;
	TArray<uint8> RawHead; // first bytes of the body, for error replies
};

FTAChatService::FTAChatService(UGameInstance* InGameInstance)
	: GameInstance(InGameInstance)
{
}

FTAChatService::~FTAChatService()
{
	Cancel();
}

ETAChatBackend FTAChatService::ResolveBackend(ETAAiProvider Selected, bool bHasClaudeKey, bool bHasOpenAiKey, bool bHasMailSocketToken, const FString& MailSocketWsUrl)
{
	switch (Selected)
	{
	case ETAAiProvider::ClaudeApi:
		return bHasClaudeKey ? ETAChatBackend::ClaudeApi : ETAChatBackend::None;
	case ETAAiProvider::OpenAiApi:
		return bHasOpenAiKey ? ETAChatBackend::OpenAi : ETAChatBackend::None;
	case ETAAiProvider::MailSocket:
		return (bHasMailSocketToken && !MailSocketWsUrl.IsEmpty()) ? ETAChatBackend::MailSocket : ETAChatBackend::None;
	default:
		return ETAChatBackend::None;
	}
}

ETAChatBackend FTAChatService::ResolveBackend() const
{
	UGameInstance* GI = GameInstance.Get();
	const UTASecretStore* Secrets = GI ? GI->GetSubsystem<UTASecretStore>() : nullptr;
	const UTASettingsSubsystem* SettingsSub = GI ? GI->GetSubsystem<UTASettingsSubsystem>() : nullptr;
	if (!Secrets || !SettingsSub)
	{
		return ETAChatBackend::None;
	}
	const FTASettingsData& Settings = SettingsSub->GetSettings();
	return ResolveBackend(Settings.AiProvider, Secrets->Has(ETASecretId::ClaudeApiKey), Secrets->Has(ETASecretId::OpenAiApiKey),
		Secrets->Has(ETASecretId::MailSocketToken), Settings.MailSocketWsUrl);
}

TArray<FTAChatTurn> FTAChatService::TrimHistory(const TArray<FTAChatTurn>& History, int32 InMaxTurns)
{
	TArray<FTAChatTurn> Merged;
	for (const FTAChatTurn& T : History)
	{
		const FString Text = T.Text.TrimStartAndEnd();
		if (Text.IsEmpty())
		{
			continue;
		}
		if (Merged.Num() > 0 && Merged.Last().bUser == T.bUser)
		{
			Merged.Last().Text += TEXT("\n\n") + Text;
		}
		else
		{
			Merged.Add({ T.bUser, Text });
		}
	}
	const int32 Start = FMath::Max(0, Merged.Num() - FMath::Max(1, InMaxTurns));
	TArray<FTAChatTurn> Out;
	for (int32 i = Start; i < Merged.Num(); ++i)
	{
		if (Out.Num() == 0 && !Merged[i].bUser)
		{
			continue; // the API needs the first message to be the user's
		}
		Out.Add(Merged[i]);
	}
	return Out;
}

FString FTAChatService::BuildApiPayload(const FString& Model, const FString& Effort, const FString& System, const TArray<FTAChatTurn>& History)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("model"), Model.IsEmpty() ? TEXT("claude-opus-5-5") : Model);
	Root->SetNumberField(TEXT("max_tokens"), 4096);
	Root->SetBoolField(TEXT("stream"), true);
	Root->SetStringField(TEXT("system"), System);

	TSharedRef<FJsonObject> OutputConfig = MakeShared<FJsonObject>();
	OutputConfig->SetStringField(TEXT("effort"), Effort.IsEmpty() ? TEXT("medium") : Effort);
	Root->SetObjectField(TEXT("output_config"), OutputConfig);

	TArray<TSharedPtr<FJsonValue>> Messages;
	for (const FTAChatTurn& T : TrimHistory(History))
	{
		TSharedRef<FJsonObject> Msg = MakeShared<FJsonObject>();
		Msg->SetStringField(TEXT("role"), T.bUser ? TEXT("user") : TEXT("assistant"));
		Msg->SetStringField(TEXT("content"), T.Text);
		Messages.Add(MakeShared<FJsonValueObject>(Msg));
	}
	Root->SetArrayField(TEXT("messages"), Messages);
	return TAChat::ToJson(Root);
}

FString FTAChatService::BuildSystemPrompt(const FTAProjectData& Project)
{
	FString Building = TEXT("none yet");
	if (Project.AiStructure.IsSet())
	{
		const FTABuildingSpec& Spec = Project.AiStructure->Spec;
		Building = FString::Printf(TEXT("%s, %d floors, %.0f m tall, footprint %.0f x %.0f m"),
			*UEnum::GetDisplayValueAsText(Spec.Form).ToString(), Spec.Floors, Spec.Floors * Spec.FloorHeight,
			Spec.FootprintWidth, Spec.FootprintDepth);
	}
	const float Hours = Project.Environment.TimeOfDayHours;
	const int32 H = FMath::Clamp(FMath::FloorToInt(Hours), 0, 23);
	const int32 M = FMath::Clamp(FMath::RoundToInt((Hours - H) * 60.f), 0, 59);

	return FString::Printf(TEXT(
		"You are the Twin Architect assistant. You help the user with their GIS digital-twin project: siting, building massing, "
		"site components, sun and weather. Reply in plain text without Markdown. Keep answers short unless the user asks for detail. "
		"You cannot change the project yourself; when a change is needed, tell the user which panel to use.\n\n"
		"Current project:\n"
		"- Name: %s\n"
		"- Location: lat %.5f, lon %.5f\n"
		"- Building: %s\n"
		"- Components placed: %d\n"
		"- Time of day: %02d:%02d, weather: %s"),
		*Project.Name, Project.Location.Lat, Project.Location.Lon, *Building, Project.Components.Num(),
		H, M, *UEnum::GetDisplayValueAsText(Project.Environment.Weather).ToString());
}

FString FTAChatService::BuildOpenAiPayload(const FString& Model, const FString& System, const TArray<FTAChatTurn>& History)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("model"), Model.IsEmpty() ? TEXT("gpt-4o") : Model);
	Root->SetBoolField(TEXT("stream"), true);

	TArray<TSharedPtr<FJsonValue>> Messages;
	TSharedRef<FJsonObject> Sys = MakeShared<FJsonObject>();
	Sys->SetStringField(TEXT("role"), TEXT("system"));
	Sys->SetStringField(TEXT("content"), System);
	Messages.Add(MakeShared<FJsonValueObject>(Sys));
	for (const FTAChatTurn& T : TrimHistory(History))
	{
		TSharedRef<FJsonObject> Msg = MakeShared<FJsonObject>();
		Msg->SetStringField(TEXT("role"), T.bUser ? TEXT("user") : TEXT("assistant"));
		Msg->SetStringField(TEXT("content"), T.Text);
		Messages.Add(MakeShared<FJsonValueObject>(Msg));
	}
	Root->SetArrayField(TEXT("messages"), Messages);
	return TAChat::ToJson(Root);
}

TSharedRef<FJsonObject> FTAChatService::BuildMailSocketChatPayload(const FString& System, const TArray<FTAChatTurn>& History)
{
	TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("context"), System);
	TArray<TSharedPtr<FJsonValue>> Messages;
	for (const FTAChatTurn& T : TrimHistory(History))
	{
		TSharedRef<FJsonObject> Msg = MakeShared<FJsonObject>();
		Msg->SetStringField(TEXT("role"), T.bUser ? TEXT("user") : TEXT("assistant"));
		Msg->SetStringField(TEXT("text"), T.Text);
		Messages.Add(MakeShared<FJsonValueObject>(Msg));
	}
	Payload->SetArrayField(TEXT("messages"), Messages);
	Payload->SetStringField(TEXT("instructions"), TEXT("Answer the last user message in plain text, briefly. The context describes the user's project."));
	return Payload;
}

FString FTAChatService::ExtractApiError(int32 Code, const FString& Body)
{
	FString Message;
	TSharedPtr<FJsonObject> Obj;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Body);
	if (FJsonSerializer::Deserialize(Reader, Obj) && Obj.IsValid())
	{
		const TSharedPtr<FJsonObject>* Err = nullptr;
		if (Obj->TryGetObjectField(TEXT("error"), Err) && Err)
		{
			Message = (*Err)->GetStringField(TEXT("message"));
		}
	}
	FString Prefix;
	switch (Code)
	{
	case 401: Prefix = TEXT("The Claude API key was rejected. Check it in Settings."); break;
	case 403: Prefix = TEXT("This API key can't use that model."); break;
	case 429: Prefix = TEXT("The Claude API is rate-limiting requests. Try again in a moment."); break;
	case 529: Prefix = TEXT("The Claude API is overloaded. Try again in a moment."); break;
	default:  Prefix = FString::Printf(TEXT("The Claude API returned an error (%d)."), Code); break;
	}
	return Message.IsEmpty() ? Prefix : FString::Printf(TEXT("%s %s"), *Prefix, *Message.Left(300));
}

FString FTAChatService::ExtractOpenAiError(int32 Code, const FString& Body)
{
	FString Message;
	TSharedPtr<FJsonObject> Obj;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Body);
	if (FJsonSerializer::Deserialize(Reader, Obj) && Obj.IsValid())
	{
		const TSharedPtr<FJsonObject>* Err = nullptr;
		if (Obj->TryGetObjectField(TEXT("error"), Err) && Err)
		{
			Message = (*Err)->GetStringField(TEXT("message"));
		}
	}
	const FString Prefix = FTAOpenAiProvider::MapHttpError(Code);
	return Message.IsEmpty() ? Prefix : FString::Printf(TEXT("%s. %s"), *Prefix, *Message.Left(300));
}

void FTAChatService::Send(const TArray<FTAChatTurn>& History, FOnDelta OnDelta, FOnDone OnDone)
{
	Cancel();
	++Generation;
	OnDeltaCb = MoveTemp(OnDelta);
	OnDoneCb = MoveTemp(OnDone);
	bBusy = true;

	if (TrimHistory(History).Num() == 0 || !History.Last().bUser)
	{
		Finish(false, TEXT("Nothing to send."));
		return;
	}

	switch (ResolveBackend())
	{
	case ETAChatBackend::ClaudeApi:  SendClaude(History); break;
	case ETAChatBackend::OpenAi:     SendOpenAi(History); break;
	case ETAChatBackend::MailSocket: SendMailSocket(History); break;
	default:                         Finish(false, NoConfigMessage); break;
	}
}

void FTAChatService::SendClaude(const TArray<FTAChatTurn>& History)
{
	UGameInstance* GI = GameInstance.Get();
	const UTASecretStore* Secrets = GI ? GI->GetSubsystem<UTASecretStore>() : nullptr;
	const UTASettingsSubsystem* SettingsSub = GI ? GI->GetSubsystem<UTASettingsSubsystem>() : nullptr;
	const FString ApiKey = Secrets ? Secrets->Get(ETASecretId::ClaudeApiKey) : FString();
	if (ApiKey.IsEmpty() || !SettingsSub)
	{
		Finish(false, NoConfigMessage);
		return;
	}
	const FTASettingsData Settings = SettingsSub->GetSettings();
	FTAProjectData ProjectData;
	if (const UTAProjectSubsystem* ProjectSub = GI->GetSubsystem<UTAProjectSubsystem>())
	{
		ProjectData = ProjectSub->GetProject();
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Req = FHttpModule::Get().CreateRequest();
	Req->SetURL(TEXT("https://api.anthropic.com/v1/messages"));
	Req->SetVerb(TEXT("POST"));
	Req->SetHeader(TEXT("x-api-key"), ApiKey);
	Req->SetHeader(TEXT("anthropic-version"), TEXT("2026-10-21"));
	Req->SetHeader(TEXT("content-type"), TEXT("application/json"));
	Req->SetHeader(TEXT("anthropic-beta"), TEXT("server-side-fallback-2026-07-01"));
	Req->SetHeader(TEXT("accept"), TEXT("text/event-stream"));
	Req->SetTimeout(180.f);
	Req->SetContentAsString(BuildApiPayload(Settings.ClaudeModel, Settings.ClaudeEffort, BuildSystemPrompt(ProjectData), History));

	TSharedPtr<FStreamState, ESPMode::ThreadSafe> State = MakeShared<FStreamState, ESPMode::ThreadSafe>();
	Stream = State;

	// Called on an HTTP worker thread: parse under the lock, the game-thread ticker drains the text.
	Req->SetResponseBodyReceiveStreamDelegateV2(FHttpRequestStreamDelegateV2::CreateLambda([State](void* Ptr, int64& InOutLength)
	{
		const uint8* Bytes = static_cast<const uint8*>(Ptr);
		FScopeLock Lock(&State->Lock);
		const int64 Room = TAChat::MaxRawErrorBytes - State->RawHead.Num();
		if (Room > 0)
		{
			State->RawHead.Append(Bytes, static_cast<int32>(FMath::Min<int64>(Room, InOutLength)));
		}
		State->Parser.Feed(Bytes, InOutLength, State->Pending);
	}));

	const TWeakPtr<FTAChatService> Weak = AsShared();
	const uint32 Gen = Generation;
	Req->OnProcessRequestComplete().BindLambda([Weak, Gen, State](FHttpRequestPtr, FHttpResponsePtr Resp, bool bConnected)
	{
		const TSharedPtr<FTAChatService> Self = Weak.Pin();
		if (!Self || Self->Generation != Gen)
		{
			return; // cancelled or superseded
		}
		Self->ActiveHttp.Reset();
		Self->DrainPending();
		const int32 Code = Resp.IsValid() ? Resp->GetResponseCode() : 0;
		FString StreamError;
		FString RawBody;
		{
			FScopeLock Lock(&State->Lock);
			StreamError = State->Parser.GetError();
			RawBody = TAChat::Utf8ToString(State->RawHead);
		}
		UE_LOG(LogTwinArchitect, Log, TEXT("Chat: Claude API finished (HTTP %d)"), Code);
		if (!bConnected || Code == 0)
		{
			Self->Finish(false, TEXT("Couldn't reach the Claude API. Check your connection."));
		}
		else if (Code != 200)
		{
			Self->Finish(false, ExtractApiError(Code, RawBody));
		}
		else if (!StreamError.IsEmpty())
		{
			Self->Finish(false, FString::Printf(TEXT("The Claude API stopped with an error: %s"), *StreamError.Left(300)));
		}
		else
		{
			Self->Finish(true, FString());
		}
	});

	DrainHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &FTAChatService::TickDrain), 0.f);
	ActiveHttp = Req;
	Req->ProcessRequest();
}

void FTAChatService::SendOpenAi(const TArray<FTAChatTurn>& History)
{
	UGameInstance* GI = GameInstance.Get();
	const UTASecretStore* Secrets = GI ? GI->GetSubsystem<UTASecretStore>() : nullptr;
	const UTASettingsSubsystem* SettingsSub = GI ? GI->GetSubsystem<UTASettingsSubsystem>() : nullptr;
	const FString ApiKey = Secrets ? Secrets->Get(ETASecretId::OpenAiApiKey) : FString();
	FTAProjectData ProjectData;
	if (const UTAProjectSubsystem* ProjectSub = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr)
	{
		ProjectData = ProjectSub->GetProject();
	}
	const FString Model = SettingsSub ? SettingsSub->GetSettings().OpenAiModel : FString();
	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> Req =
		FTAOpenAiProvider::CreateHttpRequest(ApiKey, BuildOpenAiPayload(Model, BuildSystemPrompt(ProjectData), History), true);
	if (!Req.IsValid())
	{
		Finish(false, NoConfigMessage);
		return;
	}

	TSharedPtr<FStreamState, ESPMode::ThreadSafe> State = MakeShared<FStreamState, ESPMode::ThreadSafe>();
	State->Parser = FTAChatSseParser(FTAChatSseParser::EFormat::OpenAi);
	Stream = State;

	// HTTP worker thread: parse under the lock; the game-thread ticker drains the text.
	Req->SetResponseBodyReceiveStreamDelegateV2(FHttpRequestStreamDelegateV2::CreateLambda([State](void* Ptr, int64& InOutLength)
	{
		const uint8* Bytes = static_cast<const uint8*>(Ptr);
		FScopeLock Lock(&State->Lock);
		const int64 Room = TAChat::MaxRawErrorBytes - State->RawHead.Num();
		if (Room > 0)
		{
			State->RawHead.Append(Bytes, static_cast<int32>(FMath::Min<int64>(Room, InOutLength)));
		}
		State->Parser.Feed(Bytes, InOutLength, State->Pending);
	}));

	const TWeakPtr<FTAChatService> Weak = AsShared();
	const uint32 Gen = Generation;
	Req->OnProcessRequestComplete().BindLambda([Weak, Gen, State](FHttpRequestPtr, FHttpResponsePtr Resp, bool bConnected)
	{
		const TSharedPtr<FTAChatService> Self = Weak.Pin();
		if (!Self || Self->Generation != Gen)
		{
			return;
		}
		Self->ActiveHttp.Reset();
		Self->DrainPending();
		const int32 Code = Resp.IsValid() ? Resp->GetResponseCode() : 0;
		FString StreamError;
		FString RawBody;
		{
			FScopeLock Lock(&State->Lock);
			StreamError = State->Parser.GetError();
			RawBody = TAChat::Utf8ToString(State->RawHead);
		}
		UE_LOG(LogTwinArchitect, Log, TEXT("Chat: OpenAI API finished (HTTP %d)"), Code);
		if (!bConnected || Code == 0)
		{
			Self->Finish(false, TEXT("Couldn't reach the OpenAI API. Check your connection."));
		}
		else if (Code != 200)
		{
			Self->Finish(false, ExtractOpenAiError(Code, RawBody));
		}
		else if (!StreamError.IsEmpty())
		{
			Self->Finish(false, FString::Printf(TEXT("The OpenAI API stopped with an error: %s"), *StreamError.Left(300)));
		}
		else
		{
			Self->Finish(true, FString());
		}
	});

	DrainHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &FTAChatService::TickDrain), 0.f);
	ActiveHttp = Req;
	Req->ProcessRequest();
}

void FTAChatService::SendMailSocket(const TArray<FTAChatTurn>& History)
{
	UGameInstance* GI = GameInstance.Get();
	UTAAppGatewaySubsystem* Gateway = GI ? GI->GetSubsystem<UTAAppGatewaySubsystem>() : nullptr;
	const UTASettingsSubsystem* SettingsSub = GI ? GI->GetSubsystem<UTASettingsSubsystem>() : nullptr;
	if (!Gateway || !SettingsSub)
	{
		Finish(false, NoConfigMessage);
		return;
	}
	if (!FTAMailSocketProvider::IsUrlAllowed(SettingsSub->GetSettings().MailSocketWsUrl))
	{
		Finish(false, TEXT("MailSocket URL rejected: use wss://, or ws:// on localhost only."));
		return;
	}
	FTAProjectData ProjectData;
	if (const UTAProjectSubsystem* ProjectSub = GI->GetSubsystem<UTAProjectSubsystem>())
	{
		ProjectData = ProjectSub->GetProject();
	}

	// One APP_REQUEST on the shared gateway socket; exactly one APP_RESPONSE (the answer text) or APP_ERROR comes back.
	const TWeakPtr<FTAChatService> Weak = AsShared();
	const uint32 Gen = Generation;
	MailSocketRequestId = Gateway->SendRequest(TEXT("chat"), MakeShared<FJsonValueObject>(BuildMailSocketChatPayload(BuildSystemPrompt(ProjectData), History)),
		[Weak, Gen](const FTAGatewayResult& Result)
		{
			const TSharedPtr<FTAChatService> Self = Weak.Pin();
			if (!Self || Self->Generation != Gen)
			{
				return; // cancelled or superseded
			}
			Self->MailSocketRequestId.Reset();
			UE_LOG(LogTwinArchitect, Log, TEXT("Chat: MailSocket request %s %s"), *Result.RequestId, Result.bOk ? TEXT("answered") : *Result.Code);
			if (!Result.bOk)
			{
				Self->Finish(false, Result.Message);
				return;
			}
			const FString Reply = UTAAppGatewaySubsystem::PayloadToText(Result.Payload).TrimStartAndEnd();
			if (Reply.IsEmpty())
			{
				Self->Finish(false, TEXT("The MailSocket agent sent an empty answer."));
				return;
			}
			if (Self->OnDeltaCb)
			{
				Self->OnDeltaCb(Reply);
			}
			Self->Finish(true, FString());
		});
}

bool FTAChatService::TickDrain(float)
{
	DrainPending();
	return true;
}

void FTAChatService::DrainPending()
{
	if (!Stream.IsValid())
	{
		return;
	}
	FString Text;
	{
		FScopeLock Lock(&Stream->Lock);
		Text = MoveTemp(Stream->Pending);
		Stream->Pending.Reset();
	}
	if (!Text.IsEmpty() && OnDeltaCb)
	{
		OnDeltaCb(Text);
	}
}

void FTAChatService::AbandonMailSocket()
{
	if (MailSocketRequestId.IsEmpty())
	{
		return;
	}
	if (UGameInstance* GI = GameInstance.Get())
	{
		if (UTAAppGatewaySubsystem* Gateway = GI->GetSubsystem<UTAAppGatewaySubsystem>())
		{
			Gateway->Abandon(MailSocketRequestId);
		}
	}
	MailSocketRequestId.Reset();
}

void FTAChatService::Finish(bool bOk, const FString& Error)
{
	++Generation; // ignore anything that arrives after this
	if (DrainHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(DrainHandle);
		DrainHandle.Reset();
	}
	if (ActiveHttp.IsValid())
	{
		// Never unbind here: Finish may run inside that request's own completion lambda.
		// A late completion is ignored by the Generation check.
		const TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> Req = MoveTemp(ActiveHttp);
		ActiveHttp.Reset();
		if (Req->GetStatus() == EHttpRequestStatus::Processing)
		{
			Req->CancelRequest();
		}
	}
	Stream.Reset();
	AbandonMailSocket();
	bBusy = false;
	OnDeltaCb = nullptr;
	FOnDone Done = MoveTemp(OnDoneCb);
	OnDoneCb = nullptr;
	if (Done)
	{
		Done(bOk, Error);
	}
}

void FTAChatService::Cancel()
{
	if (!bBusy && !ActiveHttp.IsValid() && MailSocketRequestId.IsEmpty())
	{
		return;
	}
	OnDoneCb = nullptr; // a cancel never reports back
	Finish(false, FString());
}
