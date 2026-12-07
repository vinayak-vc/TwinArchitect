#include "Showcase/TAGlowNetworkActor.h"
#include "Building/TAFloorPlanOverlay.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/TAComponentMeshBuilder.h"
#include "DynamicMesh/DynamicMesh3.h"

namespace TAGlowPrivate
{
	// Halo and core widths in metres. Wide enough to read from a few km up, thin enough to stay a line.
	static constexpr float HaloWidthM = 26.f;
	static constexpr float CoreWidthM = 8.f;
	// Colours above 1.0: the bloom turns them into light.
	static const FLinearColor WaterCore(0.35f, 1.6f, 3.2f, 1.f);
	static const FLinearColor WaterHalo(0.10f, 0.55f, 1.4f, 1.f);
	static const FLinearColor DrainCore(3.0f, 3.2f, 3.4f, 1.f);
	static const FLinearColor DrainHalo(0.9f, 1.0f, 1.2f, 1.f);
}

ATAGlowNetworkActor::ATAGlowNetworkActor()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

bool ATAGlowNetworkActor::IsWaterRoad(ETATwinRoadClass Class)
{
	return Class == ETATwinRoadClass::Trunk || Class == ETATwinRoadClass::Primary || Class == ETATwinRoadClass::Secondary || Class == ETATwinRoadClass::Motorway;
}

bool ATAGlowNetworkActor::IsDrainRoad(ETATwinRoadClass Class)
{
	return Class == ETATwinRoadClass::Tertiary || Class == ETATwinRoadClass::Local;
}

TArray<int32> ATAGlowNetworkActor::SelectRoads(const FTATwinDataset& Data, bool bWater)
{
	TArray<int32> Picked;
	for (int32 i = 0; i < Data.Roads.Num(); ++i)
	{
		const FTATwinRoad& R = Data.Roads[i];
		if (R.Points.Num() < 2 || R.bTunnel) { continue; }
		if (bWater ? IsWaterRoad(R.Class) : IsDrainRoad(R.Class)) { Picked.Add(i); }
	}
	Picked.Sort([&Data](int32 A, int32 B)
	{
		const double LA = Data.Roads[A].LengthM, LB = Data.Roads[B].LengthM;
		return LA != LB ? LA > LB : A < B; // longest first, ties by index: the same result every time
	});
	if (Picked.Num() > MaxRoadsPerNetwork) { Picked.SetNum(MaxRoadsPerNetwork); }
	return Picked;
}

float ATAGlowNetworkActor::PulseAt(float TimeSec)
{
	return 0.9f + 0.1f * FMath::Sin(TimeSec * 2.6f);
}

int32 ATAGlowNetworkActor::Build(const FTATwinDataset& Data, const FGeoToWorld& GeoToWorld, const FGroundAlt& GroundAlt, bool bWater, bool bDrain)
{
	using namespace TAGlowPrivate;
	while (Meshes.Num() < 4)
	{
		UDynamicMeshComponent* Comp = NewObject<UDynamicMeshComponent>(this, *FString::Printf(TEXT("GlowMesh%d"), Meshes.Num()));
		Comp->SetupAttachment(RootComponent);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCastShadow(false);
		if (UMaterialInterface* Mat = ATAFloorPlanOverlay::GetRoomTileMaterial()) { Comp->SetMaterial(0, Mat); }
		Comp->SetCustomPrimitiveDataFloat(ATAFloorPlanOverlay::HoveredDataIndex, 0.f);
		Comp->RegisterComponent();
		Meshes.Add(Comp);
	}
	RoadsDrawn = 0;
	const FVector Origin = GetActorLocation();
	auto BuildNetwork = [&](bool bWaterNet, int32 HaloIndex)
	{
		UE::Geometry::FDynamicMesh3 Halo, Core;
		for (const int32 RoadIndex : SelectRoads(Data, bWaterNet))
		{
			TArray<FVector> PointsM;
			for (const FTAGeoPoint& P : Data.Roads[RoadIndex].Points)
			{
				const double Alt = GroundAlt(P.Lat, P.Lon);
				const FVector L = (GeoToWorld(FTAGeoPoint{ P.Lat, P.Lon, Alt }) - Origin) / 100.0;
				if (!L.ContainsNaN()) { PointsM.Add(L); }
			}
			if (PointsM.Num() < 2) { continue; }
			FTAComponentMeshBuilder::AppendStrip(Halo, PointsM, -HaloWidthM * 0.5f, HaloWidthM * 0.5f, RaiseM, 0);
			FTAComponentMeshBuilder::AppendStrip(Core, PointsM, -CoreWidthM * 0.5f, CoreWidthM * 0.5f, RaiseM + 0.3f, 0);
			++RoadsDrawn;
		}
		Meshes[HaloIndex]->SetMesh(MoveTemp(Halo));
		Meshes[HaloIndex + 1]->SetMesh(MoveTemp(Core));
	};
	if (bWater) { BuildNetwork(true, 0); } else { Meshes[0]->SetMesh(UE::Geometry::FDynamicMesh3()); Meshes[1]->SetMesh(UE::Geometry::FDynamicMesh3()); }
	if (bDrain) { BuildNetwork(false, 2); } else { Meshes[2]->SetMesh(UE::Geometry::FDynamicMesh3()); Meshes[3]->SetMesh(UE::Geometry::FDynamicMesh3()); }
	ApplyColours();
	return RoadsDrawn;
}

void ATAGlowNetworkActor::SetReveal(float InTarget, float Seconds)
{
	SetNetworkReveal(true, InTarget, Seconds);
	SetNetworkReveal(false, InTarget, Seconds);
}

void ATAGlowNetworkActor::SetNetworkReveal(bool bWaterNetwork, float InTarget, float Seconds)
{
	float& T = bWaterNetwork ? Target : DrainTarget;
	float& S = bWaterNetwork ? Speed : DrainSpeed;
	T = FMath::Clamp(InTarget, 0.f, 1.f);
	S = Seconds > 0.f ? 1.f / Seconds : 1000.f;
}

void ATAGlowNetworkActor::ApplyColours()
{
	using namespace TAGlowPrivate;
	if (Meshes.Num() < 4) { return; }
	const float Pulse = PulseAt(Clock);
	const float Reveals[4] = { Reveal, Reveal, DrainReveal, DrainReveal };
	const FLinearColor Tints[4] = { WaterHalo, WaterCore, DrainHalo, DrainCore };
	const float Alpha[4] = { 0.40f, 1.f, 0.40f, 1.f };
	for (int32 i = 0; i < 4; ++i)
	{
		const FLinearColor& C = Tints[i];
		const float K = Reveals[i] * Pulse;
		Meshes[i]->SetCustomPrimitiveDataVector4(ATAFloorPlanOverlay::ColorDataIndex, FVector4(C.R * K, C.G * K, C.B * K, Alpha[i] * Reveals[i]));
		Meshes[i]->SetVisibility(Reveals[i] > 0.001f);
	}
}

void ATAGlowNetworkActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	if (!FMath::IsNearlyEqual(Reveal, Target))
	{
		Reveal = Reveal < Target ? FMath::Min(Target, Reveal + DeltaSeconds * Speed) : FMath::Max(Target, Reveal - DeltaSeconds * Speed);
	}
	if (!FMath::IsNearlyEqual(DrainReveal, DrainTarget))
	{
		DrainReveal = DrainReveal < DrainTarget ? FMath::Min(DrainTarget, DrainReveal + DeltaSeconds * DrainSpeed) : FMath::Max(DrainTarget, DrainReveal - DeltaSeconds * DrainSpeed);
	}
	if (Reveal > 0.f || Target > 0.f || DrainReveal > 0.f || DrainTarget > 0.f) { ApplyColours(); }
}
