#pragma once

#include "CoreMinimal.h"
#include "AI/TAModelSpec.h"
#include "AI/TAImageAttachment.h"
#include "Core/TAProjectTypes.h"
#include "Models/TAModelSceneBuilder.h"

class UWorld;

struct TWINARCHITECT_API FTAAiModelOutcome
{
	bool bOk = false;
	bool bCancelled = false;
	/** One short sentence when bOk is false (nothing was placed). */
	FString Error;
	/** True when the provider's own scene was built; false when the template fallback was used. */
	bool bUsedAi = false;
	/** Why the template fallback was used ("Claude API key not set", "AI reply rejected: ..."), empty when bUsedAi. */
	FString FallbackReason;
	FTASceneSpec Scene;
	FTAModelSceneBuildResult Build;
	/** Provider attempts made (1, or 2 after a rejected reply). */
	int32 Attempts = 0;
};

/**
 * BT-121: "AI Builder, build a model or a small scene".
 *
 *  1. Asks the provider chosen in Settings (Claude / OpenAI / MailSocket) for a model / scene JSON (ETABuildKind::Model).
 *  2. Validates it (FTAModelSpecs::Parse) and builds it (FTAModelSceneBuilder). A rejected reply or a build error goes back to the
 *     provider ONCE with the error text.
 *  3. No AI configured, the provider failed or the reply stayed invalid: the template fallback (FTAModelSpecs::GuessSceneFromPrompt)
 *     builds the bundled models the prompt names ("a villa compound with palms"). No match = a clear error, nothing placed.
 */
struct TWINARCHITECT_API FTAAiModelRunner
{
	static void Run(UWorld* World, const FString& Prompt, const TArray<FTAAttachment>& Attachments, const FTAGeoPoint& Site,
		TFunction<void(const FTAAiModelOutcome&)> OnDone);

	/** The prompt for the single retry: the original wish plus what was wrong with the reply. */
	static FString MakeRetryPrompt(const FString& Prompt, const FString& Error);

	/** The message shown after a run ("Built 5 objects (1 custom model, 4 templates)" / the reason it failed). */
	static FString DescribeOutcome(const FTAAiModelOutcome& Outcome);
};
