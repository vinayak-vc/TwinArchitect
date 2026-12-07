#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/TAProjectTypes.h"
#include "Models/TAGltfParser.h"
#include "TAModelActor.generated.h"

class UDynamicMeshComponent;
class UMaterialInstanceDynamic;

/**
 * One placed 3D model in the scene (BT-52). Owned and kept in sync by UTAComponentService, exactly like the other
 * placed components: the project's FTAPlacedComponent (Type == Model) is the source of truth.
 *
 * The geometry is rebuilt only when the model itself changes; moving, rotating (yaw) and scaling only change the
 * actor's transform, and colour / opacity / selection only touch materials. A model that is missing from the library
 * (deleted, or the project came from another machine) is drawn as a red placeholder box so it can still be found,
 * selected and deleted.
 */
UCLASS(NotPlaceable, Transient)
class TWINARCHITECT_API ATAModelActor : public AActor
{
	GENERATED_BODY()

public:
	/** Material slots a model can use; further materials share the last slot. */
	static constexpr int32 MaxMaterialSlots = 16;
	/** Placeholder box edge, metres (before scale). */
	static constexpr float PlaceholderSizeM = 4.f;
	/** Models above this many triangles cook their collision asynchronously (a click may miss for a frame or two). */
	static constexpr int32 MaxSyncCollisionTriangles = 50000;

	ATAModelActor();

	/**
	 * Applies one placement. Model may be null (-> placeholder). The caller positions the actor on the ground;
	 * yaw and scale come from Data.
	 */
	void ApplyPlacement(const FTAPlacedComponent& Data, TSharedPtr<const FTAGltfModel> Model);

	/** True when the actor already shows this library model's own mesh (not the placeholder), so an edit need not reload it. */
	bool IsShowingModel(const FString& ModelId) const { return bHasMesh && !bPlaceholder && ComponentData.ModelId == ModelId; }
	/** Move / yaw / scale / colour / opacity / visibility only: the mesh is left alone. Only valid while IsShowingModel(Data.ModelId). */
	void UpdatePlacement(const FTAPlacedComponent& Data);

	const FGuid& GetComponentId() const { return ComponentData.Id; }
	const FTAPlacedComponent& GetComponentData() const { return ComponentData; }
	UDynamicMeshComponent* GetMeshComponent() const { return MeshComponent; }
	int32 GetTriangleCount() const;
	bool IsPlaceholder() const { return bPlaceholder; }
	int32 GetMaterialSlotCount() const { return Materials.Num(); }
	UMaterialInstanceDynamic* GetMaterial(int32 Slot) const { return Materials.IsValidIndex(Slot) ? Materials[Slot].Get() : nullptr; }

	/** Selection highlight (card 39): accent emissive + custom-depth outline. */
	void SetSelected(bool bInSelected);
	bool IsSelected() const { return bSelected; }

private:
	void RebuildMesh(const FTAGltfModel& Model);
	void RebuildPlaceholder();
	void EnsureMaterials(const FTAGltfModel* Model);
	void ApplyTransform();
	void ApplyAppearance();

	UPROPERTY(VisibleAnywhere, Category = "TwinArchitect|Models")
	TObjectPtr<UDynamicMeshComponent> MeshComponent;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Materials;

	FTAPlacedComponent ComponentData;
	/** The model the current mesh was built from (identity compare only). */
	const FTAGltfModel* BuiltFrom = nullptr;
	/** Base colour and blend flag per slot, from the model (the placement's own opacity multiplies it). */
	TArray<FLinearColor> SlotColours;
	TArray<bool> SlotBlend;
	bool bPlaceholder = false;
	bool bHasMesh = false;
	bool bSelected = false;
};
