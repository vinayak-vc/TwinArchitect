#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/TAProjectTypes.h"
#include "TAPointComponentLayer.generated.h"

class UHierarchicalInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UPrimitiveComponent;
class UTextRenderComponent;
class UTAEnvironmentService;

/** One point component, already placed on the ground in world space (cm). */
struct FTAPointPlacement
{
	FTAPlacedComponent Data;
	FVector WorldLocation = FVector::ZeroVector;
};

/** One instanced batch: a BasicShape in one colour / opacity, shared by every placement that uses it. */
USTRUCT()
struct FTAPointBatch
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TObjectPtr<UHierarchicalInstancedStaticMeshComponent> Hism;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MID;

	bool bEmissive = false;
	bool bSelected = false;

	/** Component id per instance index, for picking (card 39). */
	TArray<FGuid> InstanceIds;
};

/**
 * All point components of the scene (BT-42, card 37): Trees, Vehicles, POI / Signs, Street Light.
 * Each placement stays its own FTAPlacedComponent in the project; here they are drawn as HISM batches
 * (one per shape + colour), so hundreds of placements cost a handful of draw calls.
 * Street lights get real point lights (no shadows) only at night, for the MaxActiveLights nearest the camera;
 * the rest glow with the emissive head only. POI labels show the component name and turn to the camera.
 * Owned and rebuilt by UTAComponentService.
 */
UCLASS(NotPlaceable, Transient)
class TWINARCHITECT_API ATAPointComponentLayer : public AActor
{
	GENERATED_BODY()

public:
	ATAPointComponentLayer();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Destroyed() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Replaces every instance with these placements. Hidden components are skipped. */
	void Rebuild(const TArray<FTAPointPlacement>& Placements);

	/** 0 = day, 1 = full night. Driven by UTAEnvironmentService::OnNightAlphaChanged. */
	void SetNightAlpha(float InNightAlpha);
	float GetNightAlpha() const { return NightAlpha; }

	/** Highlights one placement (card 39); an invalid id clears it. Rebuilds from the last placements. */
	void SetSelectedId(const FGuid& Id);
	const FGuid& GetSelectedId() const { return SelectedId; }
	/** World bounds of a placement (for Focus); false if it is not drawn. */
	bool GetPlacementBounds(const FGuid& Id, FBox& OutBounds) const;
	/** Instances drawn highlighted (tests). */
	int32 GetSelectedInstanceCount() const;

	/** Maps a hit (component + instance item) back to the placed component. */
	bool FindComponentId(const UPrimitiveComponent* HitComponent, int32 Item, FGuid& OutId) const;

	int32 GetPlacementCount() const { return PlacedIds.Num(); }
	int32 GetInstanceCount() const;
	/** Number of HISM batches holding at least one instance. */
	int32 GetUsedBatchCount() const;
	int32 GetStreetLightCount() const { return LightPositions.Num(); }
	/** Point lights currently on. */
	int32 GetActiveLightCount() const { return ActiveLightCount; }
	int32 GetLabelCount() const { return Labels.Num(); }
	FString GetLabelText(const FGuid& Id) const;
	/** Light positions of the lights that are on (tests). */
	TArray<FVector> GetActiveLightPositions() const;

	/** Tests: where "the camera" is when choosing the nearest lights. */
	void SetViewLocationOverrideForTest(TOptional<FVector> InLocation) { ViewOverride = InLocation; }

private:
	FTAPointBatch& FindOrAddBatch(uint8 Shape, const FLinearColor& Colour, float Opacity, bool bEmissive, bool bSelected, FString& OutKey);
	void BindEnvironment();
	void UnbindEnvironment();
	void UpdateLights();
	void FaceLabels();
	FVector GetViewLocation() const;
	void UpdateTickState();

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TMap<FString, FTAPointBatch> Batches;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UPointLightComponent>> LightPool;

	UPROPERTY(Transient)
	TMap<FGuid, TObjectPtr<UTextRenderComponent>> Labels;

	TSet<FGuid> PlacedIds;
	TArray<FTAPointPlacement> LastPlacements;
	TMap<FGuid, FBox> PlacementBounds;
	FGuid SelectedId;
	TArray<FVector> LightPositions;
	int32 ActiveLightCount = 0;
	float NightAlpha = 0.f;
	float LightRefreshSeconds = 0.f;
	TOptional<FVector> ViewOverride;
	TWeakObjectPtr<UTAEnvironmentService> BoundEnvironment;
	FDelegateHandle NightHandle;
};
