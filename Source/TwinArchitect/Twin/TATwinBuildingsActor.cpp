#include "Twin/TATwinBuildingsActor.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/TAComponentMeshBuilder.h"
#include "Core/TALog.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Materials/MaterialInterface.h"

ATATwinBuildingsActor::ATATwinBuildingsActor()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

int32 ATATwinBuildingsActor::BuildGeometry(const FTATwinDataset& Data, const FGeoToWorld& GeoToWorld, const FGroundAlt& GroundAlt)
{
	for (UDynamicMeshComponent* C : Chunks) { if (C) { C->DestroyComponent(); } }
	Chunks.Reset();
	Triangles = 0;
	const int32 N = FMath::Min(Data.Buildings.Num(), MaxBuildings);
	const FVector Origin = GetActorLocation();
	UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_TA_TwinBuilding.M_TA_TwinBuilding"));
	if (!Mat)
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("TwinBuildings: /Game/Materials/M_TA_TwinBuilding missing - run Tools/CreateTwinBuildingMaterial.py (buildings draw grey until then)"));
	}

	TArray<int32> TriCounts;
	TriCounts.Init(0, N);
	TArray<UE::Geometry::FDynamicMesh3> Meshes;
	const int32 ChunkCount = (N + FTATwinChunkMap::MaxPerChunk - 1) / FTATwinChunkMap::MaxPerChunk;
	Meshes.SetNum(ChunkCount);
	int32 Drawn = 0;
	for (int32 i = 0; i < N; ++i)
	{
		const FTATwinBuilding& B = Data.Buildings[i];
		if (B.Footprint.Num() < 3) { continue; }
		const double BaseAlt = GroundAlt(B.Centroid.Lat, B.Centroid.Lon);
		const FVector C = (GeoToWorld(FTAGeoPoint{ B.Centroid.Lat, B.Centroid.Lon, BaseAlt }) - Origin) / 100.0;
		if (C.ContainsNaN()) { continue; }
		TArray<FVector2D> Ring;
		for (const FTAGeoPoint& Pt : B.Footprint)
		{
			const FVector L = (GeoToWorld(FTAGeoPoint{ Pt.Lat, Pt.Lon, BaseAlt }) - Origin) / 100.0;
			Ring.Add(FVector2D(L.X, L.Y));
		}
		UE::Geometry::FDynamicMesh3& Mesh = Meshes[i / FTATwinChunkMap::MaxPerChunk];
		const int32 Before = Mesh.TriangleCount();
		const float Z0 = static_cast<float>(C.Z);
		if (FTAComponentMeshBuilder::AppendExtrudedPolygon(Mesh, Ring, Z0, Z0 + FMath::Max(B.HeightM, 3.f), 0))
		{
			TriCounts[i] = Mesh.TriangleCount() - Before;
			++Drawn;
		}
	}
	ChunkMap.Build(TriCounts);
	for (int32 k = 0; k < ChunkCount; ++k)
	{
		UDynamicMeshComponent* Comp = NewObject<UDynamicMeshComponent>(this, *FString::Printf(TEXT("TwinChunk%d"), k));
		Comp->SetupAttachment(RootComponent);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCastShadow(false);
		if (Mat) { Comp->SetMaterial(0, Mat); }
		const int32 Chunk = k;
		Comp->SetTriangleColorFunction([this, Chunk](const UE::Geometry::FDynamicMesh3*, int32 Tid) -> FColor
		{
			const int32 Building = ChunkMap.BuildingOfTriangle(Chunk, Tid);
			return (ColourOf && Building != INDEX_NONE) ? ColourOf(Building) : FColor(140, 148, 163, 255);
		}, EDynamicMeshComponentRenderUpdateMode::NoUpdate);
		Triangles += Meshes[k].TriangleCount();
		Comp->SetMesh(MoveTemp(Meshes[k]));
		Comp->RegisterComponent();
		Chunks.Add(Comp);
	}
	return Drawn;
}

void ATATwinBuildingsActor::RefreshColours()
{
	for (UDynamicMeshComponent* C : Chunks) { if (C) { C->FastNotifyColorsUpdated(); } }
}

void ATATwinBuildingsActor::SetPickingEnabled(bool bEnabled)
{
	for (UDynamicMeshComponent* C : Chunks)
	{
		if (!C) { continue; }
		if (bEnabled)
		{
			C->CollisionType = ECollisionTraceFlag::CTF_UseComplexAsSimple;
			C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			C->SetCollisionResponseToAllChannels(ECR_Ignore);
			C->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
			C->UpdateCollision();
		}
		else
		{
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}
}

int32 ATATwinBuildingsActor::ResolveHit(const UPrimitiveComponent* Component, int32 FaceIndex) const
{
	for (int32 k = 0; k < Chunks.Num(); ++k)
	{
		if (Chunks[k] == Component) { return ChunkMap.BuildingOfTriangle(k, FaceIndex); }
	}
	return INDEX_NONE;
}

void ATATwinBuildingsActor::ShowAll(bool bShow)
{
	for (UDynamicMeshComponent* C : Chunks) { if (C) { C->SetVisibility(bShow); } }
}
