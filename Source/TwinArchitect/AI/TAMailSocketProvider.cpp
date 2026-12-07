#include "AI/TAMailSocketProvider.h"
#include "AI/TAAppGateway.h"
#include "AI/TASpecValidator.h"
#include "Core/TALog.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/GameInstance.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace TAMailSocketPrivate
{
	/** Tells the answering agent what to send back (it sees only the payload, never this repository). */
	static const TCHAR* TowerAnswerFormat =
		TEXT("Answer with ONE JSON object (no other text) with these fields: form (Box, Taper, Twist, Setback, Round, Oval, Crystal, ")
		TEXT("Bulge, Lean, Twin or Podium), floors, floorHeight, footprintWidth, footprintDepth, podiumFloors, podiumScale, towerCount (max 3), ")
		TEXT("towerSpacing, taperRatio, twistDegrees, setbackEvery, setbackStep, bulgeAmount, leanDegrees, crystalFacets, skyGardenFloors (array), ")
		TEXT("helipad, rotationDeg, facade (BlueGlass, SilverGlass, GreenGlass, BronzeGlass, SmokeGlass, WhiteConcrete, GreyStone, ")
		TEXT("ChampagneMetal, Terracotta or CharcoalPanel), summary (\"<Form> - <floors> fl - <height> m\"). Pick realistic defaults for anything not asked for.");
}

FTAMailSocketProvider::FTAMailSocketProvider(UGameInstance* InGameInstance)
	: GameInstance(InGameInstance)
{
}

FTAMailSocketProvider::~FTAMailSocketProvider()
{
	Cancel();
}

bool FTAMailSocketProvider::IsUrlAllowed(const FString& Url)
{
	if (Url.IsEmpty())
	{
		return false;
	}
	for (const TCHAR Ch : Url)
	{
		if (Ch == TEXT('@') || Ch == TEXT('\\') || FChar::IsWhitespace(Ch) || Ch < 0x20 || Ch == 0x7F)
		{
			return false;
		}
	}
	if (Url.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase) || Url.StartsWith(TEXT("wss://"), ESearchCase::IgnoreCase))
	{
		return true;
	}
	FString Rest;
	if (Url.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase)) { Rest = Url.Mid(7); }
	else if (Url.StartsWith(TEXT("ws://"), ESearchCase::IgnoreCase)) { Rest = Url.Mid(5); }
	else { return false; }

	int32 SlashIdx = INDEX_NONE;
	Rest.FindChar(TEXT('/'), SlashIdx);
	const FString HostPort = (SlashIdx != INDEX_NONE) ? Rest.Left(SlashIdx) : Rest;
	int32 ColonIdx = INDEX_NONE;
	HostPort.FindChar(TEXT(':'), ColonIdx);
	const FString Host = (ColonIdx != INDEX_NONE) ? HostPort.Left(ColonIdx) : HostPort;

	return Host.Equals(TEXT("localhost"), ESearchCase::IgnoreCase) || Host == TEXT("127.0.0.1");
}

FString FTAMailSocketProvider::RequestTypeFor(const FTABuildRequest& Request)
{
	return Request.Kind == ETABuildKind::Model ? TEXT("model") : TEXT("building");
}

TSharedRef<FJsonObject> FTAMailSocketProvider::BuildRequestPayload(const FTABuildRequest& Request)
{
	TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("prompt"), Request.Prompt);
	Payload->SetNumberField(TEXT("lat"), Request.Site.Lat);
	Payload->SetNumberField(TEXT("lon"), Request.Site.Lon);
	Payload->SetStringField(TEXT("units"), TEXT("metres"));
	const int32 Attached = Request.Attachments.Num() + Request.ImagePaths.Num();
	if (Attached > 0)
	{
		// Image bytes and local paths are not sent over the gateway: the agent builds from the text alone.
		Payload->SetNumberField(TEXT("attachmentsNotSent"), Attached);
	}
	if (Request.Kind == ETABuildKind::Model)
	{
		// BT-121: a model / scene request carries its own instructions (the shape catalogue and limits).
		Payload->SetStringField(TEXT("kind"), TEXT("model"));
		Payload->SetStringField(TEXT("instructions"), Request.SystemPromptOverride);
	}
	else
	{
		Payload->SetStringField(TEXT("kind"), TEXT("building"));
		Payload->SetStringField(TEXT("formHint"), UEnum::GetDisplayValueAsText(Request.PreferredForm).ToString());
		Payload->SetStringField(TEXT("instructions"), TAMailSocketPrivate::TowerAnswerFormat);
	}
	return Payload;
}

FString FTAMailSocketProvider::ExtractJsonText(const FString& Answer)
{
	auto Fenced = [&Answer](const TCHAR* Open) -> FString
	{
		const int32 Start = Answer.Find(Open);
		if (Start == INDEX_NONE)
		{
			return FString();
		}
		const int32 ContentStart = Start + FCString::Strlen(Open);
		const int32 End = Answer.Find(TEXT("```"), ESearchCase::CaseSensitive, ESearchDir::FromStart, ContentStart);
		return End == INDEX_NONE ? FString() : Answer.Mid(ContentStart, End - ContentStart).TrimStartAndEnd();
	};
	FString Text = Fenced(TEXT("```json"));
	if (Text.IsEmpty())
	{
		Text = Fenced(TEXT("```"));
	}
	if (!Text.IsEmpty())
	{
		return Text;
	}
	const int32 First = Answer.Find(TEXT("{"));
	const int32 Last = Answer.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
	return (First != INDEX_NONE && Last > First) ? Answer.Mid(First, Last - First + 1) : FString();
}

static FString PayloadJsonText(const TSharedPtr<FJsonValue>& Payload)
{
	if (!Payload.IsValid() || Payload->IsNull())
	{
		return FString();
	}
	if (Payload->Type == EJson::Object)
	{
		return UTAAppGatewaySubsystem::PayloadToText(Payload); // already JSON
	}
	return FTAMailSocketProvider::ExtractJsonText(UTAAppGatewaySubsystem::PayloadToText(Payload));
}

bool FTAMailSocketProvider::ExtractSpecFromPayload(const TSharedPtr<FJsonValue>& Payload, FTABuildingSpec& OutSpec, FString& OutError)
{
	const FString Json = PayloadJsonText(Payload);
	if (Json.IsEmpty())
	{
		OutError = TEXT("The MailSocket agent's answer holds no JSON building spec");
		return false;
	}
	if (!UTASpecValidator::SpecFromJson(Json, OutSpec, OutError))
	{
		return false;
	}
	TArray<FString> Warnings;
	UTASpecValidator::Clamp(OutSpec, Warnings);
	return true;
}

bool FTAMailSocketProvider::ExtractModelTextFromPayload(const TSharedPtr<FJsonValue>& Payload, FString& OutText, FString& OutError)
{
	OutText = PayloadJsonText(Payload);
	if (OutText.IsEmpty())
	{
		// Not JSON: hand the text on as is; the model validator reports what is wrong with it.
		OutText = UTAAppGatewaySubsystem::PayloadToText(Payload).TrimStartAndEnd();
	}
	if (OutText.IsEmpty())
	{
		OutError = TEXT("The agent's reply is empty");
		return false;
	}
	return true;
}

bool FTAMailSocketProvider::IsConfigured() const
{
	UGameInstance* GI = GameInstance.Get();
	const UTAAppGatewaySubsystem* Gateway = GI ? GI->GetSubsystem<UTAAppGatewaySubsystem>() : nullptr;
	return Gateway && Gateway->IsConfigured();
}

void FTAMailSocketProvider::Cancel()
{
	++RunId;
	if (!ActiveRequestId.IsEmpty())
	{
		if (UGameInstance* GI = GameInstance.Get())
		{
			if (UTAAppGatewaySubsystem* Gateway = GI->GetSubsystem<UTAAppGatewaySubsystem>())
			{
				Gateway->Abandon(ActiveRequestId);
			}
		}
		ActiveRequestId.Reset();
	}
}

void FTAMailSocketProvider::BuildAsync(const FTABuildRequest& Request, TFunction<void(const FTABuildResult&)> OnDone)
{
	Cancel(); // one request at a time; an older one stops waiting
	const int32 Run = RunId;
	UGameInstance* GI = GameInstance.Get();
	UTAAppGatewaySubsystem* Gateway = GI ? GI->GetSubsystem<UTAAppGatewaySubsystem>() : nullptr;
	if (!Gateway)
	{
		FTABuildResult R;
		R.Status = ETABuildResultStatus::Failed;
		R.Source = ETASpecSource::MailSocket;
		R.Reason = TEXT("MailSocket gateway unavailable");
		if (OnDone) { OnDone(R); }
		return;
	}

	const bool bModel = Request.Kind == ETABuildKind::Model;
	ActiveRequestId = Gateway->SendRequest(RequestTypeFor(Request), MakeShared<FJsonValueObject>(BuildRequestPayload(Request)),
		[this, Run, bModel, OnDone](const FTAGatewayResult& G)
		{
			if (Run != RunId)
			{
				return; // cancelled or replaced
			}
			ActiveRequestId.Reset();
			FTABuildResult R;
			R.Source = ETASpecSource::MailSocket;
			if (!G.bOk)
			{
				R.Status = ETABuildResultStatus::Failed;
				R.Reason = G.Message;
			}
			else
			{
				FString Err;
				const bool bParsed = bModel
					? ExtractModelTextFromPayload(G.Payload, R.RawText, Err)
					: ExtractSpecFromPayload(G.Payload, R.Spec, Err);
				R.Status = bParsed ? ETABuildResultStatus::Success : ETABuildResultStatus::Failed;
				R.Reason = bParsed ? FString(TEXT("OK")) : Err;
			}
			UE_LOG(LogTwinArchitect, Log, TEXT("MailSocket build request %s: %s"), *G.RequestId,
				R.Status == ETABuildResultStatus::Success ? TEXT("answered") : *G.Code);
			if (OnDone) { OnDone(R); }
		});
	UE_LOG(LogTwinArchitect, Log, TEXT("MailSocket build request %s queued on the app gateway"), *ActiveRequestId);
}
