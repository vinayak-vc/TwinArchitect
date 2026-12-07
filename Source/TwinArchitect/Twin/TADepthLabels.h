#pragma once

#include "CoreMinimal.h"

/**
 * G3 depth labels (BT-81) and focus framing (BT-88): the pure parts. Labels are white pills like "1.2 m" over flooded buildings;
 * Declutter picks which ones fit on screen (deepest first, at most MaxLabels, no overlaps, nothing beyond MaxDistanceM).
 */
struct TWINARCHITECT_API FTADepthLabelCandidate
{
	FString Id;
	/** Screen position in pixels (the label is centred above this point). */
	FVector2D Screen = FVector2D::ZeroVector;
	float DepthM = 0.f;
	/** Distance from the camera in metres. */
	float DistanceM = 0.f;
	/** False when the point is behind the camera or off screen. */
	bool bOnScreen = true;
};

struct TWINARCHITECT_API FTADepthLabelPlaced
{
	FString Id;
	FVector2D Screen = FVector2D::ZeroVector;
	FString Text;
};

struct TWINARCHITECT_API FTADepthLabels
{
	static constexpr int32 MaxLabels = 60;
	static constexpr float MaxDistanceM = 6000.f;
	/** The size of a label on screen, used to test overlaps (pixels). */
	static constexpr float PillWidthPx = 56.f;
	static constexpr float PillHeightPx = 24.f;
	/** Labels are not shown for water shallower than this (a puddle is not worth a label). */
	static constexpr float MinDepthM = 0.05f;

	/** "1.2 m": one decimal. */
	static FString FormatDepth(float DepthM);

	/**
	 * Picks the labels to show: on screen, near enough, deep enough; deepest first (ties by id, so the result is stable); a label
	 * whose pill would overlap one already placed is dropped; at most MaxLabels.
	 */
	static TArray<FTADepthLabelPlaced> Declutter(const TArray<FTADepthLabelCandidate>& Candidates, int32 MaxCount = MaxLabels);
};

/** Where the camera goes to look at something (BT-88). */
struct TWINARCHITECT_API FTAFocusFraming
{
	/** The pitch used for every focus (degrees, looking down). */
	static constexpr float PitchDeg = -35.f;
	static constexpr float MinDistanceM = 120.f;
	static constexpr float MaxDistanceM = 4000.f;
	/** A facility or sensor point is framed from this far. */
	static constexpr float PointDistanceM = 400.f;

	/**
	 * Camera distance (metres) to frame an area of the given size and height: far enough to see all of it at the fixed pitch,
	 * clamped to MinDistanceM..MaxDistanceM. A taller building needs a little more.
	 */
	static float DistanceFor(float WidthM, float DepthM, float HeightM);
};
