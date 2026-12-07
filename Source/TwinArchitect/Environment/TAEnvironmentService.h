#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Core/TAProjectTypes.h"
#include "Environment/TAWeather.h"
#include "TAEnvironmentService.generated.h"

class ADirectionalLight;
class AExponentialHeightFog;
class AVolumetricCloud;
class ATAPrecipitationActor;
class UTARainOverlayWidget;
class UMaterialInstanceDynamic;
class UMaterialParameterCollection;
class APostProcessVolume;
class ASkyLight;
class UTAProjectSubsystem;

UENUM(BlueprintType)
enum class ETATimePreset : uint8
{
	Morning,
	Afternoon,
	Evening,
	Night
};

/** Fires when the night blend changes (0 = day, 1 = full night). Street lights (card 37) listen to this. */
DECLARE_MULTICAST_DELEGATE_OneParam(FTAOnNightAlphaChanged, float /*NightAlpha*/);
/** Fires whenever the applied time changes (slider, preset animation frames, project load). UI listens (card 43). */
DECLARE_MULTICAST_DELEGATE_OneParam(FTAOnTimeOfDayChanged, float /*Hours*/);
/** Fires when the target weather changes (start of a blend, or an instant switch). */
DECLARE_MULTICAST_DELEGATE_OneParam(FTAOnWeatherChanged, ETAWeather /*Weather*/);

/**
 * Time of day (BT-11 / card 41). Owns the lighting rig, creating any missing piece:
 * sun + moon DirectionalLights, SkyAtmosphere, SkyLight (real-time capture), ExponentialHeightFog,
 * VolumetricCloud and an unbound PostProcessVolume with fixed day/night exposure ranges.
 *
 * The sun position comes from the project's lat/lon/date with the NOAA equations (equation of time
 * included). Local time is the longitude's zone, round(lon / 15) hours; DST is ignored.
 */
UCLASS()
class TWINARCHITECT_API UTAEnvironmentService : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// ---- UWorldSubsystem / tickable ----
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return bAnimating || bWeatherBlending; }

	/** Slider path: applies immediately (no animation) and saves the time in the project. */
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Environment")
	void SetTimeOfDay(float Hours);

	/** Preset path: animates from the current time over PresetBlendSeconds. */
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Environment")
	void ApplyPreset(ETATimePreset Preset);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Environment")
	void AnimateToTime(float Hours, float DurationSec);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Environment")
	float GetTimeOfDay() const { return CurrentHours; }
	float GetSunElevation() const { return SunElevationDeg; }
	float GetSunAzimuth() const { return SunAzimuthDeg; }
	float GetNightAlpha() const { return NightAlpha; }
	bool IsAnimating() const { return bAnimating; }
	/** Where a running preset animation is heading (only meaningful while IsAnimating()). */
	float GetAnimationTargetHours() const { return AnimToHours; }

	/** Spawns any missing lighting actor (game worlds and tests). Safe to call repeatedly. */
	void EnsureLightingRig();
	ADirectionalLight* GetSunLight() const { return SunLight.Get(); }
	ADirectionalLight* GetMoonLight() const { return MoonLight.Get(); }
	APostProcessVolume* GetExposureVolume() const { return ExposureVolume.Get(); }

	FTAOnNightAlphaChanged OnNightAlphaChanged;
	FTAOnTimeOfDayChanged OnTimeOfDayChanged;
	FTAOnWeatherChanged OnWeatherChanged;

	// ---- Weather (BT-45 / card 42) ----

	/** Blends to a weather type over UTAWeatherLibrary::BlendSeconds (or instantly) and saves it in the project. */
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Environment")
	void SetWeather(ETAWeather Weather, bool bInstant = false);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Environment")
	ETAWeather GetWeather() const { return TargetWeather; }

	// ---- Scenario weather (BT-82) ----

	/**
	 * A flood scenario drives the weather: switches to Rainy (remembering the user's weather) and scales rain and fog by the
	 * rainfall. NOT saved in the project. Call again every step with the current mm/h.
	 */
	void SetScenarioRain(float MmPerHour);
	/** Hands the weather back: restores what the user had. No-op when no scenario is driving. */
	void ClearScenarioRain();
	bool IsScenarioDriven() const { return bScenarioDriven; }
	float GetScenarioRainScale() const { return ScenarioRainScale; }
	float GetScenarioFogScale() const { return ScenarioFogScale; }

	bool IsWeatherBlending() const { return bWeatherBlending; }
	const FTAWeatherParams& GetCurrentWeatherParams() const { return WeatherCurrent; }
	ATAPrecipitationActor* GetPrecipitationActor() const { return Precipitation.Get(); }
	AExponentialHeightFog* GetHeightFog() const { return HeightFog.Get(); }

	/** Advances the weather blend by DeltaTime (Tick does this; public so tests can step it). */
	void TickWeather(float DeltaTime);

	// ---- Pure helpers (unit-tested) ----

	static constexpr float PresetBlendSeconds = 1.5f;
	static float GetPresetHours(ETATimePreset Preset);

	/** Standard-time zone for a longitude (Doha 51.5°E -> +3). */
	static int32 TimezoneForLongitude(double Lon);

	/**
	 * NOAA solar position. LocalHours is clock time in the given zone (0-24).
	 * Elevation in degrees above the horizon; azimuth in degrees clockwise from true north.
	 */
	static void ComputeSolarPosition(double Lat, double Lon, int32 DayOfYear, float LocalHours, int32 TimezoneHours,
		float& OutElevationDeg, float& OutAzimuthDeg);

	/** Backwards-compatible overload: zone from the longitude. */
	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Environment")
	static void ComputeSolarPositionAuto(double Lat, double Lon, int32 DayOfYear, float LocalHours, float& OutElevationDeg, float& OutAzimuthDeg);

	/** 0 at +6° and above, 1 at -4° and below, smooth in between. */
	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Environment")
	static float ComputeNightEmissiveAlpha(float ElevationDeg);

	/** Rotation for a directional light shining from the sun at (Elev, Az), given the world's east/north axes. */
	static FRotator SunLightRotation(float ElevationDeg, float AzimuthDeg, const FVector& EastAxis, const FVector& NorthAxis);

	/** Exposure range (EV100) for a night blend: day [Min,Max] widens into a fixed night value so the night stays dark. */
	static void ComputeExposureRange(float InNightAlpha, float& OutMinEV, float& OutMaxEV);

	/** BT-131: the look grade written into the rig's post-process volume (the "washed-out noon" fix). Pure so it can be tested. */
	struct FLookGrade
	{
		float ExposureBias = 0.f;   // EV added on top of auto exposure (negative = darker)
		float Contrast = 1.f;       // colour contrast, 1 = neutral
		float Saturation = 1.f;     // colour saturation, 1 = neutral
		float Bloom = 0.675f;       // bloom intensity (engine default 0.675)
		float AmbientOcclusion = 0.5f;
	};
	/** Day: slightly darker exposure, a touch more contrast and saturation, bloom held down so bright walls do not glow. Night: neutral (the exposure is pinned there). Level is the graphics quality 0..3. */
	static FLookGrade ComputeLookGrade(float InNightAlpha, int32 QualityLevel);

	/** Full-night moon illuminance (lux). Paired with the night EV so moonlit ground stays readable (BT-11). */
	static float GetMoonMaxIntensityLux();

	/** Facade NightEmissive at full night. The M_TA_Facade emissive is unitless; at the night EV a value of 1 blows out. */
	static float GetFacadeNightEmissiveMax();

	/**
	 * Brightness of a diffuse surface (albedo 0.2) lit only by the full moon, relative to middle grey at the night EV.
	 * About 0.5 = dark but readable. Below about 0.1 renders as a black screen (the 2026-12-04 PIE bug: EV 3 with a 0.15 lux moon gave 0.01).
	 */
	static float ComputeMoonlitGroundToMidGreyRatio();

	/** Day of year (1-366) for the project's date; an unset date means today. */
	static int32 ResolveDayOfYear(const FDateTime& ProjectDate, const FDateTime& Today);

private:
	void HandleProjectChanged(ETAChangeKind Kind);
	void ApplyFromProject();
	void ApplyLighting();
	void SaveToProject();
	void ApplyWeather();
	void SetWeatherInternal(ETAWeather Weather, bool bInstant, bool bSave);
	void ResolveWorldAxes(FVector& OutEast, FVector& OutNorth) const;
	UTAProjectSubsystem* GetProjectSubsystem() const;

	float CurrentHours = 15.f;
	float SunElevationDeg = 45.f;
	float SunAzimuthDeg = 180.f;
	float NightAlpha = 0.f;
	float LastBroadcastNightAlpha = -1.f;
	float SunDayIntensity = 10.f;

	bool bAnimating = false;
	float AnimFromHours = 0.f;
	float AnimToHours = 0.f;
	float AnimElapsed = 0.f;
	float AnimDuration = PresetBlendSeconds;

	/** Set while applying a project load so the write-back does not mark the project dirty. */
	bool bApplyingFromProject = false;

	FDelegateHandle ProjectChangedHandle;
	TWeakObjectPtr<UTAProjectSubsystem> ProjectSubsystem;

	TWeakObjectPtr<ADirectionalLight> SunLight;
	TWeakObjectPtr<ADirectionalLight> MoonLight;
	TWeakObjectPtr<ASkyLight> SkyLight;
	TWeakObjectPtr<APostProcessVolume> ExposureVolume;
	TWeakObjectPtr<AExponentialHeightFog> HeightFog;
	TWeakObjectPtr<AVolumetricCloud> VolumetricCloud;
	TWeakObjectPtr<ATAPrecipitationActor> Precipitation;
	/** Rain / snow painted across the screen so it shows from any camera height (the 3D particles only fill a small box around the camera). */
	UPROPERTY(Transient) TObjectPtr<UTARainOverlayWidget> RainOverlay;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CloudMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> WeatherMPC;

	float SkyLightDayIntensity = 1.f;

	bool bScenarioDriven = false;
	ETAWeather ScenarioPreviousWeather = ETAWeather::Sunny;
	float ScenarioRainScale = 1.f;
	float ScenarioFogScale = 1.f;

	ETAWeather TargetWeather = ETAWeather::Sunny;
	bool bWeatherInitialized = false;
	bool bWeatherBlending = false;
	float WeatherElapsed = 0.f;
	FTAWeatherParams WeatherFrom;
	FTAWeatherParams WeatherTo;
	FTAWeatherParams WeatherCurrent;
};
