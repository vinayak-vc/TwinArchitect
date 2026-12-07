#pragma once

#include "CoreMinimal.h"

class UWorld;

/**
 * DLSS super resolution (NVIDIA RTX, DX12) through the DLSS plugin: the picture is drawn at a lower resolution and upscaled, which is what
 * lifts the showcases to 60 fps. Does nothing on a GPU or driver that cannot do it (the plugin says so) and in tests (no RHI).
 * Console: ta.dlss off | auto | dlaa | quality | balanced | performance | ultra (ultra performance); ta.dlss alone prints the state.
 */
struct TWINARCHITECT_API FTADlss
{
	/** Switches DLSS on in the Balanced mode (or the best supported one) once per run. Returns the mode name used, empty if DLSS is not available. */
	static FString ApplyDefault(UWorld* World);
	/** Parses a mode word ("balanced"...); false for an unknown word. OutName is the plugin's mode as text. */
	static bool IsKnownWord(const FString& Word);
	static FString Apply(UWorld* World, const FString& Word);
};
