#pragma once

#include "CoreMinimal.h"
#include "AI/TABuildingProvider.h"

class UGameInstance;
class IHttpRequest;

class TWINARCHITECT_API FTAOpenAiProvider : public ITABuildingProvider
{
public:
	explicit FTAOpenAiProvider(UGameInstance* InGameInstance);

	virtual FString GetProviderName() const override { return TEXT("OpenAI"); }
	virtual ETAAiProvider GetKind() const override { return ETAAiProvider::OpenAiApi; }
	virtual bool IsConfigured() const override;
	virtual void BuildAsync(const FTABuildRequest& Request, TFunction<void(const FTABuildResult&)> OnDone) override;
	virtual void Cancel() override;

	static FString BuildRequestBody(const FTABuildRequest& Request, const FString& Model);
	static bool ParseResponseJson(const FString& ResponseBody, FTABuildingSpec& OutSpec, FString& OutError);
	/** The assistant message text of a Chat Completions reply (no spec parsing). */
	static bool ExtractContent(const FString& ResponseBody, FString& OutContent, FString& OutError);
	static bool ParseSseDelta(const FString& SseLine, FString& OutDelta, bool& bOutDone);
	static FString MapHttpError(int32 HttpCode);
	static bool IsAllowedUrl(const FString& Url);

	/** The Chat Completions endpoint used for builds and chat (https only, on the allow-list). */
	static const TCHAR* Endpoint;

	/**
	 * Creates (does not send) the HTTP request. Logs only the body size, never the key or the body.
	 * Returns null if the key is empty.
	 */
	static TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> CreateHttpRequest(const FString& ApiKey, const FString& Body, bool bStream);

	/** Turns a finished reply into a build result. Logs only the HTTP code, never the response body. */
	static FTABuildResult MakeResult(bool bSucceeded, int32 HttpCode, const FString& ResponseBody, bool bRawText = false);

private:
	TWeakObjectPtr<UGameInstance> GameInstance;
	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> ActiveHttp;
	bool bCancelled = false;
};
