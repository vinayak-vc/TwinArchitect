#include "Twin/TADesignerLink.h"
#include "Engine/World.h"
#include "Twin/TAUseCaseService.h"

namespace
{
	FTADesignerLink::FOpenFn GOpen;
	ETADesignerReturn GPending = ETADesignerReturn::None;
}

void FTADesignerLink::Register(FOpenFn InOpen) { GOpen = MoveTemp(InOpen); GPending = ETADesignerReturn::None; }
void FTADesignerLink::Unregister() { GOpen = nullptr; GPending = ETADesignerReturn::None; }
bool FTADesignerLink::IsAvailable() { return static_cast<bool>(GOpen); }
ETADesignerReturn FTADesignerLink::GetPendingReturn() { return GPending; }

bool FTADesignerLink::OpenFor(const FString& ProjectId, ETADesignerReturn Return)
{
	if (!GOpen || ProjectId.IsEmpty())
	{
		return false;
	}
	if (!GOpen(ProjectId, Return))
	{
		return false;
	}
	GPending = Return;
	return true;
}

FString FTADesignerLink::BackLabel(ETADesignerReturn Return)
{
	return Return == ETADesignerReturn::FloodWorkflow ? FString(TEXT("← Back to flood workflow")) : FString();
}

FString FTADesignerLink::NotifyTriggerEdited(UWorld* World, float ThresholdCm, float WindowMin)
{
	UTAUseCaseService* Service = World ? World->GetSubsystem<UTAUseCaseService>() : nullptr;
	if (!Service || !Service->IsOpen())
	{
		return TEXT("The flood wizard is not open.");
	}
	return Service->ApplyThreshold(ThresholdCm, WindowMin);
}

void FTADesignerLink::NotifyDesignerClosed(UWorld* World)
{
	const ETADesignerReturn Was = GPending;
	GPending = ETADesignerReturn::None;
	if (Was == ETADesignerReturn::FloodWorkflow && World)
	{
		if (UTAUseCaseService* Service = World->GetSubsystem<UTAUseCaseService>())
		{
			Service->ShowWizardCard();
		}
	}
}
