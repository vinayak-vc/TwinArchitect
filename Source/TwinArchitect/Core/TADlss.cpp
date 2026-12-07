#include "Core/TADlss.h"
#include "Core/TALog.h"
#include "DLSSLibrary.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

namespace TADlssPrivate
{
	static bool bApplied = false;

	static bool ModeFromWord(const FString& W, UDLSSMode& Out)
	{
		if (W == TEXT("dlaa")) { Out = UDLSSMode::DLAA; return true; }
		if (W == TEXT("ultraquality")) { Out = UDLSSMode::UltraQuality; return true; }
		if (W == TEXT("quality")) { Out = UDLSSMode::Quality; return true; }
		if (W == TEXT("balanced")) { Out = UDLSSMode::Balanced; return true; }
		if (W == TEXT("performance")) { Out = UDLSSMode::Performance; return true; }
		if (W == TEXT("ultra") || W == TEXT("ultraperformance")) { Out = UDLSSMode::UltraPerformance; return true; }
		return false;
	}
}

bool FTADlss::IsKnownWord(const FString& Word)
{
	UDLSSMode M;
	return Word == TEXT("off") || Word == TEXT("auto") || TADlssPrivate::ModeFromWord(Word.ToLower(), M);
}

FString FTADlss::Apply(UWorld* World, const FString& WordIn)
{
	const FString Word = WordIn.ToLower();
	if (!UDLSSLibrary::IsDLSSSupported()) { return FString(); }
	if (Word == TEXT("off"))
	{
		UDLSSLibrary::SetDLSSMode(World, UDLSSMode::Off);
		UDLSSLibrary::EnableDLSS(false);
		return TEXT("off");
	}
	UDLSSMode Mode = UDLSSMode::Balanced;
	if (Word != TEXT("auto") && !TADlssPrivate::ModeFromWord(Word, Mode)) { return FString(); }
	if (Word == TEXT("auto")) { Mode = UDLSSLibrary::GetDefaultDLSSMode(); }
	if (!UDLSSLibrary::IsDLSSModeSupported(Mode))
	{
		// fall back to the nearest supported mode, best quality first
		bool bFound = false;
		for (const UDLSSMode Try : { UDLSSMode::Balanced, UDLSSMode::Quality, UDLSSMode::Performance, UDLSSMode::UltraPerformance })
		{
			if (UDLSSLibrary::IsDLSSModeSupported(Try)) { Mode = Try; bFound = true; break; }
		}
		if (!bFound) { return FString(); }
	}
	UDLSSLibrary::EnableDLSS(true);
	UDLSSLibrary::SetDLSSMode(World, Mode);
	return StaticEnum<UDLSSMode>() ? StaticEnum<UDLSSMode>()->GetNameStringByValue(static_cast<int64>(Mode)) : FString(TEXT("on"));
}

FString FTADlss::ApplyDefault(UWorld* World)
{
	if (TADlssPrivate::bApplied) { return FString(); }
	TADlssPrivate::bApplied = true; // once per run: the owner can change it with ta.dlss afterwards
	const FString Used = Apply(World, TEXT("balanced"));
	UE_LOG(LogTwinArchitect, Log, TEXT("DLSS: %s"), Used.IsEmpty() ? TEXT("not available on this GPU / driver / renderer (normal upscaling is used).") : *FString::Printf(TEXT("on, %s mode."), *Used));
	return Used;
}

static FAutoConsoleCommandWithWorldAndArgs GTADlssCmd(
	TEXT("ta.dlss"),
	TEXT("DLSS upscaling: ta.dlss off | auto | dlaa | quality | balanced | performance | ultra. No argument prints the state."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() >= 1)
		{
			if (!FTADlss::IsKnownWord(Args[0])) { UE_LOG(LogTwinArchitect, Log, TEXT("ta.dlss: unknown mode \"%s\"."), *Args[0]); return; }
			const FString Used = FTADlss::Apply(World, Args[0]);
			UE_LOG(LogTwinArchitect, Log, TEXT("ta.dlss: %s"), Used.IsEmpty() ? TEXT("not available here.") : *Used);
			return;
		}
		UE_LOG(LogTwinArchitect, Log, TEXT("ta.dlss: supported=%d enabled=%d"), UDLSSLibrary::IsDLSSSupported() ? 1 : 0, UDLSSLibrary::IsDLSSEnabled() ? 1 : 0);
	}));
