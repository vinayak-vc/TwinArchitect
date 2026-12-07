#include "Building/TAFootprintLibrary.h"

TArray<FVector2D> UTAFootprintLibrary::Rect(float Width, float Depth)
{
	const float HW = FMath::Max(0.5f, Width * 0.5f);
	const float HD = FMath::Max(0.5f, Depth * 0.5f);
	return {
		FVector2D(-HW, -HD),
		FVector2D( HW, -HD),
		FVector2D( HW,  HD),
		FVector2D(-HW,  HD)
	};
}

TArray<FVector2D> UTAFootprintLibrary::Ellipse(float Width, float Depth, int32 Segments)
{
	const int32 N = FMath::Clamp(Segments, 6, 128);
	const float RX = FMath::Max(0.5f, Width * 0.5f);
	const float RY = FMath::Max(0.5f, Depth * 0.5f);
	TArray<FVector2D> Out;
	Out.Reserve(N);
	for (int32 i = 0; i < N; ++i)
	{
		const float Angle = (2.f * PI * i) / static_cast<float>(N);
		Out.Add(FVector2D(RX * FMath::Cos(Angle), RY * FMath::Sin(Angle)));
	}
	return Out;
}

TArray<FVector2D> UTAFootprintLibrary::RegularPolygon(int32 Sides, float Radius)
{
	const int32 N = FMath::Clamp(Sides, 3, 64);
	const float R = FMath::Max(0.5f, Radius);
	TArray<FVector2D> Out;
	Out.Reserve(N);
	for (int32 i = 0; i < N; ++i)
	{
		const float Angle = (2.f * PI * i) / static_cast<float>(N);
		Out.Add(FVector2D(R * FMath::Cos(Angle), R * FMath::Sin(Angle)));
	}
	return Out;
}

TArray<FVector2D> UTAFootprintLibrary::Chamfered(float Width, float Depth, float Chamfer)
{
	const float HW = FMath::Max(0.5f, Width * 0.5f);
	const float HD = FMath::Max(0.5f, Depth * 0.5f);
	const float C = FMath::Clamp(Chamfer, 0.f, FMath::Min(HW, HD) * 0.8f);
	if (C <= 0.01f)
	{
		return Rect(Width, Depth);
	}
	return {
		FVector2D(-HW + C, -HD),
		FVector2D( HW - C, -HD),
		FVector2D( HW,     -HD + C),
		FVector2D( HW,      HD - C),
		FVector2D( HW - C,  HD),
		FVector2D(-HW + C,  HD),
		FVector2D(-HW,      HD - C),
		FVector2D(-HW,     -HD + C)
	};
}

TArray<FVector2D> UTAFootprintLibrary::Inset(const TArray<FVector2D>& Poly, float Metres)
{
	if (Poly.Num() < 3 || FMath::IsNearlyZero(Metres))
	{
		return Poly;
	}

	FVector2D Centroid = FVector2D::ZeroVector;
	for (const FVector2D& P : Poly)
	{
		Centroid += P;
	}
	Centroid /= static_cast<float>(Poly.Num());

	float MinDist = FLT_MAX;
	for (const FVector2D& P : Poly)
	{
		MinDist = FMath::Min(MinDist, FVector2D::Distance(P, Centroid));
	}

	const float ClampedInset = FMath::Min(Metres, MinDist * 0.85f);
	const float Scale = (MinDist > KINDA_SMALL_NUMBER) ? FMath::Max(0.05f, (MinDist - ClampedInset) / MinDist) : 1.f;

	TArray<FVector2D> Out;
	Out.Reserve(Poly.Num());
	for (const FVector2D& P : Poly)
	{
		Out.Add(Centroid + (P - Centroid) * Scale);
	}
	return Out;
}
