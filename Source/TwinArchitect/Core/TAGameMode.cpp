#include "Core/TAGameMode.h"
#include "Camera/TAMapPawn.h"
#include "Camera/TAPlayerController.h"

ATAGameMode::ATAGameMode()
{
	PlayerControllerClass = ATAPlayerController::StaticClass();
	DefaultPawnClass = ATAMapPawn::StaticClass();
	// The UMG HUD is created by ATAPlayerController::BeginPlay; no AHUD needed.
}
