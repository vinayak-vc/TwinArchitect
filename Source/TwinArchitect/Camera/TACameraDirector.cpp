#include "Camera/TACameraDirector.h"
#include "Camera/TAMapPawn.h"
#include "Camera/TAPlayerController.h"
#include "Components/TAComponentService.h"
#include "Core/TALog.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Geo/TAGeoSubsystem.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UI/TACineOverlayWidget.h"

FString UTACameraDirector::GetShippedDir()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Data") / TEXT("Showcase"));
}

FString UTACameraDirector::GetUserDir()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Showcase"));
}

TArray<FString> UTACameraDirector::ListScripts()
{
	TArray<FString> Names;
	for (const FString& Dir : { GetUserDir(), GetShippedDir() })
	{
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.json")), true, false);
		for (const FString& File : Files)
		{
			Names.AddUnique(FPaths::GetBaseFilename(File));
		}
	}
	Names.Sort();
	return Names;
}

FString UTACameraDirector::ResolveScriptPath(const FString& NameOrPath) const
{
	if (NameOrPath.EndsWith(TEXT(".json"), ESearchCase::IgnoreCase) && !FPaths::IsRelative(NameOrPath))
	{
		return NameOrPath;
	}
	// A bare name only: no folders, so a script can never be read from outside the two showcase folders by name.
	const FString Base = FPaths::GetBaseFilename(NameOrPath);
	if (Base.IsEmpty() || NameOrPath.Contains(TEXT("/")) || NameOrPath.Contains(TEXT("\\")) || NameOrPath.Contains(TEXT("..")))
	{
		return FString();
	}
	for (const FString& Dir : { GetUserDir(), GetShippedDir() })
	{
		const FString Path = Dir / (Base + TEXT(".json"));
		if (IFileManager::Get().FileExists(*Path))
		{
			return Path;
		}
	}
	return FString();
}

ATAMapPawn* UTACameraDirector::FindPawn() const
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	return PC ? Cast<ATAMapPawn>(PC->GetPawn()) : nullptr;
}

bool UTACameraDirector::GetCurrentPose(FTACinePose& OutPose) const
{
	UWorld* World = GetWorld();
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	ATAMapPawn* Pawn = FindPawn();
	if (!Geo || !Pawn || !Geo->IsMapReady())
	{
		return false;
	}
	FVector Target;
	float Heading, Pitch, Distance;
	Pawn->GetPose(Target, Heading, Pitch, Distance);
	const FTAGeoPoint Where = Geo->WorldToGeo(Target);
	if (!UTAGeoSubsystem::IsValidLatLon(Where.Lat, Where.Lon))
	{
		return false;
	}
	OutPose.Lat = Where.Lat;
	OutPose.Lon = Where.Lon;
	OutPose.AltM = Where.Alt;
	OutPose.HeadingDeg = Heading;
	OutPose.PitchDeg = Pitch;
	OutPose.DistanceM = Distance;
	return true;
}

void UTACameraDirector::SetPresentation(bool bOn)
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (ATAPlayerController* TAPC = Cast<ATAPlayerController>(PC))
	{
		TAPC->SetShowcaseMode(bOn);
	}
	if (bOn)
	{
		if (!Overlay && PC)
		{
			Overlay = CreateWidget<UTACineOverlayWidget>(PC, UTACineOverlayWidget::StaticClass());
			if (Overlay)
			{
				Overlay->AddToViewport(200);
			}
		}
		if (Overlay)
		{
			Overlay->SetActive(true);
		}
	}
	else if (Overlay)
	{
		Overlay->SetActive(false);
		Overlay->SetCaption(FString());
	}
	if (ATAMapPawn* Pawn = FindPawn())
	{
		Pawn->SetCinematicActive(bOn);
	}
}

bool UTACameraDirector::PlayScript(const FTACineScript& InScript, FString* OutError)
{
	auto Fail = [OutError](const TCHAR* Why)
	{
		if (OutError) { *OutError = Why; }
		return false;
	};
	if (InScript.Shots.Num() == 0)
	{
		return Fail(TEXT("The script has no shots."));
	}
	FTACinePose Start;
	if (PoseSink)
	{
		Start = LastPose; // tests
	}
	else if (!GetCurrentPose(Start))
	{
		return Fail(TEXT("The map is not ready yet (wait until the satellite image has loaded)."));
	}
	Script = InScript;
	Timeline.Build(Script, Start);
	TimeSec = 0.f;
	CurrentShot = 0;
	LastStartedShot = -1;
	LastArrivedShot = -1;
	bPaused = false;
	bPlaying = true;
	LastPose = Start;
	if (!PoseSink)
	{
		SetPresentation(true);
	}
	UE_LOG(LogTwinArchitect, Log, TEXT("Cinematic '%s': %d shots, %.1f s%s"), *Script.Name, Script.Shots.Num(), Timeline.GetTotalSec(), Script.bLoop ? TEXT(", looping") : TEXT(""));
	return true;
}

bool UTACameraDirector::PlayFile(const FString& NameOrPath, FString* OutError)
{
	const FString Path = ResolveScriptPath(NameOrPath);
	if (Path.IsEmpty())
	{
		if (OutError) { *OutError = FString::Printf(TEXT("No script named '%s' (see ta.cine list)."), *NameOrPath); }
		return false;
	}
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		if (OutError) { *OutError = TEXT("The script file could not be read."); }
		return false;
	}
	FTACineScript Parsed;
	FString Error;
	TArray<FString> Warnings;
	if (!FTACineScripts::Parse(Text, Parsed, Error, &Warnings))
	{
		if (OutError) { *OutError = FString::Printf(TEXT("%s: %s"), *FPaths::GetCleanFilename(Path), *Error); }
		return false;
	}
	for (const FString& W : Warnings)
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Cinematic script %s: %s"), *FPaths::GetCleanFilename(Path), *W);
	}
	return PlayScript(Parsed, OutError);
}

bool UTACameraDirector::PlayTour(bool bLoop, FString* OutError)
{
	UWorld* World = GetWorld();
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	UTAProjectSubsystem* Project = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
	if (!Project)
	{
		if (OutError) { *OutError = TEXT("There is no open project."); }
		return false;
	}
	UTAComponentService* Components = World->GetSubsystem<UTAComponentService>();
	TArray<FTACineTourStop> Stops;
	const FTAProjectData& Data = Project->GetProject();
	if (Data.AiStructure.IsSet())
	{
		FTACineTourStop Stop;
		Stop.Name = TEXT("The building");
		Stop.Point = Data.AiStructure->Site;
		Stop.RadiusM = 70.f;
		Stops.Add(Stop);
	}
	for (const FTAPlacedComponent& C : Data.Components)
	{
		if (C.Points.Num() == 0 || Stops.Num() >= 12)
		{
			continue;
		}
		FTACineTourStop Stop;
		Stop.Name = C.Name;
		double Lat = 0.0, Lon = 0.0;
		for (const FTAGeoPoint& P : C.Points)
		{
			Lat += P.Lat;
			Lon += P.Lon;
		}
		Stop.Point = FTAGeoPoint{ Lat / C.Points.Num(), Lon / C.Points.Num(), 0.0 };
		FBox Bounds;
		Stop.RadiusM = (Components && Components->GetComponentBounds(C.Id, Bounds) && Bounds.IsValid) ? static_cast<float>(Bounds.GetExtent().Size() / 100.0) : 30.f;
		Stops.Add(Stop);
	}
	return PlayScript(FTACineScripts::MakeTour(Data.Location, Stops, bLoop), OutError);
}

void UTACameraDirector::Stop()
{
	if (!bPlaying)
	{
		return;
	}
	bPlaying = false;
	bPaused = false;
	if (!PoseSink)
	{
		SetPresentation(false);
	}
	OnStopped.Broadcast();
	UE_LOG(LogTwinArchitect, Log, TEXT("Cinematic stopped."));
}

void UTACameraDirector::Pause()
{
	if (bPlaying)
	{
		bPaused = true;
	}
}

void UTACameraDirector::Resume()
{
	bPaused = false;
}

void UTACameraDirector::TogglePause()
{
	if (bPlaying)
	{
		bPaused = !bPaused;
	}
}

void UTACameraDirector::ToggleTour()
{
	if (bPlaying)
	{
		Stop();
		return;
	}
	FString Error;
	if (!PlayTour(/*bLoop=*/true, &Error))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Cinematic tour: %s"), *Error);
	}
}

void UTACameraDirector::SetSpeed(float NewSpeed)
{
	Speed = FMath::Clamp(NewSpeed, 0.1f, 4.f);
}

void UTACameraDirector::ApplyPose(const FTACinePose& Pose)
{
	LastPose = Pose;
	if (PoseSink)
	{
		PoseSink(Pose);
		return;
	}
	UWorld* World = GetWorld();
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	ATAMapPawn* Pawn = FindPawn();
	if (!Geo || !Pawn)
	{
		return;
	}
	const FVector Target = Geo->GeoToWorld(FTAGeoPoint{ Pose.Lat, Pose.Lon, Pose.AltM });
	Pawn->SetCinematicPose(Target, Pose.HeadingDeg, Pose.PitchDeg, Pose.DistanceM);
}

void UTACameraDirector::Tick(float DeltaTime)
{
	if (!bPlaying || bPaused)
	{
		return;
	}
	TimeSec += DeltaTime * Speed;
	FTACineEval Eval = Timeline.Evaluate(TimeSec);
	if (Eval.bFinished && Script.bLoop)
	{
		// Loop: the next round starts from where the camera is now, so there is no jump.
		FTACinePose Here = Eval.Pose;
		Timeline.Build(Script, Here);
		TimeSec = 0.f;
		LastStartedShot = -1;
		LastArrivedShot = -1;
		Eval = Timeline.Evaluate(0.f);
	}
	ApplyPose(Eval.Pose);
	CurrentShot = Eval.ShotIndex;
	// Shot events (a shot is announced once, even if a long frame skipped over it).
	while (LastStartedShot < Eval.ShotIndex)
	{
		++LastStartedShot;
		OnShotEvent.Broadcast(LastStartedShot, false);
	}
	if (Eval.bHolding && LastArrivedShot < Eval.ShotIndex)
	{
		LastArrivedShot = Eval.ShotIndex;
		OnShotEvent.Broadcast(LastArrivedShot, true);
	}
	if (Overlay)
	{
		Overlay->SetCaption(Eval.Caption);
	}
	if (Eval.bFinished)
	{
		Stop();
	}
}

FString UTACameraDirector::MarkShot(const FString& Name)
{
	FTACinePose Pose;
	if (!GetCurrentPose(Pose))
	{
		return FString();
	}
	const FString Path = GetUserDir() / TEXT("marks.json");
	FTACineScript Marks;
	Marks.Name = TEXT("Marks");
	FString Existing;
	FString Ignored;
	if (FFileHelper::LoadFileToString(Existing, *Path))
	{
		FTACineScripts::Parse(Existing, Marks, Ignored);
	}
	if (Marks.Shots.Num() >= FTACineLimits::MaxShots)
	{
		Marks.Shots.RemoveAt(0);
	}
	FTACineShot Shot;
	Shot.Name = Name.IsEmpty() ? FString::Printf(TEXT("Mark %d"), Marks.Shots.Num() + 1) : Name;
	Shot.Lat = Pose.Lat;
	Shot.Lon = Pose.Lon;
	Shot.AltM = Pose.AltM;
	Shot.DistanceM = Pose.DistanceM;
	Shot.HeadingDeg = Pose.HeadingDeg;
	Shot.PitchDeg = Pose.PitchDeg;
	Shot.TravelSec = 5.f;
	Shot.HoldSec = 3.f;
	Shot.Caption = Shot.Name;
	Marks.Shots.Add(Shot);
	IFileManager::Get().MakeDirectory(*GetUserDir(), true);
	return FFileHelper::SaveStringToFile(FTACineScripts::ToJson(Marks), *Path) ? Path : FString();
}

// ---------------------------------------------------------------------------------------------
// Console: ta.cine
// ---------------------------------------------------------------------------------------------

static FAutoConsoleCommandWithWorldAndArgs GTACineCmd(
	TEXT("ta.cine"),
	TEXT("Camera director. ta.cine play <name|path.json> | tour | stop | pause | resume | speed <0.1-4> | mark [name] | list. Keys: F5 tour/stop, Space pause, Esc stop."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		UTACameraDirector* Director = World ? World->GetSubsystem<UTACameraDirector>() : nullptr;
		if (!Director)
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("ta.cine: no camera director in this world"));
			return;
		}
		const FString Cmd = Args.Num() > 0 ? Args[0].ToLower() : FString(TEXT("list"));
		FString Error;
		if (Cmd == TEXT("play") && Args.Num() >= 2)
		{
			if (!Director->PlayFile(Args[1], &Error)) { UE_LOG(LogTwinArchitect, Warning, TEXT("ta.cine play: %s"), *Error); }
		}
		else if (Cmd == TEXT("tour"))
		{
			if (!Director->PlayTour(/*bLoop=*/true, &Error)) { UE_LOG(LogTwinArchitect, Warning, TEXT("ta.cine tour: %s"), *Error); }
		}
		else if (Cmd == TEXT("stop")) { Director->Stop(); }
		else if (Cmd == TEXT("pause")) { Director->Pause(); }
		else if (Cmd == TEXT("resume")) { Director->Resume(); }
		else if (Cmd == TEXT("speed") && Args.Num() >= 2) { Director->SetSpeed(FCString::Atof(*Args[1])); }
		else if (Cmd == TEXT("mark"))
		{
			const FString Path = Director->MarkShot(Args.Num() >= 2 ? Args[1] : FString());
			UE_LOG(LogTwinArchitect, Log, TEXT("ta.cine mark: %s"), Path.IsEmpty() ? TEXT("the map is not ready") : *FString::Printf(TEXT("saved to %s (play it with: ta.cine play marks)"), *Path));
		}
		else
		{
			UE_LOG(LogTwinArchitect, Log, TEXT("ta.cine scripts: %s. Playing=%d paused=%d speed=%.1f"), *FString::Join(UTACameraDirector::ListScripts(), TEXT(", ")),
				Director->IsPlaying() ? 1 : 0, Director->IsPaused() ? 1 : 0, Director->GetSpeed());
		}
	}));
