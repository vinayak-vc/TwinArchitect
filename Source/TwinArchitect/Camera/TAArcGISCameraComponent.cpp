#include "Camera/TAArcGISCameraComponent.h"
#include "Core/TALog.h"
#include "ArcGISMapsSDK/API/Unreal/ArcGISException.h"

void UTAArcGISCameraComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	try
	{
		Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	}
	catch (const Esri::Unreal::ArcGISException& Ex)
	{
		// Log the first few, then every 300th, so a persistent bad state does not flood the log.
		++SuppressedErrorCount;
		if (SuppressedErrorCount <= 3 || SuppressedErrorCount % 300 == 0)
		{
			const FVector Loc = GetOwner() ? GetOwner()->GetActorLocation() : FVector::ZeroVector;
			UE_LOG(LogTwinArchitect, Error, TEXT("ArcGIS camera update failed (%d): %s %s | owner at %s"),
				Ex.GetCode(), *Ex.GetMessage(), *Ex.GetAdditionalMessage(), *Loc.ToString());
		}
	}
	catch (const std::exception& Ex)
	{
		++SuppressedErrorCount;
		if (SuppressedErrorCount <= 3 || SuppressedErrorCount % 300 == 0)
		{
			UE_LOG(LogTwinArchitect, Error, TEXT("ArcGIS camera update failed: %hs"), Ex.what());
		}
	}
}
