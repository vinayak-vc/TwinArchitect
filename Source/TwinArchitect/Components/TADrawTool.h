#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Core/TAProjectTypes.h"
#include "TADrawTool.generated.h"

UENUM(BlueprintType)
enum class ETADrawMode : uint8
{
	Point,
	Polyline,
	Polygon
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FTAOnDrawFinished, ETADrawMode /*Mode*/, const TArray<FTAGeoPoint>& /*Vertices*/);

UCLASS()
class TWINARCHITECT_API UTADrawTool : public UObject
{
	GENERATED_BODY()

public:
	void BeginDraw(ETADrawMode InMode);
	bool AddVertex(const FTAGeoPoint& GeoPoint, const FVector& WorldPos = FVector::ZeroVector);
	bool UndoLastVertex();
	bool FinishDraw();
	void CancelDraw();

	void DrawWorldPreview(UWorld* World, const FVector* HoverWorldPos = nullptr) const;
	/**
	 * A size (cm) that looks about the same on screen at any camera distance: Factor of the distance, kept between MinCm and MaxCm.
	 * The preview dots and lines used fixed sizes (35 cm dots, 3 cm lines): invisible from a few hundred metres up.
	 */
	static float ScreenScaledSize(double DistanceCm, float Factor, float MinCm, float MaxCm);
	static bool WouldSelfIntersect(const TArray<FTAGeoPoint>& Points, const FTAGeoPoint& Candidate);
	static ETADrawMode GetDrawModeForType(ETAComponentType Type);

	bool IsActive() const { return bActive; }
	ETADrawMode GetMode() const { return Mode; }
	const TArray<FTAGeoPoint>& GetVertices() const { return Vertices; }
	const TArray<FVector>& GetWorldVertices() const { return WorldVertices; }

	FTAOnDrawFinished OnDrawFinished;

private:
	bool bActive = false;
	ETADrawMode Mode = ETADrawMode::Point;
	TArray<FTAGeoPoint> Vertices;
	TArray<FVector> WorldVertices;
};
