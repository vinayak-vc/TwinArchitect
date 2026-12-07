#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "Core/TAProjectTypes.h"
#include "TAStaticTwinProvider.generated.h"

/**
 * Always-available static fallback provider returning the fixed 18-storey twin tower.
 */
UCLASS()
class TWINARCHITECT_API UTAStaticTwinProvider : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "TwinArchitect|AI")
	static FTABuildingSpec GetFixedSpec();
};
