#include "Twin/TADepthLabels.h"

FString FTADepthLabels::FormatDepth(float DepthM)
{
	return FString::Printf(TEXT("%.1f m"), FMath::IsFinite(DepthM) ? FMath::Max(DepthM, 0.f) : 0.f);
}

TArray<FTADepthLabelPlaced> FTADepthLabels::Declutter(const TArray<FTADepthLabelCandidate>& Candidates, int32 MaxCount)
{
	TArray<const FTADepthLabelCandidate*> Usable;
	for (const FTADepthLabelCandidate& C : Candidates)
	{
		if (C.bOnScreen && FMath::IsFinite(C.DepthM) && C.DepthM >= MinDepthM && C.DistanceM <= MaxDistanceM
			&& FMath::IsFinite(C.Screen.X) && FMath::IsFinite(C.Screen.Y))
		{
			Usable.Add(&C);
		}
	}
	Usable.Sort([](const FTADepthLabelCandidate& A, const FTADepthLabelCandidate& B)
	{
		if (!FMath::IsNearlyEqual(A.DepthM, B.DepthM)) { return A.DepthM > B.DepthM; }
		return A.Id < B.Id;
	});

	TArray<FTADepthLabelPlaced> Out;
	const int32 Limit = FMath::Clamp(MaxCount, 0, MaxLabels);
	for (const FTADepthLabelCandidate* C : Usable)
	{
		if (Out.Num() >= Limit)
		{
			break;
		}
		bool bOverlaps = false;
		for (const FTADepthLabelPlaced& P : Out)
		{
			if (FMath::Abs(P.Screen.X - C->Screen.X) < PillWidthPx && FMath::Abs(P.Screen.Y - C->Screen.Y) < PillHeightPx)
			{
				bOverlaps = true;
				break;
			}
		}
		if (!bOverlaps)
		{
			Out.Add({ C->Id, C->Screen, FormatDepth(C->DepthM) });
		}
	}
	return Out;
}

float FTAFocusFraming::DistanceFor(float WidthM, float DepthM, float HeightM)
{
	const float W = FMath::IsFinite(WidthM) ? FMath::Max(WidthM, 0.f) : 0.f;
	const float D = FMath::IsFinite(DepthM) ? FMath::Max(DepthM, 0.f) : 0.f;
	const float H = FMath::IsFinite(HeightM) ? FMath::Max(HeightM, 0.f) : 0.f;
	const float Diagonal = FMath::Sqrt(W * W + D * D);
	return FMath::Clamp(Diagonal * 1.8f + H * 1.2f + 60.f, MinDistanceM, MaxDistanceM);
}
