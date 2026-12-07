#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "AI/TABuildingProvider.h"
#include "Core/TASettingsSubsystem.h"
#include "TAProviderChain.generated.h"

/**
 * Runs the AI provider the user picked in Settings > AI (BT-58):
 * the selected provider -> the static 18-storey twin tower. Only the selected provider is tried;
 * if it is not configured, fails, times out or refuses, the static twin is built and the reason is passed on for the toast.
 * "None" goes straight to the static twin.
 */
UCLASS()
class TWINARCHITECT_API UTAProviderChain : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	void Build(const FTABuildRequest& Request, TFunction<void(const FTABuildResult&)> OnDone);
	void Cancel();

	/** The ONE status line for the selected provider (Settings dialog, AI Builder pill, build toast): see DescribeActiveTier. */
	UFUNCTION(BlueprintPure, Category = "TwinArchitect|AI")
	FString GetActiveTierDescription() const;

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|AI")
	ETAAiProvider GetSelectedProvider() const;

	/**
	 * Status text for Settings.AiProvider. "<Provider> ready · <model>" when it can run, otherwise what is missing:
	 *   Claude: key present -> "Claude API ready · <model>", else "Claude API key not set"
	 *   OpenAI: key present -> "OpenAI API ready · <model>", else "OpenAI API key not set"
	 *   MailSocket: "MailSocket server URL not set" / "MailSocket token not set" / "MailSocket ready · <agent>@<project>"
	 *   None: "No AI selected · Build uses the default 18-storey twin tower"
	 */
	static FString DescribeActiveTier(bool bHasClaudeKey, bool bHasOpenAiKey, bool bHasMailSocketToken, const FTASettingsData& Settings);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	void SetProviders(const TArray<TSharedPtr<ITABuildingProvider>>& InProviders);
	const TArray<TSharedPtr<ITABuildingProvider>>& GetProviders() const { return Providers; }
	void EnsureProviders();

private:
	/** The static twin with a reason the caller can show ("Claude API key not set", "OpenAI HTTP 401", ...). */
	static FTABuildResult MakeStaticResult(const FString& Reason);

	TArray<TSharedPtr<ITABuildingProvider>> Providers;

	bool bCancelled = false;
	int32 ActiveIndex = INDEX_NONE;
};
