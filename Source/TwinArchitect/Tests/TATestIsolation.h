#pragma once

#include "CoreMinimal.h"
#include "Core/TASecretStore.h"
#include "Core/TASettingsSubsystem.h"
#include "HAL/FileManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"

/**
 * Redirects secrets.bin and TwinArchitectUser.ini to throw-away files for the life of one test.
 * Before this existed a test that set and cleared a Claude key wiped the real key out of Saved/Secure/secrets.bin.
 * Create one at the top of any test that touches secrets or saves settings, before NewObject<UGameInstance>().
 * The redirected secrets file also skips the .env bootstrap, so the store starts empty.
 */
struct FTATestIsolation
{
	FString SecretsPath;
	FString IniPath;

	FTATestIsolation()
	{
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("Tests") / TEXT("Isolated");
		const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		SecretsPath = Dir / (Id + TEXT(".secrets.bin"));
		IniPath = Dir / (Id + TEXT(".user.ini"));
		UTASecretStore::SetSecretsFilePathOverride(SecretsPath);
		UTASettingsSubsystem::SetUserIniPathOverride(IniPath);
	}

	~FTATestIsolation()
	{
		UTASecretStore::SetSecretsFilePathOverride(FString());
		UTASettingsSubsystem::SetUserIniPathOverride(FString());
		IFileManager::Get().Delete(*SecretsPath, false, true, true);
		IFileManager::Get().Delete(*IniPath, false, true, true);
	}

	/**
	 * A restart is "a new GameInstance reading the same files". Neither store keeps a cache between
	 * instances (the ini is read through its own FConfigFile, the secrets from secrets.bin), so there
	 * is nothing to drop here; the call stays so tests read like the real sequence.
	 */
	void SimulateRestart() const {}

	/** Deletes the settings ini so the next start behaves like a first run. Secrets are kept. */
	void ForgetSettings() const
	{
		IFileManager::Get().Delete(*IniPath, false, true, true);
	}
};
