#pragma once

#include "CoreMinimal.h"
#include "AI/TAModelSpec.h"
#include "Core/TAProjectTypes.h"

class UWorld;

struct TWINARCHITECT_API FTAModelSceneBuildResult
{
	bool bOk = false;
	/** One short sentence when bOk is false. Nothing is placed when this is set. */
	FString Error;
	/** Component ids placed in the project. */
	TArray<FGuid> Placed;
	int32 ModelsGenerated = 0;
	int32 TemplatesUsed = 0;
	/** Items skipped (a template missing from the library) and values the parser clamped. */
	TArray<FString> Warnings;
};

/**
 * BT-121: turns a validated scene (AI/TAModelSpec) into placed Model components around the site pin.
 *
 * Every item becomes an ordinary Model component (UTAComponentService::CreateModelFromDraw), so undo, selection, save / load,
 * the placed list and elevation draping all work unchanged. Custom models are compiled (Models/TAModelSpecCompiler) and
 * stored in the library; templates are the bundled demo models, installed on demand. All compiling happens BEFORE anything
 * is placed, so a bad item leaves the project untouched.
 */
struct TWINARCHITECT_API FTAModelSceneBuilder
{
	static FTAModelSceneBuildResult Build(UWorld* World, const FTASceneSpec& Scene, const FTAGeoPoint& Site,
		const FTAModelSpecLimits& Limits = FTAModelSpecLimits());
};
