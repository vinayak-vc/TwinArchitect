#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/TAProjectTypes.h"
#include "Twin/TATwinData.h"
#include "Twin/TATwinStyle.h"
#include "TATwinBuildingsActor.generated.h"

class UDynamicMeshComponent;
class UPrimitiveComponent;

/**
 * BT-68: every building of the twin as its own extrusion ("own extrusions": the ArcGIS plugin's building layer is not touched), grouped
 * into chunks of at most FTATwinChunkMap::MaxPerChunk buildings, one dynamic mesh per chunk. Colour comes from a per-triangle colour
 * function that reads the style state, so a recolour is a colour-buffer update (RefreshColours) and never rebuilds geometry. Needs the
 * vertex-colour material /Game/Materials/M_TA_TwinBuilding (Tools/CreateTwinBuildingMaterial.py); without it the buildings draw grey.
 */
UCLASS(NotPlaceable, Transient)
class TWINARCHITECT_API ATATwinBuildingsActor : public AActor
{
	GENERATED_BODY()

public:
	ATATwinBuildingsActor();

	using FGeoToWorld = TFunction<FVector(const FTAGeoPoint&)>;
	using FGroundAlt = TFunction<double(double, double)>;
	using FColourOf = TFunction<FColor(int32 /*BuildingIndex*/)>;

	static constexpr int32 MaxBuildings = 20000;

	/** Builds the chunk meshes (needs the map). Returns the number of buildings drawn. */
	int32 BuildGeometry(const FTATwinDataset& Data, const FGeoToWorld& GeoToWorld, const FGroundAlt& GroundAlt);
	/** Colour buffers only. */
	void RefreshColours();
	void SetColourProvider(FColourOf InProvider) { ColourOf = MoveTemp(InProvider); }
	/** Turns picking (query collision on the chunk meshes) on or off; off is the default so the layer costs nothing when unused. */
	void SetPickingEnabled(bool bEnabled);
	/** The building a hit on one of this actor's chunk meshes belongs to (INDEX_NONE when it is not one of ours). */
	int32 ResolveHit(const UPrimitiveComponent* Component, int32 FaceIndex) const;

	const FTATwinChunkMap& GetChunkMap() const { return ChunkMap; }
	int32 GetChunkCount() const { return Chunks.Num(); }
	int32 GetTriangleCount() const { return Triangles; }
	void ShowAll(bool bShow);

private:
	FTATwinChunkMap ChunkMap;
	FColourOf ColourOf;
	int32 Triangles = 0;
	UPROPERTY(Transient) TArray<TObjectPtr<UDynamicMeshComponent>> Chunks;
};
