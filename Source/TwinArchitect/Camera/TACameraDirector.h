#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Camera/TACineScript.h"
#include "TACameraDirector.generated.h"

class ATAMapPawn;
class UTACineOverlayWidget;

/**
 * BT-133 (showcase): the camera director. Plays a scene script (shots with fly / hold / orbit and captions) by driving the map
 * pawn, with a letterbox + lower-third caption overlay and the HUD hidden. Also: pause, speed, an automatic tour of the project,
 * and "mark" (save the current camera as a shot, to author scripts by flying).
 *
 * Console: ta.cine play <name|path> | tour | stop | pause | resume | speed <x> | mark [name] | list.  Keys: F5 tour / stop, Space pause, Esc stop.
 * Scripts live in Content/Data/Showcase (shipped) and Saved/Showcase (yours, and marks.json).
 */
UCLASS()
class TWINARCHITECT_API UTACameraDirector : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override { return bPlaying && !IsTemplate(); }
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UTACameraDirector, STATGROUP_Tickables); }

	/** Plays a script. False (Error says why) when there is no pawn / map or the script is empty. */
	bool PlayScript(const FTACineScript& Script, FString* OutError = nullptr);
	/** Loads and plays "<name>.json" from Saved/Showcase or Content/Data/Showcase, or an absolute .json path. */
	bool PlayFile(const FString& NameOrPath, FString* OutError = nullptr);
	/** Builds and plays the automatic tour of the open project (overview, each component, overview). */
	bool PlayTour(bool bLoop, FString* OutError = nullptr);
	void Stop();
	void Pause();
	void Resume();
	void TogglePause();
	/** F5: stops when something plays, else starts the looping tour. */
	void ToggleTour();
	void SetSpeed(float NewSpeed);

	bool IsPlaying() const { return bPlaying; }
	bool IsPaused() const { return bPaused; }
	float GetSpeed() const { return Speed; }
	float GetTimeSec() const { return TimeSec; }
	const FTACineTimeline& GetTimeline() const { return Timeline; }
	int32 GetShotIndex() const { return CurrentShot; }
	FString GetScriptName() const { return Script.Name; }

	/** Appends the current camera pose to Saved/Showcase/marks.json as a shot. Returns the file path ("" on failure). */
	FString MarkShot(const FString& Name);

	/** BT-140: where the camera is now (false without a pawn / map). Used to record camera path keyframes. */
	bool CaptureCurrentPose(FTACinePose& OutPose) const { return GetCurrentPose(OutPose); }

	/** Names (without .json) of the scripts that can be played. */
	static TArray<FString> ListScripts();
	static FString GetShippedDir();
	static FString GetUserDir();

	/** Fired when a shot starts (bArrived false) and when the camera has arrived at it (bArrived true). The showcase runs the shot's actions from this. */
	TMulticastDelegate<void(int32 /*ShotIndex*/, bool /*bArrived*/)> OnShotEvent;
	/** Fired once when the script ends or is stopped. */
	TMulticastDelegate<void()> OnStopped;
	/** The script being played (valid while IsPlaying, and in OnShotEvent / OnStopped). */
	const FTACineScript& GetScript() const { return Script; }

	/** Tests: the camera poses are sent here instead of a pawn (and the HUD / overlay are left alone). */
	void SetPoseSinkForTest(TFunction<void(const FTACinePose&)> Sink) { PoseSink = MoveTemp(Sink); }
	int32 GetLastStartedShot() const { return LastStartedShot; }

private:
	ATAMapPawn* FindPawn() const;
	bool GetCurrentPose(FTACinePose& OutPose) const;
	void ApplyPose(const FTACinePose& Pose);
	void SetPresentation(bool bOn);
	FString ResolveScriptPath(const FString& NameOrPath) const;

	bool bPlaying = false;
	bool bPaused = false;
	float Speed = 1.f;
	float TimeSec = 0.f;
	int32 CurrentShot = 0;
	int32 LastStartedShot = -1;
	int32 LastArrivedShot = -1;
	FTACineScript Script;
	FTACineTimeline Timeline;
	FTACinePose LastPose;
	TFunction<void(const FTACinePose&)> PoseSink;

	UPROPERTY(Transient)
	TObjectPtr<UTACineOverlayWidget> Overlay;

	TWeakObjectPtr<ATAMapPawn> ActivePawn;
};
