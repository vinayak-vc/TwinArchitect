#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "Core/TAProjectTypes.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "TABuildingGenerator.generated.h"

struct FTAFloorMeshData
{
	int32 FloorIndex = 0;
	int32 TowerIndex = 0;
	float BaseZ = 0.f;   // metres
	float Height = 4.6f; // metres
	TArray<FVector2D> Footprint;
	UE::Geometry::FDynamicMesh3 Mesh;
};

struct FTATreeInstanceData
{
	FVector LocationCm = FVector::ZeroVector;
	float Scale = 1.f;
	int32 FloorIndex = 0;
};

struct FTAExtraMeshData
{
	int32 FloorIndex = 0;
	FString Tag;
	UE::Geometry::FDynamicMesh3 Mesh;
};

struct FTABuildingMeshData
{
	TArray<FTAFloorMeshData> Floors;
	TArray<FTATreeInstanceData> Trees;
	TArray<FTAExtraMeshData> Extras;
	float TotalHeightM = 0.f;
};

/**
 * Pure, deterministic, thread-safe building mesh generator.
 */
UCLASS()
class TWINARCHITECT_API UTABuildingGenerator : public UObject
{
	GENERATED_BODY()

public:
	static FTABuildingMeshData Generate(const FTABuildingSpec& Spec, uint32 Seed = 1337);

	/** Towers the generator builds: 2 for Twin, 1 for every other form (Spec.TowerCount only matters for Twin). BT-50. */
	static int32 GetTowerCount(const FTABuildingSpec& Spec);

	/**
	 * Storeys in one tower. Twin tower B (index 1) has max(Floors - 2, PodiumFloors + 1); every other tower has Floors.
	 * Out-of-range tower indices return 0. Used by Generate and by the dashboard, so the two cannot drift apart.
	 */
	static int32 GetTowerFloorCount(const FTABuildingSpec& Spec, int32 TowerIndex);
};
