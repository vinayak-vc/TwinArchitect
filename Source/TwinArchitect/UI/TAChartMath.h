#pragma once

#include "CoreMinimal.h"

/**
 * The maths behind the chart widgets (BT-75), pure and tested: donut segment angles, hit tests for donut segments and bars, number text.
 * Angles are in degrees, 0 at the top (12 o'clock), growing clockwise.
 */
struct FTADonutSlice
{
	float StartDeg = 0.f;
	float SweepDeg = 0.f;
};

struct FTABarRect
{
	FVector2D Min = FVector2D::ZeroVector;
	FVector2D Max = FVector2D::ZeroVector;
	/** The part of the rect the bar itself fills (the rest is the label / value area). */
	float BarTop = 0.f;
	bool Contains(const FVector2D& P) const { return P.X >= Min.X && P.X <= Max.X && P.Y >= Min.Y && P.Y <= Max.Y; }
};

struct TWINARCHITECT_API FTAChartMath
{
	/** A slice that is not zero is always at least this wide, so a tiny class stays visible and clickable. */
	static constexpr float MinVisibleSweepDeg = 3.f;
	static constexpr float DefaultGapDeg = 2.f;

	/**
	 * One slice per value: sweeps share 360 degrees minus the gaps in proportion to the values; non-zero slices are never narrower than
	 * MinVisibleSweepDeg; zero (or negative / non-finite) values get no slice width. The slices plus the gaps always add up to 360.
	 * With a single non-zero value there is no gap (a full ring).
	 */
	static TArray<FTADonutSlice> SliceAngles(const TArray<float>& Values, float GapDeg = DefaultGapDeg, float MinSweepDeg = MinVisibleSweepDeg);

	/** Angle (degrees, 0 at the top, clockwise, 0..360) of a point around a centre. */
	static float AngleOf(const FVector2D& Centre, const FVector2D& Point);
	/** Which slice (or INDEX_NONE) a point falls on: between the inner and outer radius, inside a slice's angle (gaps hit nothing). */
	static int32 HitSlice(const TArray<FTADonutSlice>& Slices, const FVector2D& Centre, float InnerRadius, float OuterRadius, const FVector2D& Point);

	/** Equal-width bars across Width with the given gap, each Height tall; BarTop is where the bar of Value (against MaxValue) starts, leaving LabelHeight above (value) and below (label). */
	static TArray<FTABarRect> BarLayout(const TArray<float>& Values, float Width, float Height, float Gap, float LabelHeight);
	static int32 HitBar(const TArray<FTABarRect>& Bars, const FVector2D& Point);

	/** 0..1: Value against Max (0 for a non-positive max or a non-finite value). */
	static float Fraction(float Value, float Max);

	/** "1,730" (whole numbers with thousands separators; negatives keep their sign). */
	static FString FormatCount(int64 Value);
	/** "2.6" / "1,234.5": Decimals digits and thousands separators. */
	static FString FormatNumber(double Value, int32 Decimals = 1);
};
