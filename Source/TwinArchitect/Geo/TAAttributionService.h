#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "Core/TAProjectTypes.h"
#include "Core/TASettingsSubsystem.h"
#include "TAAttributionService.generated.h"

/**
 * Builds dynamic Esri and data-source attribution strings from active map layers.
 */
UCLASS(BlueprintType)
class TWINARCHITECT_API UTAAttributionService : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Geo")
	static FString BuildAttributionText(const FTALayerState& Layers);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Geo")
	static FString GetPoweredByEsriText();

	/** BT-12: credit line for the bundled synthetic city layers. */
	static FString GetSampleLayersAttribution();

	/**
	 * Credit line for the optional 3D city layer (Settings > Map). Google Photorealistic 3D Tiles must show Google's
	 * attribution while they are on screen; the other kinds name the layer so the source is never hidden. Empty for None.
	 */
	static FString GetCityLayerAttribution(ETACityLayerKind Kind);
};
