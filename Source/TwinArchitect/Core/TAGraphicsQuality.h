#pragma once

#include "CoreMinimal.h"

/**
 * BT-131: the graphics quality presets (0 Low, 1 Medium, 2 High, 3 Cinematic), applied through the engine's own scalability groups
 * and a few console variables. Pure table + one apply function; `ta.quality 0..3` calls it. The look itself (exposure, sky, shadows)
 * can only be judged in PIE.
 */
struct TWINARCHITECT_API FTAGraphicsQuality
{
	static constexpr int32 MinLevel = 0;
	static constexpr int32 MaxLevel = 3;
	static constexpr int32 DefaultLevel = 2;

	struct FPreset
	{
		/** sg.* scalability level 0..3 (the engine's own groups). */
		int32 ShadowQuality = 2;
		int32 PostProcessQuality = 2;
		int32 AntiAliasingQuality = 2;
		int32 ViewDistanceQuality = 2;
		int32 GlobalIlluminationQuality = 2;
		int32 ReflectionQuality = 2;
		int32 EffectsQuality = 2;
		/** r.ScreenPercentage (50..100 or above for supersampling). */
		float ScreenPercentage = 100.f;
	};

	static int32 Clamp(int32 Level) { return FMath::Clamp(Level, MinLevel, MaxLevel); }
	static FPreset GetPreset(int32 Level);
	static FString GetName(int32 Level);
	/** Applies the preset (console variables that do not exist in this engine build are skipped). Returns how many variables were set. */
	static int32 Apply(int32 Level);
	static int32 GetCurrent() { return Current; }

private:
	static int32 Current;
};
