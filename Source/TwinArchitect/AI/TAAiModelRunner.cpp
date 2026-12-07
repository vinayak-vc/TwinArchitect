#include "AI/TAAiModelRunner.h"
#include "AI/TAProviderChain.h"
#include "Core/TALog.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

namespace TAAiModelRunnerPrivate
{
	static void Finish(const TFunction<void(const FTAAiModelOutcome&)>& OnDone, const FTAAiModelOutcome& Outcome)
	{
		if (OnDone)
		{
			OnDone(Outcome);
		}
	}

	/** The template fallback: the bundled models a prompt names. */
	static void BuildFromTemplates(UWorld* World, const FString& Prompt, const FTAGeoPoint& Site, const FString& Reason, int32 Attempts,
		const TFunction<void(const FTAAiModelOutcome&)>& OnDone)
	{
		FTAAiModelOutcome Out;
		Out.Attempts = Attempts;
		Out.FallbackReason = Reason;
		Out.Scene = FTAModelSpecs::GuessSceneFromPrompt(Prompt);
		if (Out.Scene.Items.Num() == 0)
		{
			Out.Error = FString::Printf(TEXT("%s, and the prompt names nothing I can build without it. Try a word like %s."),
				Reason.IsEmpty() ? TEXT("No AI answered") : *Reason, *FString::Join(FTAModelSpecs::GetTemplateKeywords(), TEXT(", ")));
			Finish(OnDone, Out);
			return;
		}
		Out.Build = FTAModelSceneBuilder::Build(World, Out.Scene, Site);
		Out.bOk = Out.Build.bOk;
		Out.Error = Out.Build.Error;
		Finish(OnDone, Out);
	}

	static void Attempt(TWeakObjectPtr<UWorld> WeakWorld, FString Prompt, TArray<FTAAttachment> Attachments, FTAGeoPoint Site, int32 AttemptIndex,
		FString LastError, TFunction<void(const FTAAiModelOutcome&)> OnDone)
	{
		UWorld* World = WeakWorld.Get();
		UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
		UTAProviderChain* Chain = GI ? GI->GetSubsystem<UTAProviderChain>() : nullptr;
		if (!Chain)
		{
			FTAAiModelOutcome Out;
			Out.Error = TEXT("The AI service is not available.");
			Finish(OnDone, Out);
			return;
		}

		FTABuildRequest Request;
		Request.Kind = ETABuildKind::Model;
		Request.Prompt = AttemptIndex == 0 ? Prompt : FTAAiModelRunner::MakeRetryPrompt(Prompt, LastError);
		Request.SystemPromptOverride = FTAModelSpecs::GetSystemPrompt();
		Request.Attachments = Attachments;
		Request.Site = Site;

		Chain->Build(Request, [WeakWorld, Prompt, Attachments, Site, AttemptIndex, OnDone](const FTABuildResult& Result)
		{
			UWorld* W = WeakWorld.Get();
			if (!W)
			{
				return; // the world went away (PIE stopped): nothing to build into
			}
			if (Result.Status == ETABuildResultStatus::Cancelled)
			{
				FTAAiModelOutcome Out;
				Out.bCancelled = true;
				Out.Attempts = AttemptIndex + 1;
				Out.Error = TEXT("Cancelled.");
				Finish(OnDone, Out);
				return;
			}
			if (Result.RawText.IsEmpty())
			{
				// Nothing from an AI (not configured, failed, refused, or the static fallback): templates.
				FString Why = Result.Reason;
				if (Result.Status == ETABuildResultStatus::Success && Result.Source != ETASpecSource::StaticFallback)
				{
					Why = TEXT("The AI sent an empty answer");
				}
				else if (Why.Contains(TEXT("18-storey")))
				{
					Why = TEXT("No AI selected"); // the tower wording of the status line does not fit a model request
				}
				BuildFromTemplates(W, Prompt, Site, Why, AttemptIndex + 1, OnDone);
				return;
			}

			const FTASceneParseResult Parsed = FTAModelSpecs::Parse(Result.RawText);
			FTAAiModelOutcome Out;
			Out.Attempts = AttemptIndex + 1;
			FString Problem;
			if (Parsed.bOk)
			{
				Out.Scene = Parsed.Scene;
				Out.Build = FTAModelSceneBuilder::Build(W, Parsed.Scene, Site);
				if (Out.Build.bOk)
				{
					Out.bOk = true;
					Out.bUsedAi = true;
					Out.Build.Warnings.Append(Parsed.Warnings);
					Finish(OnDone, Out);
					return;
				}
				Problem = Out.Build.Error;
			}
			else
			{
				Problem = Parsed.Error;
			}

			UE_LOG(LogTwinArchitect, Log, TEXT("AI model reply rejected (attempt %d): %s"), AttemptIndex + 1, *Problem);
			if (AttemptIndex == 0)
			{
				Attempt(WeakWorld, Prompt, Attachments, Site, 1, Problem, OnDone); // the single retry, with the error text
				return;
			}
			BuildFromTemplates(W, Prompt, Site, FString::Printf(TEXT("The AI's answer was rejected (%s)"), *Problem), AttemptIndex + 1, OnDone);
		});
	}
}

void FTAAiModelRunner::Run(UWorld* World, const FString& Prompt, const TArray<FTAAttachment>& Attachments, const FTAGeoPoint& Site,
	TFunction<void(const FTAAiModelOutcome&)> OnDone)
{
	if (!World)
	{
		FTAAiModelOutcome Out;
		Out.Error = TEXT("No world.");
		TAAiModelRunnerPrivate::Finish(OnDone, Out);
		return;
	}
	if (Prompt.TrimStartAndEnd().IsEmpty())
	{
		FTAAiModelOutcome Out;
		Out.Error = TEXT("Describe what to build first.");
		TAAiModelRunnerPrivate::Finish(OnDone, Out);
		return;
	}
	TAAiModelRunnerPrivate::Attempt(World, Prompt, Attachments, Site, 0, FString(), MoveTemp(OnDone));
}

FString FTAAiModelRunner::MakeRetryPrompt(const FString& Prompt, const FString& Error)
{
	return FString::Printf(TEXT("%s\n\nYour previous reply could not be used: %s\nReply again with ONE corrected JSON object, nothing else."), *Prompt, *Error);
}

FString FTAAiModelRunner::DescribeOutcome(const FTAAiModelOutcome& Outcome)
{
	if (Outcome.bCancelled)
	{
		return TEXT("Cancelled.");
	}
	if (!Outcome.bOk)
	{
		return Outcome.Error.IsEmpty() ? FString(TEXT("Nothing was built.")) : Outcome.Error;
	}
	const int32 N = Outcome.Build.Placed.Num();
	FString Text = FString::Printf(TEXT("Built %d object%s (%d custom model%s, %d template%s)"), N, N == 1 ? TEXT("") : TEXT("s"), Outcome.Build.ModelsGenerated,
		Outcome.Build.ModelsGenerated == 1 ? TEXT("") : TEXT("s"), Outcome.Build.TemplatesUsed, Outcome.Build.TemplatesUsed == 1 ? TEXT("") : TEXT("s"));
	if (!Outcome.bUsedAi && !Outcome.FallbackReason.IsEmpty())
	{
		Text += FString::Printf(TEXT(" - %s, so the bundled templates were used"), *Outcome.FallbackReason);
	}
	return Text + TEXT(".");
}
