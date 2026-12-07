#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TABuildAnimator.generated.h"

DECLARE_MULTICAST_DELEGATE(FTAOnBuildAnimationFinished);

UENUM(BlueprintType)
enum class ETABuildAnimPhase : uint8
{
	Idle,
	Floors,
	Trees,
	Helipad,
	Finished
};

/**
 * Drives the bottom-up building construction animation:
 * floors scale Z 0->1 + opacity 0->1, then trees pop, then helipad drops 3 m,
 * capped <= 3 s (18 fl) or <= 4 s (tall).
 */
UCLASS()
class TWINARCHITECT_API UTABuildAnimator : public UActorComponent
{
	GENERATED_BODY()

public:
	UTABuildAnimator();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Building")
	void Play();

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Building")
	void SkipToEnd();

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Building")
	bool IsPlaying() const { return bPlaying; }

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Building")
	ETABuildAnimPhase GetPhaseAtTime(float TimeSec, int32 NumFloors) const;

	static float ComputeStaggerSec(int32 NumFloors);

	FTAOnBuildAnimationFinished OnBuildAnimationFinished;

private:
	bool bPlaying = false;
	float Elapsed = 0.f;
	float StaggerSec = 0.08f;
	float FloorsEndSec = 1.6f;
	float TreesEndSec = 1.8f;
	float TotalDurationSec = 2.0f;
	static constexpr float FloorRiseDuration = 0.25f;
	static constexpr float TreesPopDuration = 0.20f;
	static constexpr float HelipadDropDuration = 0.20f;
};
