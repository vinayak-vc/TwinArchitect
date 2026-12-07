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
	};
	struct FPlaced
	{
		FString Text;
		FVector2D Screen = FVector2D::ZeroVector;
	};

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
