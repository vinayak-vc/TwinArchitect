#pragma once

#include "CoreMinimal.h"
#include "Core/TAProjectTypes.h"

/**
 * A regular grid of ground heights over the rectangle a component covers (BT-52 follow-up: garden / plaza / buildings
 * went underground because they sat flat at the lowest drawn vertex while the ground between the vertices rises).
 *
 * Pure data and maths, no world access, unit-tested directly. Positions are the component's local XY in metres; heights
 * are metres above the component origin's Z. Sampling is bilinear and clamps outside the grid.
 */
struct TWINARCHITECT_API FTATerrainField
{
	/** At most this many nodes per component (keeps elevation lookups and traces bounded). */
	static constexpr int32 MaxNodes = 400;
	/** Nodes are never closer than this (metres), whatever the component size. */
	static constexpr double MinStepM = 4.0;

	FVector2D Min = FVector2D::ZeroVector;
	double Step = MinStepM;
	int32 NumX = 0;
	int32 NumY = 0;
	/** NumX * NumY heights, row-major (index = Y * NumX + X). */
	TArray<float> Heights;

	bool IsValid() const { return NumX >= 2 && NumY >= 2 && Step > 0.0 && Heights.Num() == NumX * NumY; }
	int32 NodeCount() const { return NumX * NumY; }

	/**
	 * A grid covering [BoundsMin, BoundsMax] (metres, local), spacing at least WantedStepM and MinStepM, growing the spacing
	 * until there are at most MaxNodeCount nodes. All heights start at 0. Degenerate bounds give a minimal 2 x 2 grid.
	 */
	static FTATerrainField MakeGrid(const FVector2D& BoundsMin, const FVector2D& BoundsMax, double WantedStepM, int32 MaxNodeCount = MaxNodes);

	/** Local position (metres) of a node. */
	FVector2D NodePosition(int32 X, int32 Y) const { return Min + FVector2D(X * Step, Y * Step); }
	int32 NodeIndex(int32 X, int32 Y) const { return Y * NumX + X; }

	/** Bilinear height (metres) at a local position; clamped to the grid. 0 for an invalid field. */
	double Sample(double X, double Y) const;
	double MinHeight() const;
	double MaxHeight() const;

	/** Equal signatures mean equal meshes: the heights rounded to centimetres plus the grid shape. */
	uint32 Signature() const;
};

/**
 * Maps world XY (cm) near a reference point back to latitude / longitude: the local linearisation of the app's own
 * geo -> world mapping, measured with two small steps. Over the few kilometres a component spans the error is far below a
 * millimetre, it needs no inverse projection, and it works for any number of vertices (a two-point road included).
 */
struct TWINARCHITECT_API FTAGeoFrame
{
	FTAGeoPoint Reference;
	FVector2D ReferenceWorld = FVector2D::ZeroVector;
	/** World cm per degree: [LatX LonX; LatY LonY]. */
	double LatX = 0.0, LonX = 0.0, LatY = 0.0, LonY = 0.0;
	double InvDet = 0.0;
	bool bValid = false;

	/** Builds the frame at Reference using Project (geo -> world cm; false when the mapping is unavailable). */
	static FTAGeoFrame Make(const FTAGeoPoint& Reference, TFunctionRef<bool(const FTAGeoPoint&, FVector&)> Project);

	/** Geographic point under a world XY (cm). Altitude is the reference's. Invalid frame: the reference. */
	FTAGeoPoint At(double WorldX, double WorldY) const;
};
