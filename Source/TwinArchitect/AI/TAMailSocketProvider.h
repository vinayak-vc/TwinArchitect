#pragma once

#include "CoreMinimal.h"
#include "AI/TABuildingProvider.h"

class FJsonObject;
class FJsonValue;
class UGameInstance;

/**
 * MailSocket AI provider over the app gateway (MailSocketTactics Documentation/APP_GATEWAY_GUIDE.md):
 * one APP_REQUEST (requestType "building" or "model") on the shared UTAAppGatewaySubsystem socket, answered by the AI session
 * running "npm run app-watch" with reply_app_request. The answer payload is the building spec / model JSON (as JSON or as text).
 *
 * Replaces the old mailbox flow (POST /api/mailbox/post as H + polling /api/mailbox/search): an app token is rejected by every
 * mailbox API, and app traffic is kept out of the agents' mailbox on purpose.
 */
class TWINARCHITECT_API FTAMailSocketProvider : public ITABuildingProvider
{
public:
	explicit FTAMailSocketProvider(UGameInstance* InGameInstance);
	virtual ~FTAMailSocketProvider() override;

	virtual FString GetProviderName() const override { return TEXT("MailSocket"); }
	virtual ETAAiProvider GetKind() const override { return ETAAiProvider::MailSocket; }
	virtual bool IsConfigured() const override;
	virtual void BuildAsync(const FTABuildRequest& Request, TFunction<void(const FTABuildResult&)> OnDone) override;
	virtual void Cancel() override;

	/** https:// and wss:// anywhere; http:// and ws:// only for localhost / 127.0.0.1 (ARCHITECTURE section 5.2). */
	static bool IsUrlAllowed(const FString& Url);

	/** requestType label sent with the APP_REQUEST. */
	static FString RequestTypeFor(const FTABuildRequest& Request);
	/**
	 * The APP_REQUEST payload: prompt, site, formHint and the answer format. No image bytes and no local file paths are sent
	 * (the answering agent must not read files because a payload says so); only the number of attachments.
	 */
	static TSharedRef<FJsonObject> BuildRequestPayload(const FTABuildRequest& Request);

	/** The JSON text inside an answer: a ```json fence, any ``` fence, or the outermost {...}. Empty when there is none. */
	static FString ExtractJsonText(const FString& Answer);
	/** Tower answers: payload (a JSON object, or text holding one) -> validated, clamped spec. */
	static bool ExtractSpecFromPayload(const TSharedPtr<FJsonValue>& Payload, FTABuildingSpec& OutSpec, FString& OutError);
	/** Model answers (BT-121): the model / scene JSON text (fence unwrapped). */
	static bool ExtractModelTextFromPayload(const TSharedPtr<FJsonValue>& Payload, FString& OutText, FString& OutError);

private:
	TWeakObjectPtr<UGameInstance> GameInstance;
	/** The request in flight, so Cancel can stop waiting for it. */
	FString ActiveRequestId;
	/** Bumped by every BuildAsync / Cancel: a late answer for an older request is ignored. */
	int32 RunId = 0;
};
