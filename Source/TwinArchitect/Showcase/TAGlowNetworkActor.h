#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Twin/TATwinData.h"
#include "TAGlowNetworkActor.generated.h"

class UDynamicMeshComponent;

/**
 * Glowing infrastructure lines for the showcase (the "water supply" and "drainage" pipelines of the reference video). It is an
 * ILLUSTRATIVE network: the lines are drawn along the real roads of the twin data, because there is no real pipe data in the project.
 * Every line is two flat ribbons on the ground: a wide soft halo and a narrow bright core, tinted above 1.0 so the bloom of the
 * post-process carries the glow. Reveal fades the lines in or out; a slow pulse runs along all of them.
 */
UCLASS(NotPlaceable, Transient)
class TWINARCHITECT_API ATAGlowNetworkActor : public AActor
{
	GENERATED_BODY()

public:
	ATAGlowNetworkActor();

	using FGeoToWorld = TFunction<FVector(const FTAGeoPoint&)>;
	using FGroundAlt = TFunction<double(double, double)>;

	static constexpr int32 MaxRoadsPerNetwork = 700;
	static constexpr float RaiseM = 4.f;

	/** Which roads feed which network (pure; tested): water = trunk, primary, secondary; drainage = tertiary and local streets. */
	static bool IsWaterRoad(ETATwinRoadClass Class);
	static bool IsDrainRoad(ETATwinRoadClass Class);
	/** The roads of one network, longest first, at most MaxRoadsPerNetwork (indices into Data.Roads). */
	static TArray<int32> SelectRoads(const FTATwinDataset& Data, bool bWater);

	/** Builds the meshes. Returns the number of roads drawn. Safe to call again (it rebuilds). */
	int32 Build(const FTATwinDataset& Data, const FGeoToWorld& GeoToWorld, const FGroundAlt& GroundAlt, bool bWater, bool bDrain);

	/** Fades both networks to Target (0 = hidden, 1 = full) over Seconds. */
	void SetReveal(float Target, float Seconds);
	/** Fades one network (water or drainage) on its own: both are built once, hidden, and shown when their shot comes. */
	void SetNetworkReveal(bool bWaterNetwork, float Target, float Seconds);
	/** The larger of the two reveals. */
	float GetReveal() const { return FMath::Max(Reveal, DrainReveal); }
	int32 GetRoadsDrawn() const { return RoadsDrawn; }

	/** Pure: the pulse factor (0.8..1.0) at a time. */
	static float PulseAt(float TimeSec);

	virtual void Tick(float DeltaSeconds) override;

private:
	void ApplyColours();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UDynamicMeshComponent>> Meshes; // 0 water halo, 1 water core, 2 drain halo, 3 drain core

	float Reveal = 0.f;       // water network
	float Target = 0.f;
	float Speed = 1.f;
	float DrainReveal = 0.f;  // drainage network
	float DrainTarget = 0.f;
	float DrainSpeed = 1.f;
	float Clock = 0.f;
	int32 RoadsDrawn = 0;
};
