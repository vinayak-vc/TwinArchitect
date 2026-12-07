#pragma once

#include "CoreMinimal.h"
#include "AI/TAModelSpec.h"

struct TWINARCHITECT_API FTAModelCompileResult
{
	bool bOk = false;
	/** One short sentence when bOk is false (fed back to the model for its retry). */
	FString Error;
	/** A self-contained binary glTF (.glb) that our own parser (FTAGltf::Parse) accepts. */
	TArray<uint8> Glb;
	int32 Triangles = 0;
	/** Metres, X / Z horizontal, Y up (before the parser re-centres the pivot). */
	FVector SizeM = FVector::ZeroVector;
};

/**
 * BT-121: turns a validated FTAModelSpec into a .glb, deterministically (same spec = same bytes). Port of the mesh builder in
 * Tools/MakeDemoModels.py. Hard limits (triangles, extent) are enforced here as well as in the parser, so a spec built in
 * code cannot bypass them. Nothing from the spec is ever executed.
 */
struct TWINARCHITECT_API FTAModelSpecCompiler
{
	static FTAModelCompileResult Compile(const FTAModelSpec& Spec, const FTAModelSpecLimits& Limits = FTAModelSpecLimits());
};
