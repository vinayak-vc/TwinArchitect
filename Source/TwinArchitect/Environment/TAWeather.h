#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Core/TAProjectTypes.h"
#include "TAWeather.generated.h"

class UMaterial;
class UMaterialExpression;

/**
 * Everything one weather type changes (BT-45 / card 42). Blended linearly between types over 2 s.
 * Values are tuned for the Doha scene; see GetWeatherParams for the per-type numbers.
 */
USTRUCT(BlueprintType)
struct FTAWeatherParams
{
	GENERATED_BODY()

	/** Volumetric cloud material: Cloud_GlobalCoverage (engine default -0.2; -1 clear .. +1 overcast). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Weather") float CloudCoverage = -0.45f;
	/** Volumetric cloud material: StormClouds (0..1, darker, taller clouds). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Weather") float StormClouds = 0.f;
	/** Multiplier on the sun's day intensity (clouds also occlude it physically). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Weather") float SunScale = 1.f;
	/** Multiplier on the sky light (flatter, darker sky under cloud). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Weather") float SkyLightScale = 1.f;
	/** ExponentialHeightFog FogDensity. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Weather") float FogDensity = 0.005f;
	/** 0..1 blend of volumetric fog (on only when > 0.01). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Weather") float VolumetricFog = 0.f;
	/** MPC_TA_Weather.Wetness: our materials lower roughness and darken albedo. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Weather") float Wetness = 0.f;
	/** MPC_TA_Weather.SnowCover: our materials whiten upward-facing surfaces. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Weather") float SnowCover = 0.f;
	/** Rain particle opacity 0..1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Weather") float Rain = 0.f;
	/** Snow particle opacity 0..1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Weather") float Snow = 0.f;
	/** Post-process white balance temperature (K). 6500 = neutral; lower looks cooler/bluer in UE. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Weather") float WhiteTemp = 6500.f;
};

UCLASS()
class TWINARCHITECT_API UTAWeatherLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	static constexpr float BlendSeconds = 2.f;

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Weather")
	static FTAWeatherParams GetWeatherParams(ETAWeather Weather);

	/** Linear blend A -> B (Alpha clamped to 0..1). */
	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Weather")
	static FTAWeatherParams BlendWeatherParams(const FTAWeatherParams& A, const FTAWeatherParams& B, float Alpha);

	/**
	 * Height-fog density for a target visibility (metres). The renderer divides FogDensity by 1000 to get an
	 * extinction per cm; visibility at 5 % contrast is ~3 / extinction (Koschmieder).
	 */
	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Weather")
	static float FogDensityForVisibility(float VisibilityMeters);

	/** Inverse of FogDensityForVisibility. */
	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Weather")
	static float VisibilityForFogDensity(float FogDensity);

	/** Precipitation density by camera height above the ground: full below 300 m, gone above 1500 m. */
	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Weather")
	static float PrecipitationHeightFade(float CameraHeightMeters);

	/** Rain strength of a flood scenario at MmPerHour: 0.3 (drizzle) .. 2.0 (cloudburst, 60 mm/h and up). BT-82. */
	static float ScenarioRainScale(float MmPerHour);
	/** Fog thickness multiplier for the same rainfall: 1 (none) .. 2.5. */
	static float ScenarioFogScale(float MmPerHour);

	/** Parse "sunny" / "cloudy" / "rainy" / "snowy" / "foggy" (case-insensitive). */
	static bool ParseWeather(const FString& Text, ETAWeather& OutWeather);

	/**
	 * Editor-only helper for Tools/CreateWeatherAssets.py: Python's MaterialProperty enum has no
	 * World Position Offset entry in UE 5.5, so the script connects that pin through this call.
	 */
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Weather|Editor")
	static bool ConnectWorldPositionOffset(UMaterial* Material, UMaterialExpression* Expression);
};
