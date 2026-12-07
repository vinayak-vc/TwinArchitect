#include "Building/TABuildingActor.h"
#include "Building/TAFloorComponent.h"
#include "Components/DynamicMeshComponent.h"

ATABuildingActor::ATABuildingActor()
{
	// Ticks only while an explode/collapse animation runs (enabled in SetExploded, disabled when it ends).
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("BuildingRoot"));
}

void ATABuildingActor::BuildFromMeshData(FTABuildingMeshData&& MeshData)
{
	for (UTAFloorComponent* Comp : FloorComponents)
	{
		if (Comp) { Comp->DestroyComponent(); }
	}
	FloorComponents.Reset();

	for (UDynamicMeshComponent* Comp : ExtraComponents)
	{
		if (Comp) { Comp->DestroyComponent(); }
	}
	ExtraComponents.Reset();
	ExtraFloorIndices.Reset();

	for (FTAFloorMeshData& Floor : MeshData.Floors)
	{
		UTAFloorComponent* Comp = NewObject<UTAFloorComponent>(this);
		Comp->FloorIndex = Floor.FloorIndex;
		Comp->TowerIndex = Floor.TowerIndex;
		Comp->SetMesh(MoveTemp(Floor.Mesh));
		Comp->SetupAttachment(RootComponent);
		Comp->RegisterComponent();
		FloorComponents.Add(Comp);
	}

	for (FTAExtraMeshData& Extra : MeshData.Extras)
	{
		UDynamicMeshComponent* Comp = NewObject<UDynamicMeshComponent>(this);
		Comp->SetMesh(MoveTemp(Extra.Mesh));
		Comp->SetupAttachment(RootComponent);
		Comp->RegisterComponent();
		ExtraComponents.Add(Comp);
		ExtraFloorIndices.Add(Extra.FloorIndex);
	}

	// Meshes can arrive after SetExploded (async build / project load): put the new floors where they belong.
	ApplyExplodeAlpha(ExplodeAlpha);
}

float ATABuildingActor::ComputeExplodeOffsetCm(int32 FloorIndex, float Alpha)
{
	return FMath::Max(0, FloorIndex) * ExplodeStepCm * FMath::Clamp(Alpha, 0.f, 1.f);
}

float ATABuildingActor::EaseExplode(float T)
{
	T = FMath::Clamp(T, 0.f, 1.f);
	return T * T * (3.f - 2.f * T);
}

void ATABuildingActor::SetExploded(bool bExplode, bool bAnimate)
{
	bExplodeTarget = bExplode;
	const float Target = bExplode ? 1.f : 0.f;
	if (!bAnimate || FMath::IsNearlyEqual(ExplodeAlpha, Target))
	{
		bExplodeAnimating = false;
		SetActorTickEnabled(false);
		ApplyExplodeAlpha(Target);
		return;
	}
	// Reversing mid-animation starts from the current height, so there is no jump.
	ExplodeFrom = ExplodeAlpha;
	ExplodeTo = Target;
	ExplodeElapsed = 0.f;
	bExplodeAnimating = true;
	SetActorTickEnabled(true);
}

void ATABuildingActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bExplodeAnimating)
	{
		SetActorTickEnabled(false);
		return;
	}
	ExplodeElapsed += DeltaSeconds;
	// A partial reverse covers its shorter distance in proportionally less time.
	const float Duration = FMath::Max(KINDA_SMALL_NUMBER, ExplodeDurationSec * FMath::Abs(ExplodeTo - ExplodeFrom));
	const float T = FMath::Clamp(ExplodeElapsed / Duration, 0.f, 1.f);
	ApplyExplodeAlpha(FMath::Lerp(ExplodeFrom, ExplodeTo, EaseExplode(T)));
	if (T >= 1.f)
	{
		bExplodeAnimating = false;
		SetActorTickEnabled(false);
	}
}

void ATABuildingActor::ApplyExplodeAlpha(float Alpha)
{
	ExplodeAlpha = FMath::Clamp(Alpha, 0.f, 1.f);
	// Only Z moves: the floor meshes are generated at their real height, so the offset is pure extra gap.
	// Collision moves with each component, so floor picking / hover keep working while exploded.
	for (UTAFloorComponent* Comp : FloorComponents)
	{
		if (Comp)
		{
			FVector Loc = Comp->GetRelativeLocation();
			Loc.Z = ComputeExplodeOffsetCm(Comp->FloorIndex, ExplodeAlpha);
			Comp->SetRelativeLocation(Loc);
		}
	}
	for (int32 i = 0; i < ExtraComponents.Num(); ++i)
	{
		if (UDynamicMeshComponent* Comp = ExtraComponents[i])
		{
			FVector Loc = Comp->GetRelativeLocation();
			Loc.Z = ComputeExplodeOffsetCm(ExtraFloorIndices.IsValidIndex(i) ? ExtraFloorIndices[i] : 0, ExplodeAlpha);
			Comp->SetRelativeLocation(Loc);
		}
	}
	OnExplodeUpdated.Broadcast(ExplodeAlpha);
}

void ATABuildingActor::SetHovered(bool bHovered)
{
	for (UTAFloorComponent* Comp : FloorComponents)
	{
		if (Comp)
		{
			Comp->SetHoveredHighlight(bHovered);
		}
	}
}
