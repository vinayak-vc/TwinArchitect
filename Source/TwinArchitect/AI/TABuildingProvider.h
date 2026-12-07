#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Core/TAProjectTypes.h"
#include "Core/TASettingsSubsystem.h"
#include "AI/TAImageAttachment.h"
#include "TABuildingProvider.generated.h"

UENUM(BlueprintType)
enum class ETASpecSource : uint8
{
	ClaudeApi,
	OpenAiApi,
	MailSocket,
	StaticFallback
};

UENUM(BlueprintType)
enum class ETABuildResultStatus : uint8
{
	Success,
	Failed,
	Refused,
	Cancelled
};

/** BT-121: what the AI Builder asks for. Tower = the building spec (schema-forced JSON); Model = a part-assembly model / scene (free JSON). */
UENUM(BlueprintType)
enum class ETABuildKind : uint8
{
	Tower,
	Model
};

USTRUCT(BlueprintType)
struct TWINARCHITECT_API FTABuildRequest
{
	GENERATED_BODY()

	/** Tower (default) or Model. A Model request carries its own system prompt and gets the reply text back in FTABuildResult::RawText. */
	UPROPERTY(BlueprintReadWrite, Category = "TwinArchitect|AI")
	ETABuildKind Kind = ETABuildKind::Tower;

	/** Model requests only: the system prompt (FTAModelSpecs::GetSystemPrompt). */
	UPROPERTY(BlueprintReadWrite, Category = "TwinArchitect|AI")
	FString SystemPromptOverride;

	UPROPERTY(BlueprintReadWrite, Category = "TwinArchitect|AI")
	FString Prompt;

	UPROPERTY(BlueprintReadWrite, Category = "TwinArchitect|AI")
	ETABuildingForm PreferredForm = ETABuildingForm::Auto;

	UPROPERTY(BlueprintReadWrite, Category = "TwinArchitect|AI")
	FTAGeoPoint Site;

	UPROPERTY(BlueprintReadWrite, Category = "TwinArchitect|AI")
	TArray<FString> ImagePaths;

	UPROPERTY(BlueprintReadWrite, Category = "TwinArchitect|AI")
	TArray<FTAAttachment> Attachments;
};

USTRUCT(BlueprintType)
struct TWINARCHITECT_API FTABuildResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "TwinArchitect|AI")
	ETABuildResultStatus Status = ETABuildResultStatus::Failed;

	UPROPERTY(BlueprintReadWrite, Category = "TwinArchitect|AI")
	FTABuildingSpec Spec;

	UPROPERTY(BlueprintReadWrite, Category = "TwinArchitect|AI")
	ETASpecSource Source = ETASpecSource::StaticFallback;

	UPROPERTY(BlueprintReadWrite, Category = "TwinArchitect|AI")
	FString Reason;

	UPROPERTY(BlueprintReadWrite, Category = "TwinArchitect|AI")
	float ElapsedMs = 0.f;

	/** Model requests: the provider's reply text (JSON, maybe fenced). Empty for a Tower request and for the static fallback. */
	UPROPERTY(BlueprintReadWrite, Category = "TwinArchitect|AI")
	FString RawText;
};

UINTERFACE(MinimalAPI, Blueprintable)
class UTABuildingProvider : public UInterface
{
	GENERATED_BODY()
};

class TWINARCHITECT_API ITABuildingProvider
{
	GENERATED_BODY()

public:
	virtual FString GetProviderName() const = 0;
	/** BT-58: which Settings > AI choice selects this provider. None (the default) means no choice ever selects it. */
	virtual ETAAiProvider GetKind() const { return ETAAiProvider::None; }
	virtual bool IsConfigured() const = 0;
	virtual void BuildAsync(const FTABuildRequest& Request, TFunction<void(const FTABuildResult&)> OnDone) = 0;
	virtual void Cancel() {}
};
