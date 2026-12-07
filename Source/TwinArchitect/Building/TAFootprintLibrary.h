#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "TAFootprintLibrary.generated.h"

/**
 * Pure 2D counter-clockwise footprint polygon helpers (units: metres, centred at origin).
 */
UCLASS()
class TWINARCHITECT_API UTAFootprintLibrary : public UObject
{
	GENERATED_BODY()

public:
	static TArray<FVector2D> Rect(float Width, float Depth);
	static TArray<FVector2D> Ellipse(float Width, float Depth, int32 Segments = 24);
	static TArray<FVector2D> RegularPolygon(int32 Sides, float Radius);
	static TArray<FVector2D> Chamfered(float Width, float Depth, float Chamfer);
	static TArray<FVector2D> Inset(const TArray<FVector2D>& Poly, float Metres);
};
