#include "UI/TAChartMath.h"

TArray<FTADonutSlice> FTAChartMath::SliceAngles(const TArray<float>& Values, float GapDeg, float MinSweepDeg)
{
	TArray<FTADonutSlice> Out;
	Out.SetNum(Values.Num());
	TArray<float> V;
	int32 NonZero = 0;
	double Sum = 0.0;
	for (const float X : Values)
	{
		const float Clean = (FMath::IsFinite(X) && X > 0.f) ? X : 0.f;
		V.Add(Clean);
		if (Clean > 0.f) { ++NonZero; Sum += Clean; }
	}
	if (NonZero == 0)
	{
		return Out;
	}
	const float Gap = NonZero > 1 ? FMath::Clamp(GapDeg, 0.f, 10.f) : 0.f;
	const float Available = 360.f - Gap * NonZero;
	// Proportional sweeps, then lift the tiny ones to the minimum and take the difference from the biggest.
	TArray<float> Sweep;
	float Total = 0.f;
	int32 Biggest = INDEX_NONE;
	for (int32 i = 0; i < V.Num(); ++i)
	{
		float S = V[i] > 0.f ? static_cast<float>(V[i] / Sum) * Available : 0.f;
		if (V[i] > 0.f && S < MinSweepDeg) { S = MinSweepDeg; }
		Sweep.Add(S);
		Total += S;
		if (V[i] > 0.f && (Biggest == INDEX_NONE || Sweep[i] > Sweep[Biggest])) { Biggest = i; }
	}
	if (Biggest != INDEX_NONE) { Sweep[Biggest] += Available - Total; } // exact: everything adds up to 360
	float At = 0.f;
	for (int32 i = 0; i < V.Num(); ++i)
	{
		Out[i].StartDeg = At;
		Out[i].SweepDeg = Sweep[i];
		if (Sweep[i] > 0.f) { At += Sweep[i] + Gap; }
	}
	return Out;
}

float FTAChartMath::AngleOf(const FVector2D& Centre, const FVector2D& Point)
{
	const FVector2D D = Point - Centre;
	float Deg = FMath::RadiansToDegrees(FMath::Atan2(D.X, -D.Y)); // 0 at the top, clockwise
	if (Deg < 0.f) { Deg += 360.f; }
	return Deg;
}

int32 FTAChartMath::HitSlice(const TArray<FTADonutSlice>& Slices, const FVector2D& Centre, float InnerRadius, float OuterRadius, const FVector2D& Point)
{
	const float R = static_cast<float>(FVector2D::Distance(Centre, Point));
	if (R < InnerRadius || R > OuterRadius)
	{
		return INDEX_NONE;
	}
	const float A = AngleOf(Centre, Point);
	for (int32 i = 0; i < Slices.Num(); ++i)
	{
		if (Slices[i].SweepDeg > 0.f && A >= Slices[i].StartDeg && A <= Slices[i].StartDeg + Slices[i].SweepDeg)
		{
			return i;
		}
	}
	return INDEX_NONE;
}

TArray<FTABarRect> FTAChartMath::BarLayout(const TArray<float>& Values, float Width, float Height, float Gap, float LabelHeight)
{
	TArray<FTABarRect> Out;
	const int32 N = Values.Num();
	if (N == 0 || !(Width > 0.f) || !(Height > 0.f))
	{
		return Out;
	}
	float Max = 0.f;
	for (const float V : Values) { if (FMath::IsFinite(V)) { Max = FMath::Max(Max, V); } }
	const float BarW = FMath::Max(1.f, (Width - Gap * (N - 1)) / N);
	const float BarArea = FMath::Max(1.f, Height - 2.f * LabelHeight);
	for (int32 i = 0; i < N; ++i)
	{
		FTABarRect R;
		R.Min = FVector2D(i * (BarW + Gap), 0.f);
		R.Max = FVector2D(R.Min.X + BarW, Height);
		const float F = Fraction(Values[i], Max);
		R.BarTop = LabelHeight + BarArea * (1.f - F);
		Out.Add(R);
	}
	return Out;
}

int32 FTAChartMath::HitBar(const TArray<FTABarRect>& Bars, const FVector2D& Point)
{
	for (int32 i = 0; i < Bars.Num(); ++i) { if (Bars[i].Contains(Point)) { return i; } }
	return INDEX_NONE;
}

float FTAChartMath::Fraction(float Value, float Max)
{
	if (!FMath::IsFinite(Value) || !FMath::IsFinite(Max) || !(Max > 0.f)) { return 0.f; }
	return FMath::Clamp(Value / Max, 0.f, 1.f);
}

FString FTAChartMath::FormatCount(int64 Value)
{
	const bool bNeg = Value < 0;
	FString Digits = FString::Printf(TEXT("%lld"), bNeg ? -Value : Value);
	FString Out;
	for (int32 i = 0; i < Digits.Len(); ++i)
	{
		if (i > 0 && (Digits.Len() - i) % 3 == 0) { Out.AppendChar(TEXT(',')); }
		Out.AppendChar(Digits[i]);
	}
	return bNeg ? TEXT("-") + Out : Out;
}

FString FTAChartMath::FormatNumber(double Value, int32 Decimals)
{
	if (!FMath::IsFinite(Value)) { return TEXT("–"); }
	const int32 D = FMath::Clamp(Decimals, 0, 6);
	const bool bNeg = Value < 0.0;
	const FString Raw = FString::Printf(TEXT("%.*f"), D, FMath::Abs(Value));
	FString IntPart = Raw, Frac;
	Raw.Split(TEXT("."), &IntPart, &Frac);
	const FString Grouped = FormatCount(FCString::Atoi64(*IntPart));
	FString Out = D > 0 ? Grouped + TEXT(".") + Frac : Grouped;
	const bool bAllZero = FCString::Atod(*Raw) == 0.0;
	return (bNeg && !bAllZero) ? TEXT("-") + Out : Out;
}
