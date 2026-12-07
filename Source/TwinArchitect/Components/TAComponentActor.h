#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/TAProjectTypes.h"
#include "TAComponentActor.generated.h"

class UDynamicMeshComponent;
class UHierarchicalInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
struct FTATerrainField;

/** Trace channel for picking placed components (card 39). Declared as "TAComponent" in DefaultEngine.ini. */
#define TA_COMPONENT_TRACE_CHANNEL ECC_GameTraceChannel2
/** Custom primitive data slot of M_TA_Facade's "Selected" (the facade floors use it too; "Hovered" is slot 1). */
inline constexpr int32 TASelectedDataIndex = 0;

/**
 * One placed component in the scene (BT-40, card 35). Owned and kept in sync by UTAComponentService.
 * Area types: Building (extruded polygon), Garden / Park (green slab + seeded trees), Plaza (paved slab + kerb).
 * Geometry is rebuilt only when the shape changes; colour / opacity / visibility only touch the material.
 */
UCLASS(NotPlaceable, Transient)
class TWINARCHITECT_API ATAComponentActor : public AActor
{
	GENERATED_BODY()

public:
	ATAComponentActor();

	/**
	 * Applies the component's data. LocalPointsM are in metres around the actor origin: the outline for area
	 * types (Z ignored), or the resampled centreline with ground heights for line types.
	 * The mesh is rebuilt when the shape, height, width or type changed, or when bForceRebuild is set.
	 */
	void ApplyComponent(const FTAPlacedComponent& Data, const TArray<FVector>& LocalPointsM, bool bForceRebuild);

	/**
	 * Same, with the ground under an area component (heights above the actor origin). A valid field makes a garden / plaza
	 * follow the terrain, gives a building a hidden foundation and stands the garden's trees on the ground; the mesh is rebuilt
	 * when the field changed. Null: the old flat shapes.
	 */
	void ApplyComponent(const FTAPlacedComponent& Data, const TArray<FVector>& LocalPointsM, const FTATerrainField* Field, bool bForceRebuild);

	const FGuid& GetComponentId() const { return ComponentData.Id; }
	const FTAPlacedComponent& GetComponentData() const { return ComponentData; }
	UDynamicMeshComponent* GetMeshComponent() const { return MeshComponent; }
	int32 GetTriangleCount() const;
	int32 GetTreeCount() const;
	UMaterialInstanceDynamic* GetMainMaterial() const { return MainMID; }

	/** Selection highlight (card 39): accent emissive ("Selected" on M_TA_Facade) + custom-depth outline. */
	void SetSelected(bool bInSelected);
	bool IsSelected() const { return bSelected; }

private:
	void RebuildMesh(const TArray<FVector>& LocalPointsM, const FTATerrainField* Field);
	void RebuildTrees(const TArray<FVector2D>& LocalPolyM, const FTATerrainField* Field);
	void ApplyAppearance();
	void EnsureMaterials();

	UPROPERTY(VisibleAnywhere, Category = "TwinArchitect|Components")
	TObjectPtr<UDynamicMeshComponent> MeshComponent;

	UPROPERTY(Transient)
	TObjectPtr<UHierarchicalInstancedStaticMeshComponent> TreeTrunks;

	UPROPERTY(Transient)
	TObjectPtr<UHierarchicalInstancedStaticMeshComponent> TreeCanopies;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MainMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BorderMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MarkingMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> TrunkMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CanopyMID;

	FTAPlacedComponent ComponentData;
	TArray<FVector> BuiltPointsM;
	uint32 BuiltFieldSignature = 0;
	bool bHasMesh = false;
	bool bSelected = false;
};
