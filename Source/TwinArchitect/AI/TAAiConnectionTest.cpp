#include "AI/TAAiConnectionTest.h"
#include "AI/TAAppGateway.h"
#include "AI/TAMailSocketProvider.h"
#include "Core/TALog.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"

FTAConnectionRequest FTAAiConnectionTest::MakeRequest(ETAAiProvider Provider, const FString& ApiKeyOrToken, const FTASettingsData& Settings)
{
	FTAConnectionRequest Out;
	const FString Key = ApiKeyOrToken.TrimStartAndEnd();

	switch (Provider)
	{
	case ETAAiProvider::ClaudeApi:
		if (Key.IsEmpty())
		{
			Out.Error = TEXT("Enter the Claude API key first");
			return Out;
		}
		Out.Url = TEXT("https://api.anthropic.com/v1/models");
		Out.Headers.Add(TEXT("x-api-key"), Key);
		Out.Headers.Add(TEXT("anthropic-version"), TEXT("2026-10-21"));
		return Out;

	case ETAAiProvider::OpenAiApi:
		if (Key.IsEmpty())
		{
			Out.Error = TEXT("Enter the OpenAI API key first");
			return Out;
		}
		Out.Url = TEXT("https://api.openai.com/v1/models");
		Out.Headers.Add(TEXT("Authorization"), FString::Printf(TEXT("Bearer %s"), *Key));
		return Out;

	case ETAAiProvider::MailSocket:
	{
		// App gateway (APP_GATEWAY_GUIDE.md section 2): the test opens the WebSocket and sends APP_AUTH; nothing else is sent.
		const FString Url = Settings.MailSocketWsUrl.TrimStartAndEnd();
		if (Url.IsEmpty())
		{
			Out.Error = TEXT("Enter the MailSocket WebSocket URL first");
			return Out;
		}
		if (!Url.StartsWith(TEXT("ws://"), ESearchCase::IgnoreCase) && !Url.StartsWith(TEXT("wss://"), ESearchCase::IgnoreCase))
		{
			Out.Error = TEXT("The MailSocket WebSocket URL must start with ws:// or wss://");
			return Out;
		}
		// Plain ws:// is only allowed for this machine (ARCHITECTURE section 5.2).
		if (!FTAMailSocketProvider::IsUrlAllowed(Url))
		{
			Out.Error = TEXT("MailSocket URL must be wss:// unless it is localhost or 127.0.0.1");
			return Out;
		}
		if (!UTAAppGatewaySubsystem::IsValidAppName(Settings.MailSocketApp.TrimStartAndEnd()))
		{
			Out.Error = TEXT("Enter the MailSocket app name from the dashboard's Apps tab (lowercase letters, digits, - and _)");
			return Out;
		}
		if (Key.IsEmpty())
		{
			Out.Error = TEXT("Enter the MailSocket app token first");
			return Out;
		}
		Out.Url = Url;
		return Out;
	}

	default:
		Out.Error = TEXT("No AI provider selected");
		return Out;
	}
}

FString FTAAiConnectionTest::Interpret(ETAAiProvider Provider, int32 HttpCode, bool bConnected)
{
	const TCHAR* Name = Provider == ETAAiProvider::OpenAiApi ? TEXT("OpenAI API")
		: Provider == ETAAiProvider::MailSocket ? TEXT("MailSocket") : TEXT("Claude API");

	if (!bConnected || HttpCode == 0)
	{
		return FString::Printf(TEXT("%s did not answer. Check the internet connection or the address."), Name);
	}
	if (IsSuccess(HttpCode, bConnected))
	{
		return Provider == ETAAiProvider::MailSocket
			? FString(TEXT("MailSocket connected"))
			: FString::Printf(TEXT("%s key accepted"), Name);
	}
	if (HttpCode == 401 || HttpCode == 403)
	{
		return FString::Printf(TEXT("%s key rejected (HTTP %d)"), Name, HttpCode);
	}
	if (HttpCode == 429)
	{
		return FString::Printf(TEXT("%s reached, but the rate limit is hit (HTTP 429)"), Name);
	}
	return FString::Printf(TEXT("%s answered HTTP %d"), Name, HttpCode);
}

void FTAAiConnectionTest::Run(ETAAiProvider Provider, const FString& ApiKeyOrToken, const FTASettingsData& Settings,
	TFunction<void(bool bOk, const FString& Message)> OnDone)
{
	const FTAConnectionRequest Req = MakeRequest(Provider, ApiKeyOrToken, Settings);
	if (!Req.IsValid())
	{
		if (OnDone) { OnDone(false, Req.Error); }
		return;
	}
	if (Provider == ETAAiProvider::MailSocket)
	{
		UTAAppGatewaySubsystem::ProbeAuth(Req.Url, Settings.MailSocketApp.TrimStartAndEnd(), ApiKeyOrToken.TrimStartAndEnd(), TimeoutSeconds, MoveTemp(OnDone));
		return;
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Http = FHttpModule::Get().CreateRequest();
	Http->SetVerb(TEXT("GET"));
	Http->SetURL(Req.Url);
	for (const TPair<FString, FString>& H : Req.Headers)
	{
		Http->SetHeader(H.Key, H.Value);
	}
	Http->SetTimeout(TimeoutSeconds);
	Http->OnProcessRequestComplete().BindLambda([Provider, OnDone](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		const int32 Code = (bConnected && Response.IsValid()) ? Response->GetResponseCode() : 0;
		// Only the status code is logged: no URL with a key, no headers, no body.
		UE_LOG(LogTwinArchitect, Log, TEXT("AI connection test [%d] -> HTTP %d"), static_cast<int32>(Provider), Code);
		if (OnDone) { OnDone(IsSuccess(Code, bConnected), Interpret(Provider, Code, bConnected)); }
	});
	if (!Http->ProcessRequest())
	{
		if (OnDone) { OnDone(false, TEXT("Could not start the request")); }
	}
}
