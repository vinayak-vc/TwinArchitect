#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "TASettingsSubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE(FTAOnSettingsChanged);

/**
 * BT-58: which AI provider answers AI Builder requests and chat. Chosen in Settings > AI.
 * Only the selected provider is tried; if it is not configured or fails, the builder falls back to the static twin.
 */
UENUM(BlueprintType)
enum class ETAAiProvider : uint8
{
	ClaudeApi,
	OpenAiApi,
	MailSocket,
	None
};

/**
 * An optional extra 3D city layer drawn on top of the base map (Settings > Map). Off by default: nothing is bundled and no
 * third-party service is contacted unless the user picks one and supplies their own key where the service needs one.
 */
UENUM(BlueprintType)
enum class ETACityLayerKind : uint8
{
	/** Only Esri's Open 3D Buildings (Overture and OpenStreetMap data, always on). */
	None,
	/** Google Photorealistic 3D Tiles: needs the user's own Google Maps Platform key; Google's terms and billing apply. */
	GooglePhotorealistic,
	/** Any OGC 3D Tiles tileset (tileset.json or .3tz) at a URL. */
	Tiles3D,
	/** An Esri 3D object scene layer (SceneServer URL). */
	SceneLayer,
	/** An Esri integrated mesh layer (photogrammetry SceneServer URL). */
	IntegratedMesh
};

USTRUCT(BlueprintType)
struct FTASettingsData
{
	GENERATED_BODY()

	/** BT-58: the selected AI provider (persisted as a word, never a secret). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Settings")
	ETAAiProvider AiProvider = ETAAiProvider::ClaudeApi;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Settings")
	FString ClaudeModel = TEXT("claude-opus-5-5");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Settings")
	FString ClaudeEffort = TEXT("medium");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Settings")
	FString OpenAiModel = TEXT("gpt-4o");

	/** MailSocket app gateway WebSocket (APP_GATEWAY_GUIDE.md section 2): the broker's agent port on this PC. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Settings")
	FString MailSocketWsUrl = TEXT("ws://127.0.0.1:8765");

	/** The app name created in the MailSocket dashboard (Apps tab). Its token lives in the secret store (MailSocketToken). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Settings")
	FString MailSocketApp = TEXT("twinarchitect");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Settings")
	int32 MailSocketTimeoutSec = 180;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Settings")
	FString GraphicsPreset = TEXT("High");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Settings")
	FString Units = TEXT("metres");

	/** The optional 3D city layer and, for the kinds that need one, its URL (never a key: keys live in the secret store). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Settings")
	ETACityLayerKind CityLayerKind = ETACityLayerKind::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Settings")
	FString CityLayerUrl;

	/** Where the hover / select highlight takes a building's shape from: "esri" (the real mesh of the map, any building) or "osm" (the OpenStreetMap footprints of the West Bay data). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Settings")
	FString BuildingHighlightSource = TEXT("esri");

	/** True for the Esri-mesh source (anything but "osm"). */
	bool UsesEsriMeshHighlight() const { return !BuildingHighlightSource.Equals(TEXT("osm"), ESearchCase::IgnoreCase); }
};

/**
 * Non-secret user settings persisted in Saved/Config/TwinArchitectUser.ini.
 */
UCLASS()
class TWINARCHITECT_API UTASettingsSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	const FTASettingsData& GetSettings() const { return Settings; }

	/** bPersist = false keeps the change in memory only (tests use it so they never touch the user's ini). */
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Settings")
	void UpdateSettings(const FTASettingsData& NewSettings, bool bPersist = true);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Settings")
	void LoadSettings();

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Settings")
	void SaveSettings();

	static FString GetUserIniPath();
	/** Tests only: read and write this file instead of Saved/Config/TwinArchitectUser.ini. Empty string = the real one. */
	static void SetUserIniPathOverride(const FString& Path);

	// ---- BT-58 provider helpers (pure, unit-tested) ----
	/** "Claude" / "OpenAI" / "MailSocket" / "None": the ini spelling. */
	static FString AiProviderToIni(ETAAiProvider Provider);
	/** Unknown or empty text gives Fallback. Case-insensitive. */
	static ETAAiProvider AiProviderFromIni(const FString& Text, ETAAiProvider Fallback);
	/** The dropdown label, e.g. "MailSocket (agent)". */
	static FString AiProviderLabel(ETAAiProvider Provider);
	/**
	 * First-run choice for a user who has no saved provider: the first one that is already configured
	 * (Claude key, then OpenAI key, then MailSocket token + URL), else Claude so Settings shows what to fill in.
	 */
	static ETAAiProvider InferProvider(bool bHasClaudeKey, bool bHasOpenAiKey, bool bMailSocketReady);

	// ---- 3D city layer helpers (pure, unit-tested) ----
	/** Google's root tileset for Photorealistic 3D Tiles (the key is added separately, never in the URL). */
	static const TCHAR* GetGoogleTilesUrl() { return TEXT("https://tile.googleapis.com/v1/3dtiles/root.json"); }
	/** "None" / "Google" / "Tiles3D" / "SceneLayer" / "IntegratedMesh": the ini spelling. */
	static FString CityLayerKindToIni(ETACityLayerKind Kind);
	/** Unknown or empty text gives Fallback. Case-insensitive. */
	static ETACityLayerKind CityLayerKindFromIni(const FString& Text, ETACityLayerKind Fallback);
	/** The dropdown label, e.g. "Google Photorealistic 3D Tiles". */
	static FString CityLayerKindLabel(ETACityLayerKind Kind);
	/** Kinds where the user types the layer's URL (everything except None and Google). */
	static bool CityLayerNeedsUrl(ETACityLayerKind Kind);
	/** The endpoint to load: Google's fixed root tileset, else the saved URL; empty when there is nothing to load. */
	static FString ResolveCityLayerUrl(const FTASettingsData& Data);
	/**
	 * A URL can be saved only if it is https, has no spaces or control characters, is not absurdly long, and carries no key
	 * (a key in a URL would end up in the plain-text settings file: it belongs in the key field). None needs no URL.
	 */
	static bool ValidateCityLayerUrl(ETACityLayerKind Kind, const FString& Url, FString& OutError);

	FTAOnSettingsChanged OnSettingsChanged;

private:
	FTASettingsData Settings;
	/** True once TwinArchitectUser.ini carried an AiProvider value. */
	bool bAiProviderStored = false;
};
