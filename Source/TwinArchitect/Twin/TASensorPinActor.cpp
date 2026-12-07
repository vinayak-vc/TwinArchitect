#include "Twin/TASensorPinActor.h"
#include "Building/TAFloorPlanOverlay.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/TAComponentMeshBuilder.h"
#include "DynamicMesh/DynamicMesh3.h"

namespace TASensorPinPrivate
{
	static TArray<FVector2D> Circle(float RadiusM, int32 Sides = 24)
	{
		TArray<FVector2D> P;
		for (int32 i = 0; i < Sides; ++i)
		{
			const float A = 2.f * PI * i / Sides;
			P.Add(FVector2D(FMath::Cos(A) * RadiusM, FMath::Sin(A) * RadiusM));
		}
		return P;
	}
}

ATASensorPinActor::ATASensorPinActor()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	auto Make = [this](const TCHAR* Name) -> UDynamicMeshComponent*
	{
		UDynamicMeshComponent* C = CreateDefaultSubobject<UDynamicMeshComponent>(Name);
		C->SetupAttachment(RootComponent);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		return C;
	};
	RimMesh = Make(TEXT("Rim"));
	DiscMesh = Make(TEXT("Disc"));
	PoleMesh = Make(TEXT("Pole"));
	RingMesh = Make(TEXT("Ring"));

	using namespace TASensorPinPrivate;
	UE::Geometry::FDynamicMesh3 Rim, Disc, Pole, Ring;
	FTAComponentMeshBuilder::AppendExtrudedPolygon(Rim, Circle(14.f), 0.f, 1.2f, 0);
	FTAComponentMeshBuilder::AppendExtrudedPolygon(Disc, Circle(11.f), 0.f, 1.8f, 0);
	FTAComponentMeshBuilder::AppendExtrudedPolygon(Pole, Circle(1.0f, 8), 0.f, 30.f, 0);
	FTAComponentMeshBuilder::AppendExtrudedPolygon(Ring, Circle(14.f), 0.f, 0.6f, 0);
	RimMesh->SetMesh(MoveTemp(Rim));
	DiscMesh->SetMesh(MoveTemp(Disc));
	PoleMesh->SetMesh(MoveTemp(Pole));
	RingMesh->SetMesh(MoveTemp(Ring));
	RingMesh->SetVisibility(false);
	BaseColour = FLinearColor::White;
}

void ATASensorPinActor::ApplyColour()
{
	if (UMaterialInterface* Mat = ATAFloorPlanOverlay::GetRoomTileMaterial())
	{
		for (UDynamicMeshComponent* C : { RimMesh.Get(), DiscMesh.Get(), PoleMesh.Get(), RingMesh.Get() }) { if (C && !C->GetMaterial(0)) { C->SetMaterial(0, Mat); } }
	}
	auto Set = [](UDynamicMeshComponent* C, const FLinearColor& Col)
	{
		if (C)
		{
			C->SetCustomPrimitiveDataVector4(ATAFloorPlanOverlay::ColorDataIndex, FVector4(Col.R, Col.G, Col.B, 1.f));
			C->SetCustomPrimitiveDataFloat(ATAFloorPlanOverlay::HoveredDataIndex, 0.f);
		}
	};
	const FLinearColor Shown = GetShownColour();
	Set(RimMesh, FLinearColor::White);
	Set(DiscMesh, Shown);
	Set(PoleMesh, Shown);
	Set(RingMesh, Shown);
}

void ATASensorPinActor::SetBaseColour(const FLinearColor& Colour)
{
	BaseColour = Colour;
	ApplyColour();
}

void ATASensorPinActor::SetBreached(bool bBreached)
{
	if (bBreachedState != bBreached)
	{
		bBreachedState = bBreached;
		BreachClock = 0.f;
		if (!bBreached) { SetActorScale3D(FVector::OneVector); }
		ApplyColour();
	}
}

float ATASensorPinActor::SpawnRingScale(float SecondsSinceSpawn)
{
	if (SecondsSinceSpawn < 0.f || SecondsSinceSpawn >= SpawnPulseSeconds) { return 0.f; }
	return 1.f + 2.f * (SecondsSinceSpawn / SpawnPulseSeconds);
}

float ATASensorPinActor::BreachPulseScale(float Seconds)
{
	return 1.f + 0.125f * (1.f - FMath::Cos(2.f * PI * Seconds / BreachPulseSeconds));
}

void ATASensorPinActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bSpawnPulse)
	{
		PulseClock += DeltaSeconds;
		const float S = SpawnRingScale(PulseClock);
		if (S <= 0.f)
		{
			bSpawnPulse = false;
			RingMesh->SetVisibility(false);
		}
		else
		{
			RingMesh->SetVisibility(true);
			RingMesh->SetRelativeScale3D(FVector(S, S, 1.f));
		}
	}
	if (bBreachedState)
	{
		BreachClock += DeltaSeconds;
		const float S = BreachPulseScale(BreachClock);
		SetActorScale3D(FVector(S, S, 1.f));
	}
}
