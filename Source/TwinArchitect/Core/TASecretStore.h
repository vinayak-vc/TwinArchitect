#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "TASecretStore.generated.h"

UENUM(BlueprintType)
enum class ETASecretId : uint8
{
	ClaudeApiKey,
	MailSocketToken,
	ArcGisApiKey,
	OpenAiApiKey,
	/** The optional 3D city layer's key: a Google Maps Platform key, or an ArcGIS token for an Esri layer. */
	CityLayerKey
};

/**
 * Stores API keys and tokens encrypted with Windows DPAPI (current-user scope)
 * in Saved/Secure/secrets.bin, with one-time .env dev bootstrap.
 */
UCLASS()
class TWINARCHITECT_API UTASecretStore : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Secrets")
	FString Get(ETASecretId Id) const;

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Secrets")
	void Set(ETASecretId Id, const FString& Value);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Secrets")
	void Clear(ETASecretId Id);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Secrets")
	bool Has(ETASecretId Id) const;

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Secrets")
	FString Mask(ETASecretId Id) const;

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Secrets")
	bool IsMailSocketTokenDefault() const;

	// Pure helpers (public for unit testing)
	static FString MaskString(const FString& Secret);
	static TMap<FString, FString> ParseEnvContent(const FString& EnvText);
	/** The variable names in the project .env file that fill a secret (first name wins). MAILBOX_API_KEY is accepted for the MailSocket token. */
	static TArray<FString> GetEnvNamesFor(ETASecretId Id);
	static bool ProtectBytes(const TArray<uint8>& PlainBytes, TArray<uint8>& OutEncrypted);
	static bool UnprotectBytes(const TArray<uint8>& EncryptedBytes, TArray<uint8>& OutPlain);
	static FString GetSecretsFilePath();
	/** Tests only: use this file instead of Saved/Secure/secrets.bin. Pass an empty string to go back to the real one. */
	static void SetSecretsFilePathOverride(const FString& Path);

private:
	void LoadFromDisk();
	void SaveToDisk() const;
	void BootstrapFromDotEnv();

	static FString SecretKeyName(ETASecretId Id);

	TMap<ETASecretId, FString> Secrets;
};
