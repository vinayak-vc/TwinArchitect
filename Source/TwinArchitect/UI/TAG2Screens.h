#pragma once

#include "CoreMinimal.h"

class UWorld;
class APlayerController;
class UTAUseCaseDesignerScreen;
class UTASemanticMapperScreen;

/**
 * G2: opens the Use Case Designer and Semantic Mapper screens (one instance of each per world, created on first use and kept hidden
 * between uses), and hooks the designer into the G3 flood wizard (FTADesignerLink). Console: ta.designer, ta.mapper.
 */
namespace TAG2Screens
{
	/** Shows the designer (creating it on first use). OpenUseCase, when valid, selects that use case. Null when there is no rule engine / viewport. */
	TWINARCHITECT_API UTAUseCaseDesignerScreen* OpenDesigner(UWorld* World, const FGuid& OpenUseCase = FGuid());
	TWINARCHITECT_API UTASemanticMapperScreen* OpenMapper(UWorld* World);
	/** Called by the player controller at start: registers the designer with the wizard's link (so "Open in Use Case Designer" appears). */
	TWINARCHITECT_API void RegisterDesignerLink(APlayerController* Controller);
	TWINARCHITECT_API void UnregisterDesignerLink();
}
