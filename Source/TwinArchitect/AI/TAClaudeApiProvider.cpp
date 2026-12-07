#include "AI/TAClaudeApiProvider.h"
#include "Containers/Ticker.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "AI/TASpecValidator.h"
#include "Core/TASecretStore.h"
#include "Core/TASettingsSubsystem.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/GameInstance.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

FTAClaudeApiProvider::FTAClaudeApiProvider(UGameInstance* InGameInstance)
	: GameInstance(InGameInstance)
{
}

bool FTAClaudeApiProvider::IsConfigured() const
{
	if (UGameInstance* GI = GameInstance.Get())
	{
		if (const UTASecretStore* Secrets = GI->GetSubsystem<UTASecretStore>())
		{
			return Secrets->Has(ETASecretId::ClaudeApiKey);
		}
	}
	return false;
}

void FTAClaudeApiProvider::Cancel()
{
	bCancelled = true;
	if (ActiveRequest.IsValid())
	{
		ActiveRequest->CancelRequest();
		ActiveRequest.Reset();
	}
}

FString FTAClaudeApiProvider::BuildRequestPayload(const FTABuildRequest& Request, const FTASettingsData& Settings)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("model"), Settings.ClaudeModel.IsEmpty() ? TEXT("claude-opus-5-5") : Settings.ClaudeModel);
	Root->SetNumberField(TEXT("max_tokens"), 16000);
	Root->SetStringField(TEXT("fallbacks"), TEXT("default"));
	const bool bModel = Request.Kind == ETABuildKind::Model;
	Root->SetStringField(TEXT("system"), bModel ? Request.SystemPromptOverride : FString(UTASpecValidator::GetSpecSystemPrompt()));

	TSharedRef<FJsonObject> OutputConfig = MakeShared<FJsonObject>();
	OutputConfig->SetStringField(TEXT("effort"), Settings.ClaudeEffort.IsEmpty() ? TEXT("medium") : Settings.ClaudeEffort);

	if (!bModel)
	{
		// A tower is schema-forced; a model / scene is free JSON that FTAModelSpecs::Parse validates (BT-121).
		TSharedRef<FJsonObject> FormatObj = MakeShared<FJsonObject>();
		FormatObj->SetStringField(TEXT("type"), TEXT("json_schema"));
		const TSharedPtr<FJsonObject> SchemaObj = UTASpecValidator::LoadSpecSchema();
		if (!SchemaObj.IsValid())
		{
			return FString();
		}
		FormatObj->SetObjectField(TEXT("schema"), SchemaObj.ToSharedRef());
		OutputConfig->SetObjectField(TEXT("format"), FormatObj);
	}
	Root->SetObjectField(TEXT("output_config"), OutputConfig);

	TArray<TSharedPtr<FJsonValue>> Messages;
	TSharedRef<FJsonObject> UserMsg = MakeShared<FJsonObject>();
	UserMsg->SetStringField(TEXT("role"), TEXT("user"));

	TArray<TSharedPtr<FJsonValue>> ContentBlocks;
	for (const FTAAttachment& Att : Request.Attachments)
	{
		if (Att.Base64Data.IsEmpty()) { continue; }
		TSharedRef<FJsonObject> ImgBlock = MakeShared<FJsonObject>();
		ImgBlock->SetStringField(TEXT("type"), TEXT("image"));
		TSharedRef<FJsonObject> SrcObj = MakeShared<FJsonObject>();
		SrcObj->SetStringField(TEXT("type"), TEXT("base64"));
		SrcObj->SetStringField(TEXT("media_type"), Att.MediaType.IsEmpty() ? TEXT("image/jpeg") : Att.MediaType);
		SrcObj->SetStringField(TEXT("data"), Att.Base64Data);
		ImgBlock->SetObjectField(TEXT("source"), SrcObj);
		ContentBlocks.Add(MakeShared<FJsonValueObject>(ImgBlock));
	}

	TSharedRef<FJsonObject> ReqPayload = MakeShared<FJsonObject>();
	ReqPayload->SetStringField(TEXT("prompt"), Request.Prompt);
	ReqPayload->SetStringField(TEXT("preferredForm"), UEnum::GetValueAsString(Request.PreferredForm));
	TSharedRef<FJsonObject> SiteObj = MakeShared<FJsonObject>();
	SiteObj->SetNumberField(TEXT("lat"), Request.Site.Lat);
	SiteObj->SetNumberField(TEXT("lon"), Request.Site.Lon);
	ReqPayload->SetObjectField(TEXT("site"), SiteObj);
	FString ReqJsonStr;
	TSharedRef<TJsonWriter<>> ReqWriter = TJsonWriterFactory<>::Create(&ReqJsonStr);
	FJsonSerializer::Serialize(ReqPayload, ReqWriter);

	TSharedRef<FJsonObject> TextBlock = MakeShared<FJsonObject>();
	TextBlock->SetStringField(TEXT("type"), TEXT("text"));
	TextBlock->SetStringField(TEXT("text"), bModel ? Request.Prompt : ReqJsonStr);
	ContentBlocks.Add(MakeShared<FJsonValueObject>(TextBlock));

	UserMsg->SetArrayField(TEXT("content"), ContentBlocks);
	Messages.Add(MakeShared<FJsonValueObject>(UserMsg));
	Root->SetArrayField(TEXT("messages"), Messages);

	FString OutJson;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutJson);
	FJsonSerializer::Serialize(Root, Writer);
	return OutJson;
}

bool FTAClaudeApiProvider::ParseResponseBody(int32 HttpCode, const FString& ResponseBody, FTABuildResult& OutResult, bool bRawText)
{
	OutResult.Source = ETASpecSource::ClaudeApi;

	if (HttpCode != 200)
	{
		OutResult.Status = ETABuildResultStatus::Failed;
		OutResult.Reason = FString::Printf(TEXT("HTTP %d"), HttpCode);
		return false;
	}

	TSharedPtr<FJsonObject> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResponseBody);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutResult.Status = ETABuildResultStatus::Failed;
		OutResult.Reason = TEXT("Invalid JSON response");
		return false;
	}

	FString StopReason;
	Root->TryGetStringField(TEXT("stop_reason"), StopReason);
	if (StopReason == TEXT("refusal"))
	{
		OutResult.Status = ETABuildResultStatus::Refused;
		OutResult.Reason = TEXT("Claude declined this request");
		return false;
	}
	if (StopReason == TEXT("max_tokens"))
	{
		OutResult.Status = ETABuildResultStatus::Failed;
		OutResult.Reason = TEXT("Response truncated (max_tokens)");
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* ContentArray = nullptr;
	if (!Root->TryGetArrayField(TEXT("content"), ContentArray) || ContentArray->Num() == 0)
	{
		OutResult.Status = ETABuildResultStatus::Failed;
		OutResult.Reason = TEXT("Empty content array");
		return false;
	}

	const TSharedPtr<FJsonObject>* FirstBlock = nullptr;
	FString SpecJsonText;
	if (!(*ContentArray)[0]->TryGetObject(FirstBlock) || !(*FirstBlock)->TryGetStringField(TEXT("text"), SpecJsonText))
	{
		OutResult.Status = ETABuildResultStatus::Failed;
		OutResult.Reason = TEXT("Missing text block");
		return false;
	}

	if (bRawText)
	{
		OutResult.RawText = SpecJsonText;
		OutResult.Status = ETABuildResultStatus::Success;
		OutResult.Reason = TEXT("OK");
		return true;
	}

	FTABuildingSpec ParsedSpec;
	FString ParseError;
	if (!UTASpecValidator::SpecFromJson(SpecJsonText, ParsedSpec, ParseError))
	{
		OutResult.Status = ETABuildResultStatus::Failed;
		OutResult.Reason = ParseError;
		return false;
	}

	TArray<FString> Warnings;
	UTASpecValidator::Clamp(ParsedSpec, Warnings);
	OutResult.Spec = ParsedSpec;
	OutResult.Status = ETABuildResultStatus::Success;
	OutResult.Reason = TEXT("OK");
	return true;
}

void FTAClaudeApiProvider::BuildAsync(const FTABuildRequest& Request, TFunction<void(const FTABuildResult&)> OnDone)
{
	bCancelled = false;
	UGameInstance* GI = GameInstance.Get();
	UTASecretStore* Secrets = GI ? GI->GetSubsystem<UTASecretStore>() : nullptr;
	UTASettingsSubsystem* SettingsSub = GI ? GI->GetSubsystem<UTASettingsSubsystem>() : nullptr;

	const FString ApiKey = Secrets ? Secrets->Get(ETASecretId::ClaudeApiKey) : FString();
	if (ApiKey.IsEmpty())
	{
		FTABuildResult Fail;
		Fail.Status = ETABuildResultStatus::Failed;
		Fail.Source = ETASpecSource::ClaudeApi;
		Fail.Reason = TEXT("Claude API key not configured");
		if (OnDone) { OnDone(Fail); }
		return;
	}

	const FTASettingsData Settings = SettingsSub ? SettingsSub->GetSettings() : FTASettingsData();
	SendAttempt(Request, ApiKey, Settings, 0, MoveTemp(OnDone));
}

void FTAClaudeApiProvider::SendAttempt(const FTABuildRequest& Request, const FString& ApiKey, const FTASettingsData& Settings, int32 AttemptIndex, TFunction<void(const FTABuildResult&)> OnDone)
{
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> HttpReq = FHttpModule::Get().CreateRequest();
	ActiveRequest = HttpReq;

	HttpReq->SetURL(TEXT("https://api.anthropic.com/v1/messages"));
	HttpReq->SetVerb(TEXT("POST"));
	HttpReq->SetHeader(TEXT("x-api-key"), ApiKey);
	HttpReq->SetHeader(TEXT("anthropic-version"), TEXT("2026-10-21"));
	HttpReq->SetHeader(TEXT("content-type"), TEXT("application/json"));
	HttpReq->SetHeader(TEXT("anthropic-beta"), TEXT("server-side-fallback-2026-07-01"));
	HttpReq->SetTimeout(120.0f);
	const FString Payload = BuildRequestPayload(Request, Settings);
	if (Payload.IsEmpty())
	{
		FTABuildResult Fail;
		Fail.Status = ETABuildResultStatus::Failed;
		Fail.Source = ETASpecSource::ClaudeApi;
		Fail.Reason = TEXT("BuildingSpec.schema.json missing or invalid");
		if (OnDone) { OnDone(Fail); }
		return;
	}
	HttpReq->SetContentAsString(Payload);

	HttpReq->OnProcessRequestComplete().BindLambda([this, Request, ApiKey, Settings, AttemptIndex, OnDone](FHttpRequestPtr Req, FHttpResponsePtr Resp, bool bSucceeded)
	{
		ActiveRequest.Reset();
		if (bCancelled)
		{
			FTABuildResult Cancelled;
			Cancelled.Status = ETABuildResultStatus::Cancelled;
			Cancelled.Source = ETASpecSource::ClaudeApi;
			Cancelled.Reason = TEXT("Cancelled");
			if (OnDone) { OnDone(Cancelled); }
			return;
		}

		const int32 Code = (bSucceeded && Resp.IsValid()) ? Resp->GetResponseCode() : 0;
		const bool bRetryable = (Code == 429 || Code >= 500 || Code == 0);
		if (bRetryable && AttemptIndex == 0)
		{
			float DelaySec = 0.5f;
			if (Code == 429 && Resp.IsValid())
			{
				const FString RetryHdr = Resp->GetHeader(TEXT("retry-after"));
				DelaySec = RetryHdr.IsEmpty() ? 2.0f : FMath::Clamp(FCString::Atof(*RetryHdr), 0.5f, 30.0f);
			}
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Request, ApiKey, Settings, OnDone](float) -> bool
			{
				if (!bCancelled)
				{
					SendAttempt(Request, ApiKey, Settings, 1, OnDone);
				}
				return false;
			}), DelaySec);
			return;
		}

		FTABuildResult Result;
		const FString Body = (Resp.IsValid()) ? Resp->GetContentAsString() : FString();
		ParseResponseBody(Code, Body, Result, Request.Kind == ETABuildKind::Model);
		if (OnDone) { OnDone(Result); }
	});

	HttpReq->ProcessRequest();
}
