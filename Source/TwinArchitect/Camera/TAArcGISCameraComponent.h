#pragma once

#include "CoreMinimal.h"
#include "ArcGISMapsSDK/Components/ArcGISCameraComponent.h"
#include "TAArcGISCameraComponent.generated.h"

/**
 * ArcGIS camera component that never lets an ArcGIS SDK exception escape the game tick.
 * The stock component throws Esri::Unreal::ArcGISException (uncaught -> editor crash) when it is given an
 * invalid camera (e.g. a non-finite position). This wrapper logs the SDK message and skips that frame.
 * The plugin itself is not modified.
 */
UCLASS(ClassGroup = (TwinArchitect), meta = (BlueprintSpawnableComponent))
class TWINARCHITECT_API UTAArcGISCameraComponent : public UArcGISCameraComponent
{
	GENERATED_BODY()

public:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Number of ArcGIS exceptions swallowed so far (for tests and diagnostics). */
	int32 GetSuppressedErrorCount() const { return SuppressedErrorCount; }

private:
	int32 SuppressedErrorCount = 0;
};
