#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Twin/TATwinStyle.h"
#include "Twin/TATwinData.h"
#include "TATwinStyleService.generated.h"

class ATATwinBuildingsActor;

/**
 * BT-68: the per-building twin layer in the world. Holds the style state and the chunk map, owns the chunked buildings actor, and
 * turns a picked triangle into OnTwinBuildingClicked. Style changes (colour-by, isolate, highlight, tint, reset) only refresh colour
 * buffers; BuildLayer is the only call that creates geometry.
 *
 * Console: ta.twin isolate <n> | highlight <i> | reset | pick on|off | info
 */
UCLASS()
class TWINARCHITECT_API UTATwinStyleService : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnTwinBuildingClicked, int32 /*BuildingIndex*/, const FString& /*BuildingId*/);
	FOnTwinBuildingClicked OnTwinBuildingClicked;

	using FGeoToWorld = TFunction<FVector(const FTAGeoPoint&)>;
	using FGroundAlt = TFunction<double(double, double)>;

	virtual void Deinitialize() override;

	/** Builds the chunked geometry for a dataset (the only call that creates meshes). Returns buildings drawn; 0 when nothing can be built. */
	int32 BuildLayer(TSharedPtr<FTATwinDataset> InData, const FVector& AnchorCm, const FGeoToWorld& GeoToWorld, const FGroundAlt& GroundAlt);
	/** Tests: sets up the state and the chunk map from triangle counts, no actor. */
	void SetLayerForTest(const TArray<FString>& Ids, const TArray<int32>& TriCounts);

	bool HasLayer() const { return State.GetBuildingCount() > 0; }
	int32 GetGeometryBuildCount() const { return GeometryBuilds; }
	const FTATwinStyleState& GetState() const { return State; }
	const FTATwinChunkMap& GetChunkMap() const { return ChunkMap; }

	/** The colour-by result, one colour per building (false for a wrong-sized array). */
	bool SetColourBy(const TArray<FLinearColor>& Colours);
	void Isolate(const TSet<int32>& Keep);
	void ClearIsolation();
	void Highlight(int32 Building);
	void Tint(int32 Building, const FLinearColor& TintColour);
	void ResetStyle();
	/** Colour-buffer refreshes done so far (tests). */
	int32 GetColourRefreshCount() const { return ColourRefreshes; }

	/** Picking is only live while twin mode is active, so site-pick clicks elsewhere are never touched. */
	void SetTwinModeActive(bool bActive);
	bool IsTwinModeActive() const { return bTwinMode; }
	/** A triangle of a chunk was picked: fires OnTwinBuildingClicked and returns the building (INDEX_NONE when not twin mode / nothing). */
	int32 ResolvePick(int32 Chunk, int32 Triangle);
	/** Traces a ray at the layer (twin mode only) and resolves the hit as a click. Returns the building or INDEX_NONE. */
	int32 PickRay(const FVector& Start, const FVector& End);

	FString DescribeStatus() const;

private:
	void PushColours();

	FTATwinStyleState State;
	FTATwinChunkMap ChunkMap;
	TSharedPtr<FTATwinDataset> Data;
	TArray<FString> BuildingIds;
	bool bTwinMode = false;
	int32 GeometryBuilds = 0;
	int32 ColourRefreshes = 0;
	UPROPERTY(Transient) TWeakObjectPtr<ATATwinBuildingsActor> Actor;
};
