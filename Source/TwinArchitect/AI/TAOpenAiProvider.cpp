#include "AI/TAOpenAiProvider.h"
#include "AI/TASpecValidator.h"
#include "Core/TALog.h"
#include "Core/TASecretStore.h"
#include "Core/TASettingsSubsystem.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/GameInstance.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

FTAOpenAiProvider::FTAOpenAiProvider(UGameInstance* InGameInstance)
	: GameInstance(InGameInstance)
{
}

bool FTAOpenAiProvider::IsAllowedUrl(const FString& Url)
{
	return Url.StartsWith(TEXT("https://api.openai.com/"));
}

FString FTAOpenAiProvider::MapHttpError(int32 HttpCode)
{
	if (HttpCode == 401) { return TEXT("OpenAI key rejected"); }
	if (HttpCode == 429) { return TEXT("OpenAI rate limit — try again"); }
	if (HttpCode == 0) { return TEXT("OpenAI request timed out"); }
	return FString::Printf(TEXT("OpenAI HTTP %d"), HttpCode);
}

bool FTAOpenAiProvider::IsConfigured() const
{
	if (UGameInstance* GI = GameInstance.Get())
	{
		if (const UTASecretStore* Secrets = GI->GetSubsystem<UTASecretStore>())
		{
			return Secrets->Has(ETASecretId::OpenAiApiKey);
		}
	}
	return false;
}

FString FTAOpenAiProvider::BuildRequestBody(const FTABuildRequest& Request, const FString& Model)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("model"), Model.IsEmpty() ? TEXT("gpt-4o") : Model);

	const bool bModel = Request.Kind == ETABuildKind::Model;
	if (bModel)
	{
		// BT-121: a model / scene is free JSON (the system prompt says "JSON"), validated by FTAModelSpecs::Parse.
		TSharedRef<FJsonObject> RespFmt = MakeShared<FJsonObject>();
		RespFmt->SetStringField(TEXT("type"), TEXT("json_object"));
		Root->SetObjectField(TEXT("response_format"), RespFmt);
	}
	else
	{
		// One source of truth: the same schema file the Claude provider uses, whose keys are exactly
		// the ones UTASpecValidator::SpecFromJson reads (all required, additionalProperties false = strict-mode valid).
		const TSharedPtr<FJsonObject> Schema = UTASpecValidator::LoadSpecSchema();
		if (!Schema.IsValid())
		{
			return FString();
		}

		TSharedRef<FJsonObject> JsonSchema = MakeShared<FJsonObject>();
		JsonSchema->SetStringField(TEXT("name"), TEXT("building_spec"));
		JsonSchema->SetBoolField(TEXT("strict"), true);
		JsonSchema->SetObjectField(TEXT("schema"), Schema.ToSharedRef());

		TSharedRef<FJsonObject> RespFmt = MakeShared<FJsonObject>();
		RespFmt->SetStringField(TEXT("type"), TEXT("json_schema"));
		RespFmt->SetObjectField(TEXT("json_schema"), JsonSchema);
		Root->SetObjectField(TEXT("response_format"), RespFmt);
	}

	TArray<TSharedPtr<FJsonValue>> Messages;
	{
		TSharedRef<FJsonObject> Sys = MakeShared<FJsonObject>();
		Sys->SetStringField(TEXT("role"), TEXT("system"));
		Sys->SetStringField(TEXT("content"), bModel ? Request.SystemPromptOverride : FString(UTASpecValidator::GetSpecSystemPrompt()));
		Messages.Add(MakeShared<FJsonValueObject>(Sys));
	}
	{
		TSharedRef<FJsonObject> Usr = MakeShared<FJsonObject>();
		Usr->SetStringField(TEXT("role"), TEXT("user"));
		if (Request.Attachments.Num() > 0)
		{
			TArray<TSharedPtr<FJsonValue>> Parts;
			TSharedRef<FJsonObject> TextPart = MakeShared<FJsonObject>();
			TextPart->SetStringField(TEXT("type"), TEXT("text"));
			TextPart->SetStringField(TEXT("text"), Request.Prompt);
			Parts.Add(MakeShared<FJsonValueObject>(TextPart));
			for (const FTAAttachment& Att : Request.Attachments)
			{
				if (!Att.Base64Data.IsEmpty())
				{
					TSharedRef<FJsonObject> ImgUrl = MakeShared<FJsonObject>();
					const FString Mime = Att.MediaType.IsEmpty() ? TEXT("image/png") : Att.MediaType;
					ImgUrl->SetStringField(TEXT("url"), FString::Printf(TEXT("data:%s;base64,%s"), *Mime, *Att.Base64Data));
					TSharedRef<FJsonObject> ImgPart = MakeShared<FJsonObject>();
					ImgPart->SetStringField(TEXT("type"), TEXT("image_url"));
					ImgPart->SetObjectField(TEXT("image_url"), ImgUrl);
					Parts.Add(MakeShared<FJsonValueObject>(ImgPart));
				}
			}
			Usr->SetArrayField(TEXT("content"), Parts);
		}
		else
		{
			Usr->SetStringField(TEXT("content"), Request.Prompt);
		}
		Messages.Add(MakeShared<FJsonValueObject>(Usr));
	}
	Root->SetArrayField(TEXT("messages"), Messages);

	FString Out;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
	FJsonSerializer::Serialize(Root, Writer);
	return Out;
}

bool FTAOpenAiProvider::ParseSseDelta(const FString& SseLine, FString& OutDelta, bool& bOutDone)
{
	OutDelta.Empty();
	bOutDone = false;
	FString Trimmed = SseLine;
	Trimmed.TrimStartAndEndInline();
	if (!Trimmed.StartsWith(TEXT("data:")))
	{
		return false;
	}
	FString Payload = Trimmed.Mid(5);
	Payload.TrimStartAndEndInline();
	if (Payload == TEXT("[DONE]"))
	{
		bOutDone = true;
		return true;
	}
	TSharedPtr<FJsonObject> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Payload);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Choices = nullptr;
	if (!Root->TryGetArrayField(TEXT("choices"), Choices) || !Choices || Choices->Num() == 0)
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* ChoiceObj = nullptr;
	if (!(*Choices)[0]->TryGetObject(ChoiceObj) || !ChoiceObj)
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* DeltaObj = nullptr;
	if ((*ChoiceObj)->TryGetObjectField(TEXT("delta"), DeltaObj) && DeltaObj)
	{
		(*DeltaObj)->TryGetStringField(TEXT("content"), OutDelta);
		return true;
	}
	return false;
}

bool FTAOpenAiProvider::ParseResponseJson(const FString& ResponseBody, FTABuildingSpec& OutSpec, FString& OutError)
{
	FString Content;
	if (!ExtractContent(ResponseBody, Content, OutError))
	{
		return false;
	}
	if (!UTASpecValidator::SpecFromJson(Content, OutSpec, OutError))
	{
		return false;
	}
	TArray<FString> Warnings;
	UTASpecValidator::Clamp(OutSpec, Warnings);
	return true;
}

bool FTAOpenAiProvider::ExtractContent(const FString& ResponseBody, FString& OutContent, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResponseBody);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = TEXT("Invalid JSON response");
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Choices = nullptr;
	if (!Root->TryGetArrayField(TEXT("choices"), Choices) || !Choices || Choices->Num() == 0)
	{
		OutError = TEXT("Missing choices");
		return false;
	}
	const TSharedPtr<FJsonObject>* ChoiceObj = nullptr;
	if (!(*Choices)[0]->TryGetObject(ChoiceObj) || !ChoiceObj)
	{
		OutError = TEXT("Invalid choice object");
		return false;
	}
	const TSharedPtr<FJsonObject>* MsgObj = nullptr;
	if (!(*ChoiceObj)->TryGetObjectField(TEXT("message"), MsgObj) || !MsgObj)
	{
		OutError = TEXT("Missing message");
		return false;
	}
	if (!(*MsgObj)->TryGetStringField(TEXT("content"), OutContent))
	{
		OutError = TEXT("Missing content");
		return false;
	}
	return true;
}

void FTAOpenAiProvider::BuildAsync(const FTABuildRequest& Request, TFunction<void(const FTABuildResult&)> OnDone)
{
	bCancelled = false;
	UGameInstance* GI = GameInstance.Get();
	const UTASecretStore* Secrets = GI ? GI->GetSubsystem<UTASecretStore>() : nullptr;
	const UTASettingsSubsystem* SettingsSub = GI ? GI->GetSubsystem<UTASettingsSubsystem>() : nullptr;
	const FString ApiKey = Secrets ? Secrets->Get(ETASecretId::OpenAiApiKey) : FString();
	const FString Model = SettingsSub ? SettingsSub->GetSettings().OpenAiModel : TEXT("gpt-4o");

	const FString Body = BuildRequestBody(Request, Model);
	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> Http = Body.IsEmpty() ? nullptr : CreateHttpRequest(ApiKey, Body, false);
	if (!Http.IsValid())
	{
		// Reported as a failure so the provider chain falls through to the next tier / static twin.
		FTABuildResult Fail;
		Fail.Status = ETABuildResultStatus::Failed;
		Fail.Source = ETASpecSource::OpenAiApi;
		Fail.Reason = ApiKey.IsEmpty() ? TEXT("OpenAI API key not set") : TEXT("OpenAI request could not be built (schema missing)");
		if (OnDone) { OnDone(Fail); }
		return;
	}
	ActiveHttp = Http;

	const bool bRawText = Request.Kind == ETABuildKind::Model;
	Http->OnProcessRequestComplete().BindLambda([this, OnDone, bRawText](FHttpRequestPtr Req, FHttpResponsePtr Resp, bool bSucceeded)
	{
		(void)Req;
		ActiveHttp.Reset();
		if (bCancelled)
		{
			FTABuildResult Cancelled;
			Cancelled.Status = ETABuildResultStatus::Cancelled;
			if (OnDone) { OnDone(Cancelled); }
			return;
		}
		const int32 Code = Resp.IsValid() ? Resp->GetResponseCode() : 0;
		const FTABuildResult Result = MakeResult(bSucceeded, Code, Resp.IsValid() ? Resp->GetContentAsString() : FString(), bRawText);
		if (OnDone) { OnDone(Result); }
	});
	Http->ProcessRequest();
}

const TCHAR* FTAOpenAiProvider::Endpoint = TEXT("https://api.openai.com/v1/chat/completions");

TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> FTAOpenAiProvider::CreateHttpRequest(const FString& ApiKey, const FString& Body, bool bStream)
{
	if (ApiKey.IsEmpty() || !IsAllowedUrl(Endpoint))
	{
		return nullptr;
	}
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Http = FHttpModule::Get().CreateRequest();
	Http->SetURL(Endpoint);
	Http->SetVerb(TEXT("POST"));
	Http->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Http->SetHeader(TEXT("Authorization"), FString::Printf(TEXT("Bearer %s"), *ApiKey));
	if (bStream)
	{
		Http->SetHeader(TEXT("Accept"), TEXT("text/event-stream"));
	}
	// A timeout reaches MakeResult as code 0 → failure → the chain falls back to the static twin.
	Http->SetTimeout(bStream ? 180.f : 90.f);
	Http->SetContentAsString(Body);
	UE_LOG(LogTwinArchitect, Log, TEXT("OpenAI request prepared (%d bytes, stream=%d)"), Body.Len(), bStream ? 1 : 0);
	return Http;
}

FTABuildResult FTAOpenAiProvider::MakeResult(bool bSucceeded, int32 HttpCode, const FString& ResponseBody, bool bRawText)
{
	UE_LOG(LogTwinArchitect, Log, TEXT("OpenAI HTTP %d"), HttpCode);
	FTABuildResult Result;
	Result.Source = ETASpecSource::OpenAiApi;
	if (!bSucceeded || HttpCode < 200 || HttpCode >= 300)
	{
		Result.Status = ETABuildResultStatus::Failed;
		Result.Reason = MapHttpError(HttpCode);
		return Result;
	}
	FString Err;
	if (bRawText)
	{
		if (!ExtractContent(ResponseBody, Result.RawText, Err))
		{
			Result.Status = ETABuildResultStatus::Failed;
			Result.Reason = Err;
			return Result;
		}
		Result.Status = ETABuildResultStatus::Success;
		Result.Reason = TEXT("OK");
		return Result;
	}
	if (!ParseResponseJson(ResponseBody, Result.Spec, Err))
	{
		Result.Status = ETABuildResultStatus::Failed;
		Result.Reason = Err;
		return Result;
	}
	Result.Status = ETABuildResultStatus::Success;
	return Result;
}

void FTAOpenAiProvider::Cancel()
{
	bCancelled = true;
	if (ActiveHttp.IsValid())
	{
		ActiveHttp->CancelRequest();
		ActiveHttp.Reset();
	}
}
