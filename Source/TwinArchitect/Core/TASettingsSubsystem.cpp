#include "Core/TASettingsSubsystem.h"
#include "Core/TALog.h"
#include "Core/TASecretStore.h"
#include "HAL/FileManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"

namespace
{
	const TCHAR* SettingsSection = TEXT("TwinArchitect.UserSettings");

	/** Set by tests only: keeps a test's saves out of the user's real TwinArchitectUser.ini. */
	FString GUserIniPathOverride;
}

void UTASettingsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	LoadSettings();

	// BT-58: an install that predates the provider dropdown has no saved choice. Pick the provider
	// that was already working (so nobody's setup silently stops), and save it so it stays put.
	if (!bAiProviderStored)
	{
		const UTASecretStore* Secrets = Cast<UTASecretStore>(Collection.InitializeDependency(UTASecretStore::StaticClass()));
		const bool bMailSocketReady = Secrets && Secrets->Has(ETASecretId::MailSocketToken) && !Settings.MailSocketWsUrl.IsEmpty() && !Settings.MailSocketApp.IsEmpty();
		Settings.AiProvider = InferProvider(
			Secrets && Secrets->Has(ETASecretId::ClaudeApiKey),
			Secrets && Secrets->Has(ETASecretId::OpenAiApiKey),
			bMailSocketReady);
		bAiProviderStored = true;
		UE_LOG(LogTwinArchitect, Log, TEXT("TASettingsSubsystem: no saved AI provider, using %s"), *AiProviderToIni(Settings.AiProvider));

		// Automation tests start many game instances. Unless a test redirected the ini (FTATestIsolation),
		// they must not write the user's real settings file as a side effect of starting up.
		const bool bWouldTouchRealIniFromATest = GIsAutomationTesting && GUserIniPathOverride.IsEmpty();
		if (!bWouldTouchRealIniFromATest)
		{
			SaveSettings();
		}
	}
}

void UTASettingsSubsystem::SetUserIniPathOverride(const FString& Path)
{
	GUserIniPathOverride = Path;
}

FString UTASettingsSubsystem::GetUserIniPath()
{
	if (!GUserIniPathOverride.IsEmpty())
	{
		return GUserIniPathOverride;
	}
	return FPaths::ProjectSavedDir() / TEXT("Config") / TEXT("TwinArchitectUser.ini");
}

FString UTASettingsSubsystem::AiProviderToIni(ETAAiProvider Provider)
{
	switch (Provider)
	{
	case ETAAiProvider::OpenAiApi: return TEXT("OpenAI");
	case ETAAiProvider::MailSocket: return TEXT("MailSocket");
	case ETAAiProvider::None: return TEXT("None");
	default: return TEXT("Claude");
	}
}

ETAAiProvider UTASettingsSubsystem::AiProviderFromIni(const FString& Text, ETAAiProvider Fallback)
{
	for (ETAAiProvider P : { ETAAiProvider::ClaudeApi, ETAAiProvider::OpenAiApi, ETAAiProvider::MailSocket, ETAAiProvider::None })
	{
		if (Text.TrimStartAndEnd().Equals(AiProviderToIni(P), ESearchCase::IgnoreCase))
		{
			return P;
		}
	}
	return Fallback;
}

FString UTASettingsSubsystem::AiProviderLabel(ETAAiProvider Provider)
{
	switch (Provider)
	{
	case ETAAiProvider::OpenAiApi: return TEXT("OpenAI API");
	case ETAAiProvider::MailSocket: return TEXT("MailSocket (agent)");
	case ETAAiProvider::None: return TEXT("None (static twin only)");
	default: return TEXT("Claude API");
	}
}

FString UTASettingsSubsystem::CityLayerKindToIni(ETACityLayerKind Kind)
{
	switch (Kind)
	{
	case ETACityLayerKind::GooglePhotorealistic: return TEXT("Google");
	case ETACityLayerKind::Tiles3D: return TEXT("Tiles3D");
	case ETACityLayerKind::SceneLayer: return TEXT("SceneLayer");
	case ETACityLayerKind::IntegratedMesh: return TEXT("IntegratedMesh");
	default: return TEXT("None");
	}
}

ETACityLayerKind UTASettingsSubsystem::CityLayerKindFromIni(const FString& Text, ETACityLayerKind Fallback)
{
	for (ETACityLayerKind K : { ETACityLayerKind::None, ETACityLayerKind::GooglePhotorealistic, ETACityLayerKind::Tiles3D,
		ETACityLayerKind::SceneLayer, ETACityLayerKind::IntegratedMesh })
	{
		if (Text.TrimStartAndEnd().Equals(CityLayerKindToIni(K), ESearchCase::IgnoreCase))
		{
			return K;
		}
	}
	return Fallback;
}

FString UTASettingsSubsystem::CityLayerKindLabel(ETACityLayerKind Kind)
{
	switch (Kind)
	{
	case ETACityLayerKind::GooglePhotorealistic: return TEXT("Google Photorealistic 3D Tiles");
	case ETACityLayerKind::Tiles3D: return TEXT("3D Tiles (URL)");
	case ETACityLayerKind::SceneLayer: return TEXT("Esri scene layer (URL)");
	case ETACityLayerKind::IntegratedMesh: return TEXT("Esri integrated mesh (URL)");
	default: return TEXT("None (OpenStreetMap buildings only)");
	}
}

bool UTASettingsSubsystem::CityLayerNeedsUrl(ETACityLayerKind Kind)
{
	return Kind == ETACityLayerKind::Tiles3D || Kind == ETACityLayerKind::SceneLayer || Kind == ETACityLayerKind::IntegratedMesh;
}

FString UTASettingsSubsystem::ResolveCityLayerUrl(const FTASettingsData& Data)
{
	switch (Data.CityLayerKind)
	{
	case ETACityLayerKind::GooglePhotorealistic:
		return GetGoogleTilesUrl();
	case ETACityLayerKind::None:
		return FString();
	default:
		return Data.CityLayerUrl.TrimStartAndEnd();
	}
}

bool UTASettingsSubsystem::ValidateCityLayerUrl(ETACityLayerKind Kind, const FString& Url, FString& OutError)
{
	if (!CityLayerNeedsUrl(Kind))
	{
		return true; // None and Google have no user URL
	}
	const FString Trimmed = Url.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		OutError = TEXT("Enter the URL of the 3D layer, or pick None.");
		return false;
	}
	if (!Trimmed.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase))
	{
		OutError = TEXT("The 3D layer URL must start with https://");
		return false;
	}
	if (Trimmed.Len() > 2048)
	{
		OutError = TEXT("The 3D layer URL is too long.");
		return false;
	}
	for (const TCHAR C : Trimmed)
	{
		if (C <= TEXT(' ') || C == 127)
		{
			OutError = TEXT("The 3D layer URL must not contain spaces or control characters.");
			return false;
		}
	}
	// A key pasted into the URL would be saved in plain text (Saved/Config): refuse and say where it goes.
	const FString Lower = Trimmed.ToLower();
	for (const TCHAR* Param : { TEXT("key="), TEXT("token="), TEXT("apikey="), TEXT("api_key="), TEXT("access_token="), TEXT("signature=") })
	{
		if (Lower.Contains(FString::Printf(TEXT("?%s"), Param)) || Lower.Contains(FString::Printf(TEXT("&%s"), Param)))
		{
			OutError = TEXT("Leave the key out of the URL: type it in the key field, where it is stored encrypted.");
			return false;
		}
	}
	return true;
}

ETAAiProvider UTASettingsSubsystem::InferProvider(bool bHasClaudeKey, bool bHasOpenAiKey, bool bMailSocketReady)
{
	if (bHasClaudeKey) { return ETAAiProvider::ClaudeApi; }
	if (bHasOpenAiKey) { return ETAAiProvider::OpenAiApi; }
	if (bMailSocketReady) { return ETAAiProvider::MailSocket; }
	return ETAAiProvider::ClaudeApi;
}

void UTASettingsSubsystem::UpdateSettings(const FTASettingsData& NewSettings, bool bPersist)
{
	Settings = NewSettings;
	bAiProviderStored = true;
	if (bPersist)
	{
		SaveSettings();
	}
	OnSettingsChanged.Broadcast();
}

// The ini is read and written through a private FConfigFile, never through GConfig. GConfig marks any file it
// loads on demand as NoSave and skips writing it, which left Saved/Config/TwinArchitectUser.ini at 0 bytes
// (settings silently not persisted). A standalone FConfigFile has no such rule and no cache to go stale.
void UTASettingsSubsystem::LoadSettings()
{
	const FString IniPath = GetUserIniPath();
	if (!FPaths::FileExists(IniPath))
	{
		return;
	}

	FConfigFile Ini;
	Ini.Read(IniPath);

	FString ProviderText;
	if (Ini.GetString(SettingsSection, TEXT("AiProvider"), ProviderText) && !ProviderText.IsEmpty())
	{
		Settings.AiProvider = AiProviderFromIni(ProviderText, Settings.AiProvider);
		bAiProviderStored = true;
	}
	Ini.GetString(SettingsSection, TEXT("ClaudeModel"), Settings.ClaudeModel);
	Ini.GetString(SettingsSection, TEXT("ClaudeEffort"), Settings.ClaudeEffort);
	Ini.GetString(SettingsSection, TEXT("OpenAiModel"), Settings.OpenAiModel);
	Ini.GetString(SettingsSection, TEXT("MailSocketWsUrl"), Settings.MailSocketWsUrl);
	Ini.GetString(SettingsSection, TEXT("MailSocketApp"), Settings.MailSocketApp);
	Ini.GetInt(SettingsSection, TEXT("MailSocketTimeoutSec"), Settings.MailSocketTimeoutSec);
	Ini.GetString(SettingsSection, TEXT("GraphicsPreset"), Settings.GraphicsPreset);
	Ini.GetString(SettingsSection, TEXT("Units"), Settings.Units);
	Ini.GetString(SettingsSection, TEXT("BuildingHighlightSource"), Settings.BuildingHighlightSource);
	FString CityKindText;
	if (Ini.GetString(SettingsSection, TEXT("CityLayerKind"), CityKindText))
	{
		Settings.CityLayerKind = CityLayerKindFromIni(CityKindText, Settings.CityLayerKind);
	}
	Ini.GetString(SettingsSection, TEXT("CityLayerUrl"), Settings.CityLayerUrl);
}

void UTASettingsSubsystem::SaveSettings()
{
	const FString IniPath = GetUserIniPath();
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(IniPath), true);

	// Start from what is on disk so a section somebody else added is kept.
	FConfigFile Ini;
	if (FPaths::FileExists(IniPath))
	{
		Ini.Read(IniPath);
	}
	Ini.SetString(SettingsSection, TEXT("AiProvider"), *AiProviderToIni(Settings.AiProvider));
	Ini.SetString(SettingsSection, TEXT("ClaudeModel"), *Settings.ClaudeModel);
	Ini.SetString(SettingsSection, TEXT("ClaudeEffort"), *Settings.ClaudeEffort);
	Ini.SetString(SettingsSection, TEXT("OpenAiModel"), *Settings.OpenAiModel);
	Ini.SetString(SettingsSection, TEXT("MailSocketWsUrl"), *Settings.MailSocketWsUrl);
	Ini.SetString(SettingsSection, TEXT("MailSocketApp"), *Settings.MailSocketApp);
	Ini.SetInt64(SettingsSection, TEXT("MailSocketTimeoutSec"), Settings.MailSocketTimeoutSec);
	Ini.SetString(SettingsSection, TEXT("GraphicsPreset"), *Settings.GraphicsPreset);
	Ini.SetString(SettingsSection, TEXT("Units"), *Settings.Units);
	Ini.SetString(SettingsSection, TEXT("BuildingHighlightSource"), *Settings.BuildingHighlightSource);
	Ini.SetString(SettingsSection, TEXT("CityLayerKind"), *CityLayerKindToIni(Settings.CityLayerKind));
	Ini.SetString(SettingsSection, TEXT("CityLayerUrl"), *Settings.CityLayerUrl);
	if (!Ini.Write(IniPath))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("TASettingsSubsystem: could not write %s"), *IniPath);
	}
}
