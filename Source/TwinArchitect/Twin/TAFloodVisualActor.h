#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/TAProjectTypes.h"
#include "Twin/TARoadGraph.h"
#include "TAFloodVisualActor.generated.h"

class UDynamicMeshComponent;
class FTASimDriver;

/**
 * G3 flood visuals (BT-77, BT-78, BT-79): draws a running simulation on the map.
 *  - water: one quad per wet cell, in three depth bands (shallow / deep / very deep) at ground + depth
 *  - buildings: the flooded buildings re-drawn in amber / orange / red by depth class (BT-78 tint)
 *  - roads: closed links in red, detours in amber (BT-79)
 *  - cars: small boxes that drive the detours over and over (BT-79 animation)
 * Everything is a SIMULATION. The actor holds no state of its own besides the meshes: UTATwinSimService feeds it.
 * Positions come from the caller's GeoToWorld (centimetres); ground height from GroundAltFn (metres, 0 when unknown).
 */
UCLASS(NotPlaceable, Transient)
class TWINARCHITECT_API ATAFloodVisualActor : public AActor
{
	GENERATED_BODY()

public:
	ATAFloodVisualActor();

	using FGeoToWorld = TFunction<FVector(const FTAGeoPoint&)>;
	using FGroundAlt = TFunction<double(double /*Lat*/, double /*Lon*/)>;

	static constexpr float WetThresholdM = 0.05f;
	static constexpr float WaterRaiseM = 0.15f;
	static constexpr float ClosedRoadWidthM = 10.f;
	static constexpr float DetourWidthM = 7.f;
	static constexpr int32 MaxBuildingsDrawn = 1500;
	static constexpr float CarSpeedMps = 40.f;

	/** Where the meshes are anchored (call once, before the first Update). */
	void SetAnchor(const FVector& WorldCm) { SetActorLocation(WorldCm); }

	/** Rebuilds water + building tint for the driver's current flood. Returns the water triangle count. */
	int32 UpdateFlood(const FTASimDriver& Driver, const FGeoToWorld& GeoToWorld, const FGroundAlt& GroundAlt, const TSet<FString>* BuildingFilter = nullptr);
	/** Rebuilds closed roads, detours and the car routes. Returns the road triangle count. */
	/** RoadEmphasis (insights filter): those closed links stay red, the other closed links are drawn dimmed (about 25 %). */
	int32 UpdateRoads(const FTASimDriver& Driver, const FGeoToWorld& GeoToWorld, const FGroundAlt& GroundAlt, const TSet<int32>* RoadEmphasis = nullptr);

	void ShowAll(bool bShow);
	void ClearAll();

	int32 GetWaterTriangles() const { return WaterTriangles; }
	int32 GetBuildingTriangles() const { return BuildingTriangles; }
	int32 GetRoadTriangles() const { return RoadTriangles; }
	int32 GetCarRouteCount() const { return CarRoutes.Num(); }
	int32 GetBuildingsDrawn() const { return BuildingsDrawn; }
	void SetCarsVisible(bool bVisible);
	/** The legend's "Show reroutes" switch: detour lines and cars together. */
	void SetReroutesVisible(bool bVisible);
	bool AreReroutesVisible() const { return bDetoursVisible; }

	/** Pure (tested): water colour band for a depth: 0 shallow (<30 cm), 1 deep (<1 m), 2 very deep. */
	static int32 WaterBandForDepth(float DepthM);
	/** Pure (tested): where a car is on a route of cumulative distances after Time seconds (wraps at the end). Returns the segment index. */
	static int32 LocateOnRoute(const TArray<float>& CumulativeM, float DistanceM, float& OutAlongSegmentM);

	virtual void Tick(float DeltaSeconds) override;

private:
	UDynamicMeshComponent* MakeMesh(const TCHAR* Name, const FLinearColor& Color, bool bCastShadow = false);
	void SetMeshColor(UDynamicMeshComponent* Comp, const FLinearColor& Color) const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UDynamicMeshComponent>> WaterBands;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UDynamicMeshComponent>> BuildingBands;
	UPROPERTY(Transient)
	TObjectPtr<UDynamicMeshComponent> ClosedRoadMesh;
	UPROPERTY(Transient)
	TObjectPtr<UDynamicMeshComponent> DetourMesh;
	UPROPERTY(Transient)
	TObjectPtr<UDynamicMeshComponent> DimRoadMesh;
	UPROPERTY(Transient)
	TObjectPtr<UDynamicMeshComponent> CarMesh;

	/** A car route: points (local metres, relative to the actor) and cumulative distances. */
	struct FCarRoute
	{
		TArray<FVector> PointsM;
		TArray<float> CumulativeM;
	};
	TArray<FCarRoute> CarRoutes;
	float CarClock = 0.f;
	bool bCarsVisible = true;
	bool bDetoursVisible = true;
	void RebuildCars();

	int32 WaterTriangles = 0;
	int32 BuildingTriangles = 0;
	int32 RoadTriangles = 0;
	int32 BuildingsDrawn = 0;
};
