#include "UI/TAFriendlyError.h"
#include "Internationalization/Regex.h"

namespace TAFriendlyPrivate
{
	struct FRule
	{
		TArray<FString> Any;       // the rule applies when the text contains any of these (case-insensitive)
		const TCHAR* Rewrite;      // the plain sentence; null = keep the (redacted) original
		ETAToastFix Fix;
		const TCHAR* FixLabel;
	};

	static const TArray<FRule>& Rules()
	{
		static const TArray<FRule> R = {
			// The AI answered, but not in a way the app can use.
			{ { TEXT("Invalid JSON response"), TEXT("Missing choices"), TEXT("Missing content"), TEXT("Missing message"), TEXT("Invalid choice object"), TEXT("stream error"), TEXT("holds no JSON"), TEXT("reply is empty") },
				TEXT("The AI sent an answer the app could not use. Try again, or choose another AI in Settings."), ETAToastFix::OpenSettings, TEXT("Open Settings") },
			// The key was refused.
			{ { TEXT("HTTP 401"), TEXT("HTTP 403"), TEXT("Unauthorized"), TEXT("invalid_api_key"), TEXT("authentication_error"), TEXT("invalid x-api-key") },
				TEXT("The AI service did not accept your key. Check the key in Settings."), ETAToastFix::OpenSettings, TEXT("Open Settings") },
			{ { TEXT("HTTP 429"), TEXT("rate limit"), TEXT("rate_limit") },
				TEXT("The AI service is busy right now. Wait a minute, then try again."), ETAToastFix::None, TEXT("") },
			{ { TEXT("HTTP 500"), TEXT("HTTP 502"), TEXT("HTTP 503"), TEXT("HTTP 529"), TEXT("overloaded") },
				TEXT("The AI service is having trouble. Try again in a few minutes."), ETAToastFix::None, TEXT("") },
			{ { TEXT("timed out"), TEXT("timeout") },
				TEXT("That took too long. Check your connection and try again."), ETAToastFix::None, TEXT("") },
			// The map.
			{ { TEXT("map is not ready"), TEXT("map not ready"), TEXT("spatial reference"), TEXT("ArcGIS map") },
				TEXT("The map is still loading. Wait a moment, then try again."), ETAToastFix::None, TEXT("") },
			// Saving.
			{ { TEXT("Could not write"), TEXT("Failed to save"), TEXT("could not be saved"), TEXT("Failed to write") },
				TEXT("The file could not be saved. Check that the disk has free space and that the folder is not read-only."), ETAToastFix::None, TEXT("") },
			// Already-plain messages that deserve a fix button.
			{ { TEXT("API key"), TEXT("No AI provider"), TEXT("MailSocket URL"), TEXT("MailSocket WebSocket"), TEXT("MailSocket app"), TEXT("Settings") },
				nullptr, ETAToastFix::OpenSettings, TEXT("Open Settings") },
			{ { TEXT("GeoJSON"), TEXT("road lines"), TEXT("roads file") },
				nullptr, ETAToastFix::OpenLayers, TEXT("Open Layers") },
			{ { TEXT("glTF"), TEXT(".glb"), TEXT("model library") },
				nullptr, ETAToastFix::OpenModels, TEXT("Open My 3D models") },
			{ { TEXT("Describe what to build") },
				nullptr, ETAToastFix::OpenAiBuilder, TEXT("Open the builder") },
		};
		return R;
	}

	static const TCHAR* GenericText() { return TEXT("Something went wrong. Try again; if it keeps happening, the details are in the log file."); }

	static bool LooksTechnical(const FString& S)
	{
		static const TCHAR* Marks[] = { TEXT("Exception"), TEXT("EXCEPTION"), TEXT("nullptr"), TEXT("0x"), TEXT("::"), TEXT("HRESULT"), TEXT("Failed to"), TEXT("failed with"), TEXT("Assertion"), TEXT("stack") };
		for (const TCHAR* M : Marks) { if (S.Contains(M, ESearchCase::CaseSensitive)) { return true; } }
		return false;
	}
}

FString FTAFriendlyError::Redact(const FString& Raw)
{
	FString S = Raw;
	auto Replace = [&S](const TCHAR* Pattern, const TCHAR* With)
	{
		FRegexPattern P(Pattern);
		FRegexMatcher M(P, S);
		FString Out;
		int32 Last = 0;
		while (M.FindNext())
		{
			Out += S.Mid(Last, M.GetMatchBeginning() - Last);
			Out += With;
			Last = M.GetMatchEnding();
		}
		Out += S.Mid(Last);
		S = Out;
	};
	Replace(TEXT("(?i)bearer\\s+[A-Za-z0-9._~+/=-]+"), TEXT("[hidden]"));
	Replace(TEXT("(?i)(api[-_ ]?key|token|secret|password|key)=[^\\s&\"']+"), TEXT("[hidden]"));
	Replace(TEXT("sk-[A-Za-z0-9_-]{12,}"), TEXT("[hidden]"));
	Replace(TEXT("[A-Za-z0-9+/_=-]{40,}"), TEXT("[hidden]"));                       // a long key-like string
	// A path that ends in a file name (spaces allowed, so a user name like "Some Name" does not leak), then any other drive path to the end of the line.
	Replace(TEXT("[A-Za-z]:[\\\\/][^\"'<>|\\r\\n]*?\\.[A-Za-z0-9]{1,5}(?![A-Za-z0-9])"), TEXT("the file"));
	Replace(TEXT("[A-Za-z]:[\\\\/][^\"'<>|\\r\\n]*"), TEXT("the file"));
	Replace(TEXT("(?<![A-Za-z0-9])/(?:Users|home|var|tmp|etc)/[^\\s\"'<>|]*"), TEXT("the file")); // /Users/... on other systems
	return S;
}

FTAFriendlyError FTAFriendlyError::Translate(const FString& Raw, bool bIsError)
{
	using namespace TAFriendlyPrivate;
	FTAFriendlyError Out;
	const FString Clean = Redact(Raw);
	Out.Text = Clean;
	Out.bRewritten = !Clean.Equals(Raw);
	for (const FRule& Rule : Rules())
	{
		bool bHit = false;
		for (const FString& Key : Rule.Any) { if (Raw.Contains(Key, ESearchCase::IgnoreCase)) { bHit = true; break; } }
		if (!bHit) { continue; }
		if (Rule.Rewrite) { Out.Text = Rule.Rewrite; Out.bRewritten = true; }
		Out.Fix = Rule.Fix;
		Out.FixLabel = Rule.FixLabel;
		return Out;
	}
	if (bIsError && LooksTechnical(Raw))
	{
		Out.Text = GenericText();
		Out.bRewritten = true;
	}
	return Out;
}

TArray<FString> FTAFriendlyError::AllRewrittenTexts()
{
	using namespace TAFriendlyPrivate;
	TArray<FString> All = { GenericText() };
	for (const FRule& R : Rules())
	{
		if (R.Rewrite) { All.Add(R.Rewrite); }
		if (R.FixLabel && *R.FixLabel) { All.Add(R.FixLabel); }
	}
	return All;
}
