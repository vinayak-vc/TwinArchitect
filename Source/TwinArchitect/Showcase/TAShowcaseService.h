#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Core/TAProjectTypes.h"
#include "Camera/TACineScript.h"
#include "TAShowcaseService.generated.h"

class ATAGlowNetworkActor;
class UTAShowcaseHud;
class UTAUseCaseDesignerScreen;
class UTASemanticMapperScreen;
struct FTATwinDataset;

/**
 * Plays a showcase: a cine script from Content/Data/Showcase whose shots also carry actions (see FTAShowcase). The camera director flies
 * the camera and shows the captions; this service listens to its shot events and carries the actions out through the real services
 * (weather, time of day, the AI tower, the flood run, the drawers, the Decide board, the Designer and Mapper screens, the glow lines and
 * the cinematic HUD). Console: ta.showcase <id> | stop | list.
 */
UCLASS()
class TWINARCHITECT_API UTAShowcaseService : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Plays a shipped showcase by id (file name without .json) or a script file path. Returns false with a reason when it cannot start. */
	bool Play(const FString& IdOrPath, FString* OutError = nullptr);
	/** Like Play, but waits (up to a minute) until the map is ready: used right after a project was opened. */
	void PlayWhenReady(const FString& IdOrPath);
	/** Stops the camera and runs the script's end actions. */
	void Stop();
	bool IsPlaying() const { return bPlaying; }
	FString GetCurrentId() const { return CurrentId; }

	/** Frame-time statistics of the showcase that just ran (logged when it ends; -TAShowcase=<id> runs one and quits, for measuring). */
	struct FPerfReport
	{
		int32 Frames = 0;
		double AvgFps = 0.0;
		double OnePercentLowFps = 0.0;
		double WorstMs = 0.0;
		int32 SlowFrames = 0;   // frames over 16.7 ms
		FString PerShot;        // "shot: avg fps / worst ms" lines
	};
	/** Turns frame times into the report (pure, tested). ShotOfFrame[i] is the shot index of frame i. */
	static FPerfReport MakeReport(const TArray<float>& FrameSeconds, const TArray<int32>& ShotOfFrame, const TArray<FString>& ShotNames);

	/** Carries out one action. False with a reason when it could not be done (the showcase goes on). */
	bool Execute(const FTACineAction& Action, FString* OutWhy = nullptr);

	// What is on (tests and the HUD).
	bool IsGlowOn() const { return bGlowWater || bGlowDrain; }
	bool IsHudOn() const { return bHudOn; }
	ETAWeather GetShownWeather() const { return ShownWeather; }
	/** The temperature the HUD shows for a weather, in C. A stand-in (labelled SIMULATED), not a measurement. */
	static int32 SimulatedTempC(ETAWeather Weather);
	static FString WeatherWord(ETAWeather Weather);

private:
	void HandleShot(int32 ShotIndex, bool bArrived);
	void HandleStopped();
	void UnbindDirector();
	bool EnsureDataset();
	bool BuildGlow(bool bWater, bool bDrain);
	void PrebuildGlowFor(const FTACineScript& Script);
	UTAShowcaseHud* EnsureHud();
	void RefreshHud();
	bool Tick1s(float);
	void RunWhenModelReady(TFunction<void()> Work);
	bool SampleFrame(float DeltaSeconds);
	void StartAutoRun(const FString& Id);
	void ResetAll();
	bool DoTower(const FTACineAction& A, FString* Why);
	bool DoSim(const FString& Name, const FTACineAction& A, FString* Why);

	bool bPlaying = false;
	bool bHudOn = false;
	bool bGlowWater = false;
	bool bFpsWasOn = false;
	bool bCollidersWere = true;
	bool bCollidersChanged = false;
	TArray<FVector3f> ThreadSamples;
	bool bGlowPrebuilt = false; // both networks are built (hidden) ahead of their shot, so no mesh build hitches the camera move
	bool bGlowDrain = false;
	bool bRisk = false;
	bool bCalloutsOn = false;
	bool bAffectedOn = false;
	ETAWeather ShownWeather = ETAWeather::Sunny;
	FString CurrentId;
	FString PendingId;
	int32 PendingTries = 0;
	double PendingReadySince = 0.0;
	FTSTicker::FDelegateHandle PendingHandle;
	TArray<FTACineAction> EndActions;
	TArray<TArray<FTACineAction>> ShotActions;

	FDelegateHandle ShotHandle;
	FDelegateHandle StopHandle;
	FTSTicker::FDelegateHandle TickHandle;
	FTSTicker::FDelegateHandle SampleHandle;
	FTSTicker::FDelegateHandle OrbitHandle;
	double OrbitLeft = 0.0;
	TArray<float> FrameSeconds;
	TArray<int32> FrameShot;
	TArray<FString> ShotNames;
	int32 CurrentShot = 0;
	bool bAutoRun = false;
	bool bProfileGpu = false;
	TWeakObjectPtr<class UTACameraDirector> BoundDirector;
	TSharedPtr<FTATwinDataset> Dataset;

	UPROPERTY(Transient) TObjectPtr<ATAGlowNetworkActor> Glow;
	UPROPERTY(Transient) TObjectPtr<UTAShowcaseHud> Hud;
	UPROPERTY(Transient) TObjectPtr<UTAUseCaseDesignerScreen> Designer;
	UPROPERTY(Transient) TObjectPtr<UTASemanticMapperScreen> Mapper;
};
