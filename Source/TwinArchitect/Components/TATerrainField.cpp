#include "Components/TATerrainField.h"

#include "Misc/Crc.h"

FTATerrainField FTATerrainField::MakeGrid(const FVector2D& BoundsMin, const FVector2D& BoundsMax, double WantedStepM, int32 MaxNodeCount)
{
	FTATerrainField Field;
	// NaN / infinite bounds (a corrupt component) collapse to a minimal grid at the origin instead of an undefined size.
	const bool bFinite = FMath::IsFinite(BoundsMin.X) && FMath::IsFinite(BoundsMin.Y) && FMath::IsFinite(BoundsMax.X) && FMath::IsFinite(BoundsMax.Y);
	const FVector2D SafeMin = bFinite ? BoundsMin : FVector2D::ZeroVector;
	const double Width = bFinite ? FMath::Max(0.0, BoundsMax.X - BoundsMin.X) : 0.0;
	const double Height = bFinite ? FMath::Max(0.0, BoundsMax.Y - BoundsMin.Y) : 0.0;
	double Step = FMath::Max(MinStepM, FMath::IsFinite(WantedStepM) ? WantedStepM : MinStepM);
	const int32 Cap = FMath::Max(4, MaxNodeCount);

	auto CountFor = [Width, Height](double S, int32& OutX, int32& OutY)
	{
		OutX = FMath::Max(2, FMath::CeilToInt(Width / S) + 1);
		OutY = FMath::Max(2, FMath::CeilToInt(Height / S) + 1);
	};
	int32 NumX = 2;
	int32 NumY = 2;
	CountFor(Step, NumX, NumY);
	// A huge component: widen the spacing until the grid fits. Terminates because a wider step shrinks the counts to 2 x 2.
	while (static_cast<int64>(NumX) * NumY > Cap && Step < 1.0e7)
	{
		Step *= 1.25;
		CountFor(Step, NumX, NumY);
	}

	Field.Min = SafeMin;
	Field.Step = Step;
	Field.NumX = NumX;
	Field.NumY = NumY;
	Field.Heights.Init(0.f, NumX * NumY);
	return Field;
}

double FTATerrainField::Sample(double X, double Y) const
{
	if (!IsValid())
	{
		return 0.0;
	}
	const double Fx = FMath::Clamp((X - Min.X) / Step, 0.0, static_cast<double>(NumX - 1));
	const double Fy = FMath::Clamp((Y - Min.Y) / Step, 0.0, static_cast<double>(NumY - 1));
	const int32 X0 = FMath::Min(FMath::FloorToInt(Fx), NumX - 2);
	const int32 Y0 = FMath::Min(FMath::FloorToInt(Fy), NumY - 2);
	const double Tx = Fx - X0;
	const double Ty = Fy - Y0;
	const double H00 = Heights[NodeIndex(X0, Y0)];
	const double H10 = Heights[NodeIndex(X0 + 1, Y0)];
	const double H01 = Heights[NodeIndex(X0, Y0 + 1)];
	const double H11 = Heights[NodeIndex(X0 + 1, Y0 + 1)];
	return FMath::Lerp(FMath::Lerp(H00, H10, Tx), FMath::Lerp(H01, H11, Tx), Ty);
}

double FTATerrainField::MinHeight() const
{
	if (Heights.Num() == 0)
	{
		return 0.0;
	}
	float Result = Heights[0];
	for (const float H : Heights)
	{
		Result = FMath::Min(Result, H);
	}
	return Result;
}

double FTATerrainField::MaxHeight() const
{
	if (Heights.Num() == 0)
	{
		return 0.0;
	}
	float Result = Heights[0];
	for (const float H : Heights)
	{
		Result = FMath::Max(Result, H);
	}
	return Result;
}

uint32 FTATerrainField::Signature() const
{
	uint32 Hash = FCrc::MemCrc32(&NumX, sizeof(NumX));
	Hash = FCrc::MemCrc32(&NumY, sizeof(NumY), Hash);
	for (const float H : Heights)
	{
		const int32 Centimetres = FMath::RoundToInt(H * 100.f);
		Hash = FCrc::MemCrc32(&Centimetres, sizeof(Centimetres), Hash);
	}
	return Hash;
}

FTAGeoFrame FTAGeoFrame::Make(const FTAGeoPoint& InReference, TFunctionRef<bool(const FTAGeoPoint&, FVector&)> Project)
{
	FTAGeoFrame Frame;
	Frame.Reference = InReference;
	constexpr double DeltaDeg = 1.0e-5; // ~1.1 m: far above float noise, far below the curvature scale
	FVector W0, WLat, WLon;
	FTAGeoPoint PLat = InReference;
	FTAGeoPoint PLon = InReference;
	PLat.Lat += DeltaDeg;
	PLon.Lon += DeltaDeg;
	if (!Project(InReference, W0) || !Project(PLat, WLat) || !Project(PLon, WLon))
	{
		return Frame;
	}
	Frame.ReferenceWorld = FVector2D(W0.X, W0.Y);
	Frame.LatX = (WLat.X - W0.X) / DeltaDeg;
	Frame.LatY = (WLat.Y - W0.Y) / DeltaDeg;
	Frame.LonX = (WLon.X - W0.X) / DeltaDeg;
	Frame.LonY = (WLon.Y - W0.Y) / DeltaDeg;
	const double Det = Frame.LatX * Frame.LonY - Frame.LonX * Frame.LatY;
	if (!FMath::IsFinite(Det) || FMath::Abs(Det) < 1.0e-6)
	{
		return Frame; // a degenerate mapping cannot be inverted
	}
	Frame.InvDet = 1.0 / Det;
	Frame.bValid = true;
	return Frame;
}

FTAGeoPoint FTAGeoFrame::At(double WorldX, double WorldY) const
{
	if (!bValid)
	{
		return Reference;
	}
	const double Dx = WorldX - ReferenceWorld.X;
	const double Dy = WorldY - ReferenceWorld.Y;
	// Solve [LatX LonX; LatY LonY] * (dLat, dLon) = (Dx, Dy).
	const double DLat = (LonY * Dx - LonX * Dy) * InvDet;
	const double DLon = (LatX * Dy - LatY * Dx) * InvDet;
	FTAGeoPoint Result = Reference;
	Result.Lat += DLat;
	Result.Lon += DLon;
	return Result;
}
