#pragma once

#include "CoreMinimal.h"
#include "Camera/TACineScript.h"
#include "Core/TAProjectTypes.h"

/**
 * BT-140: the pure core of recorded camera paths: a key from the current pose (with a travel time that fits the hop), cleaning a path
 * that came from a file or the UI, turning it into the camera director's scene script, and the duration maths. No world, no camera.
 */
struct TWINARCHITECT_API FTACameraPaths
{
	static constexpr int32 MaxPaths = 20;
	static constexpr int32 MaxKeys = FTACineLimits::MaxShots;
	static constexpr int32 MaxNameChars = 40;
	static constexpr float DefaultHoldSec = 1.f;

	/** A key at a pose. TravelSec is suggested from the distance to the previous pose (PreviousPose null = the first key: a short settle). */
	static FTACameraPathKey KeyFromPose(const FTACinePose& Pose, const FTACinePose* PreviousPose);
	/** How long a hop of this many metres should take: 2 s plus a second per 600 m, between 1.5 s and 12 s. */
	static float SuggestTravelSec(double HopMetres);
	/**
	 * A cleaned copy: name sanitised (control characters dropped, whitespace collapsed, 40 characters, "Path" when empty), at most
	 * MaxKeys keys, keys with a non-finite or out-of-range position dropped, distances / angles / durations clamped to the director's limits.
	 * False when no key is left.
	 */
	static bool Sanitize(const FTACameraPath& In, FTACameraPath& Out);
	/** The scene script the director plays: one shot per key (fly, then hold), named "<path> 1", "<path> 2" ... */
	static FTACineScript ToScript(const FTACameraPath& Path);
	/** Seconds from the first fly to the end of the last hold at speed 1. */
	static float TotalSec(const FTACameraPath& Path);
	/** "Path 1", "Path 2" ...: the first name not used by the existing paths. */
	static FString NextName(const TArray<FTACameraPath>& Existing);
};
