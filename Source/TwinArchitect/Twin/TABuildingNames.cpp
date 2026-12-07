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

TArray<FTABuildingNames::FPlaced> FTABuildingNames::Pick(const TArray<FCandidate>& Candidates, int32 MaxCount, const TArray<FBox2D>& Blocked)
{
	TArray<const FCandidate*> Order;
	for (const FCandidate& C : Candidates)
	{
		if (!C.bOnScreen || C.DistanceM > MaxDistanceM || C.DistanceM < 0.f || C.Name.IsEmpty() || !IsDrawable(C.Name)) { continue; }
		if (!FMath::IsFinite(C.Screen.X) || !FMath::IsFinite(C.Screen.Y)) { continue; }
		Order.Add(&C);
	}
	Order.Sort([](const FCandidate& A, const FCandidate& B)
	{
		if (!FMath::IsNearlyEqual(A.HeightM, B.HeightM, 0.5f)) { return A.HeightM > B.HeightM; }
		if (!FMath::IsNearlyEqual(A.DistanceM, B.DistanceM, 1.f)) { return A.DistanceM < B.DistanceM; }
		return A.Name < B.Name;
	});

	TArray<FPlaced> Placed;
	TArray<FBox2D> Boxes;
	for (const FCandidate* C : Order)
	{
		if (Placed.Num() >= MaxCount) { break; }
		const FString Text = PillText(C->Name);
		const float W = PillWidthPx(Text);
		const FBox2D Box(C->Screen - FVector2D(W * 0.5f, PillHeightPx * 0.5f), C->Screen + FVector2D(W * 0.5f, PillHeightPx * 0.5f));
		bool bOverlap = false;
		for (const FBox2D& Other : Blocked) { if (Box.Intersect(Other)) { bOverlap = true; break; } }
		if (bOverlap) { continue; }
		for (const FBox2D& Other : Boxes) { if (Box.Intersect(Other)) { bOverlap = true; break; } }
		if (bOverlap) { continue; }
		Boxes.Add(Box);
		FPlaced P;
		P.Text = Text;
		P.Screen = C->Screen;
		Placed.Add(MoveTemp(P));
	}
	return Placed;
}
