#pragma once

#include "CoreMinimal.h"
#include "Core/TAProjectTypes.h"
#include "Twin/TATwinData.h"

/**
 * Building names over the 3D buildings (the reference look: white blocks with the building's name floating beside each tower).
 * The 3D building layer (Esri Open 3D Buildings) draws the shapes but the engine plugin cannot draw its labels, so the names come
 * from the real OpenStreetMap data we already hold (the West Bay twin dataset). Pure and tested: which names exist, and which ones fit
 * on screen. Never invents a name: a building without a name gets no label.
 */
struct TWINARCHITECT_API FTABuildingNames
{
	static constexpr int32 MaxLabels = 45;
	static constexpr float MaxDistanceM = 4500.f;
	static constexpr int32 MaxChars = 30;
	static constexpr float PillHeightPx = 22.f;
	static constexpr float CharWidthPx = 7.f;
	static constexpr float PillPaddingPx = 16.f;

	struct FNamed
	{
		FString Name;
		FTAGeoPoint Point;
		float HeightM = 0.f;
	};
	struct FCandidate
	{
		FString Name;
		FVector2D Screen = FVector2D::ZeroVector; // pill centre, Slate units
		float DistanceM = 0.f;
		float HeightM = 0.f;
		bool bOnScreen = true;
		FVector WorldCm = FVector::ZeroVector;  // the roof anchor in the world: the widget re-projects it every frame
		int32 FocusKind = 0;                    // 0 none, 1 hovered, 2 selected: shown whatever the tier says, full name, highlighted
		bool bWasShown = false;                 // placed by the last pass: kept a little longer (no flicker as the camera moves)
	};
	struct FPlaced
	{
		FString Text;
		FVector2D Screen = FVector2D::ZeroVector;   // the pill's centre (Slate units)
		FString Key;                                // the same label has the same key from pass to pass (the widget fades it in and out by key)
		FVector WorldCm = FVector::ZeroVector;
		bool bHasWorld = false;                     // true: the widget follows WorldCm every frame, draws a roof dot and a leader line
		FVector2D Anchor = FVector2D::ZeroVector;   // the roof point on screen when the label was placed
		float DistanceM = 0.f;
		float Scale = 1.f;                          // smaller far away
		float DistanceAlpha = 1.f;                  // fainter far away
		int32 FocusKind = 0;
	};

	/** What a camera height allows on screen: how many names, how tall a building must be to get one, how far a name may be. */
	struct FTier
	{
		int32 MaxCount = MaxLabels;
		float MinHeightM = 0.f;
		float MaxDistanceM = MaxDistanceM_Default;
	};
	static constexpr float MaxDistanceM_Default = 4500.f;
	static constexpr float PinPx = 30.f;            // the leader line from the roof dot up to the pill, at scale 1
	/** High up: a few landmark towers; lower: more; at street level: the near ones, all heights. */
	static FTier TierFor(double CameraAltitudeM);
	/** 1.0 near, 0.62 from 4 km: names shrink with distance. */
	static float ScaleFor(float DistanceM);
	/** 1.0 until three quarters of the range, then fading to 0 at the range's end. */
	static float DistanceAlphaFor(float DistanceM, float RangeM);
	/** A key that is the same for the same label (name and a ~10 m cell of its anchor), whatever the frame. */
	static FString KeyFor(const FString& Name, const FVector& WorldCm);
	/** The label's full text for the highlighted (hovered / selected) one: the whole name, up to 80 characters. */
	static FString FullText(const FString& Name);

	/** The tiered pick: focus labels first (always shown), then by height (labels that were shown get a bonus), tier limits, no overlaps, roof pins. FocusOnly = hover-only mode. */
	static TArray<FPlaced> PickTiered(const TArray<FCandidate>& Candidates, const FTier& Tier, bool bFocusOnly, const TArray<FBox2D>& Blocked, float PinPixels);

	/** Every building that has a real name: trimmed, control characters removed, at most 80 characters; the same name twice at nearly the same place is listed once. */
	static TArray<FNamed> NamedFrom(const FTATwinDataset& Data);
	/** The key two entries share when they are the same building: the lower-case name and a ~25 m grid cell. */
	static FString DedupeKey(const FNamed& Named);
	/** What the pill shows: at most MaxChars characters, "..." when cut. */
	static FString PillText(const FString& Name);
	/** Estimated pill width in pixels for a text. */
	static float PillWidthPx(const FString& Text);
	/**
	 * The labels that fit: on screen and near enough; tall buildings first (landmarks), then nearer, then by name (so the result is
	 * stable from frame to frame); a pill that would overlap one already placed is dropped; at most MaxCount.
	 */
	static TArray<FPlaced> Pick(const TArray<FCandidate>& Candidates, int32 MaxCount = MaxLabels, const TArray<FBox2D>& Blocked = TArray<FBox2D>());
	/** False when a name has characters the UI font cannot draw (Arabic and other scripts show as boxes): such names are skipped. */
	static bool IsDrawable(const FString& Name);
	/** The screen areas the UI covers (left panel, top bar, guide bar, right edge), in Slate units, for a viewport of this size. Labels are never placed on them. */
	static TArray<FBox2D> UiBlockedRects(const FVector2D& ViewportSlate);
};
