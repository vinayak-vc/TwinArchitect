#pragma once

#include "CoreMinimal.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/TAOutline.h"
#include "TAFloorComponent.generated.h"

/**
 * Per-floor UDynamicMeshComponent with floor/tower indices and simple collision.
 */
UCLASS()
class TWINARCHITECT_API UTAFloorComponent : public UDynamicMeshComponent
{
	GENERATED_BODY()

public:
	UTAFloorComponent();

	/** M_TA_Facade reads "Selected" from custom primitive data 0 and "Hovered" from 1 (BT-6). Separate slots, so hover never clears a selection. */
	static constexpr int32 SelectedDataIndex = 0;
	static constexpr int32 HoveredDataIndex = 1;

	/** BT-126: besides the material highlight, a selected floor gets the strong outline and a hovered one the thin outline (selection wins). */
	void SetSelectedHighlight(bool bSelected) { bSelectedState = bSelected; SetCustomPrimitiveDataFloat(SelectedDataIndex, bSelected ? 1.f : 0.f); RefreshOutline(); }
	void SetHoveredHighlight(bool bHovered) { bHoveredState = bHovered; SetCustomPrimitiveDataFloat(HoveredDataIndex, bHovered ? 1.f : 0.f); RefreshOutline(); }
	void RefreshOutline() { FTAOutline::Apply(this, bSelectedState ? ETAOutlineLevel::Selected : (bHoveredState ? ETAOutlineLevel::Hover : ETAOutlineLevel::None)); }

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|Building")
	int32 FloorIndex = 0;

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|Building")
	int32 TowerIndex = 0;

private:
	bool bSelectedState = false;
	bool bHoveredState = false;
};
