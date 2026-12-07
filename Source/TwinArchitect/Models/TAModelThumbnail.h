#pragma once

#include "CoreMinimal.h"
#include "Models/TAGltfParser.h"

/**
 * Software thumbnail of an imported model (BT-52): orthographic three-quarter view (front-left, above), z-buffered,
 * smooth-shaded with the material base colours, transparent background, 2x2 supersampled. Pure CPU - no GPU, no
 * render target, no world - so it runs in packaged builds and in headless tests alike and is deterministic.
 */
struct TWINARCHITECT_API FTAModelThumbnail
{
	static constexpr int32 DefaultSize = 128;
	static constexpr int32 MinSize = 16;
	static constexpr int32 MaxSize = 512;

	/** Size x Size BGRA pixels, transparent where the model is not. Empty for an empty model. */
	static void Render(const FTAGltfModel& Model, int32 Size, TArray<FColor>& OutPixels);

	/** PNG-encoded Render(). False if the model is empty or the encoder is unavailable. */
	static bool RenderPng(const FTAGltfModel& Model, int32 Size, TArray<uint8>& OutPng);
};
