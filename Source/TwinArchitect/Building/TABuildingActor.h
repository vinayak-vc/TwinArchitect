#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Building/TABuildingGenerator.h"
#include "TABuildingActor.generated.h"

class UTAFloorComponent;
class UDynamicMeshComponent;

/** Fires every frame of an explode/collapse animation (and once on an instant change). Alpha 0 = collapsed, 1 = exploded. */
DECLARE_MULTICAST_DELEGATE_OneParam(FTAOnExplodeUpdated, float /*Alpha*/);

/**
 * Owns per-floor UTAFloorComponents and feature extras for the single AI structure.
 */
UCLASS()
class TWINARCHITECT_API ATABuildingActor : public AActor
{
	GENERATED_BODY()

public:
	ATABuildingActor();

	void BuildFromMeshData(FTABuildingMeshData&& MeshData);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Building")
	void SetHovered(bool bHovered);

	const TArray<TObjectPtr<UTAFloorComponent>>& GetFloorComponents() const { return FloorComponents; }

	// --- Explode / collapse (BT-38, card 31; ARCHITECTURE.md section 6) ---
	/** Vertical gap added per floor index when fully exploded: floor i rises i x 2.2 m. */
	static constexpr float ExplodeStepCm = 220.f;
	/** Card 31: 0.6 s ease-in-out (ARCHITECTURE.md section 6 says 0.4 s; the card is newer and wins). */
	static constexpr float ExplodeDurationSec = 0.6f;

	/** Pure helper: Z offset (cm) of floor FloorIndex at explode Alpha (0..1, already eased). */
	static float ComputeExplodeOffsetCm(int32 FloorIndex, float Alpha);
	/** Ease-in-out used by the animation (smoothstep). */
	static float EaseExplode(float T);

	/** Explode (true) or collapse (false). bAnimate=false snaps (project load). Safe before the meshes exist. */
	void SetExploded(bool bExplode, bool bAnimate = true);
	bool IsExploded() const { return bExplodeTarget; }
	bool IsExplodeAnimating() const { return bExplodeAnimating; }
	/** Current eased alpha, 0 = collapsed, 1 = exploded. */
	float GetExplodeAlpha() const { return ExplodeAlpha; }
	/** Current Z offset of a floor (cm, relative to the actor). The overlay (card 29) uses this to follow the selected floor. */
	float GetFloorExplodeOffsetCm(int32 FloorIndex) const { return ComputeExplodeOffsetCm(FloorIndex, ExplodeAlpha); }

	FTAOnExplodeUpdated OnExplodeUpdated;

	virtual void Tick(float DeltaSeconds) override;

private:
	void ApplyExplodeAlpha(float Alpha);

	bool bExplodeTarget = false;
	bool bExplodeAnimating = false;
	float ExplodeAlpha = 0.f;   // eased value currently applied
	float ExplodeFrom = 0.f;
	float ExplodeTo = 0.f;
	float ExplodeElapsed = 0.f;

	/** Floor index of each ExtraComponents entry (gardens, trees, helipad move with their floor). */
	TArray<int32> ExtraFloorIndices;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTAFloorComponent>> FloorComponents;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UDynamicMeshComponent>> ExtraComponents;
};
