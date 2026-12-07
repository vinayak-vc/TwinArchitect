#include "Core/TAGraphicsQuality.h"
#include "Core/TALog.h"
#include "HAL/IConsoleManager.h"

int32 FTAGraphicsQuality::Current = FTAGraphicsQuality::DefaultLevel;

FTAGraphicsQuality::FPreset FTAGraphicsQuality::GetPreset(int32 Level)
{
	FPreset P;
	switch (Clamp(Level))
	{
	case 0:
		P.ShadowQuality = 0; P.PostProcessQuality = 0; P.AntiAliasingQuality = 0; P.ViewDistanceQuality = 0;
		P.GlobalIlluminationQuality = 0; P.ReflectionQuality = 0; P.EffectsQuality = 0; P.ScreenPercentage = 70.f; break;
	case 1:
		P.ShadowQuality = 1; P.PostProcessQuality = 1; P.AntiAliasingQuality = 1; P.ViewDistanceQuality = 1;
		P.GlobalIlluminationQuality = 1; P.ReflectionQuality = 1; P.EffectsQuality = 1; P.ScreenPercentage = 85.f; break;
	case 3:
		P.ShadowQuality = 3; P.PostProcessQuality = 3; P.AntiAliasingQuality = 3; P.ViewDistanceQuality = 3;
		P.GlobalIlluminationQuality = 3; P.ReflectionQuality = 3; P.EffectsQuality = 3; P.ScreenPercentage = 100.f; break;
	default: break; // High
	}
	return P;
}

FString FTAGraphicsQuality::GetName(int32 Level)
{
	static const TCHAR* Names[] = { TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Cinematic") };
	return Names[Clamp(Level)];
}

int32 FTAGraphicsQuality::Apply(int32 Level)
{
	Level = Clamp(Level);
	const FPreset P = GetPreset(Level);
	int32 Set = 0;
	auto SetInt = [&Set](const TCHAR* Name, int32 V)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name)) { Var->Set(V, ECVF_SetByGameSetting); ++Set; }
	};
	SetInt(TEXT("sg.ShadowQuality"), P.ShadowQuality);
	SetInt(TEXT("sg.PostProcessQuality"), P.PostProcessQuality);
	SetInt(TEXT("sg.AntiAliasingQuality"), P.AntiAliasingQuality);
	SetInt(TEXT("sg.ViewDistanceQuality"), P.ViewDistanceQuality);
	SetInt(TEXT("sg.GlobalIlluminationQuality"), P.GlobalIlluminationQuality);
	SetInt(TEXT("sg.ReflectionQuality"), P.ReflectionQuality);
	SetInt(TEXT("sg.EffectsQuality"), P.EffectsQuality);
	if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))
	{
		Var->Set(P.ScreenPercentage, ECVF_SetByGameSetting);
		++Set;
	}
	Current = Level;
	UE_LOG(LogTwinArchitect, Log, TEXT("Graphics quality %d (%s): %d variables set"), Level, *GetName(Level), Set);
	return Set;
}

static FAutoConsoleCommand GTAQualityCmd(
	TEXT("ta.quality"),
	TEXT("Graphics quality preset: ta.quality 0 (Low) | 1 (Medium) | 2 (High) | 3 (Cinematic); no argument prints the current one."),
	FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& Args)
	{
		if (Args.Num() >= 1 && Args[0].IsNumeric()) { FTAGraphicsQuality::Apply(FCString::Atoi(*Args[0])); }
		else { UE_LOG(LogTwinArchitect, Log, TEXT("ta.quality: %d (%s)"), FTAGraphicsQuality::GetCurrent(), *FTAGraphicsQuality::GetName(FTAGraphicsQuality::GetCurrent())); }
	}));
