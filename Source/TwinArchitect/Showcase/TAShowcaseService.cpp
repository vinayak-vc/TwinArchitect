#include "Showcase/TAShowcaseService.h"
#include "Core/TATime.h"
#include "Building/TABuildingService.h"
#include "Camera/TACameraDirector.h"
#include "Core/TALog.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Environment/TAEnvironmentService.h"
#include "GameFramework/PlayerController.h"
#include "Geo/TAElevationService.h"
#include "Geo/TAGeoSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "UnrealClient.h"
#include "RHI.h"
#include "RenderCore.h"
#include "Misc/FileHelper.h"
#include "Misc/App.h"
#include "Engine/Engine.h"
#include "Demo/TADemoPreset.h"
#include "Misc/Paths.h"
#include "Components/TAComponentService.h"
#include "Showcase/TAGlowNetworkActor.h"
#include "Showcase/TAShowcase.h"
#include "Twin/TABuildingIntelService.h"
#include "Twin/TABuildingNamesService.h"
#include "Twin/TATwinData.h"
#include "Twin/TATwinSimService.h"
#include "UI/TAG2Screens.h"
#include "UI/TASemanticMapperScreen.h"
#include "UI/TAFpsOverlayWidget.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/TAComponentService.h"
#include "Components/TAComponentActor.h"
#include "Components/TAPointComponentLayer.h"
#include "Engine/ExponentialHeightFog.h"
#include "EngineUtils.h"
#include "Engine/SkyLight.h"
#include "Engine/DirectionalLight.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "UI/TAShowcaseHud.h"
#include "UI/TAToastSubsystem.h"
#include "UI/TAUseCaseDesignerScreen.h"

namespace TAShowcaseServicePrivate
{
	template <typename TEnum>
	static bool EnumFromWord(const FString& Word, TEnum& Out)
	{
		const UEnum* E = StaticEnum<TEnum>();
		if (!E) { return false; }
		const int64 V = E->GetValueByNameString(Word, EGetByNameFlags::CaseSensitive);
		if (V != INDEX_NONE) { Out = static_cast<TEnum>(V); return true; }
		// "twist" -> "Twist", "blueglass" -> "BlueGlass": a case-insensitive match on the short name.
		for (int32 i = 0; i < E->NumEnums() - 1; ++i)
		{
			if (E->GetNameStringByIndex(i).Equals(Word, ESearchCase::IgnoreCase)) { Out = static_cast<TEnum>(E->GetValueByIndex(i)); return true; }
		}
		return false;
	}

	static FString TrimId(const FString& S) { return S.TrimStartAndEnd(); }
}

int32 UTAShowcaseService::SimulatedTempC(ETAWeather Weather)
{
	switch (Weather)
	{
	case ETAWeather::Sunny:  return 31;
	case ETAWeather::Cloudy: return 28;
	case ETAWeather::Rainy:  return 22;
	case ETAWeather::Snowy:  return 0;
	case ETAWeather::Foggy:  return 24;
	}
	return 28;
}

FString UTAShowcaseService::WeatherWord(ETAWeather Weather)
{
	switch (Weather)
	{
	case ETAWeather::Sunny:  return TEXT("Clear sky");
	case ETAWeather::Cloudy: return TEXT("Cloudy");
	case ETAWeather::Rainy:  return TEXT("Rain storm");
	case ETAWeather::Snowy:  return TEXT("Snow");
	case ETAWeather::Foggy:  return TEXT("Fog");
	}
	return FString();
}

void UTAShowcaseService::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// A command-line run for measuring: -TAShowcase=<id> opens the demo project, plays that showcase, logs its frame times and quits.
	FString AutoId;
	if (GetWorld() && GetWorld()->IsGameWorld() && FParse::Value(FCommandLine::Get(), TEXT("-TAShowcase="), AutoId) && !AutoId.IsEmpty())
	{
		bProfileGpu = FParse::Param(FCommandLine::Get(), TEXT("TAProfileGPU"));
		StartAutoRun(AutoId);
	}

	// A command-line script for looking at the rendering without anyone at the keyboard: -TAExec="@20|HighResShot 1|@3|showflag.bloom 0|@2|HighResShot 1|@2|quit"
	// ("@N" waits N seconds; the other parts are console commands). Used to find what draws something on the screen.
	FString ExecScript;
	if (GetWorld() && GetWorld()->IsGameWorld() && FParse::Value(FCommandLine::Get(), TEXT("-TAExec="), ExecScript) && !ExecScript.IsEmpty())
	{
		TArray<FString> Parts;
		ExecScript.ParseIntoArray(Parts, TEXT("|"));
		TSharedRef<TArray<FString>> Queue = MakeShared<TArray<FString>>(Parts);
		TSharedRef<double> WaitUntil = MakeShared<double>(FPlatformTime::Seconds());
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, Queue, WaitUntil](float)
		{
			if (FPlatformTime::Seconds() < *WaitUntil) { return true; }
			while (Queue->Num() > 0)
			{
				const FString Cmd = (*Queue)[0].TrimStartAndEnd();
				Queue->RemoveAt(0);
				if (Cmd.StartsWith(TEXT("@"))) { *WaitUntil = FPlatformTime::Seconds() + FCString::Atod(*Cmd.Mid(1)); return true; }
				if (Cmd.Equals(TEXT("quit"), ESearchCase::IgnoreCase)) { FPlatformMisc::RequestExit(false); return false; }
				UE_LOG(LogTwinArchitect, Log, TEXT("TAExec: %s"), *Cmd);
				if (GEngine && GetWorld()) { GEngine->Exec(GetWorld(), *Cmd); }
			}
			return false;
		}), 0.25f);
	}
}

void UTAShowcaseService::StartAutoRun(const FString& Id)
{
	bAutoRun = true;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, Id](float)
	{
		UWorld* World = GetWorld();
		UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
		UTADemoSubsystem* Demo = GI ? GI->GetSubsystem<UTADemoSubsystem>() : nullptr;
		if (!Demo || !Demo->OpenDemo(true)) { UE_LOG(LogTwinArchitect, Warning, TEXT("Showcase auto-run: the demo project could not be opened.")); FPlatformMisc::RequestExit(false); return false; }
		PlayWhenReady(Id);
		return false;
	}), 6.0f);
}

bool UTAShowcaseService::SampleFrame(float DeltaSeconds)
{
	if (bPlaying && FrameSeconds.Num() < 200000)
	{
		const UTACameraDirector* Dir = BoundDirector.Get();
		FrameSeconds.Add(FApp::GetDeltaTime());
		FrameShot.Add(Dir ? FMath::Max(0, Dir->GetLastStartedShot()) : 0);
		// Where the time goes: the game thread, the render thread and the GPU, in ms (what `stat unit` shows).
		ThreadSamples.Add(FVector3f(FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadTime), FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles())));
	}
	return true;
}

UTAShowcaseService::FPerfReport UTAShowcaseService::MakeReport(const TArray<float>& Frames, const TArray<int32>& ShotOfFrame, const TArray<FString>& Names)
{
	FPerfReport R;
	R.Frames = Frames.Num();
	if (Frames.Num() == 0) { return R; }
	double Sum = 0.0;
	TArray<float> Sorted = Frames;
	for (const float F : Frames) { Sum += F; R.WorstMs = FMath::Max(R.WorstMs, F * 1000.0); if (F > 1.f / 60.f + 0.0005f) { ++R.SlowFrames; } }
	R.AvgFps = Sum > 0.0 ? Frames.Num() / Sum : 0.0;
	Sorted.Sort();
	const int32 Slowest = FMath::Max(1, FMath::CeilToInt(Frames.Num() * 0.01));
	double SlowSum = 0.0;
	for (int32 i = Sorted.Num() - Slowest; i < Sorted.Num(); ++i) { SlowSum += Sorted[i]; }
	R.OnePercentLowFps = SlowSum > 0.0 ? Slowest / SlowSum : 0.0;
	TMap<int32, TArray<float>> ByShot;
	for (int32 i = 0; i < Frames.Num(); ++i) { ByShot.FindOrAdd(ShotOfFrame.IsValidIndex(i) ? ShotOfFrame[i] : 0).Add(Frames[i]); }
	TArray<int32> Keys;
	ByShot.GetKeys(Keys);
	Keys.Sort();
	for (const int32 K : Keys)
	{
		double S = 0.0, W = 0.0;
		for (const float F : ByShot[K]) { S += F; W = FMath::Max(W, (double)F); }
		R.PerShot += FString::Printf(TEXT("  shot %d %-22s avg %5.1f fps, worst %5.0f ms\n"), K, Names.IsValidIndex(K) ? *Names[K] : TEXT("?"), S > 0.0 ? ByShot[K].Num() / S : 0.0, W * 1000.0);
	}
	return R;
}

void UTAShowcaseService::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(SampleHandle);
	FTSTicker::GetCoreTicker().RemoveTicker(OrbitHandle);
	UnbindDirector();
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	FTSTicker::GetCoreTicker().RemoveTicker(PendingHandle);
	Super::Deinitialize();
}

void UTAShowcaseService::UnbindDirector()
{
	if (UTACameraDirector* Dir = BoundDirector.Get())
	{
		Dir->OnShotEvent.Remove(ShotHandle);
		Dir->OnStopped.Remove(StopHandle);
	}
	BoundDirector.Reset();
	ShotHandle.Reset();
	StopHandle.Reset();
}

bool UTAShowcaseService::Play(const FString& IdOrPath, FString* OutError)
{
	auto Fail = [OutError](const FString& Why) { if (OutError) { *OutError = Why; } UE_LOG(LogTwinArchitect, Warning, TEXT("Showcase: %s"), *Why); return false; };
	UWorld* World = GetWorld();
	UTACameraDirector* Dir = World ? World->GetSubsystem<UTACameraDirector>() : nullptr;
	if (!Dir) { return Fail(TEXT("There is no camera director (open a project on the map first).")); }
	if (bPlaying) { Stop(); }

	FString Path = IdOrPath;
	if (!FPaths::FileExists(Path)) { Path = FTAShowcase::GetShippedDir() / (IdOrPath + TEXT(".json")); }
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *Path)) { return Fail(FString::Printf(TEXT("Showcase \"%s\" was not found."), *IdOrPath)); }
	FTACineScript Script;
	FString Error;
	if (!FTACineScripts::Parse(Json, Script, Error)) { return Fail(FString::Printf(TEXT("Showcase \"%s\": %s"), *IdOrPath, *Error)); }
	const TArray<FString> Problems = FTAShowcase::Validate(Script);
	if (Problems.Num() > 0) { return Fail(FString::Printf(TEXT("Showcase \"%s\": %s"), *IdOrPath, *Problems[0])); }

	ResetAll();
	UnbindDirector();
	EndActions = Script.EndActions;
	ShotActions.Reset();
	for (const FTACineShot& S : Script.Shots) { ShotActions.Add(S.Actions); }
	ShotNames.Reset();
	for (const FTACineShot& S : Script.Shots) { ShotNames.Add(S.Name); }
	FrameSeconds.Reset();
	FrameShot.Reset();
	if (!SampleHandle.IsValid()) { SampleHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UTAShowcaseService::SampleFrame), 0.f); }
	BoundDirector = Dir;
	ShotHandle = Dir->OnShotEvent.AddUObject(this, &UTAShowcaseService::HandleShot);
	StopHandle = Dir->OnStopped.AddUObject(this, &UTAShowcaseService::HandleStopped);
	bPlaying = true;
	CurrentId = FPaths::GetBaseFilename(Path);
	PrebuildGlowFor(Script);
	// No collision is cooked for the streamed map tiles while a showcase flies (nothing is picked in a cinematic): one of the biggest per-tile costs.
	if (UTAGeoSubsystem* GeoSub = World->GetSubsystem<UTAGeoSubsystem>()) { bCollidersWere = GeoSub->SetMeshColliders(false); bCollidersChanged = true; }
	ThreadSamples.Reset();
	if (UTAComponentService* Comps = World->GetSubsystem<UTAComponentService>()) { Comps->SetElevationReconcileSuspended(true); } // no 200 ms re-place of every component while the camera flies
	if (APlayerController* FpsPC = World->GetFirstPlayerController()) { bFpsWasOn = UTAFpsOverlayWidget::IsOn(); UTAFpsOverlayWidget::Set(FpsPC, true); } // the counter is in every recording
	if (UTABuildingNamesService* N = World->GetSubsystem<UTABuildingNamesService>()) { N->SetEnabled(false, false); } // clean cinematic picture; a shot can turn them back on
	if (!Dir->PlayScript(Script, &Error))
	{
		bPlaying = false;
		UnbindDirector();
		return Fail(Error);
	}
	if (!TickHandle.IsValid())
	{
		TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UTAShowcaseService::Tick1s), 1.0f);
	}
	UE_LOG(LogTwinArchitect, Log, TEXT("Showcase \"%s\" started (%d shots)."), *CurrentId, Script.Shots.Num());
	return true;
}

void UTAShowcaseService::PrebuildGlowFor(const FTACineScript& Script)
{
	bGlowPrebuilt = false;
	bool bUsesGlow = false;
	for (const FTACineShot& S : Script.Shots) { for (const FTACineAction& A : S.Actions) { if (A.Do.Equals(TEXT("glow"), ESearchCase::IgnoreCase) && !A.Arg.Equals(TEXT("off"), ESearchCase::IgnoreCase)) { bUsesGlow = true; } } }
	if (!bUsesGlow) { return; }
	// Hidden builds during the first shots, when the camera is only flying: one now (heights are requested), one later (heights have arrived).
	for (const float Delay : { 1.5f, 14.f })
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, Delay](float)
		{
			if (!bPlaying) { return false; }
			if (BuildGlow(true, true)) { bGlowPrebuilt = true; }
			return false;
		}), Delay);
	}
}

void UTAShowcaseService::PlayWhenReady(const FString& IdOrPath)
{
	PendingId = IdOrPath;
	PendingTries = 0;
	FTSTicker::GetCoreTicker().RemoveTicker(PendingHandle);
	PendingHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		// Once the map is ready wait for the first load work (placing the components, the first tiles) to settle: that is where the 1.3 s hitch was.
		const UWorld* W = GetWorld();
		const UTAGeoSubsystem* GeoSub = W ? W->GetSubsystem<UTAGeoSubsystem>() : nullptr;
		if (GeoSub && GeoSub->IsMapReady())
		{
			if (PendingReadySince <= 0.0) { PendingReadySince = FPlatformTime::Seconds(); }
			if (FPlatformTime::Seconds() - PendingReadySince < 4.0) { return true; }
		}
		else { PendingReadySince = 0.0; }
		FString Error;
		if (Play(PendingId, &Error)) { PendingReadySince = 0.0; return false; }
		const bool bWaiting = Error.Contains(TEXT("not ready")) || Error.Contains(TEXT("no camera director"));
		if (bWaiting && ++PendingTries < (bAutoRun ? 1200 : 120)) { return true; } // try again in half a second: a minute (ten when measuring)
		if (UWorld* World = GetWorld())
		{
			if (UTAToastSubsystem* Toast = World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UTAToastSubsystem>() : nullptr)
			{
				Toast->Show(FString::Printf(TEXT("The showcase could not start: %s"), *Error), ETAToastKind::Warning, 6.f);
			}
		}
		return false;
	}), 0.5f);
}

void UTAShowcaseService::Stop()
{
	if (UTACameraDirector* Dir = BoundDirector.Get()) { if (Dir->IsPlaying()) { Dir->Stop(); return; } }
	HandleStopped();
}

void UTAShowcaseService::HandleShot(int32 ShotIndex, bool bArrived)
{
	if (bProfileGpu && bArrived && GEngine && GetWorld())
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, ShotIndex](float)
		{
			UE_LOG(LogTwinArchitect, Log, TEXT("Showcase GPU profile at shot %d"), ShotIndex);
			if (GEngine && GetWorld()) { GEngine->Exec(GetWorld(), TEXT("ProfileGPU")); }
			return false;
		}), 2.0f);
	}
	if (!ShotActions.IsValidIndex(ShotIndex)) { return; }
	for (const FTACineAction& A : ShotActions[ShotIndex])
	{
		if (A.bOnArrive != bArrived) { continue; }
		FString Why;
		const double T0 = FPlatformTime::Seconds();
		const bool bDone = Execute(A, &Why);
		const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
		if (!bDone) { UE_LOG(LogTwinArchitect, Warning, TEXT("Showcase %s shot %d: \"%s\" failed: %s"), *CurrentId, ShotIndex, *A.Do, *Why); }
		if (Ms > 30.0) { UE_LOG(LogTwinArchitect, Log, TEXT("Showcase %s shot %d: action \"%s\" took %.0f ms (a hitch of that size)."), *CurrentId, ShotIndex, *A.Do, Ms); }
	}
}

void UTAShowcaseService::HandleStopped()
{
	if (!bPlaying) { return; }
	bPlaying = false;
	const TArray<FTACineAction> Ends = EndActions;
	UnbindDirector();
	for (const FTACineAction& A : Ends)
	{
		FString Why;
		if (!Execute(A, &Why)) { UE_LOG(LogTwinArchitect, Warning, TEXT("Showcase %s end: \"%s\" failed: %s"), *CurrentId, *A.Do, *Why); }
	}
	if (UWorld* RW = GetWorld()) { if (UTAComponentService* Comps = RW->GetSubsystem<UTAComponentService>()) { Comps->SetElevationReconcileSuspended(false); } }
	if (bCollidersChanged)
	{
		if (UWorld* CW = GetWorld()) { if (UTAGeoSubsystem* GeoSub = CW->GetSubsystem<UTAGeoSubsystem>()) { GeoSub->SetMeshColliders(bCollidersWere); } }
		bCollidersChanged = false;
	}
	if (UWorld* W = GetWorld()) { if (UTABuildingNamesService* N = W->GetSubsystem<UTABuildingNamesService>()) { N->SetEnabled(UTABuildingNamesService::LoadEnabledSetting(), false); } } // back to the user's own choice
	UE_LOG(LogTwinArchitect, Log, TEXT("Showcase \"%s\" ended."), *CurrentId);
	if (UWorld* FW = GetWorld()) { if (APlayerController* FpsPC = FW->GetFirstPlayerController()) { UTAFpsOverlayWidget::Set(FpsPC, bFpsWasOn); } }
	const FPerfReport Perf = MakeReport(FrameSeconds, FrameShot, ShotNames);
	if (Perf.Frames > 0)
	{
		UE_LOG(LogTwinArchitect, Log, TEXT("Showcase perf \"%s\": %d frames, average %.1f fps, 1%% low %.1f fps, worst frame %.0f ms, %d frames slower than 16.7 ms\n%s"),
			*CurrentId, Perf.Frames, Perf.AvgFps, Perf.OnePercentLowFps, Perf.WorstMs, Perf.SlowFrames, *Perf.PerShot);
	}
	if (ThreadSamples.Num() > 0)
	{
		TMap<int32, FVector4f> Sum; // x game, y render, z gpu, w count
		for (int32 i = 0; i < ThreadSamples.Num() && i < FrameShot.Num(); ++i) { FVector4f& A = Sum.FindOrAdd(FrameShot[i]); A += FVector4f(ThreadSamples[i].X, ThreadSamples[i].Y, ThreadSamples[i].Z, 1.f); }
		TArray<int32> Keys; Sum.GetKeys(Keys); Keys.Sort();
		FString Lines;
		for (const int32 K : Keys) { const FVector4f& A = Sum[K]; Lines += FString::Printf(TEXT("  shot %d game %.1f ms, render %.1f ms, GPU %.1f ms (averages)\n"), K, A.X / A.W, A.Y / A.W, A.Z / A.W); }
		UE_LOG(LogTwinArchitect, Log, TEXT("Showcase threads \"%s\":\n%s"), *CurrentId, *Lines);
	}
	if (bAutoRun) { FPlatformMisc::RequestExit(false); }
}

void UTAShowcaseService::ResetAll()
{
	for (const TCHAR* Name : { TEXT("reset") })
	{
		FTACineAction A;
		A.Do = Name;
		Execute(A);
	}
}

bool UTAShowcaseService::EnsureDataset()
{
	if (Dataset.IsValid()) { return true; }
	TSharedPtr<FTATwinDataset> Loaded = MakeShared<FTATwinDataset>();
	FString Error;
	if (!FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), *Loaded, Error))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Showcase: the West Bay data did not load: %s"), *Error);
		return false;
	}
	Dataset = Loaded;
	return true;
}

bool UTAShowcaseService::BuildGlow(bool bWater, bool bDrain)
{
	UWorld* World = GetWorld();
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	if (!Geo || !EnsureDataset()) { return false; }
	if (!Glow)
	{
		const FTATwinManifest& M = Dataset->Manifest;
		const FVector Anchor = Geo->GeoToWorld(FTAGeoPoint{ 0.5 * (M.South + M.North), 0.5 * (M.West + M.East), 0.0 });
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		Glow = World->SpawnActor<ATAGlowNetworkActor>(Anchor, FRotator::ZeroRotator, Params);
	}
	if (!Glow) { return false; }
	UTAElevationService* Elevation = World->GetSubsystem<UTAElevationService>();
	auto GroundAlt = [Elevation](double Lat, double Lon) -> double
	{
		double A = 0.0;
		if (Elevation) { Elevation->Request(Lat, Lon); if (Elevation->TryGetGroundAlt(Lat, Lon, A)) { return A; } }
		return 0.0;
	};
	auto ToWorld = [Geo](const FTAGeoPoint& P) { return Geo->GeoToWorld(P); };
	Glow->Build(*Dataset, ToWorld, GroundAlt, bWater, bDrain);
	return true;
}

UTAShowcaseHud* UTAShowcaseService::EnsureHud()
{
	if (Hud) { return Hud; }
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC) { return nullptr; }
	Hud = CreateWidget<UTAShowcaseHud>(PC, UTAShowcaseHud::StaticClass());
	if (Hud) { Hud->AddToViewport(150); Hud->SetShown(false); }
	return Hud;
}

void UTAShowcaseService::RefreshHud()
{
	UWorld* World = GetWorld();
	if (!Hud || !World) { return; }
	float Hours = 16.f;
	if (const UTAEnvironmentService* Env = World->GetSubsystem<UTAEnvironmentService>()) { Hours = Env->GetTimeOfDay(); }
	const int32 H = FMath::FloorToInt(Hours) % 24;
	const int32 M = FMath::FloorToInt((Hours - FMath::FloorToFloat(Hours)) * 60.f) % 60;
	Hud->SetWeatherCard(FString::Printf(TEXT("%02d:%02d"), H, M), TATime::FormatIstLabel(FDateTime::UtcNow(), false), SimulatedTempC(ShownWeather), WeatherWord(ShownWeather));
	Hud->SetLayers(bGlowWater, bGlowDrain, bRisk);
	Hud->SetRiskLegend(bRisk);
}

bool UTAShowcaseService::Tick1s(float)
{
	if (bHudOn) { RefreshHud(); }
	return bPlaying || bHudOn;
}

bool UTAShowcaseService::DoTower(const FTACineAction& A, FString* Why)
{
	UWorld* World = GetWorld();
	UTABuildingService* Bldg = World ? World->GetSubsystem<UTABuildingService>() : nullptr;
	UTAProjectSubsystem* Proj = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UTAProjectSubsystem>() : nullptr;
	if (!Bldg || !Proj) { if (Why) { *Why = TEXT("no building service"); } return false; }
	ETABuildingForm Form = ETABuildingForm::Twist;
	if (!TAShowcaseServicePrivate::EnumFromWord(A.Arg, Form)) { if (Why) { *Why = TEXT("unknown form"); } return false; }
	FTABuildingInstance Inst;
	Inst.Id = FGuid::NewGuid();
	Inst.Site = Proj->GetBuildSite();
	if (Inst.Site.Lat == 0.0 && Inst.Site.Lon == 0.0) { Inst.Site = FTAGeoPoint{ 25.3078, 51.5174, 0.0 }; Proj->SetBuildSiteQuiet(Inst.Site); }
	Inst.Spec.Form = Form;
	Inst.Spec.Floors = FMath::Clamp(FMath::RoundToInt(A.Value), 8, 120);
	Inst.Spec.FloorHeight = 4.2f;
	Inst.Spec.FootprintWidth = 36.f;
	Inst.Spec.FootprintDepth = 32.f;
	Inst.Spec.PodiumFloors = 3;
	Inst.Spec.TowerCount = (Form == ETABuildingForm::Twin) ? 2 : 1;
	Inst.Spec.SkyGardenFloors = { Inst.Spec.Floors / 2 };
	Inst.Spec.bHelipad = true;
	Inst.Spec.Facade = ETAFacadePreset::BlueGlass;
	Inst.Spec.Summary = FString::Printf(TEXT("Showcase tower: %s, %d floors"), *A.Arg, Inst.Spec.Floors);
	Bldg->SpawnFromInstance(Inst, true);
	return true;
}

bool UTAShowcaseService::DoSim(const FString& Name, const FTACineAction& A, FString* Why)
{
	UWorld* World = GetWorld();
	UTATwinSimService* Sim = World ? World->GetSubsystem<UTATwinSimService>() : nullptr;
	if (!Sim) { if (Why) { *Why = TEXT("no simulation service"); } return false; }
	FString Error;
	if (Name == TEXT("sim_start")) { const bool bOk = Sim->Start(&Error); if (!bOk && Why) { *Why = Error; } return bOk; }
	if (Name == TEXT("sim_play")) { const bool bOk = Sim->Play(&Error); if (!bOk && Why) { *Why = Error; } return bOk; }
	if (Name == TEXT("sim_pause")) { Sim->Pause(); return true; }
	if (Name == TEXT("sim_stop")) { Sim->Stop(); return true; }
	if (Name == TEXT("sim_seek")) { Sim->ScrubToFraction(A.Value); return true; }
	if (Name == TEXT("sim_speed")) { Sim->SetSpeed(A.Value); return true; }
	if (Name == TEXT("sim_rain")) { Sim->SetRainfallTotal(A.Value); return true; }
	return false;
}

void UTAShowcaseService::RunWhenModelReady(TFunction<void()> Work)
{
	if (Mapper && Mapper->HasModel()) { Work(); return; }
	TSharedRef<int32> Tries = MakeShared<int32>(0);
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, Work, Tries](float)
	{
		if (!Mapper || !Mapper->IsShowing()) { return false; }
		if (Mapper->HasModel()) { Work(); return false; }
		return ++(*Tries) < 50; // every half a second for 25 s
	}), 0.5f);
}

bool UTAShowcaseService::Execute(const FTACineAction& A, FString* OutWhy)
{
	using namespace TAShowcaseServicePrivate;
	auto Fail = [OutWhy](const FString& Why) { if (OutWhy) { *OutWhy = Why; } return false; };
	const FString Problem = FTAShowcase::ValidateAction(A);
	if (!Problem.IsEmpty()) { return Fail(Problem); }
	UWorld* World = GetWorld();
	if (!World) { return Fail(TEXT("no world")); }
	const FString Do = A.Do.ToLower();
	const FString Arg = TrimId(A.Arg);
	bool bOn = false;

	if (Do == TEXT("weather"))
	{
		ETAWeather W = ETAWeather::Sunny;
		if (!EnumFromWord(Arg, W)) { return Fail(TEXT("unknown weather")); }
		ShownWeather = W;
		if (UTAEnvironmentService* Env = World->GetSubsystem<UTAEnvironmentService>()) { Env->SetWeather(W, false); }
		return true;
	}
	if (Do == TEXT("time"))
	{
		UTAEnvironmentService* Env = World->GetSubsystem<UTAEnvironmentService>();
		if (!Env) { return Fail(TEXT("no environment service")); }
		float Hours = A.Value;
		if (!Arg.IsEmpty())
		{
			ETATimePreset P = ETATimePreset::Afternoon;
			if (!EnumFromWord(Arg, P)) { return Fail(TEXT("unknown time")); }
			Hours = UTAEnvironmentService::GetPresetHours(P);
		}
		Env->AnimateToTime(Hours, 4.f);
		return true;
	}
	if (Do == TEXT("site"))
	{
		double Lat = 0.0, Lon = 0.0;
		if (!FTAShowcase::ParseLatLon(Arg, Lat, Lon)) { return Fail(TEXT("bad lat,lon")); }
		if (UTAProjectSubsystem* Proj = World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UTAProjectSubsystem>() : nullptr) { Proj->SetBuildSiteQuiet(FTAGeoPoint{ Lat, Lon, 0.0 }); return true; }
		return Fail(TEXT("no project"));
	}
	if (Do == TEXT("tower")) { return DoTower(A, OutWhy); }
	if (Do == TEXT("facade"))
	{
		ETAFacadePreset P = ETAFacadePreset::BlueGlass;
		if (!EnumFromWord(Arg, P)) { return Fail(TEXT("unknown facade")); }
		if (UTABuildingService* B = World->GetSubsystem<UTABuildingService>()) { B->SetFacadePreset(P); return true; }
		return Fail(TEXT("no building service"));
	}
	if (Do == TEXT("explode"))
	{
		FTAShowcase::ParseOnOff(Arg, bOn);
		if (UTABuildingService* B = World->GetSubsystem<UTABuildingService>()) { B->SetExploded(bOn); return true; }
		return Fail(TEXT("no building service"));
	}
	if (Do == TEXT("clear_tower"))
	{
		if (UTABuildingService* B = World->GetSubsystem<UTABuildingService>()) { B->Clear(); return true; }
		return Fail(TEXT("no building service"));
	}
	if (Do.StartsWith(TEXT("sim_"))) { return DoSim(Do, A, OutWhy); }

	UTATwinSimService* Sim = World->GetSubsystem<UTATwinSimService>();
	if (Do == TEXT("insights"))
	{
		if (!Sim) { return Fail(TEXT("no simulation service")); }
		if (Arg == TEXT("close")) { Sim->CloseInsights(); return true; }
		if (Arg != TEXT("open"))
		{
			ETAInsightsTab Tab = ETAInsightsTab::Buildings;
			if (Arg.Equals(TEXT("roads"), ESearchCase::IgnoreCase)) { Tab = ETAInsightsTab::Roads; }
			else if (Arg.Equals(TEXT("facilities"), ESearchCase::IgnoreCase)) { Tab = ETAInsightsTab::Facilities; }
			else if (Arg.Equals(TEXT("sensors"), ESearchCase::IgnoreCase)) { Tab = ETAInsightsTab::Sensors; }
			Sim->OpenInsights();
			Sim->SetInsightsTab(Tab);
			return true;
		}
		Sim->OpenInsights();
		return true;
	}
	if (Do == TEXT("decide"))
	{
		if (!Sim) { return Fail(TEXT("no simulation service")); }
		if (Arg == TEXT("close")) { Sim->CloseDecide(); } else { Sim->OpenDecide(); }
		return true;
	}
	if (Do == TEXT("dashboard"))
	{
		if (!Sim) { return Fail(TEXT("no simulation service")); }
		if (Arg.Equals(TEXT("close"), ESearchCase::IgnoreCase)) { Sim->CloseDashboard(); return true; }
		FString Error;
		if (!Sim->OpenDashboard(Arg, &Error)) { return Fail(Error); }
		return true;
	}
	if (Do == TEXT("depth_labels"))
	{
		FTAShowcase::ParseOnOff(Arg, bOn);
		if (!Sim) { return Fail(TEXT("no simulation service")); }
		Sim->SetDepthLabels(bOn);
		return true;
	}
	if (Do == TEXT("intel"))
	{
		UTABuildingIntelService* Intel = World->GetSubsystem<UTABuildingIntelService>();
		if (!Intel) { return Fail(TEXT("no building intelligence service")); }
		if (Arg == TEXT("close")) { Intel->Close(); bRisk = false; return true; }
		FString Error;
		if (!Intel->IsOpen() && !Intel->Open(&Error)) { return Fail(Error); }
		if (Arg == TEXT("height")) { Intel->SetColorBy(ETAIntelGroup::HeightBand); }
		else if (Arg == TEXT("landuse")) { Intel->SetColorBy(ETAIntelGroup::LandUse); }
		else if (Arg == TEXT("approval")) { Intel->SetColorBy(ETAIntelGroup::ApprovalStatus); }
		else if (Arg == TEXT("zone")) { Intel->SetColorBy(ETAIntelGroup::MasterPlanZone); }
		else if (Arg == TEXT("bim")) { Intel->SetColorBy(ETAIntelGroup::Bim); }
		else if (Arg == TEXT("floors")) { Intel->SetColorBy(ETAIntelGroup::FloorBand); }
		bRisk = true;
		return true;
	}
	if (Do == TEXT("glow"))
	{
		if (Arg == TEXT("off"))
		{
			bGlowWater = bGlowDrain = false;
			if (Glow) { Glow->SetReveal(0.f, 1.2f); }
			return true;
		}
		bGlowWater = Arg == TEXT("water") || Arg == TEXT("both") || bGlowWater;
		bGlowDrain = Arg == TEXT("drain") || Arg == TEXT("both") || bGlowDrain;
		if (!bGlowPrebuilt)
		{
			// Not built ahead (a script run by hand): build both now, and once more when the ground heights have arrived.
			if (!BuildGlow(true, true)) { return Fail(TEXT("the glow lines could not be built (map or data not ready)")); }
			bGlowPrebuilt = true;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float) { if (IsGlowOn()) { BuildGlow(true, true); } return false; }), 4.0f);
		}
		Glow->SetNetworkReveal(true, bGlowWater ? 1.f : 0.f, 2.5f);
		Glow->SetNetworkReveal(false, bGlowDrain ? 1.f : 0.f, 2.5f);
		return true;
	}
	if (Do == TEXT("names"))
	{
		FTAShowcase::ParseOnOff(Arg, bOn);
		if (UTABuildingNamesService* N = World->GetSubsystem<UTABuildingNamesService>()) { N->SetEnabled(bOn, false); return true; }
		return Fail(TEXT("no names service"));
	}
	if (Do == TEXT("hud"))
	{
		FTAShowcase::ParseOnOff(Arg, bOn);
		bHudOn = bOn;
		if (UTAShowcaseHud* H = EnsureHud()) { H->SetShown(bOn); RefreshHud(); }
		if (bOn && !TickHandle.IsValid()) { TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UTAShowcaseService::Tick1s), 1.0f); }
		return true;
	}
	if (Do == TEXT("callouts"))
	{
		UTAShowcaseHud* H = EnsureHud();
		if (!H) { return Fail(TEXT("no HUD")); }
		bCalloutsOn = Arg.Equals(TEXT("storm"), ESearchCase::IgnoreCase);
		TArray<UTAShowcaseHud::FCallout> Cards;
		if (bCalloutsOn)
		{
			Cards.Add({ TEXT("Water levels"), { TEXT("Now: 0.3 - 1.0 m"), TEXT("Peak expected: 1.5 - 2.6 m") } });
			Cards.Add({ TEXT("Expected time"), { TEXT("To reach the peak: 2 h"), TEXT("Flooding lasts: about 3 h") } });
			Cards.Add({ TEXT("Affected people"), { TEXT("Illustrative estimate:"), TEXT("2,000 - 3,500 in the area") } });
			Cards.Add({ TEXT("Affected assets"), { TEXT("Hospitals and schools"), TEXT("Power station"), TEXT("Tourist places") } });
		}
		H->SetCallouts(Cards);
		return true;
	}
	if (Do == TEXT("affected"))
	{
		UTAShowcaseHud* H = EnsureHud();
		if (!H) { return Fail(TEXT("no HUD")); }
		FTAShowcase::ParseOnOff(Arg, bOn);
		bAffectedOn = bOn;
		TArray<FString> Names;
		if (bOn && EnsureDataset())
		{
			TArray<const FTATwinRoad*> Named;
			for (const FTATwinRoad& R : Dataset->Roads) { if (!R.Name.IsEmpty()) { Named.Add(&R); } }
			Named.Sort([](const FTATwinRoad& A, const FTATwinRoad& B) { return A.LengthM != B.LengthM ? A.LengthM > B.LengthM : A.Name < B.Name; });
			for (const FTATwinRoad* R : Named) { if (!Names.Contains(R->Name)) { Names.Add(R->Name); } if (Names.Num() >= 4) { break; } }
		}
		H->SetAffectedAreas(Names);
		return true;
	}
	if (Do == TEXT("toast"))
	{
		if (UTAToastSubsystem* Toast = World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UTAToastSubsystem>() : nullptr) { Toast->Show(Arg, ETAToastKind::Info, 4.f); return true; }
		return Fail(TEXT("no toast service"));
	}
	if (Do == TEXT("designer"))
	{
		if (Arg.Equals(TEXT("close"), ESearchCase::IgnoreCase)) { if (Designer) { Designer->HideScreen(); } return true; }
		Designer = TAG2Screens::OpenDesigner(World);
		if (!Designer) { return Fail(TEXT("the Designer could not open")); }
		Designer->ActionNewFromBlueprint(FName(*Arg));
		return true;
	}
	if (Do == TEXT("designer_deploy")) { if (!Designer) { return Fail(TEXT("the Designer is not open")); } Designer->ActionDeployToggle(); return true; }
	if (Do == TEXT("designer_test")) { if (!Designer) { return Fail(TEXT("the Designer is not open")); } Designer->ActionTestRun(); return true; }
	if (Do == TEXT("mapper"))
	{
		if (Arg == TEXT("close")) { if (Mapper) { Mapper->HideScreen(); } return true; }
		Mapper = TAG2Screens::OpenMapper(World);
		return Mapper != nullptr ? true : Fail(TEXT("the Mapper could not open"));
	}
	if (Do == TEXT("mapper_load"))
	{
		if (!Mapper) { return Fail(TEXT("the Mapper is not open")); }
		const FString Path = FPaths::ProjectContentDir() / TEXT("Data/Semantic/samples") / FPaths::GetCleanFilename(Arg);
		if (!FPaths::FileExists(Path)) { return Fail(FString::Printf(TEXT("sample \"%s\" is missing"), *Arg)); }
		Mapper->ActionImport(Path);
		return true;
	}
	// The actions below need the IFC to be read (an import runs in the background): they wait for it, up to 25 s, instead of failing.
	if (Do == TEXT("mapper_tab") || Do == TEXT("mapper_autotag") || Do == TEXT("mapper_isolate") || Do == TEXT("mapper_orbit") || Do == TEXT("mapper_node"))
	{
		if (!Mapper) { return Fail(TEXT("the Mapper is not open")); }
		const FTACineAction Copy = A;
		RunWhenModelReady([this, Copy]()
		{
			if (!Mapper) { return; }
			const FString D = Copy.Do.ToLower();
			if (D == TEXT("mapper_tab")) { Mapper->SelectTab(FMath::RoundToInt(Copy.Value)); }
			else if (D == TEXT("mapper_autotag")) { Mapper->ActionRunAutoTag(); }
			else if (D == TEXT("mapper_isolate")) { const int32 C = FMath::RoundToInt(Copy.Value); if (C < 0) { Mapper->ActionShowAll(); } else { Mapper->ActionIsolate(C); } }
			else if (D == TEXT("mapper_node")) { Mapper->SelectTab(2); if (Copy.Value >= 0.0) { Mapper->ActionSelectNode(FMath::RoundToInt(Copy.Value)); } }
			else if (D == TEXT("mapper_orbit"))
			{
				const double Seconds = FMath::Clamp(Copy.Arg.IsNumeric() ? FCString::Atod(*Copy.Arg) : 6.0, 1.0, 30.0);
				const double PerSecond = Copy.Value / Seconds;
				OrbitLeft = Seconds;
				FTSTicker::GetCoreTicker().RemoveTicker(OrbitHandle);
				OrbitHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, PerSecond](float Dt)
				{
					if (!Mapper || !Mapper->IsShowing() || OrbitLeft <= 0.0) { return false; }
					const double Step = FMath::Min<double>(Dt, OrbitLeft);
					OrbitLeft -= Step;
					Mapper->OrbitPreview(PerSecond * Step);
					return OrbitLeft > 0.0;
				}), 0.f);
			}
		});
		return true;
	}

	if (Do == TEXT("reset"))
	{
		ShownWeather = ETAWeather::Sunny;
		if (UTAEnvironmentService* Env = World->GetSubsystem<UTAEnvironmentService>()) { Env->SetWeather(ETAWeather::Sunny, false); }
		bGlowWater = bGlowDrain = bRisk = bCalloutsOn = bAffectedOn = false;
		if (Glow) { Glow->SetReveal(0.f, 0.8f); }
		bHudOn = false;
		if (Hud) { Hud->SetCallouts({}); Hud->SetAffectedAreas({}); Hud->SetShown(false); }
		if (Sim)
		{
			Sim->CloseInsights();
			Sim->CloseDecide();
			Sim->CloseDashboard();
			Sim->SetDepthLabels(false);
			Sim->Stop();
		}
		if (UTABuildingIntelService* Intel = World->GetSubsystem<UTABuildingIntelService>()) { if (Intel->IsOpen()) { Intel->Close(); } }
		if (Designer) { Designer->HideScreen(); }
		if (Mapper) { Mapper->HideScreen(); }
		return true;
	}
	return Fail(TEXT("not implemented"));
}

// ---------------------------------------------------------------------------------------------
// Console
// ---------------------------------------------------------------------------------------------

static FAutoConsoleCommandWithWorldAndArgs GTAShowcaseCmd(
	TEXT("ta.showcase"),
	TEXT("Plays a showcase: ta.showcase <id> | stop | list. The ids are the files in Content/Data/Showcase."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UTAShowcaseService* S = World ? World->GetSubsystem<UTAShowcaseService>() : nullptr;
		if (!S) { UE_LOG(LogTwinArchitect, Log, TEXT("ta.showcase: only in a running game.")); return; }
		if (Args.Num() == 0 || Args[0].Equals(TEXT("list"), ESearchCase::IgnoreCase))
		{
			for (const FString& N : FTAShowcase::ListShowcases()) { UE_LOG(LogTwinArchitect, Log, TEXT("showcase: %s"), *N); }
			return;
		}
		if (Args[0].Equals(TEXT("stop"), ESearchCase::IgnoreCase)) { S->Stop(); return; }
		FString Error;
		if (!S->Play(Args[0], &Error)) { UE_LOG(LogTwinArchitect, Warning, TEXT("ta.showcase: %s"), *Error); }
	}));

// ta.shot <name>: a screenshot of the picture (3D only, no UI) into Saved/QA/<name>.png. Used with -TAExec to compare rendering settings.
static FAutoConsoleCommand GTAShotCmd(
	TEXT("ta.shot"),
	TEXT("ta.shot <name>: saves the 3D picture to Saved/QA/<name>.png (no UI)."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		const FString Name = Args.Num() > 0 ? Args[0] : TEXT("shot");
		FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("QA") / (Name + TEXT(".png"))), /*bInShowUI=*/false, /*bAddFilenameSuffix=*/false);
	}));

static FAutoConsoleCommandWithWorldAndArgs GTAFpsCmd(
	TEXT("ta.fps"),
	TEXT("The frame-rate counter: ta.fps | ta.fps on | ta.fps off (F10 toggles it too)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (!PC) { return; }
		if (Args.Num() >= 1) { UTAFpsOverlayWidget::Set(PC, Args[0].Equals(TEXT("on"), ESearchCase::IgnoreCase)); }
		else { UTAFpsOverlayWidget::Toggle(PC); }
	}));

// ta.hide <part> [on|off]: switches one part of the scene off (on = hidden) so the frame-rate counter shows what it costs. Parts:
// buildings (the Esri 3D city), components (our placed models, trees, lights), clouds, fog, sky, roads. Nothing is saved; restart restores everything.
static FAutoConsoleCommandWithWorldAndArgs GTAHideCmd(
	TEXT("ta.hide"),
	TEXT("ta.hide <buildings|components|clouds|fog|sky|roads> [on|off]: hides (on, default) or shows (off) a part of the scene, to see what it costs in the fps counter."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (!World || Args.Num() == 0) { UE_LOG(LogTwinArchitect, Log, TEXT("ta.hide <buildings|components|clouds|fog|sky|roads> [on|off]")); return; }
		const FString Part = Args[0].ToLower();
		const bool bHide = !(Args.Num() > 1 && Args[1].Equals(TEXT("off"), ESearchCase::IgnoreCase));
		auto HideActors = [&](auto* Tag) { using T = std::remove_pointer_t<decltype(Tag)>; for (TActorIterator<T> It(World); It; ++It) { It->SetActorHiddenInGame(bHide); } };
		if (Part == TEXT("buildings")) { if (UTAGeoSubsystem* G = World->GetSubsystem<UTAGeoSubsystem>()) { G->SetLayerVisible(ETALayer::Buildings3D, !bHide); } }
		else if (Part == TEXT("roads")) { if (UTAGeoSubsystem* G = World->GetSubsystem<UTAGeoSubsystem>()) { G->SetLayerVisible(ETALayer::RoadNetwork, !bHide); } }
		else if (Part == TEXT("components")) { HideActors((ATAPointComponentLayer*)nullptr); HideActors((ATAComponentActor*)nullptr); }
		else if (Part == TEXT("clouds")) { HideActors((AVolumetricCloud*)nullptr); }
		else if (Part == TEXT("fog")) { HideActors((AExponentialHeightFog*)nullptr); }
		else if (Part == TEXT("sky")) { HideActors((ASkyAtmosphere*)nullptr); }
		else { UE_LOG(LogTwinArchitect, Log, TEXT("ta.hide: unknown part \"%s\"."), *Part); return; }
		UE_LOG(LogTwinArchitect, Log, TEXT("ta.hide: %s %s."), *Part, bHide ? TEXT("hidden") : TEXT("shown"));
	}));
