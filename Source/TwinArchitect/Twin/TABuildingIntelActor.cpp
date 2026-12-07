#include "Twin/TABuildingIntelActor.h"
#include "Building/TAFloorPlanOverlay.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/TAComponentMeshBuilder.h"
#include "DynamicMesh/DynamicMesh3.h"

ATABuildingIntelActor::ATABuildingIntelActor()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

int32 ATABuildingIntelActor::Prepare(const FTATwinDataset& Data, const FGeoToWorld& GeoToWorld, const FGroundAlt& GroundAlt)
{
	Prepared.Reset();
	const int32 N = FMath::Min(Data.Buildings.Num(), MaxBuildings);
	Prepared.SetNum(N);
	const FVector Origin = GetActorLocation();
	int32 Ok = 0;
	for (int32 i = 0; i < N; ++i)
	{
		const FTATwinBuilding& B = Data.Buildings[i];
		FPrepared& P = Prepared[i];
		if (B.Footprint.Num() < 3) { continue; }
		const double BaseAlt = GroundAlt(B.Centroid.Lat, B.Centroid.Lon);
		const FVector C = (GeoToWorld(FTAGeoPoint{ B.Centroid.Lat, B.Centroid.Lon, BaseAlt }) - Origin) / 100.0;
		if (C.ContainsNaN()) { continue; }
		for (const FTAGeoPoint& Pt : B.Footprint)
		{
			const FVector L = (GeoToWorld(FTAGeoPoint{ Pt.Lat, Pt.Lon, BaseAlt }) - Origin) / 100.0;
			P.RingM.Add(FVector2D(L.X, L.Y));
		}
		P.Z0M = static_cast<float>(C.Z);
		P.HeightM = FMath::Max(B.HeightM, 3.f) + RaiseM;
		P.bOk = true;
		++Ok;
	}
	return Ok;
}

int32 ATABuildingIntelActor::Apply(const TArray<int32>& PaletteIndex, const TArray<FLinearColor>& Palette)
{
	Triangles = 0;
	while (Meshes.Num() < Palette.Num())
	{
		UDynamicMeshComponent* Comp = NewObject<UDynamicMeshComponent>(this, *FString::Printf(TEXT("IntelMesh%d"), Meshes.Num()));
		Comp->SetupAttachment(RootComponent);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCastShadow(false);
		if (UMaterialInterface* Mat = ATAFloorPlanOverlay::GetRoomTileMaterial()) { Comp->SetMaterial(0, Mat); }
		Comp->SetCustomPrimitiveDataFloat(ATAFloorPlanOverlay::HoveredDataIndex, 0.f);
		Comp->RegisterComponent();
		Meshes.Add(Comp);
	}
	TArray<UE::Geometry::FDynamicMesh3> Out;
	Out.SetNum(Palette.Num());
	const int32 N = FMath::Min(Prepared.Num(), PaletteIndex.Num());
	for (int32 i = 0; i < N; ++i)
	{
		const int32 Idx = PaletteIndex[i];
		if (Idx < 0 || Idx >= Palette.Num() || !Prepared[i].bOk) { continue; }
		const FPrepared& P = Prepared[i];
		const int32 Before = Out[Idx].TriangleCount();
		if (FTAComponentMeshBuilder::AppendExtrudedPolygon(Out[Idx], P.RingM, P.Z0M, P.Z0M + P.HeightM, 0))
		{
			Triangles += Out[Idx].TriangleCount() - Before;
		}
	}
	for (int32 k = 0; k < Meshes.Num(); ++k)
	{
		if (k < Palette.Num())
		{
			const FLinearColor& C = Palette[k];
			Meshes[k]->SetCustomPrimitiveDataVector4(ATAFloorPlanOverlay::ColorDataIndex, FVector4(C.R, C.G, C.B, 1.f));
			Meshes[k]->SetMesh(MoveTemp(Out[k]));
		}
		else
		{
			Meshes[k]->SetMesh(UE::Geometry::FDynamicMesh3());
		}
	}
	return Triangles;
}

void ATABuildingIntelActor::ShowAll(bool bShow)
{
	for (UDynamicMeshComponent* C : Meshes) { if (C) { C->SetVisibility(bShow); } }
}

void ATABuildingIntelActor::ClearAll()
{
	for (UDynamicMeshComponent* C : Meshes) { if (C) { C->SetMesh(UE::Geometry::FDynamicMesh3()); } }
	Triangles = 0;
}
