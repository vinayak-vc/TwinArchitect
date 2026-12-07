#include "Twin/TABuildingNames.h"

namespace TABuildingNamesPrivate
{
	static FString CleanName(const FString& Raw)
	{
		FString Out;
		bool bPrevSpace = true;
		for (const TCHAR C : Raw)
		{
			const bool bSpace = FChar::IsWhitespace(C);
			if (C < 32 && !bSpace) { continue; }
			if (bSpace && bPrevSpace) { continue; }
			Out.AppendChar(bSpace ? TEXT(' ') : C);
			bPrevSpace = bSpace;
			if (Out.Len() >= 80) { break; }
		}
		return Out.TrimEnd();
	}
}

TArray<FTABuildingNames::FNamed> FTABuildingNames::NamedFrom(const FTATwinDataset& Data)
{
	TArray<FNamed> Out;
	TSet<FString> Seen;
	for (const FTATwinBuilding& B : Data.Buildings)
	{
		const FString Name = TABuildingNamesPrivate::CleanName(B.Name);
		if (Name.IsEmpty()) { continue; }
		if (!FMath::IsFinite(B.Centroid.Lat) || !FMath::IsFinite(B.Centroid.Lon) || FMath::Abs(B.Centroid.Lat) > 90.0 || FMath::Abs(B.Centroid.Lon) > 180.0) { continue; }
		// The same name at nearly the same place (a building mapped as two parts) is one label: key on the name and a ~25 m grid cell.
		FNamed N;
		N.Name = Name;
		N.Point = B.Centroid;
		N.HeightM = FMath::IsFinite(B.HeightM) ? FMath::Max(0.f, B.HeightM) : 0.f;
		const FString Key = DedupeKey(N);
		if (Seen.Contains(Key)) { continue; }
		Seen.Add(Key);
		Out.Add(MoveTemp(N));
	}
	return Out;
}

FString FTABuildingNames::DedupeKey(const FNamed& N)
{
	return FString::Printf(TEXT("%s|%lld|%lld"), *N.Name.ToLower(), static_cast<int64>(FMath::FloorToDouble(N.Point.Lat * 4000.0)), static_cast<int64>(FMath::FloorToDouble(N.Point.Lon * 4000.0)));
}

FString FTABuildingNames::PillText(const FString& Name)
{
	const FString T = TABuildingNamesPrivate::CleanName(Name);
	return T.Len() <= MaxChars ? T : T.Left(MaxChars - 3).TrimEnd() + TEXT("...");
}

float FTABuildingNames::PillWidthPx(const FString& Text)
{
	return Text.Len() * CharWidthPx + PillPaddingPx;
}

bool FTABuildingNames::IsDrawable(const FString& Name)
{
	for (const TCHAR Ch : Name)
	{
		// Latin (with accents), digits, punctuation, general symbols (dashes, quotes): up to U+024F plus U+2000..U+206F.
		const bool bOk = Ch < 0x0250 || (Ch >= 0x2000 && Ch <= 0x206F);
		if (!bOk) { return false; }
	}
	return true;
}

TArray<FBox2D> FTABuildingNames::UiBlockedRects(const FVector2D& V)
{
	TArray<FBox2D> R;
	R.Add(FBox2D(FVector2D(0.0, 0.0), FVector2D(372.0, V.Y)));                 // left panel and its tabs
	R.Add(FBox2D(FVector2D(0.0, 0.0), FVector2D(V.X, 68.0)));                  // top bar
	R.Add(FBox2D(FVector2D(0.0, V.Y - 150.0), FVector2D(V.X, V.Y)));           // guide bar, toasts and the credit line
	R.Add(FBox2D(FVector2D(V.X - 110.0, 0.0), FVector2D(V.X, V.Y)));           // right edge: nav and assistant button
	return R;
}

FTABuildingNames::FTier FTABuildingNames::TierFor(double CameraAltitudeM)
{
	FTier T;
	if (CameraAltitudeM > 2500.0) { T.MaxCount = 10; T.MinHeightM = 90.f; T.MaxDistanceM = 7000.f; }
	else if (CameraAltitudeM > 1000.0) { T.MaxCount = 18; T.MinHeightM = 45.f; T.MaxDistanceM = 4500.f; }
	else if (CameraAltitudeM > 400.0) { T.MaxCount = 28; T.MinHeightM = 15.f; T.MaxDistanceM = 2600.f; }
	else { T.MaxCount = MaxLabels; T.MinHeightM = 0.f; T.MaxDistanceM = 1400.f; }
	return T;
}

float FTABuildingNames::ScaleFor(float DistanceM)
{
	return FMath::GetMappedRangeValueClamped(FVector2f(300.f, 4000.f), FVector2f(1.f, 0.62f), DistanceM);
}

float FTABuildingNames::DistanceAlphaFor(float DistanceM, float RangeM)
{
	if (RangeM <= 1.f) { return 0.f; }
	return FMath::GetMappedRangeValueClamped(FVector2f(RangeM * 0.75f, RangeM), FVector2f(1.f, 0.f), DistanceM);
}

FString FTABuildingNames::KeyFor(const FString& Name, const FVector& WorldCm)
{
	return FString::Printf(TEXT("%s|%lld|%lld"), *Name.ToLower(), static_cast<int64>(FMath::FloorToDouble(WorldCm.X / 1000.0)), static_cast<int64>(FMath::FloorToDouble(WorldCm.Y / 1000.0)));
}

FString FTABuildingNames::FullText(const FString& Name)
{
	return TABuildingNamesPrivate::CleanName(Name);
}

TArray<FTABuildingNames::FPlaced> FTABuildingNames::PickTiered(const TArray<FCandidate>& Candidates, const FTier& Tier, bool bFocusOnly, const TArray<FBox2D>& Blocked, float PinPixels)
{
	TArray<const FCandidate*> Order;
	for (const FCandidate& C : Candidates)
	{
		const bool bFocus = C.FocusKind != 0;
		if (!C.bOnScreen || C.DistanceM < 0.f || C.Name.IsEmpty() || !IsDrawable(C.Name)) { continue; }
		if (!FMath::IsFinite(C.Screen.X) || !FMath::IsFinite(C.Screen.Y)) { continue; }
		if (bFocusOnly && !bFocus) { continue; }
		if (!bFocus)
		{
			// A label that was shown keeps its place a little beyond the limits (hysteresis: no flicker at the edge of a tier).
			const float Slack = C.bWasShown ? 1.15f : 1.f;
			if (C.DistanceM > Tier.MaxDistanceM * Slack) { continue; }
			if (C.HeightM < Tier.MinHeightM * (C.bWasShown ? 0.75f : 1.f)) { continue; }
		}
		else if (C.DistanceM > 20000.f) { continue; }
		Order.Add(&C);
	}
	Order.Sort([](const FCandidate& A, const FCandidate& B)
	{
		if (A.FocusKind != B.FocusKind) { return A.FocusKind > B.FocusKind; }
		const float Ha = A.HeightM + (A.bWasShown ? 25.f : 0.f), Hb = B.HeightM + (B.bWasShown ? 25.f : 0.f);
		if (!FMath::IsNearlyEqual(Ha, Hb, 0.5f)) { return Ha > Hb; }
		if (!FMath::IsNearlyEqual(A.DistanceM, B.DistanceM, 1.f)) { return A.DistanceM < B.DistanceM; }
		return A.Name < B.Name;
	});

	TArray<FPlaced> Placed;
	TArray<FBox2D> Boxes;
	int32 Normal = 0;
	for (const FCandidate* C : Order)
	{
		const bool bFocus = C->FocusKind != 0;
		if (!bFocus && Normal >= Tier.MaxCount) { continue; }
		const FString Text = bFocus ? FullText(C->Name) : PillText(C->Name);
		const float Scale = bFocus ? FMath::Max(1.15f, ScaleFor(C->DistanceM)) : ScaleFor(C->DistanceM);
		const float W = PillWidthPx(Text) * Scale;
		const float H = PillHeightPx * Scale;
		// With a pin the pill stands PinPixels above the roof dot; without one (the old placement) it is centred on the point.
		const FVector2D Centre = PinPixels > 0.f ? C->Screen - FVector2D(0.0, PinPixels * Scale + H * 0.5) : C->Screen;
		const FBox2D Box(Centre - FVector2D(W * 0.5f, H * 0.5f), Centre + FVector2D(W * 0.5f, H * 0.5f));
		bool bOverlap = false;
		for (const FBox2D& Other : Blocked) { if (Box.Intersect(Other)) { bOverlap = true; break; } }
		if (bOverlap && !bFocus) { continue; }
		if (!bFocus) { for (const FBox2D& Other : Boxes) { if (Box.Intersect(Other)) { bOverlap = true; break; } } if (bOverlap) { continue; } }
		Boxes.Add(Box);
		FPlaced P;
		P.Text = Text;
		P.Screen = Centre;
		P.Anchor = C->Screen;
		P.bHasWorld = PinPixels > 0.f;
		P.WorldCm = C->WorldCm;
		P.Key = KeyFor(C->Name, C->WorldCm);
		P.DistanceM = C->DistanceM;
		P.Scale = Scale;
		P.DistanceAlpha = bFocus ? 1.f : DistanceAlphaFor(C->DistanceM, Tier.MaxDistanceM);
		P.FocusKind = C->FocusKind;
		Placed.Add(MoveTemp(P));
		if (!bFocus) { ++Normal; }
	}
	return Placed;
}

TArray<FTABuildingNames::FPlaced> FTABuildingNames::Pick(const TArray<FCandidate>& Candidates, int32 MaxCount, const TArray<FBox2D>& Blocked)
{
	FTier T;
	T.MaxCount = MaxCount;
	T.MinHeightM = 0.f;
	T.MaxDistanceM = MaxDistanceM_Default; // the old rule: everything up to 4.5 km, tallest first
	return PickTiered(Candidates, T, false, Blocked, 0.f);
}
