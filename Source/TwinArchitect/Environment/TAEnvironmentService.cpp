#include "Environment/TAEnvironmentService.h"
#include "Components/TAOutline.h"
#include "Building/TAFacadeService.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Core/TALog.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/GameInstance.h"
#include "Core/TAGraphicsQuality.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Core/TADlss.h"
#include "Environment/TAPrecipitationActor.h"
#include "Blueprint/UserWidget.h"
#include "GameFramework/PlayerController.h"
#include "UI/TARainOverlayWidget.h"
#include "Geo/TAGeoSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

namespace TAEnv
{
	static const FName MoonTag(TEXT("TA_Moon"));
	static const FName RigTag(TEXT("TA_EnvRig"));

	// Exposure (EV100, extended luminance range is on in DefaultEngine.ini).
	// Day: normal auto exposure inside a wide range. Night: pinned so the scene neither pumps nor blows up.
	// BT-11 (owner PIE 2026-12-04): EV 3 with a 0.15 lux moon rendered a pure black screen. Middle grey at EV 3 is
	// 1 cd/m2, while moonlit ground is about 0.01 cd/m2. A real moonlit night is about EV -2..-1, so pin it at -1.5
	// and raise the moon to 0.3 lux: ground ~0.5x middle grey, so dark blue but readable.
	static constexpr float DayMinEV = 0.f;
	static constexpr float DayMaxEV = 14.f;
	static constexpr float NightEV = -1.5f;

	static constexpr float MoonMaxIntensityLux = 0.3f;

	// The facade emissive is NightEmissive x white. At EV -1.5 a value of 1 is ~23x middle grey (a white blob),
	// so full night drives it to 0.15 (~3.4x middle grey: a clear glow without blowing out).
	static constexpr float FacadeNightEmissiveMax = 0.15f;
	static constexpr float GroundAlbedo = 0.2f;

	static const TCHAR* WeatherMPCPath = TEXT("/Game/Environment/MPC_TA_Weather.MPC_TA_Weather");
	static const FName CloudCoverageParam(TEXT("Cloud_GlobalCoverage"));
	static const FName StormCloudsParam(TEXT("StormClouds"));
	static const FLinearColor MoonColor(0.55f, 0.65f, 1.0f);

	/** Hermite smoothstep of X over [Edge0, Edge1], clamped to 0..1. */
	static float SmoothStep(float Edge0, float Edge1, float X)
	{
		const float T = FMath::Clamp((X - Edge0) / (Edge1 - Edge0), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	template <typename T>
	static T* FindFirst(UWorld* World, TFunctionRef<bool(T*)> Pred)
	{
		for (TActorIterator<T> It(World); It; ++It)
		{
			if (IsValid(*It) && Pred(*It))
			{
				return *It;
			}
		}
		return nullptr;
	}

	template <typename T>
	static T* SpawnRigActor(UWorld* World, const TCHAR* Label)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient; // never saved into the level
		T* Actor = World->SpawnActor<T>(T::StaticClass(), FTransform::Identity, Params);
		if (Actor)
		{
			Actor->Tags.Add(RigTag);
#if WITH_EDITOR
			Actor->SetActorLabel(Label);
#endif
		}
		return Actor;
	}
}

// "ta.time 22" sets the clock directly; "ta.time night" (morning/afternoon/evening/night) animates to a preset.
// Registered once at module scope (per-instance registration crashes with several worlds).
static FAutoConsoleCommandWithWorldAndArgs GTATimeCommand(
	TEXT("ta.time"),
	TEXT("Time of day: ta.time <0-24 | morning | afternoon | evening | night>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UTAEnvironmentService* Env = World ? World->GetSubsystem<UTAEnvironmentService>() : nullptr;
		if (!Env || Args.Num() == 0)
		{
			return;
		}
		const FString Arg = Args[0].ToLower();
		if (Arg == TEXT("morning"))        { Env->ApplyPreset(ETATimePreset::Morning); }
		else if (Arg == TEXT("afternoon")) { Env->ApplyPreset(ETATimePreset::Afternoon); }
		else if (Arg == TEXT("evening"))   { Env->ApplyPreset(ETATimePreset::Evening); }
		else if (Arg == TEXT("night"))     { Env->ApplyPreset(ETATimePreset::Night); }
		else if (Arg.IsNumeric())          { Env->SetTimeOfDay(FCString::Atof(*Arg)); }
		UE_LOG(LogTwinArchitect, Log, TEXT("ta.time: %.2f h, sun el %.1f az %.1f, night %.2f"),
			Env->GetTimeOfDay(), Env->GetSunElevation(), Env->GetSunAzimuth(), Env->GetNightAlpha());
	}));

// "ta.weather rainy" blends to a weather type (sunny/cloudy/rainy/snowy/foggy); "ta.weather rainy now" skips the blend.
static FAutoConsoleCommandWithWorldAndArgs GTAWeatherCommand(
	TEXT("ta.weather"),
	TEXT("Weather: ta.weather <sunny | cloudy | rainy | snowy | foggy> [now]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UTAEnvironmentService* Env = World ? World->GetSubsystem<UTAEnvironmentService>() : nullptr;
		ETAWeather Weather;
		if (!Env || Args.Num() == 0 || !UTAWeatherLibrary::ParseWeather(Args[0], Weather))
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("ta.weather: usage ta.weather <sunny|cloudy|rainy|snowy|foggy> [now]"));
			return;
		}
		const bool bNow = Args.Num() > 1 && Args[1].Equals(TEXT("now"), ESearchCase::IgnoreCase);
		Env->SetWeather(Weather, bNow);
		UE_LOG(LogTwinArchitect, Log, TEXT("ta.weather: %s%s"), *UEnum::GetValueAsString(Weather), bNow ? TEXT(" (instant)") : TEXT(""));
	}));

// ---------------------------------------------------------------------------
// Pure helpers
// ---------------------------------------------------------------------------

float UTAEnvironmentService::GetPresetHours(ETATimePreset Preset)
{
	switch (Preset)
	{
	case ETATimePreset::Morning:   return 8.f;
	case ETATimePreset::Afternoon: return 15.f;
	case ETATimePreset::Evening:   return 18.5f;
	case ETATimePreset::Night:     return 22.f;
	default:                       return 15.f;
	}
}

int32 UTAEnvironmentService::TimezoneForLongitude(double Lon)
{
	return FMath::Clamp(FMath::RoundToInt(Lon / 15.0), -12, 14);
}

void UTAEnvironmentService::ComputeSolarPosition(double Lat, double Lon, int32 DayOfYear, float LocalHours, int32 TimezoneHours,
	float& OutElevationDeg, float& OutAzimuthDeg)
{
	// NOAA "General Solar Position Calculations" (fractional-year form, accurate to well under 1°).
	const double Hours = FMath::Clamp<double>(LocalHours, 0.0, 24.0);
	const double DaysInYear = 365.0;
	const double Gamma = (2.0 * UE_DOUBLE_PI / DaysInYear) * (FMath::Clamp(DayOfYear, 1, 366) - 1 + (Hours - 12.0) / 24.0);

	const double EqTimeMin = 229.18 * (0.000075 + 0.001868 * FMath::Cos(Gamma) - 0.032077 * FMath::Sin(Gamma)
		- 0.014615 * FMath::Cos(2.0 * Gamma) - 0.040849 * FMath::Sin(2.0 * Gamma));
	const double Decl = 0.006918 - 0.399912 * FMath::Cos(Gamma) + 0.070257 * FMath::Sin(Gamma)
		- 0.006758 * FMath::Cos(2.0 * Gamma) + 0.000907 * FMath::Sin(2.0 * Gamma)
		- 0.002697 * FMath::Cos(3.0 * Gamma) + 0.00148 * FMath::Sin(3.0 * Gamma);

	// True solar time (minutes) -> hour angle (degrees, 0 at solar noon, + in the afternoon).
	const double TimeOffsetMin = EqTimeMin + 4.0 * Lon - 60.0 * TimezoneHours;
	const double TrueSolarMin = Hours * 60.0 + TimeOffsetMin;
	const double HourAngleRad = FMath::DegreesToRadians(TrueSolarMin / 4.0 - 180.0);
	const double LatRad = FMath::DegreesToRadians(Lat);

	const double CosZenith = FMath::Clamp(FMath::Sin(LatRad) * FMath::Sin(Decl) + FMath::Cos(LatRad) * FMath::Cos(Decl) * FMath::Cos(HourAngleRad), -1.0, 1.0);
	OutElevationDeg = static_cast<float>(90.0 - FMath::RadiansToDegrees(FMath::Acos(CosZenith)));

	// Azimuth from north, clockwise.
	const double AzFromSouth = FMath::Atan2(FMath::Sin(HourAngleRad), FMath::Cos(HourAngleRad) * FMath::Sin(LatRad) - FMath::Tan(Decl) * FMath::Cos(LatRad));
	double AzDeg = FMath::RadiansToDegrees(AzFromSouth) + 180.0;
	AzDeg = FMath::Fmod(AzDeg + 360.0, 360.0);
	OutAzimuthDeg = static_cast<float>(AzDeg);
}

void UTAEnvironmentService::ComputeSolarPositionAuto(double Lat, double Lon, int32 DayOfYear, float LocalHours, float& OutElevationDeg, float& OutAzimuthDeg)
{
	ComputeSolarPosition(Lat, Lon, DayOfYear, LocalHours, TimezoneForLongitude(Lon), OutElevationDeg, OutAzimuthDeg);
}

float UTAEnvironmentService::ComputeNightEmissiveAlpha(float ElevationDeg)
{
	return 1.f - TAEnv::SmoothStep(-4.f, 6.f, ElevationDeg);
}

FRotator UTAEnvironmentService::SunLightRotation(float ElevationDeg, float AzimuthDeg, const FVector& EastAxis, const FVector& NorthAxis)
{
	const FVector East = EastAxis.GetSafeNormal();
	const FVector North = NorthAxis.GetSafeNormal();
	const FVector Up = FVector::UpVector;
	const float El = FMath::DegreesToRadians(ElevationDeg);
	const float Az = FMath::DegreesToRadians(AzimuthDeg);
	// Direction from the ground towards the sun; the light shines the opposite way.
	const FVector ToSun = FMath::Cos(El) * (FMath::Sin(Az) * East + FMath::Cos(Az) * North) + FMath::Sin(El) * Up;
	return (-ToSun).GetSafeNormal().Rotation();
}

float UTAEnvironmentService::GetMoonMaxIntensityLux()
{
	return TAEnv::MoonMaxIntensityLux;
}

float UTAEnvironmentService::GetFacadeNightEmissiveMax()
{
	return TAEnv::FacadeNightEmissiveMax;
}

float UTAEnvironmentService::ComputeMoonlitGroundToMidGreyRatio()
{
	// Lambertian luminance L = E * albedo / pi (cd/m2). Middle grey at EV100 is 0.125 * 2^EV cd/m2 (calibration K=12.5, S=100).
	const float GroundLuminance = TAEnv::MoonMaxIntensityLux * TAEnv::GroundAlbedo / PI;
	float MinEV = 0.f, MaxEV = 0.f;
	ComputeExposureRange(1.f, MinEV, MaxEV);
	const float MidGreyLuminance = 0.125f * FMath::Pow(2.f, MinEV);
	return GroundLuminance / MidGreyLuminance;
}

void UTAEnvironmentService::ComputeExposureRange(float InNightAlpha, float& OutMinEV, float& OutMaxEV)
{
	const float A = FMath::Clamp(InNightAlpha, 0.f, 1.f);
	OutMinEV = FMath::Lerp(TAEnv::DayMinEV, TAEnv::NightEV, A);
	OutMaxEV = FMath::Lerp(TAEnv::DayMaxEV, TAEnv::NightEV, A);
}

UTAEnvironmentService::FLookGrade UTAEnvironmentService::ComputeLookGrade(float InNightAlpha, int32 QualityLevel)
{
	const float A = FMath::Clamp(InNightAlpha, 0.f, 1.f);
	const int32 Q = FMath::Clamp(QualityLevel, 0, 3);
	// Day values per quality level 0 Low .. 3 Cinematic. Low stays close to neutral (it has no shadows or AO to carry the depth).
	// Owner PIE 2026-12-06: "the buildings are very dark". The city meshes are untextured and mid grey, so the old negative day bias (made for
	// bright white scenes) left them murky: day is now lifted, still a little less at higher quality where shadows and AO carry the depth.
	static const float DayBias[4] = { 0.7f, 0.6f, 0.5f, 0.5f };
	static const float DayContrast[4] = { 1.f, 1.04f, 1.08f, 1.10f };
	static const float DaySaturation[4] = { 1.f, 1.03f, 1.06f, 1.08f };
	static const float DayBloom[4] = { 0.10f, 0.30f, 0.40f, 0.50f };
	static const float DayAO[4] = { 0.f, 0.4f, 0.6f, 0.7f };
	FLookGrade G;
	G.ExposureBias = FMath::Lerp(DayBias[Q], 0.f, A);
	G.Contrast = FMath::Lerp(DayContrast[Q], 1.f, A);
	G.Saturation = FMath::Lerp(DaySaturation[Q], 1.f, A);
	G.Bloom = FMath::Lerp(DayBloom[Q], 0.25f, A);
	G.AmbientOcclusion = DayAO[Q];
	return G;
}

int32 UTAEnvironmentService::ResolveDayOfYear(const FDateTime& ProjectDate, const FDateTime& Today)
{
	// FDateTime() is year 1: treat it as "unset" and use today.
	const FDateTime& Use = (ProjectDate.GetYear() < 1900) ? Today : ProjectDate;
	return Use.GetDayOfYear();
}

// ---------------------------------------------------------------------------
// Subsystem
// ---------------------------------------------------------------------------

void UTAEnvironmentService::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (UTAProjectSubsystem* Sub = GetProjectSubsystem())
	{
		ProjectSubsystem = Sub;
		ProjectChangedHandle = Sub->OnProjectChanged.AddUObject(this, &UTAEnvironmentService::HandleProjectChanged);
	}
}

void UTAEnvironmentService::Deinitialize()
{
	if (UTAProjectSubsystem* Sub = ProjectSubsystem.Get())
	{
		Sub->OnProjectChanged.Remove(ProjectChangedHandle);
	}
	ProjectChangedHandle.Reset();
	bAnimating = false;
	bWeatherBlending = false;
	if (ATAPrecipitationActor* P = Precipitation.Get())
	{
		P->Destroy();
	}
	Precipitation.Reset();
	Super::Deinitialize();
}

void UTAEnvironmentService::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	// BT-131: apply the graphics preset once at start (High by default); `ta.quality 0..3` changes it later and the lighting tick picks the look grade up.
	if (InWorld.IsGameWorld()) { FTAGraphicsQuality::Apply(FTAGraphicsQuality::GetCurrent()); }
	if (InWorld.IsGameWorld())
	{
		EnsureLightingRig();
		ApplyFromProject();
	}
}

TStatId UTAEnvironmentService::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UTAEnvironmentService, STATGROUP_Tickables);
}

UTAProjectSubsystem* UTAEnvironmentService::GetProjectSubsystem() const
{
	UWorld* World = GetWorld();
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
}

void UTAEnvironmentService::HandleProjectChanged(ETAChangeKind Kind)
{
	// Our own SetEnvironment write-back also lands here; it only re-applies the same values.
	if (Kind == ETAChangeKind::ProjectLoaded || Kind == ETAChangeKind::Location || Kind == ETAChangeKind::Environment)
	{
		if (!bAnimating)
		{
			ApplyFromProject();
		}
	}
}

void UTAEnvironmentService::ApplyFromProject()
{
	ETAWeather ProjectWeather = TargetWeather;
	if (const UTAProjectSubsystem* Sub = ProjectSubsystem.Get())
	{
		CurrentHours = FMath::Clamp(Sub->GetProject().Environment.TimeOfDayHours, 0.f, 24.f);
		ProjectWeather = Sub->GetProject().Environment.Weather;
	}
	TGuardValue<bool> Guard(bApplyingFromProject, true);
	// A load restores the weather without a blend. Our own write-back (same target) leaves a running blend alone.
	if (!bWeatherInitialized || (ProjectWeather != TargetWeather && !(bScenarioDriven && ProjectWeather == ScenarioPreviousWeather)))
	{
		SetWeather(ProjectWeather, true);
	}
	ApplyLighting();
}

void UTAEnvironmentService::SetTimeOfDay(float Hours)
{
	bAnimating = false;
	CurrentHours = FMath::Clamp(Hours, 0.f, 24.f);
	ApplyLighting();
	SaveToProject();
}

void UTAEnvironmentService::ApplyPreset(ETATimePreset Preset)
{
	AnimateToTime(GetPresetHours(Preset), PresetBlendSeconds);
}

void UTAEnvironmentService::AnimateToTime(float Hours, float DurationSec)
{
	const float Target = FMath::Clamp(Hours, 0.f, 24.f);
	if (DurationSec <= KINDA_SMALL_NUMBER)
	{
		SetTimeOfDay(Target);
		return;
	}
	AnimFromHours = CurrentHours;
	AnimToHours = Target;
	AnimElapsed = 0.f;
	AnimDuration = DurationSec;
	bAnimating = true;
}

void UTAEnvironmentService::SetWeather(ETAWeather Weather, bool bInstant)
{
	// The user picking a weather while a scenario drives it is the "Override": the scenario lets go.
	if (bScenarioDriven)
	{
		bScenarioDriven = false;
		ScenarioRainScale = 1.f;
		ScenarioFogScale = 1.f;
		if (ATAPrecipitationActor* P = Precipitation.Get())
		{
			P->SetRainDensityScale(1.f);
		}
	}
	SetWeatherInternal(Weather, bInstant, true);
}

void UTAEnvironmentService::SetScenarioRain(float MmPerHour)
{
	ScenarioRainScale = UTAWeatherLibrary::ScenarioRainScale(MmPerHour);
	ScenarioFogScale = UTAWeatherLibrary::ScenarioFogScale(MmPerHour);
	if (!bScenarioDriven)
	{
		bScenarioDriven = true;
		ScenarioPreviousWeather = TargetWeather;
		SetWeatherInternal(ETAWeather::Rainy, false, /*bSave=*/false);
		return;
	}
	ApplyWeather();
}

void UTAEnvironmentService::ClearScenarioRain()
{
	if (!bScenarioDriven)
	{
		return;
	}
	bScenarioDriven = false;
	ScenarioRainScale = 1.f;
	ScenarioFogScale = 1.f;
	if (ATAPrecipitationActor* P = Precipitation.Get())
	{
		P->SetRainDensityScale(1.f);
	}
	SetWeatherInternal(ScenarioPreviousWeather, false, /*bSave=*/false);
}

void UTAEnvironmentService::SetWeatherInternal(ETAWeather Weather, bool bInstant, bool bSave)
{
	TargetWeather = Weather;
	WeatherTo = UTAWeatherLibrary::GetWeatherParams(Weather);
	if (bInstant || !bWeatherInitialized)
	{
		WeatherCurrent = WeatherTo;
		bWeatherBlending = false;
	}
	else
	{
		WeatherFrom = WeatherCurrent; // blend from wherever a previous blend got to
		WeatherElapsed = 0.f;
		bWeatherBlending = true;
	}
	bWeatherInitialized = true;
	ApplyWeather();
	ApplyLighting();
	if (bSave)
	{
		SaveToProject();
	}
	OnWeatherChanged.Broadcast(TargetWeather);
}

void UTAEnvironmentService::TickWeather(float DeltaTime)
{
	if (!bWeatherBlending)
	{
		return;
	}
	WeatherElapsed += DeltaTime;
	const float T = FMath::Clamp(WeatherElapsed / UTAWeatherLibrary::BlendSeconds, 0.f, 1.f);
	WeatherCurrent = UTAWeatherLibrary::BlendWeatherParams(WeatherFrom, WeatherTo, TAEnv::SmoothStep(0.f, 1.f, T));
	if (T >= 1.f)
	{
		WeatherCurrent = WeatherTo;
		bWeatherBlending = false;
	}
	ApplyWeather();
	if (!bAnimating)
	{
		ApplyLighting(); // sun / sky scale follow the blend
	}
}

void UTAEnvironmentService::ApplyWeather()
{
	const FTAWeatherParams& W = WeatherCurrent;
	UWorld* World = GetWorld();

	if (AExponentialHeightFog* Fog = HeightFog.Get())
	{
		if (UExponentialHeightFogComponent* C = Fog->GetComponent())
		{
			C->SetFogDensity(W.FogDensity * (bScenarioDriven ? ScenarioFogScale : 1.f));
			const bool bVolumetric = W.VolumetricFog > 0.01f;
			if (C->bEnableVolumetricFog != bVolumetric)
			{
				C->SetVolumetricFog(bVolumetric);
			}
			C->SetVolumetricFogExtinctionScale(FMath::Lerp(1.f, 4.f, W.VolumetricFog));
		}
	}

	if (AVolumetricCloud* Cloud = VolumetricCloud.Get())
	{
		if (UVolumetricCloudComponent* C = Cloud->FindComponentByClass<UVolumetricCloudComponent>())
		{
			if (!CloudMID)
			{
				// The engine default cloud material (m_SimpleVolumetricCloud_Inst) exposes these two parameters.
				UMaterialInterface* Base = C->GetMaterial();
				CloudMID = Base ? UMaterialInstanceDynamic::Create(Base, this) : nullptr;
				if (CloudMID)
				{
					C->SetMaterial(CloudMID);
				}
			}
			if (CloudMID)
			{
				CloudMID->SetScalarParameterValue(TAEnv::CloudCoverageParam, W.CloudCoverage);
				CloudMID->SetScalarParameterValue(TAEnv::StormCloudsParam, W.StormClouds);
			}
		}
	}

	if (APostProcessVolume* V = ExposureVolume.Get())
	{
		V->Settings.bOverride_WhiteTemp = true;
		V->Settings.WhiteTemp = W.WhiteTemp;
	}

	// Wet / snow on OUR materials only (building, components and roads read MPC_TA_Weather). ArcGIS tiles use
	// the plugin's own materials and there's no safe global hook, so they stay dry.
	if (!WeatherMPC)
	{
		WeatherMPC = LoadObject<UMaterialParameterCollection>(nullptr, TAEnv::WeatherMPCPath);
	}
	if (World && WeatherMPC)
	{
		if (UMaterialParameterCollectionInstance* Inst = World->GetParameterCollectionInstance(WeatherMPC))
		{
			Inst->SetScalarParameterValue(TEXT("Wetness"), W.Wetness);
			Inst->SetScalarParameterValue(TEXT("SnowCover"), W.SnowCover);
		}
	}

	if (ATAPrecipitationActor* P = Precipitation.Get())
	{
		P->SetRainDensityScale(bScenarioDriven ? ScenarioRainScale : 1.f);
		P->SetIntensities(W.Rain, W.Snow);
	}

	// The screen-space rain: visible from any height. Only in a running game (it needs a player to own the widget).
	if (World && World->IsGameWorld())
	{
		const float RainAmount = W.Rain * (bScenarioDriven ? FMath::Clamp(ScenarioRainScale, 0.3f, 1.f) : 1.f);
		if (!RainOverlay && (RainAmount > 0.f || W.Snow > 0.f))
		{
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				RainOverlay = CreateWidget<UTARainOverlayWidget>(PC, UTARainOverlayWidget::StaticClass());
				if (RainOverlay) { RainOverlay->AddToViewport(1); } // under the HUD (10) and the cinematic captions
			}
		}
		if (RainOverlay) { RainOverlay->SetIntensities(RainAmount, W.Snow); }
	}
}

void UTAEnvironmentService::Tick(float DeltaTime)
{
	TickWeather(DeltaTime);
	if (!bAnimating)
	{
		return;
	}
	AnimElapsed += DeltaTime;
	const float T = FMath::Clamp(AnimElapsed / AnimDuration, 0.f, 1.f);
	CurrentHours = FMath::Lerp(AnimFromHours, AnimToHours, TAEnv::SmoothStep(0.f, 1.f, T));
	ApplyLighting();
	if (T >= 1.f)
	{
		bAnimating = false;
		CurrentHours = AnimToHours;
		SaveToProject(); // once, at the end, so the undo history isn't flooded
	}
}

void UTAEnvironmentService::SaveToProject()
{
	if (bApplyingFromProject)
	{
		return;
	}
	UTAProjectSubsystem* Sub = ProjectSubsystem.Get();
	if (!Sub)
	{
		return;
	}
	FTAEnvironmentState Env = Sub->GetProject().Environment;
	if (FMath::IsNearlyEqual(Env.TimeOfDayHours, CurrentHours, 0.001f) && Env.Weather == TargetWeather)
	{
		return;
	}
	Env.TimeOfDayHours = CurrentHours;
	Env.Weather = TargetWeather;
	Sub->SetEnvironment(Env);
}

void UTAEnvironmentService::ResolveWorldAxes(FVector& OutEast, FVector& OutNorth) const
{
	// Default for the ArcGIS engine frame (verify in PIE: 08:00 shadows must point west in Doha).
	OutEast = FVector(1.f, 0.f, 0.f);
	OutNorth = FVector(0.f, -1.f, 0.f);

	UWorld* World = GetWorld();
	const UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	const UTAProjectSubsystem* Sub = ProjectSubsystem.Get();
	if (!Geo || !Sub)
	{
		return;
	}
	// Measure the real axes at the site: small steps east and north through the map's own transform.
	const FTAGeoPoint Site = Sub->GetProject().Location;
	const FVector P0 = Geo->GeoToWorld({ Site.Lat, Site.Lon, 0.0 });
	const FVector PE = Geo->GeoToWorld({ Site.Lat, Site.Lon + 0.001, 0.0 });
	const FVector PN = Geo->GeoToWorld({ Site.Lat + 0.001, Site.Lon, 0.0 });
	FVector E = PE - P0;
	FVector N = PN - P0;
	E.Z = 0.f;
	N.Z = 0.f;
	if (E.Size() > 1.f && N.Size() > 1.f) // GeoToWorld returns zero when there is no map
	{
		OutEast = E.GetSafeNormal();
		OutNorth = N.GetSafeNormal();
		static bool bLoggedAxes = false;
		if (!bLoggedAxes)
		{
			bLoggedAxes = true;
			UE_LOG(LogTwinArchitect, Log, TEXT("Environment: measured world axes east=%s north=%s"), *OutEast.ToString(), *OutNorth.ToString());
		}
	}
}

void UTAEnvironmentService::EnsureLightingRig()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (!SunLight.IsValid())
	{
		SunLight = TAEnv::FindFirst<ADirectionalLight>(World, [](ADirectionalLight* L) { return !L->Tags.Contains(TAEnv::MoonTag); });
		if (!SunLight.IsValid())
		{
			SunLight = TAEnv::SpawnRigActor<ADirectionalLight>(World, TEXT("TA_Sun"));
		}
		else if (const ULightComponent* Existing = SunLight->GetLightComponent())
		{
			SunDayIntensity = FMath::Max(Existing->Intensity, 12.f); // the level's daylight level, but never dimmer than a clear day
		}
		if (ADirectionalLight* Sun = SunLight.Get())
		{
			Sun->SetMobility(EComponentMobility::Movable);
			if (UDirectionalLightComponent* C = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
			{
				C->SetAtmosphereSunLight(true);
				C->SetAtmosphereSunLightIndex(0);
			}
		}
	}

	if (!MoonLight.IsValid())
	{
		MoonLight = TAEnv::FindFirst<ADirectionalLight>(World, [](ADirectionalLight* L) { return L->Tags.Contains(TAEnv::MoonTag); });
		if (!MoonLight.IsValid())
		{
			MoonLight = TAEnv::SpawnRigActor<ADirectionalLight>(World, TEXT("TA_Moon"));
			if (ADirectionalLight* Moon = MoonLight.Get())
			{
				Moon->Tags.Add(TAEnv::MoonTag);
			}
		}
		if (ADirectionalLight* Moon = MoonLight.Get())
		{
			Moon->SetMobility(EComponentMobility::Movable);
			if (UDirectionalLightComponent* C = Cast<UDirectionalLightComponent>(Moon->GetLightComponent()))
			{
				C->SetAtmosphereSunLight(true);
				C->SetAtmosphereSunLightIndex(1);
				C->SetLightColor(TAEnv::MoonColor);
				C->SetCastShadows(false);
				C->SetIntensity(0.f);
			}
		}
	}

	if (!TAEnv::FindFirst<ASkyAtmosphere>(World, [](ASkyAtmosphere*) { return true; }))
	{
		TAEnv::SpawnRigActor<ASkyAtmosphere>(World, TEXT("TA_SkyAtmosphere"));
	}

	if (!SkyLight.IsValid())
	{
		SkyLight = TAEnv::FindFirst<ASkyLight>(World, [](ASkyLight*) { return true; });
		if (!SkyLight.IsValid())
		{
			SkyLight = TAEnv::SpawnRigActor<ASkyLight>(World, TEXT("TA_SkyLight"));
		}
		if (ASkyLight* Sky = SkyLight.Get())
		{
			if (USkyLightComponent* C = Sky->GetLightComponent())
			{
				C->SetMobility(EComponentMobility::Movable);
				C->SetRealTimeCapture(true); // follows the sun, no baked capture
				SkyLightDayIntensity = FMath::Max(C->Intensity, 2.f); // fill light: shaded building sides were near black
			}
		}
	}

	if (!HeightFog.IsValid())
	{
		HeightFog = TAEnv::FindFirst<AExponentialHeightFog>(World, [](AExponentialHeightFog*) { return true; });
		if (!HeightFog.IsValid())
		{
			HeightFog = TAEnv::SpawnRigActor<AExponentialHeightFog>(World, TEXT("TA_HeightFog"));
		}
	}
	if (!VolumetricCloud.IsValid())
	{
		VolumetricCloud = TAEnv::FindFirst<AVolumetricCloud>(World, [](AVolumetricCloud*) { return true; });
		if (!VolumetricCloud.IsValid())
		{
			VolumetricCloud = TAEnv::SpawnRigActor<AVolumetricCloud>(World, TEXT("TA_VolumetricCloud"));
		}
		CloudMID = nullptr;
	}
	if (!Precipitation.IsValid())
	{
		Precipitation = TAEnv::SpawnRigActor<ATAPrecipitationActor>(World, TEXT("TA_Precipitation"));
	}

	if (!ExposureVolume.IsValid())
	{
		ExposureVolume = TAEnv::FindFirst<APostProcessVolume>(World, [](APostProcessVolume* V) { return V->Tags.Contains(TAEnv::RigTag); });
		if (!ExposureVolume.IsValid())
		{
			ExposureVolume = TAEnv::SpawnRigActor<APostProcessVolume>(World, TEXT("TA_Exposure"));
		}
		if (APostProcessVolume* V = ExposureVolume.Get())
		{
			V->bUnbound = true;
			V->Priority = 10.f; // above level volumes for exposure only (no other overrides set)
			V->Settings.bOverride_AutoExposureMinBrightness = true;
			V->Settings.bOverride_AutoExposureMaxBrightness = true;
			// BT-131: the look grade (exposure bias, contrast, saturation, bloom, AO) is written every lighting update.
			V->Settings.bOverride_AutoExposureBias = true;
			V->Settings.bOverride_ColorContrast = true;
			V->Settings.bOverride_ColorSaturation = true;
			V->Settings.bOverride_BloomIntensity = true;
			V->Settings.bOverride_AmbientOcclusionIntensity = true;
			// No lens dirt, vignette or flares: the bloom dirt mask drew a stone-like border around the picture (owner, 2026-12-07).
			V->Settings.bOverride_BloomDirtMask = true;
			V->Settings.BloomDirtMask = nullptr;
			V->Settings.bOverride_BloomDirtMaskIntensity = true;
			V->Settings.BloomDirtMaskIntensity = 0.f;
			V->Settings.bOverride_VignetteIntensity = true;
			V->Settings.VignetteIntensity = 0.f;
			V->Settings.bOverride_LensFlareIntensity = true;
			V->Settings.LensFlareIntensity = 0.f;
			// BT-126: the selection / hover outline (a post-process material, present once Tools/CreateOutlineMaterial.py has run).
			// The outline material is NOT added: it reads the custom-depth STENCIL, which this project does not enable (r.CustomDepth is depth only), so
			// its buffer held garbage and it drew a stone-like frame around the whole picture (found 2026-12-07 with screenshot A/B runs). Turning the
			// stencil on (r.CustomDepth=3) gave a black screen with DLSS, so the hover / selection outline stays off until that is solved properly.
			if (World->IsGameWorld()) { FTADlss::ApplyDefault(World); } // DLSS upscaling for 60 fps where the GPU supports it
		}
	}
}

void UTAEnvironmentService::ApplyLighting()
{
	double Lat = 25.3060;
	double Lon = 51.5216;
	FDateTime Date;
	if (const UTAProjectSubsystem* Sub = ProjectSubsystem.Get())
	{
		Lat = Sub->GetProject().Location.Lat;
		Lon = Sub->GetProject().Location.Lon;
		Date = Sub->GetProject().Environment.Date;
	}
	const int32 DayOfYear = ResolveDayOfYear(Date, FDateTime::Now());
	ComputeSolarPosition(Lat, Lon, DayOfYear, CurrentHours, TimezoneForLongitude(Lon), SunElevationDeg, SunAzimuthDeg);
	NightAlpha = ComputeNightEmissiveAlpha(SunElevationDeg);

	FVector East, North;
	ResolveWorldAxes(East, North);

	if (ADirectionalLight* Sun = SunLight.Get())
	{
		Sun->SetActorRotation(SunLightRotation(SunElevationDeg, SunAzimuthDeg, East, North));
		if (ULightComponent* C = Sun->GetLightComponent())
		{
			// Fade out just below the horizon; the atmosphere does the colour.
			C->SetIntensity(SunDayIntensity * WeatherCurrent.SunScale * TAEnv::SmoothStep(-2.f, 4.f, SunElevationDeg));
		}
	}
	if (ADirectionalLight* Moon = MoonLight.Get())
	{
		// A simple moon: opposite the sun's azimuth, fixed 35° up, only at night.
		Moon->SetActorRotation(SunLightRotation(35.f, FMath::Fmod(SunAzimuthDeg + 180.f, 360.f), East, North));
		if (ULightComponent* C = Moon->GetLightComponent())
		{
			C->SetIntensity(TAEnv::MoonMaxIntensityLux * NightAlpha);
		}
	}
	if (ASkyLight* Sky = SkyLight.Get())
	{
		if (USkyLightComponent* C = Sky->GetLightComponent())
		{
			C->SetIntensity(SkyLightDayIntensity * WeatherCurrent.SkyLightScale);
		}
	}
	if (ATAPrecipitationActor* P = Precipitation.Get())
	{
		// Unlit streaks: dim them at night and under heavy cloud so rain at 22:00 doesn't glow.
		P->SetBrightness((1.f - 0.85f * NightAlpha) * FMath::Lerp(0.5f, 1.f, WeatherCurrent.SkyLightScale));
	}
	if (APostProcessVolume* V = ExposureVolume.Get())
	{
		ComputeExposureRange(NightAlpha, V->Settings.AutoExposureMinBrightness, V->Settings.AutoExposureMaxBrightness);
		const FLookGrade Grade = ComputeLookGrade(NightAlpha, FTAGraphicsQuality::GetCurrent());
		V->Settings.AutoExposureBias = Grade.ExposureBias;
		V->Settings.ColorContrast = FVector4(Grade.Contrast, Grade.Contrast, Grade.Contrast, 1.0);
		V->Settings.ColorSaturation = FVector4(Grade.Saturation, Grade.Saturation, Grade.Saturation, 1.0);
		V->Settings.BloomIntensity = Grade.Bloom;
		V->Settings.AmbientOcclusionIntensity = Grade.AmbientOcclusion;
	}

	// Night emissive windows (card 32) and the street-light hook (card 37). Only on change, to avoid MID churn.
	if (!FMath::IsNearlyEqual(NightAlpha, LastBroadcastNightAlpha, 0.002f))
	{
		LastBroadcastNightAlpha = NightAlpha;
		if (UWorld* World = GetWorld())
		{
			if (UTAFacadeService* Facade = World->GetSubsystem<UTAFacadeService>())
			{
				Facade->SetNightEmissive(NightAlpha * TAEnv::FacadeNightEmissiveMax);
			}
		}
		OnNightAlphaChanged.Broadcast(NightAlpha);
	}
	OnTimeOfDayChanged.Broadcast(CurrentHours);
}

// ta.ppv: lists the post-process volumes of the level with what they add (blendable materials, dirt mask, vignette): finding what draws on the picture.
static FAutoConsoleCommandWithWorldAndArgs GTAPpvCmd(
	TEXT("ta.ppv"),
	TEXT("Lists the post-process volumes: their blendables, bloom dirt mask and vignette."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (!World) { return; }
		if (Args.Num() > 0 && Args[0] == TEXT("clear"))
		{
			for (TActorIterator<APostProcessVolume> It(World); It; ++It) { It->Settings.WeightedBlendables.Array.Reset(); }
			UE_LOG(LogTwinArchitect, Log, TEXT("ta.ppv: blendables cleared."));
			return;
		}
		for (TActorIterator<APostProcessVolume> It(World); It; ++It)
		{
			const FPostProcessSettings& S = It->Settings;
			UE_LOG(LogTwinArchitect, Log, TEXT("ta.ppv: %s unbound=%d priority=%.1f enabled=%d blendables=%d dirtMask=%s dirtIntensity=%.2f(override %d) vignette=%.2f(override %d) bloom=%.2f lensFlare=%.2f grain=%.2f"),
				*It->GetName(), It->bUnbound ? 1 : 0, It->Priority, It->bEnabled ? 1 : 0, S.WeightedBlendables.Array.Num(), S.BloomDirtMask ? *S.BloomDirtMask->GetPathName() : TEXT("none"),
				S.BloomDirtMaskIntensity, S.bOverride_BloomDirtMaskIntensity ? 1 : 0, S.VignetteIntensity, S.bOverride_VignetteIntensity ? 1 : 0, S.BloomIntensity, S.LensFlareIntensity, S.FilmGrainIntensity);
			for (const FWeightedBlendable& B : S.WeightedBlendables.Array) { UE_LOG(LogTwinArchitect, Log, TEXT("ta.ppv:   blendable %s weight %.2f"), B.Object ? *B.Object->GetPathName() : TEXT("(none)"), B.Weight); }
		}
	}));
