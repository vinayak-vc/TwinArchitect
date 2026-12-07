#include "AI/TAProviderChain.h"
#include "AI/TAClaudeApiProvider.h"
#include "AI/TAMailSocketProvider.h"
#include "AI/TAOpenAiProvider.h"
#include "AI/TASpecValidator.h"
#include "AI/TAStaticTwinProvider.h"
#include "Core/TALog.h"
#include "Core/TASecretStore.h"
#include "Core/TASettingsSubsystem.h"
#include "Engine/GameInstance.h"
#include "HAL/PlatformTime.h"

void UTAProviderChain::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	EnsureProviders();
}

void UTAProviderChain::EnsureProviders()
{
	if (Providers.Num() == 0)
	{
		Providers.Add(MakeShared<FTAClaudeApiProvider>(GetGameInstance()));
		Providers.Add(MakeShared<FTAOpenAiProvider>(GetGameInstance()));
		Providers.Add(MakeShared<FTAMailSocketProvider>(GetGameInstance()));
	}
}

void UTAProviderChain::SetProviders(const TArray<TSharedPtr<ITABuildingProvider>>& InProviders)
{
	Providers = InProviders;
}

void UTAProviderChain::Cancel()
{
	bCancelled = true;
	if (Providers.IsValidIndex(ActiveIndex) && Providers[ActiveIndex].IsValid())
	{
		Providers[ActiveIndex]->Cancel();
	}
}

ETAAiProvider UTAProviderChain::GetSelectedProvider() const
{
	const UGameInstance* GI = GetGameInstance();
	const UTASettingsSubsystem* SettingsSub = GI ? GI->GetSubsystem<UTASettingsSubsystem>() : nullptr;
	return SettingsSub ? SettingsSub->GetSettings().AiProvider : FTASettingsData().AiProvider;
}

FString UTAProviderChain::DescribeActiveTier(bool bHasClaudeKey, bool bHasOpenAiKey, bool bHasMailSocketToken, const FTASettingsData& Settings)
{
	switch (Settings.AiProvider)
	{
	case ETAAiProvider::ClaudeApi:
		return bHasClaudeKey
			? FString::Printf(TEXT("Claude API ready · %s"), *Settings.ClaudeModel)
			: FString(TEXT("Claude API key not set"));
	case ETAAiProvider::OpenAiApi:
		return bHasOpenAiKey
			? FString::Printf(TEXT("OpenAI API ready · %s"), *Settings.OpenAiModel)
			: FString(TEXT("OpenAI API key not set"));
	case ETAAiProvider::MailSocket:
		if (Settings.MailSocketWsUrl.IsEmpty())
		{
			return TEXT("MailSocket WebSocket URL not set");
		}
		if (Settings.MailSocketApp.IsEmpty())
		{
			return TEXT("MailSocket app name not set");
		}
		if (!bHasMailSocketToken)
		{
			return TEXT("MailSocket app token not set");
		}
		return FString::Printf(TEXT("MailSocket ready · app %s"), *Settings.MailSocketApp);
	default:
		return TEXT("No AI selected · Build uses the default 18-storey twin tower");
	}
}

FString UTAProviderChain::GetActiveTierDescription() const
{
	UGameInstance* GI = GetGameInstance();
	const UTASecretStore* Secrets = GI ? GI->GetSubsystem<UTASecretStore>() : nullptr;
	const UTASettingsSubsystem* SettingsSub = GI ? GI->GetSubsystem<UTASettingsSubsystem>() : nullptr;

	const bool bHasClaude = Secrets && Secrets->Has(ETASecretId::ClaudeApiKey);
	const bool bHasMailSocketToken = Secrets && Secrets->Has(ETASecretId::MailSocketToken);
	const bool bHasOpenAi = Secrets && Secrets->Has(ETASecretId::OpenAiApiKey);
	const FTASettingsData Settings = SettingsSub ? SettingsSub->GetSettings() : FTASettingsData();

	return DescribeActiveTier(bHasClaude, bHasOpenAi, bHasMailSocketToken, Settings);
}

FTABuildResult UTAProviderChain::MakeStaticResult(const FString& Reason)
{
	FTABuildResult StaticResult;
	StaticResult.Status = ETABuildResultStatus::Success;
	StaticResult.Spec = UTAStaticTwinProvider::GetFixedSpec();
	StaticResult.Source = ETASpecSource::StaticFallback;
	StaticResult.Reason = Reason;
	return StaticResult;
}

void UTAProviderChain::Build(const FTABuildRequest& Request, TFunction<void(const FTABuildResult&)> OnDone)
{
	EnsureProviders();
	bCancelled = false;
	ActiveIndex = INDEX_NONE;

	// Only the provider chosen in Settings runs (BT-58). Everything else ends in the static twin.
	const ETAAiProvider Selected = GetSelectedProvider();
	if (Selected == ETAAiProvider::None)
	{
		UE_LOG(LogTwinArchitect, Log, TEXT("AI Provider [None] selected: building the static twin"));
		if (OnDone) { OnDone(MakeStaticResult(GetActiveTierDescription())); }
		return;
	}

	int32 Index = INDEX_NONE;
	for (int32 i = 0; i < Providers.Num(); ++i)
	{
		if (Providers[i].IsValid() && Providers[i]->GetKind() == Selected)
		{
			Index = i;
			break;
		}
	}
	if (Index == INDEX_NONE || !Providers[Index]->IsConfigured())
	{
		// Not set up: say what is missing, e.g. "Claude API key not set".
		const FString Missing = GetActiveTierDescription();
		UE_LOG(LogTwinArchitect, Log, TEXT("AI Provider [%s] skipped: not configured"), *UTASettingsSubsystem::AiProviderToIni(Selected));
		if (OnDone) { OnDone(MakeStaticResult(Missing)); }
		return;
	}

	ActiveIndex = Index;
	ITABuildingProvider* Provider = Providers[Index].Get();
	const double StartSec = FPlatformTime::Seconds();
	TWeakObjectPtr<UTAProviderChain> WeakThis(this);
	Provider->BuildAsync(Request, [WeakThis, StartSec, ProviderName = Provider->GetProviderName(), OnDone](const FTABuildResult& Result)
	{
		const float ElapsedMs = static_cast<float>((FPlatformTime::Seconds() - StartSec) * 1000.0);
		UE_LOG(LogTwinArchitect, Log, TEXT("AI Provider [%s] -> status=%d, %.1f ms, reason=%s"),
			*ProviderName, static_cast<int32>(Result.Status), ElapsedMs, *Result.Reason);

		UTAProviderChain* Self = WeakThis.Get();
		if (!Self)
		{
			return;
		}
		if (Result.Status == ETABuildResultStatus::Success || Result.Status == ETABuildResultStatus::Cancelled)
		{
			if (OnDone) { OnDone(Result); }
			return;
		}
		if (Self->bCancelled)
		{
			FTABuildResult Cancelled;
			Cancelled.Status = ETABuildResultStatus::Cancelled;
			Cancelled.Reason = TEXT("Cancelled by user");
			if (OnDone) { OnDone(Cancelled); }
			return;
		}
		// The selected provider failed: build the static twin and keep the real reason for the toast.
		const FString Why = Result.Reason.IsEmpty() ? FString::Printf(TEXT("%s failed"), *ProviderName) : Result.Reason;
		UE_LOG(LogTwinArchitect, Log, TEXT("AI Provider [StaticFallback] -> status=0, 0.0 ms"));
		if (OnDone) { OnDone(MakeStaticResult(Why)); }
	});
}
