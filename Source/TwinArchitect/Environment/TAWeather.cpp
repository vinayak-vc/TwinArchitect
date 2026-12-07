#include "Environment/TAWeather.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"

FTAWeatherParams UTAWeatherLibrary::GetWeatherParams(ETAWeather Weather)
{
	FTAWeatherParams P; // Sunny defaults: clear sky, a few low clouds, ~6 km visibility
	switch (Weather)
	{
	case ETAWeather::Sunny:
		P.FogDensity = FogDensityForVisibility(6000.f);
		break;
	case ETAWeather::Cloudy:
		P.CloudCoverage = 0.35f;
		P.StormClouds = 0.35f;
		P.SunScale = 0.45f;
		P.SkyLightScale = 0.7f;
		P.FogDensity = FogDensityForVisibility(2500.f);
		P.WhiteTemp = 6300.f;
		break;
	case ETAWeather::Rainy:
		P.CloudCoverage = 0.6f;
		P.StormClouds = 0.85f;
		P.SunScale = 0.2f;
		P.SkyLightScale = 0.45f;
		P.FogDensity = FogDensityForVisibility(1000.f); // light fog
		P.Wetness = 1.f;
		P.Rain = 1.f;
		P.WhiteTemp = 6200.f;
		break;
	case ETAWeather::Snowy:
		P.CloudCoverage = 0.5f;
		P.StormClouds = 0.5f;
		P.SunScale = 0.35f;
		P.SkyLightScale = 0.65f;
		P.FogDensity = FogDensityForVisibility(1200.f);
		P.SnowCover = 0.6f; // light ground whitening
		P.Snow = 1.f;
		P.WhiteTemp = 5600.f; // cool white balance
		break;
	case ETAWeather::Foggy:
		P.CloudCoverage = 0.1f;
		P.StormClouds = 0.2f;
		P.SunScale = 0.5f;
		P.SkyLightScale = 0.8f;
		P.FogDensity = FogDensityForVisibility(300.f);
		P.VolumetricFog = 1.f;
		P.Wetness = 0.2f;
		P.WhiteTemp = 6400.f;
		break;
	default:
		break;
	}
	return P;
}

FTAWeatherParams UTAWeatherLibrary::BlendWeatherParams(const FTAWeatherParams& A, const FTAWeatherParams& B, float Alpha)
{
	const float T = FMath::Clamp(Alpha, 0.f, 1.f);
	FTAWeatherParams R;
	R.CloudCoverage = FMath::Lerp(A.CloudCoverage, B.CloudCoverage, T);
	R.StormClouds = FMath::Lerp(A.StormClouds, B.StormClouds, T);
	R.SunScale = FMath::Lerp(A.SunScale, B.SunScale, T);
	R.SkyLightScale = FMath::Lerp(A.SkyLightScale, B.SkyLightScale, T);
	R.FogDensity = FMath::Lerp(A.FogDensity, B.FogDensity, T);
	R.VolumetricFog = FMath::Lerp(A.VolumetricFog, B.VolumetricFog, T);
	R.Wetness = FMath::Lerp(A.Wetness, B.Wetness, T);
	R.SnowCover = FMath::Lerp(A.SnowCover, B.SnowCover, T);
	R.Rain = FMath::Lerp(A.Rain, B.Rain, T);
	R.Snow = FMath::Lerp(A.Snow, B.Snow, T);
	R.WhiteTemp = FMath::Lerp(A.WhiteTemp, B.WhiteTemp, T);
	return R;
}

float UTAWeatherLibrary::FogDensityForVisibility(float VisibilityMeters)
{
	// extinction (1/cm) = FogDensity / 1000; visibility (cm) = 3 / extinction  =>  FogDensity = 3000 / (V_m * 100)
	return 30.f / FMath::Max(VisibilityMeters, 1.f);
}

float UTAWeatherLibrary::VisibilityForFogDensity(float FogDensity)
{
	return 30.f / FMath::Max(FogDensity, KINDA_SMALL_NUMBER);
}

float UTAWeatherLibrary::PrecipitationHeightFade(float CameraHeightMeters)
{
	const float T = FMath::Clamp((CameraHeightMeters - 300.f) / (1500.f - 300.f), 0.f, 1.f);
	return 1.f - T * T * (3.f - 2.f * T);
}

bool UTAWeatherLibrary::ParseWeather(const FString& Text, ETAWeather& OutWeather)
{
	const FString S = Text.TrimStartAndEnd().ToLower();
	if (S == TEXT("sunny"))  { OutWeather = ETAWeather::Sunny;  return true; }
	if (S == TEXT("cloudy")) { OutWeather = ETAWeather::Cloudy; return true; }
	if (S == TEXT("rainy"))  { OutWeather = ETAWeather::Rainy;  return true; }
	if (S == TEXT("snowy"))  { OutWeather = ETAWeather::Snowy;  return true; }
	if (S == TEXT("foggy"))  { OutWeather = ETAWeather::Foggy;  return true; }
	return false;
}

bool UTAWeatherLibrary::ConnectWorldPositionOffset(UMaterial* Material, UMaterialExpression* Expression)
{
#if WITH_EDITORONLY_DATA
	if (!Material || !Expression)
	{
		return false;
	}
	Material->Modify();
	Material->GetEditorOnlyData()->WorldPositionOffset.Connect(0, Expression);
	return true;
#else
	return false;
#endif
}

float UTAWeatherLibrary::ScenarioRainScale(float MmPerHour)
{
	const float T = FMath::Clamp(FMath::IsFinite(MmPerHour) ? MmPerHour : 0.f, 0.f, 60.f) / 60.f;
	return FMath::Lerp(0.3f, 2.0f, T);
}

float UTAWeatherLibrary::ScenarioFogScale(float MmPerHour)
{
	const float T = FMath::Clamp(FMath::IsFinite(MmPerHour) ? MmPerHour : 0.f, 0.f, 60.f) / 60.f;
	return FMath::Lerp(1.0f, 2.5f, T);
}
