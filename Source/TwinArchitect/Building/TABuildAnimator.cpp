#include "Building/TABuildAnimator.h"
#include "Building/TABuildingActor.h"
#include "Building/TAFloorComponent.h"
#include "Camera/TAMapPawn.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

UTABuildAnimator::UTABuildAnimator()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

float UTABuildAnimator::ComputeStaggerSec(int32 NumFloors)
{
	if (NumFloors <= 1)
	{
		return 0.f;
	}
	const float MaxTotal = (NumFloors <= 18) ? 3.0f : 4.0f;
	const float AvailableForStagger = FMath::Max(0.1f, MaxTotal - FloorRiseDuration - TreesPopDuration - HelipadDropDuration);
	return FMath::Min(0.08f, AvailableForStagger / static_cast<float>(NumFloors - 1));
}

ETABuildAnimPhase UTABuildAnimator::GetPhaseAtTime(float TimeSec, int32 NumFloors) const
{
	if (NumFloors <= 0)
	{
		return ETABuildAnimPhase::Finished;
	}
	const float Stagger = ComputeStaggerSec(NumFloors);
	const float FEnd = (NumFloors - 1) * Stagger + FloorRiseDuration;
	const float TEnd = FEnd + TreesPopDuration;
	const float HEnd = TEnd + HelipadDropDuration;

	if (TimeSec < FEnd) { return ETABuildAnimPhase::Floors; }
	if (TimeSec < TEnd) { return ETABuildAnimPhase::Trees; }
	if (TimeSec < HEnd) { return ETABuildAnimPhase::Helipad; }
	return ETABuildAnimPhase::Finished;
}

void UTABuildAnimator::Play()
{
	ATABuildingActor* OwnerActor = Cast<ATABuildingActor>(GetOwner());
	if (!OwnerActor)
	{
		return;
	}

	const int32 NumFloors = OwnerActor->GetFloorComponents().Num();
	if (NumFloors == 0)
	{
		OnBuildAnimationFinished.Broadcast();
		return;
	}

	StaggerSec = ComputeStaggerSec(NumFloors);
	FloorsEndSec = (NumFloors - 1) * StaggerSec + FloorRiseDuration;
	TreesEndSec = FloorsEndSec + TreesPopDuration;
	TotalDurationSec = TreesEndSec + HelipadDropDuration;
	Elapsed = 0.f;
	bPlaying = true;
	SetComponentTickEnabled(true);

	for (UTAFloorComponent* Comp : OwnerActor->GetFloorComponents())
	{
		if (Comp)
		{
			Comp->SetRelativeScale3D(FVector(1.f, 1.f, 0.01f));
			Comp->SetScalarParameterValueOnMaterials(TEXT("Opacity"), 0.f);
		}
	}

	if (UWorld* World = GetWorld())
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (ATAMapPawn* Pawn = Cast<ATAMapPawn>(PC->GetPawn()))
			{
				if (AActor* FramedActor = GetOwner())
				{
					Pawn->FrameBounds(FramedActor->GetComponentsBoundingBox(true));
				}
			}
		}
	}
}

void UTABuildAnimator::SkipToEnd()
{
	if (ATABuildingActor* OwnerActor = Cast<ATABuildingActor>(GetOwner()))
	{
		for (UTAFloorComponent* Comp : OwnerActor->GetFloorComponents())
		{
			if (Comp)
			{
				Comp->SetRelativeScale3D(FVector(1.f, 1.f, 1.f));
				Comp->SetScalarParameterValueOnMaterials(TEXT("Opacity"), 1.f);
			}
		}
	}
	bPlaying = false;
	SetComponentTickEnabled(false);
	OnBuildAnimationFinished.Broadcast();
}

void UTABuildAnimator::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!bPlaying)
	{
		return;
	}

	Elapsed += DeltaTime;
	ATABuildingActor* OwnerActor = Cast<ATABuildingActor>(GetOwner());
	if (!OwnerActor)
	{
		SkipToEnd();
		return;
	}

	const TArray<TObjectPtr<UTAFloorComponent>>& Floors = OwnerActor->GetFloorComponents();
	for (int32 i = 0; i < Floors.Num(); ++i)
	{
		if (UTAFloorComponent* Comp = Floors[i])
		{
			const float StartT = i * StaggerSec;
			const float LocalAlpha = FMath::Clamp((Elapsed - StartT) / FloorRiseDuration, 0.f, 1.f);
			const float Eased = 1.f - FMath::Pow(1.f - LocalAlpha, 3.f);
			Comp->SetRelativeScale3D(FVector(1.f, 1.f, FMath::Max(0.01f, Eased)));
			Comp->SetScalarParameterValueOnMaterials(TEXT("Opacity"), Eased);
		}
	}

	const float FEnd = Floors.Num() * StaggerSec + FloorRiseDuration;
	const float TEnd = FEnd + 0.5f;
	const float HEnd = TEnd + 0.4f;
	TArray<USceneComponent*> ExtraComps;
	OwnerActor->GetComponents<USceneComponent>(ExtraComps);
	int32 TreeIdx = 0;
	for (USceneComponent* Sc : ExtraComps)
	{
		if (!Sc || Sc->IsA<UTAFloorComponent>() || Sc == OwnerActor->GetRootComponent())
		{
			continue;
		}
		const FString Name = Sc->GetName();
		if (Name.Contains(TEXT("Helipad")))
		{
			const float HAlpha = FMath::Clamp((Elapsed - TEnd) / 0.4f, 0.f, 1.f);
			FVector Loc = Sc->GetRelativeLocation();
			Loc.Z = FMath::Lerp(300.f, 0.f, HAlpha);
			Sc->SetRelativeLocation(Loc);
		}
		else
		{
			const float TStart = FEnd + (TreeIdx++ * 0.05f);
			const float TAlpha = FMath::Clamp((Elapsed - TStart) / 0.2f, 0.f, 1.f);
			const float Overshoot = (TAlpha > 0.f && TAlpha < 1.f) ? (TAlpha + 0.15f * FMath::Sin(TAlpha * PI)) : TAlpha;
			Sc->SetRelativeScale3D(FVector(FMath::Max(0.0f, Overshoot)));
		}
	}

	if (Elapsed >= HEnd)
	{
		SkipToEnd();
	}
}
