#pragma once

#include "CoreMinimal.h"
#include "Core/TASettingsSubsystem.h"

/** What the "Test connection" button contacts: an HTTP GET (Claude, OpenAI) or the MailSocket app-gateway WebSocket. */
struct TWINARCHITECT_API FTAConnectionRequest
{
	/** HTTP URL, or the MailSocket WebSocket URL (no headers: the app token goes in the APP_AUTH frame). */
	FString Url;
	TMap<FString, FString> Headers;
	/** Non-empty when the test cannot run (key missing, URL refused). Shown to the user as is; never contains a secret. */
	FString Error;

	bool IsValid() const { return Error.IsEmpty() && !Url.IsEmpty(); }
};

/**
 * BT-58: Settings > AI "Test connection". Each provider gets one cheap authenticated GET:
 *   Claude  GET https://api.anthropic.com/v1/models   (x-api-key)
 *   OpenAI  GET https://api.openai.com/v1/models      (Authorization: Bearer)
 *   MailSocket  WebSocket APP_AUTH {app, token} -> APP_AUTH_OK   (APP_GATEWAY_GUIDE.md section 2)
 * A key is sent only to its own service, never logged and never shown in the result text.
 * MakeRequest / Interpret are pure so they can be unit-tested without a network.
 */
class TWINARCHITECT_API FTAAiConnectionTest
{
public:
	/** ApiKeyOrToken is the typed value, or the stored secret when the box was left empty. */
	static FTAConnectionRequest MakeRequest(ETAAiProvider Provider, const FString& ApiKeyOrToken, const FTASettingsData& Settings);

	/** HttpCode 0 = no answer (offline / timeout). Returns the one-line result for the dialog. */
	static FString Interpret(ETAAiProvider Provider, int32 HttpCode, bool bConnected);
	static bool IsSuccess(int32 HttpCode, bool bConnected) { return bConnected && HttpCode >= 200 && HttpCode < 300; }

	/** Sends the request on the game thread's HTTP module. OnDone runs on the game thread exactly once. */
	static void Run(ETAAiProvider Provider, const FString& ApiKeyOrToken, const FTASettingsData& Settings,
		TFunction<void(bool bOk, const FString& Message)> OnDone);

	static constexpr float TimeoutSeconds = 10.f;
};
