#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "TAGameMode.generated.h"

/**
 * Game mode for L_TwinArchitect: ATAPlayerController (HUD, splash, floor picking, draw tool, shortcuts)
 * possessing ATAMapPawn (GIS orbit camera + ArcGIS camera component).
 * Set as the project's GlobalDefaultGameMode and as the level's World Settings override.
 */
UCLASS()
class TWINARCHITECT_API ATAGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ATAGameMode();
};
