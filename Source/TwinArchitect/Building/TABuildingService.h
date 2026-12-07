#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Core/TAProjectTypes.h"
#include "AI/TABuildingProvider.h"
#include "TABuildingService.generated.h"

class ATABuildingActor;
class IConsoleObject;
struct FTAGeoFrame;

DECLARE_MULTICAST_DELEGATE_TwoParams(FTAOnFloorSelected, int32 /*TowerIndex*/, int32 /*FloorNumber*/);
/** Explode, surroundings, facade preset, opacity or the active building changed (the facade panel listens, card 33). */
DECLARE_MULTICAST_DELEGATE(FTAOnBuildingViewChanged);

/**
 * World subsystem managing the single ATABuildingActor lifecycle:
 * SpawnFromInstance, SpawnFromInstanceAsync, replace, Clear, and OnProjectChanged respawn.
 */
UCLASS()
class TWINARCHITECT_API UTABuildingService : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	ATABuildingActor* SpawnFromInstance(const FTABuildingInstance& Instance, bool bAnimate = true);
	void SpawnFromInstanceAsync(const FTABuildingInstance& Instance, bool bAnimate = true);
	void BuildWithAI(const FTABuildRequest& Request);
	/** The instance BuildWithAI spawns for a provider result: a new Id, the requested site, the result's spec (BT-60). */
	static FTABuildingInstance MakeInstanceFromResult(const FTABuildResult& Result, const FTAGeoPoint& RequestedSite);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Building")
	void Clear();

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Building")
	ATABuildingActor* GetActiveBuilding() const { return ActiveBuilding; }
	/** BT-36: the one 3D plan overlay (null when no floor is selected). */
	class ATAFloorPlanOverlay* GetActiveOverlay() const { return ActiveOverlay; }
	const FTABuildingInstance& GetActiveInstance() const { return ActiveInstance; }

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Building")
	void SelectFloor(int32 TowerIndex, int32 FloorNumber);

	/** BT-130: floors of a tower of the active building (0 when there is no building or no such tower). */
	int32 GetFloorCount(int32 TowerIndex) const;
	/** The list the floor navigator shows: "Floor 1" .. "Floor N", plus "Roof" is not a floor. Empty without a building. */
	TArray<FString> GetFloorLabels(int32 TowerIndex) const;
	/**
	 * BT-130: moves the selected floor up (+1) or down (-1) in the selected tower (tower 0 when none is selected), clamped to the
	 * first and last floor; with nothing selected, +1 picks floor 1 and -1 picks the top floor. Returns the floor now selected (0 = none).
	 */
	int32 StepFloor(int32 Delta);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Building")
	void ClearFloorSelection();

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Building")
	int32 GetSelectedTower() const { return SelectedTower; }

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Building")
	int32 GetSelectedFloor() const { return SelectedFloor; }

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Building")
	static FVector ComputePlinthScale(float FootprintWidthM, float FootprintDepthM, float PlinthHeightCm);

	/**
	 * The widest ground-level outline of a tower: its podium (or, with no podium, its base) and for a Twin the shared podium under
	 * both towers. Corners in metres around the building's origin, in the building's own X/Y axes. The city's own building under
	 * it has to make room for this.
	 */
	static TArray<FVector2D> ComputeGroundFootprintM(const FTABuildingSpec& Spec);
	/**
	 * That outline as lat/lon corners: the building stands at SiteWorldXY (engine cm) and Frame maps engine X/Y back to
	 * lat/lon. Empty when the frame is not valid or a corner does not map to a real place.
	 */
	static TArray<FTAGeoPoint> ComputeFootprintRing(const FTABuildingSpec& Spec, const FVector2D& SiteWorldXY, const FTAGeoFrame& Frame);
	/** The tower's footprint as the "Tower" source of the city's hidden-building footprints (none without a tower). */
	void PublishTowerFootprint(const FVector& SiteWorld);
	void ClearTowerFootprint();

	FTAOnFloorSelected OnFloorSelected;

	// --- Explode / collapse + hide surroundings (BT-38, card 31) ---
	/** Animates the active building (0.6 s) and saves bExploded in the project. No-op without a building. */
	void SetExploded(bool bExplode);
	void ToggleExploded() { SetExploded(!IsExploded()); }
	bool IsExploded() const;
	/** Temporary override of the ArcGIS 3D-buildings + landmark layers; the Layers panel toggles are untouched. Reset on project load. */
	void SetSurroundingsHidden(bool bHidden);
	void ToggleSurroundingsHidden() { SetSurroundingsHidden(!AreSurroundingsHidden()); }
	bool AreSurroundingsHidden() const;
	/** Bound to UTAProjectSubsystem::OnProjectLoaded: clears "Hide surroundings" (explode is restored from the project instead). */
	void ResetTemporaryViewOverrides();
	/** Button strings from VIDEO_SPEC 01:10-01:50. */
	static FString GetExplodeButtonLabel(bool bExploded) { return bExploded ? TEXT("Collapse floors") : TEXT("Explode floors"); }
	static FString GetSurroundingsButtonLabel(bool bHidden) { return bHidden ? TEXT("Show surroundings") : TEXT("Hide surroundings"); }

	FTAOnBuildingViewChanged OnBuildingViewChanged;

	// --- Facade preset + opacity (BT-39, card 33) ---
	/** Applies the preset to the active building at once and saves it (project dirty). No-op without a building. */
	void SetFacadePreset(ETAFacadePreset Preset);
	ETAFacadePreset GetFacadePreset() const { return ActiveInstance.Spec.Facade; }
	/**
	 * Opacity multiplier 0..1 (the panel's 0-100 %). 100 % = the preset as designed (glass keeps its own
	 * transparency), 0 % = invisible. bSave = false only updates the material (not used by the panel today).
	 */
	void SetBuildingOpacity(float Opacity, bool bSave = true);
	float GetBuildingOpacity() const { return ActiveInstance.Opacity; }
	bool HasActiveBuilding() const { return ActiveBuilding != nullptr; }
	/** Material opacity = preset default opacity x multiplier. */
	static float ComputeEffectiveOpacity(ETAFacadePreset Preset, float Multiplier);

private:
	void OnProjectChanged(ETAChangeKind ChangeKind);
	void HandleBuildConsoleCommand(const TArray<FString>& Args);
	/** Pushes ActiveInstance's preset + opacity into UTAFacadeService. */
	void ApplyFacadeToService();
	/**
	 * Stores ActiveInstance in the project as its AI structure (BT-13), so Save writes it and Load restores it.
	 * Skipped when the project already holds this instance (project load), so loading never marks the project dirty.
	 * Guarded by bPersistingToProject so the resulting AiStructure event does not respawn the building.
	 */
	void PersistActiveInstanceToProject();

	/** True while PersistActiveInstanceToProject is writing; OnProjectChanged ignores the echoed AiStructure event. */
	bool bPersistingToProject = false;

	UPROPERTY(Transient)
	TObjectPtr<ATABuildingActor> ActiveBuilding;

	UPROPERTY(Transient)
	TObjectPtr<class ATAFloorPlanOverlay> ActiveOverlay;

	FTABuildingInstance ActiveInstance;

	int32 SelectedTower = 0;
	int32 SelectedFloor = 0;
	FDelegateHandle ProjectChangedHandle;
	FDelegateHandle ProjectLoadedHandle;
};
