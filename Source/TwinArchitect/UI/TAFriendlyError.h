#pragma once

#include "CoreMinimal.h"

/** What the one fix button on an error toast does. Only things the app can really do. */
enum class ETAToastFix : uint8
{
	None,
	OpenSettings,
	OpenLayers,
	OpenModels,
	OpenAiBuilder
};

/**
 * BT-139: turns what the code reports into what a person should read: a plain sentence (what happened, what to do), at most one fix
 * button, never a secret, a key or a full file path. Pure and tested. Messages that are already plain pass through unchanged (they
 * may still get a fix button); technical ones are rewritten; anything else that looks technical becomes a generic sentence. The
 * original text goes to the log only (redacted), never to the screen.
 */
struct TWINARCHITECT_API FTAFriendlyError
{
	FString Text;
	FString FixLabel;
	ETAToastFix Fix = ETAToastFix::None;
	/** True when Text is not the (redacted) original. */
	bool bRewritten = false;

	/** Warnings and errors only: Info and Success pass through untouched (isError = false is for those; the toast subsystem decides). */
	static FTAFriendlyError Translate(const FString& Raw, bool bIsError);
	/** Removes keys / tokens / bearer strings and absolute file paths. */
	static FString Redact(const FString& Raw);
	/** The rewritten texts and fix labels, for the tests to check against the jargon list. */
	static TArray<FString> AllRewrittenTexts();
};
