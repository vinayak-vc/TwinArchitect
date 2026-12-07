#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "Core/TAProjectTypes.h"
#include "TAFloorPlanGenerator.generated.h"

/**
 * Deterministic floor-plan generator: creates a central core (lift/stair)
 * and 5-8 non-overlapping perimeter rooms around it.
 */
UCLASS()
class TWINARCHITECT_API UTAFloorPlanGenerator : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Building")
	static FTAFloorPlan Generate(const FTABuildingSpec& Spec, int32 TowerIndex, int32 FloorNumber, const FGuid& BuildingId);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Building")
	static FLinearColor GetRoomColor(ETARoomType Type);

	/** Lift + Stair area (m²). */
	static float GetCoreArea(const FTAFloorPlan& Plan);
	/** Legend name, e.g. "Office". */
	static FString GetRoomTypeName(ETARoomType Type);
};
