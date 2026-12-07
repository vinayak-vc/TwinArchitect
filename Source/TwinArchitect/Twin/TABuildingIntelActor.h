#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/TAProjectTypes.h"
#include "Twin/TATwinData.h"
#include "TABuildingIntelActor.generated.h"

class UDynamicMeshComponent;

/**
 * Draws every building of the real inventory in the colour of the current colour-by mode (BT-90): one dynamic mesh per palette colour,
 * so a colour change only moves buildings between meshes (the footprints and heights are prepared once). Buildings that do not match
 * an isolation get the dim navy colour. It stands slightly taller than the city's own 3D building so the colour shows.
 */
UCLASS(NotPlaceable, Transient)
class TWINARCHITECT_API ATABuildingIntelActor : public AActor
{
	GENERATED_BODY()

public:
	ATABuildingIntelActor();

	using FGeoToWorld = TFunction<FVector(const FTAGeoPoint&)>;
	using FGroundAlt = TFunction<double(double, double)>;

	static constexpr float RaiseM = 0.5f;
	static constexpr int32 MaxBuildings = 20000;

	/** Computes the local footprints once (needs the map). Returns the number of buildings prepared. */
	int32 Prepare(const FTATwinDataset& Data, const FGeoToWorld& GeoToWorld, const FGroundAlt& GroundAlt);
	bool IsPrepared() const { return Prepared.Num() > 0; }
	void Invalidate() { Prepared.Reset(); }

	/** Palette index per building (same order as the dataset); INDEX_NONE hides the building. Rebuilds the meshes. Returns triangles. */
	int32 Apply(const TArray<int32>& PaletteIndex, const TArray<FLinearColor>& Palette);
	void ShowAll(bool bShow);
	void ClearAll();

	int32 GetMeshCount() const { return Meshes.Num(); }
	int32 GetTriangleCount() const { return Triangles; }

private:
	struct FPrepared
	{
		TArray<FVector2D> RingM;
		float Z0M = 0.f;
		float HeightM = 3.f;
		bool bOk = false;
	};
	TArray<FPrepared> Prepared;
	UPROPERTY(Transient) TArray<TObjectPtr<UDynamicMeshComponent>> Meshes;
	int32 Triangles = 0;
};
