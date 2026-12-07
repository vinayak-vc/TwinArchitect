#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/TAProjectTypes.h"
#include "TAFloorPlanOverlay.generated.h"

class UDynamicMeshComponent;
class UMaterialInterface;
class UTextRenderComponent;
class UTAFloorComponent;
class ATABuildingActor;

/**
 * 3D floor-plan overlay spawned beside the building when a floor is selected (BT-36).
 * Owned by UTABuildingService only: exactly one exists while a floor is selected.
 * - Room slabs (0.3 m, core 2.0 m, 0.15 m gap) share M_TA_RoomTile; colour is custom primitive data (no MIDs, BT-35).
 * - Slabs rise (staggered, 0.3 s each) on Tick; labels always face the camera.
 * - Z follows the selected floor, including while the building explodes (OnExplodeUpdated + Tick).
 * - Hover shows "<TYPE> · <area> m²" on the room label; clicking a room opens the 2D plan.
 */
UCLASS()
class TWINARCHITECT_API ATAFloorPlanOverlay : public AActor
{
	GENERATED_BODY()

public:
	ATAFloorPlanOverlay();
	virtual void Tick(float DeltaTime) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Custom primitive data layout read by M_TA_RoomTile. */
	static constexpr int32 ColorDataIndex = 0; // 0..3 RGBA
	static constexpr int32 HoveredDataIndex = 4;
	static constexpr float RiseSeconds = 0.3f;
	static constexpr float RiseStaggerSeconds = 0.03f;

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|FloorPlan")
	void BuildFromPlan(const FTAFloorPlan& Plan);

	/** Follows Floor's world Z; XY sits at Building + CameraRight * OffsetCm (computed once, at spawn). */
	void SetFollowTarget(ATABuildingActor* Building, UTAFloorComponent* Floor, const FVector& CameraRight, float FootprintWidthM);
	/** Re-reads the followed floor's Z (called from Tick and OnExplodeUpdated). */
	void UpdateFollow();

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|FloorPlan")
	int32 GetSlabCount() const { return SlabComponents.Num(); }
	int32 GetLabelCount() const { return LabelComponents.Num(); }
	UDynamicMeshComponent* GetSlab(int32 Index) const { return SlabComponents.IsValidIndex(Index) ? SlabComponents[Index] : nullptr; }
	UTextRenderComponent* GetLabel(int32 Index) const { return LabelComponents.IsValidIndex(Index) ? LabelComponents[Index] : nullptr; }
	const FTAFloorPlan& GetPlan() const { return CurrentPlan; }

	/** Index of the room slab the ray hits (pure box test, no physics), or INDEX_NONE. */
	int32 HitTestRoom(const FVector& RayOrigin, const FVector& RayDir) const;
	void SetHoveredRoom(int32 Index);
	int32 GetHoveredRoom() const { return HoveredRoom; }

	/** Advances the rise animation (Tick calls this; public so tests can step it). Returns the overall 0..1 progress. */
	float StepRise(float DeltaTime);
	/** Turns every label toward ViewLocation (Tick calls this with the player camera). */
	void FaceLabelsTo(const FVector& ViewLocation);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|FloorPlan")
	static FVector ComputeOverlayLocation(const FVector& BuildingLoc, const FVector& CameraRight, float FootprintWidthM, float FloorZ);

	/** "<TYPE> · <area> m²", e.g. "OFFICE · 124 m²". */
	static FString FormatRoomTooltip(const FTARoom& Room);
	static UMaterialInterface* GetRoomTileMaterial();

private:
	void HandleExplodeUpdated(float Alpha);
	void ClearRooms();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UDynamicMeshComponent>> SlabComponents;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextRenderComponent>> LabelComponents;

	TArray<float> SlabHeightsCm;
	FTAFloorPlan CurrentPlan;
	float AnimElapsed = 0.f;
	int32 HoveredRoom = INDEX_NONE;

	TWeakObjectPtr<ATABuildingActor> FollowBuilding;
	TWeakObjectPtr<UTAFloorComponent> FollowFloor;
	FVector FollowXY = FVector::ZeroVector;
	FDelegateHandle ExplodeHandle;
};
