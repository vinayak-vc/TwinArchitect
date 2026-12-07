#include "Misc/AutomationTest.h"
#include "Environment/TAEnvironmentService.h"
#include "Components/LightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Tests/AutomationEditorCommon.h"

namespace TAEnvTestUtil
{
	template <typename T>
	static int32 CountActors(UWorld* World)
	{
		int32 N = 0;
		for (TActorIterator<T> It(World); It; ++It)
		{
			++N;
		}
		return N;
	}
}

// Reference values: full NOAA spreadsheet algorithm (Julian-century form), computed independently.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTASolarPositionTest,
	"TwinArchitect.Env.SolarPosition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTASolarPositionTest::RunTest(const FString& Parameters)
{
	struct FCase { const TCHAR* Name; double Lat, Lon; int32 Tz, Doy; float Hours; float RefEl, RefAz; };
	const FCase Cases[] = {
		{ TEXT("Doha 2026-12-04 08:00 +3"),      25.3060, 51.5216, 3, 338, 8.0f,  21.40f, 129.41f },
		{ TEXT("Doha 2026-06-21 15:00 +3"),      25.3060, 51.5216, 3, 172, 15.0f, 43.73f, 279.01f },
		{ TEXT("Greenwich 2026-03-20 12:00 +0"), 51.4779, -0.0015, 0, 79,  12.0f, 38.45f, 177.62f },
		{ TEXT("Sydney 2026-01-15 09:30 +10"),  -33.8688, 151.2093, 10, 15, 9.5f, 53.74f, 79.63f },
	};
	for (const FCase& C : Cases)
	{
		float El = 0.f, Az = 0.f;
		UTAEnvironmentService::ComputeSolarPosition(C.Lat, C.Lon, C.Doy, C.Hours, C.Tz, El, Az);
		TestTrue(FString::Printf(TEXT("%s elevation %.2f vs %.2f (±1°)"), C.Name, El, C.RefEl), FMath::Abs(El - C.RefEl) <= 1.f);
		TestTrue(FString::Printf(TEXT("%s azimuth %.2f vs %.2f (±1°)"), C.Name, Az, C.RefAz), FMath::Abs(Az - C.RefAz) <= 1.f);
	}

	// Solstice noon physics at Doha: max elevation 90 - |lat - decl|, solar noon near 11:35 local.
	auto ScanNoon = [](int32 Doy, float& OutMaxEl, float& OutAtHours)
	{
		OutMaxEl = -90.f;
		OutAtHours = 0.f;
		for (float H = 10.f; H <= 14.f; H += 1.f / 60.f)
		{
			float El, Az;
			UTAEnvironmentService::ComputeSolarPosition(25.3060, 51.5216, Doy, H, 3, El, Az);
			if (El > OutMaxEl) { OutMaxEl = El; OutAtHours = H; }
		}
	};
	float MaxEl, At;
	ScanNoon(172, MaxEl, At);
	TestTrue(FString::Printf(TEXT("June solstice noon elevation %.2f ≈ 88.1"), MaxEl), FMath::Abs(MaxEl - 88.13f) <= 1.f);
	TestTrue(FString::Printf(TEXT("June solar noon at %.3f h ≈ 11.60"), At), FMath::Abs(At - 11.60f) <= 5.f / 60.f);
	ScanNoon(355, MaxEl, At);
	TestTrue(FString::Printf(TEXT("December solstice noon elevation %.2f ≈ 41.3"), MaxEl), FMath::Abs(MaxEl - 41.25f) <= 1.f);

	// Midnight is well below the horizon; 08:00 sun is in the east.
	float El, Az;
	UTAEnvironmentService::ComputeSolarPositionAuto(25.3060, 51.5216, 338, 0.f, El, Az);
	TestTrue(TEXT("midnight below horizon"), El < -30.f);
	UTAEnvironmentService::ComputeSolarPositionAuto(25.3060, 51.5216, 338, 8.f, El, Az);
	TestTrue(TEXT("08:00 sun in the east half"), Az > 45.f && Az < 180.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAEnvHelpersTest,
	"TwinArchitect.Env.Helpers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAEnvHelpersTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Doha zone"), UTAEnvironmentService::TimezoneForLongitude(51.5216), 3);
	TestEqual(TEXT("London zone"), UTAEnvironmentService::TimezoneForLongitude(-0.1), 0);
	TestEqual(TEXT("New York zone"), UTAEnvironmentService::TimezoneForLongitude(-74.0), -5);

	TestEqual(TEXT("Morning"), UTAEnvironmentService::GetPresetHours(ETATimePreset::Morning), 8.f);
	TestEqual(TEXT("Afternoon"), UTAEnvironmentService::GetPresetHours(ETATimePreset::Afternoon), 15.f);
	TestEqual(TEXT("Evening"), UTAEnvironmentService::GetPresetHours(ETATimePreset::Evening), 18.5f);
	TestEqual(TEXT("Night"), UTAEnvironmentService::GetPresetHours(ETATimePreset::Night), 22.f);

	TestEqual(TEXT("night alpha below -4"), UTAEnvironmentService::ComputeNightEmissiveAlpha(-10.f), 1.f);
	TestEqual(TEXT("night alpha above +6"), UTAEnvironmentService::ComputeNightEmissiveAlpha(10.f), 0.f);
	TestTrue(TEXT("night alpha midpoint"), FMath::IsNearlyEqual(UTAEnvironmentService::ComputeNightEmissiveAlpha(1.f), 0.5f, 0.001f));
	float Prev = 1.f;
	for (float E = -4.f; E <= 6.f; E += 0.25f)
	{
		const float A = UTAEnvironmentService::ComputeNightEmissiveAlpha(E);
		TestTrue(TEXT("night alpha is monotonic (no pops)"), A <= Prev + 1e-5f);
		Prev = A;
	}

	float MinEV, MaxEV;
	UTAEnvironmentService::ComputeExposureRange(0.f, MinEV, MaxEV);
	TestTrue(TEXT("day exposure is a range"), MaxEV > MinEV);
	UTAEnvironmentService::ComputeExposureRange(1.f, MinEV, MaxEV);
	TestEqual(TEXT("night exposure is pinned"), MinEV, MaxEV);

	// BT-131: the look grade. Day is a little darker with more contrast and less bloom than the engine defaults; night is neutral; no values blow up.
	for (int32 Q = 0; Q <= 3; ++Q)
	{
		const UTAEnvironmentService::FLookGrade Day = UTAEnvironmentService::ComputeLookGrade(0.f, Q);
		const UTAEnvironmentService::FLookGrade Night = UTAEnvironmentService::ComputeLookGrade(1.f, Q);
		TestTrue(TEXT("day exposure is lifted a little, never more than +1 EV"), Day.ExposureBias > 0.f && Day.ExposureBias <= 1.f);
		TestTrue(TEXT("day bloom is below the engine default (no glowing walls)"), Day.Bloom < 0.675f);
		TestTrue(TEXT("contrast and saturation stay in a sane range"), Day.Contrast >= 1.f && Day.Contrast <= 1.2f && Day.Saturation >= 1.f && Day.Saturation <= 1.2f);
		TestEqual(TEXT("night exposure bias is neutral (exposure is pinned there)"), Night.ExposureBias, 0.f);
		TestEqual(TEXT("night contrast is neutral"), Night.Contrast, 1.f);
		TestEqual(TEXT("night saturation is neutral"), Night.Saturation, 1.f);
	}
	TestTrue(TEXT("higher quality darkens noon more and adds more contrast"), UTAEnvironmentService::ComputeLookGrade(0.f, 3).ExposureBias <= UTAEnvironmentService::ComputeLookGrade(0.f, 0).ExposureBias
		&& UTAEnvironmentService::ComputeLookGrade(0.f, 3).Contrast >= UTAEnvironmentService::ComputeLookGrade(0.f, 0).Contrast);
	TestEqual(TEXT("an out-of-range level is clamped"), UTAEnvironmentService::ComputeLookGrade(0.f, 99).Contrast, UTAEnvironmentService::ComputeLookGrade(0.f, 3).Contrast);

	// BT-11 (owner PIE 2026-12-04): night rendered pure black. Moonlit ground must be dark but readable,
	// and the full-night facade glow must stand out without blowing out to white.
	const float MoonlitRatio = UTAEnvironmentService::ComputeMoonlitGroundToMidGreyRatio();
	TestTrue(*FString::Printf(TEXT("moonlit ground is readable at night (%.3f x middle grey, want 0.2..1.0)"), MoonlitRatio),
		MoonlitRatio >= 0.2f && MoonlitRatio <= 1.0f);
	const float NightMidGrey = 0.125f * FMath::Pow(2.f, MinEV);
	const float GlowRatio = UTAEnvironmentService::GetFacadeNightEmissiveMax() / NightMidGrey;
	TestTrue(*FString::Printf(TEXT("night facade glow stands out without blowing out (%.2f x middle grey, want 2..8)"), GlowRatio),
		GlowRatio >= 2.f && GlowRatio <= 8.f);

	const FDateTime Today(2026, 12, 4);
	TestEqual(TEXT("unset date -> today"), UTAEnvironmentService::ResolveDayOfYear(FDateTime(), Today), 338);
	TestEqual(TEXT("set date wins"), UTAEnvironmentService::ResolveDayOfYear(FDateTime(2026, 6, 21), Today), 172);

	// Direction: with east=+X, north=-Y, a morning sun (az 90) shines west and down; a noon sun (az 180) shines north.
	const FVector East(1, 0, 0), North(0, -1, 0);
	const FVector Morning = UTAEnvironmentService::SunLightRotation(20.f, 90.f, East, North).Vector();
	TestTrue(TEXT("morning light travels west"), FVector::DotProduct(Morning, East) < -0.9f);
	TestTrue(TEXT("morning light travels down"), Morning.Z < 0.f);
	const FVector Noon = UTAEnvironmentService::SunLightRotation(60.f, 180.f, East, North).Vector();
	TestTrue(TEXT("noon light travels north"), FVector::DotProduct(Noon, North) > 0.4f);
	TestTrue(TEXT("noon light steep"), Noon.Z < -0.8f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAEnvRigTest,
	"TwinArchitect.Env.LightingRig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAEnvRigTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	UTAEnvironmentService* Env = World->GetSubsystem<UTAEnvironmentService>();
	if (!TestNotNull(TEXT("service"), Env))
	{
		return false;
	}

	const int32 LightsBefore = TAEnvTestUtil::CountActors<ADirectionalLight>(World);
	Env->EnsureLightingRig();
	Env->EnsureLightingRig(); // idempotent
	TestNotNull(TEXT("sun"), Env->GetSunLight());
	TestNotNull(TEXT("moon"), Env->GetMoonLight());
	TestTrue(TEXT("sun and moon are different"), Env->GetSunLight() != Env->GetMoonLight());
	TestTrue(TEXT("at most sun + moon added"), TAEnvTestUtil::CountActors<ADirectionalLight>(World) <= LightsBefore + 2);
	TestEqual(TEXT("one sky atmosphere"), TAEnvTestUtil::CountActors<ASkyAtmosphere>(World), 1);
	TestEqual(TEXT("one sky light"), TAEnvTestUtil::CountActors<ASkyLight>(World), 1);
	TestEqual(TEXT("one height fog"), TAEnvTestUtil::CountActors<AExponentialHeightFog>(World), 1);
	TestEqual(TEXT("one volumetric cloud"), TAEnvTestUtil::CountActors<AVolumetricCloud>(World), 1);
	APostProcessVolume* PPV = Env->GetExposureVolume();
	if (!TestNotNull(TEXT("exposure volume"), PPV))
	{
		return false;
	}
	TestTrue(TEXT("exposure volume unbound"), PPV->bUnbound);

	int32 NightEvents = 0;
	float LastAlpha = -1.f;
	Env->OnNightAlphaChanged.AddLambda([&](float A) { ++NightEvents; LastAlpha = A; });

	Env->SetTimeOfDay(0.f);
	TestTrue(TEXT("midnight: night"), Env->GetNightAlpha() > 0.99f);
	TestEqual(TEXT("midnight: sun off"), Env->GetSunLight()->GetLightComponent()->Intensity, 0.f);
	TestTrue(TEXT("midnight: moon on"), Env->GetMoonLight()->GetLightComponent()->Intensity > 0.f);
	TestEqual(TEXT("midnight: exposure pinned"), PPV->Settings.AutoExposureMinBrightness, PPV->Settings.AutoExposureMaxBrightness);
	TestTrue(TEXT("street-light hook fired"), NightEvents > 0 && LastAlpha > 0.99f);

	Env->SetTimeOfDay(12.f);
	TestTrue(TEXT("noon: day"), Env->GetNightAlpha() < 0.01f);
	TestTrue(TEXT("noon: sun on"), Env->GetSunLight()->GetLightComponent()->Intensity > 0.f);
	TestEqual(TEXT("noon: moon off"), Env->GetMoonLight()->GetLightComponent()->Intensity, 0.f);
	TestTrue(TEXT("noon: light points down"), Env->GetSunLight()->GetActorForwardVector().Z < 0.f);

	// Preset animation: 1.5 s, eased, lands exactly on the preset.
	Env->ApplyPreset(ETATimePreset::Evening);
	TestTrue(TEXT("animating"), Env->IsAnimating());
	Env->Tick(0.75f);
	TestTrue(TEXT("halfway between 12 and 18.5"), Env->GetTimeOfDay() > 12.f && Env->GetTimeOfDay() < 18.5f);
	Env->Tick(1.0f);
	TestFalse(TEXT("animation done"), Env->IsAnimating());
	TestEqual(TEXT("lands on 18:30"), Env->GetTimeOfDay(), 18.5f);

	// A slider change cancels the animation and applies directly.
	Env->ApplyPreset(ETATimePreset::Morning);
	Env->SetTimeOfDay(10.f);
	TestFalse(TEXT("slider cancels animation"), Env->IsAnimating());
	TestEqual(TEXT("slider time"), Env->GetTimeOfDay(), 10.f);
	return true;
}

// ---------------------------------------------------------------------------
// BT-45 / card 42: weather
// ---------------------------------------------------------------------------

#include "Components/ExponentialHeightFogComponent.h"
#include "Environment/TAPrecipitationActor.h"
#include "Environment/TAWeather.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAEnvWeatherParamsTest,
	"TwinArchitect.Env.WeatherParams",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAEnvWeatherParamsTest::RunTest(const FString& Parameters)
{
	const FTAWeatherParams Sunny = UTAWeatherLibrary::GetWeatherParams(ETAWeather::Sunny);
	const FTAWeatherParams Cloudy = UTAWeatherLibrary::GetWeatherParams(ETAWeather::Cloudy);
	const FTAWeatherParams Rainy = UTAWeatherLibrary::GetWeatherParams(ETAWeather::Rainy);
	const FTAWeatherParams Snowy = UTAWeatherLibrary::GetWeatherParams(ETAWeather::Snowy);
	const FTAWeatherParams Foggy = UTAWeatherLibrary::GetWeatherParams(ETAWeather::Foggy);

	// Each type matches its name.
	TestTrue(TEXT("sunny: no precipitation, dry"), Sunny.Rain == 0.f && Sunny.Snow == 0.f && Sunny.Wetness == 0.f);
	TestTrue(TEXT("cloudy: more cloud than sunny"), Cloudy.CloudCoverage > Sunny.CloudCoverage);
	TestTrue(TEXT("cloudy: dimmer sun, flatter sky"), Cloudy.SunScale < Sunny.SunScale && Cloudy.SkyLightScale < Sunny.SkyLightScale);
	TestTrue(TEXT("rainy: rain + wet"), Rainy.Rain == 1.f && Rainy.Wetness == 1.f && Rainy.Snow == 0.f);
	TestTrue(TEXT("rainy: darker than cloudy"), Rainy.SunScale < Cloudy.SunScale && Rainy.CloudCoverage > Cloudy.CloudCoverage);
	TestTrue(TEXT("rainy: light fog"), Rainy.FogDensity > Sunny.FogDensity && Rainy.FogDensity < Foggy.FogDensity);
	TestTrue(TEXT("snowy: snow + whitening, no rain"), Snowy.Snow == 1.f && Snowy.SnowCover > 0.f && Snowy.Rain == 0.f);
	TestTrue(TEXT("snowy: cool white balance"), Snowy.WhiteTemp < 6500.f);
	TestTrue(TEXT("foggy: volumetric fog"), Foggy.VolumetricFog > 0.99f);
	TestEqual(TEXT("foggy: ~300 m visibility"), UTAWeatherLibrary::VisibilityForFogDensity(Foggy.FogDensity), 300.f, 1.f);

	// Fog math round-trips.
	TestEqual(TEXT("fog density for 300 m"), UTAWeatherLibrary::FogDensityForVisibility(300.f), 0.1f, 1e-5f);
	TestEqual(TEXT("visibility round-trip"), UTAWeatherLibrary::VisibilityForFogDensity(UTAWeatherLibrary::FogDensityForVisibility(1234.f)), 1234.f, 0.1f);

	// Blend: endpoints, midpoint, clamping.
	const FTAWeatherParams Mid = UTAWeatherLibrary::BlendWeatherParams(Sunny, Rainy, 0.5f);
	TestEqual(TEXT("blend mid rain"), Mid.Rain, 0.5f);
	TestEqual(TEXT("blend mid fog"), Mid.FogDensity, (Sunny.FogDensity + Rainy.FogDensity) * 0.5f, 1e-6f);
	TestEqual(TEXT("blend clamps high"), UTAWeatherLibrary::BlendWeatherParams(Sunny, Rainy, 3.f).Rain, 1.f);
	TestEqual(TEXT("blend clamps low"), UTAWeatherLibrary::BlendWeatherParams(Sunny, Rainy, -1.f).Rain, 0.f);

	// Precipitation fades with camera height.
	TestEqual(TEXT("ground: full"), UTAWeatherLibrary::PrecipitationHeightFade(50.f), 1.f);
	TestEqual(TEXT("1500 m: none"), UTAWeatherLibrary::PrecipitationHeightFade(1500.f), 0.f);
	const float Mid900 = UTAWeatherLibrary::PrecipitationHeightFade(900.f);
	TestTrue(TEXT("900 m: partial"), Mid900 > 0.f && Mid900 < 1.f);

	// Console parsing.
	ETAWeather W;
	TestTrue(TEXT("parse Rainy"), UTAWeatherLibrary::ParseWeather(TEXT(" Rainy "), W) && W == ETAWeather::Rainy);
	TestTrue(TEXT("parse foggy"), UTAWeatherLibrary::ParseWeather(TEXT("foggy"), W) && W == ETAWeather::Foggy);
	TestFalse(TEXT("reject hail"), UTAWeatherLibrary::ParseWeather(TEXT("hail"), W));

	TestEqual(TEXT("rain mesh triangles"), ATAPrecipitationActor::TrianglesForParticles(ATAPrecipitationActor::RainParticleCount), 16000);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAEnvWeatherTest,
	"TwinArchitect.Env.Weather",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAEnvWeatherTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTAEnvironmentService* Env = World ? World->GetSubsystem<UTAEnvironmentService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Env))
	{
		return false;
	}
	Env->EnsureLightingRig();
	Env->EnsureLightingRig();
	TestEqual(TEXT("one precipitation actor"), TAEnvTestUtil::CountActors<ATAPrecipitationActor>(World), 1);
	ATAPrecipitationActor* Precip = Env->GetPrecipitationActor();
	AExponentialHeightFog* Fog = Env->GetHeightFog();
	if (!TestNotNull(TEXT("precipitation"), Precip) || !TestNotNull(TEXT("fog"), Fog))
	{
		return false;
	}
	UExponentialHeightFogComponent* FogC = Fog->GetComponent();

	// Instant weather (project load path).
	Env->SetTimeOfDay(12.f);
	Env->SetWeather(ETAWeather::Sunny, true);
	const float SunnySun = Env->GetSunLight()->GetLightComponent()->Intensity;
	Env->SetWeather(ETAWeather::Rainy, true);
	TestEqual(TEXT("rainy now"), Env->GetWeather(), ETAWeather::Rainy);
	TestFalse(TEXT("instant: no blend"), Env->IsWeatherBlending());
	TestEqual(TEXT("rainy: rain on"), Precip->GetRainIntensity(), 1.f);
	TestEqual(TEXT("rainy: fog density"), FogC->FogDensity, UTAWeatherLibrary::GetWeatherParams(ETAWeather::Rainy).FogDensity, 1e-6f);
	TestTrue(TEXT("rainy: dimmer sun"), Env->GetSunLight()->GetLightComponent()->Intensity < SunnySun);

	// Wet parameter collection (asset from Tools/CreateWeatherAssets.py).
	if (UMaterialParameterCollection* MPC = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Environment/MPC_TA_Weather.MPC_TA_Weather")))
	{
		float Wet = -1.f;
		World->GetParameterCollectionInstance(MPC)->GetScalarParameterValue(TEXT("Wetness"), Wet);
		TestEqual(TEXT("MPC wetness"), Wet, 1.f);
	}
	else
	{
		AddError(TEXT("MPC_TA_Weather missing: run Tools/CreateWeatherAssets.py"));
	}

	// Rain is visible near the ground and fades away high above the city.
	Precip->UpdateForCamera(FVector(0, 0, 5000), FRotator(-10, 0, 0), 0.016f);
	TestTrue(TEXT("rain visible at 50 m"), Precip->IsRainVisible());
	Precip->UpdateForCamera(FVector(0, 0, 200000), FRotator(-60, 0, 0), 0.016f);
	TestFalse(TEXT("rain hidden at 2 km"), Precip->IsRainVisible());

	// Smooth 2 s blend Rainy -> Foggy.
	Env->SetWeather(ETAWeather::Foggy);
	TestTrue(TEXT("blending"), Env->IsWeatherBlending());
	Env->TickWeather(1.f);
	const float RainMid = Precip->GetRainIntensity();
	TestTrue(TEXT("halfway: rain fading"), RainMid > 0.f && RainMid < 1.f);
	Env->TickWeather(1.1f);
	TestFalse(TEXT("blend done"), Env->IsWeatherBlending());
	TestEqual(TEXT("foggy: rain off"), Precip->GetRainIntensity(), 0.f);
	TestEqual(TEXT("foggy: ~300 m"), UTAWeatherLibrary::VisibilityForFogDensity(FogC->FogDensity), 300.f, 1.f);
	TestTrue(TEXT("foggy: volumetric fog on"), FogC->bEnableVolumetricFog);

	// Weather and time combine: rain at night.
	Env->SetTimeOfDay(22.f);
	Env->SetWeather(ETAWeather::Rainy, true);
	TestTrue(TEXT("night"), Env->GetNightAlpha() > 0.99f);
	TestEqual(TEXT("rain at night"), Precip->GetRainIntensity(), 1.f);
	TestEqual(TEXT("time kept"), Env->GetTimeOfDay(), 22.f);

	// Snow.
	Env->SetWeather(ETAWeather::Snowy, true);
	TestEqual(TEXT("snowy: snow on"), Precip->GetSnowIntensity(), 1.f);
	TestEqual(TEXT("snowy: rain off"), Precip->GetRainIntensity(), 0.f);
	return true;
}
