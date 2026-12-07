#pragma once

#include "CoreMinimal.h"
#include "AI/TABuildingProvider.h"
#include "Core/TASettingsSubsystem.h"
#include "Interfaces/IHttpRequest.h"

class UGameInstance;

/**
 * Raw HTTPS Claude API provider (POST https://api.anthropic.com/v1/messages).
 */
class TWINARCHITECT_API FTAClaudeApiProvider : public ITABuildingProvider
{
public:
	explicit FTAClaudeApiProvider(UGameInstance* InGameInstance);

	virtual FString GetProviderName() const override { return TEXT("ClaudeAPI"); }
	virtual ETAAiProvider GetKind() const override { return ETAAiProvider::ClaudeApi; }
	virtual bool IsConfigured() const override;
	virtual void BuildAsync(const FTABuildRequest& Request, TFunction<void(const FTABuildResult&)> OnDone) override;
	virtual void Cancel() override;

	static FString BuildRequestPayload(const FTABuildRequest& Request, const FTASettingsData& Settings);
	/** bRawText (Model requests): hand the reply text back in OutResult.RawText instead of parsing a building spec. */
	static bool ParseResponseBody(int32 HttpCode, const FString& ResponseBody, FTABuildResult& OutResult, bool bRawText = false);

private:
	void SendAttempt(const FTABuildRequest& Request, const FString& ApiKey, const FTASettingsData& Settings, int32 AttemptIndex, TFunction<void(const FTABuildResult&)> OnDone);

	TWeakObjectPtr<UGameInstance> GameInstance;
	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> ActiveRequest;
	bool bCancelled = false;
};
