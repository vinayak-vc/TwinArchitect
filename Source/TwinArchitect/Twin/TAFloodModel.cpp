#include "Twin/TAFloodModel.h"
#include "Geo/TAGeoSubsystem.h"

namespace
{
	constexpr double MetresPerDegree = 111320.0;
}

bool FTAFloodModel::Init(int32 InNx, int32 InNy, float InCellM, const FTAGeoPoint& InOrigin, const TArray<float>& InGround, FString& Error, float InSeaLevelM)
{
	Nx = 0;
	Ny = 0;
	if (InNx < MinSide || InNy < MinSide)
	{
		Error = TEXT("The grid needs at least 2 x 2 cells");
		return false;
	}
	if (static_cast<int64>(InNx) * InNy > MaxCells)
	{
		Error = FString::Printf(TEXT("The grid is too large (%d x %d cells, the limit is %d cells)"), InNx, InNy, MaxCells);
		return false;
	}
	if (!FMath::IsFinite(InCellM) || InCellM < MinCellM || InCellM > MaxCellM)
	{
		Error = FString::Printf(TEXT("The cell size must be %.0f to %.0f metres"), MinCellM, MaxCellM);
		return false;
	}
	if (InGround.Num() != InNx * InNy)
	{
		Error = FString::Printf(TEXT("The ground has %d heights, the grid needs %d"), InGround.Num(), InNx * InNy);
		return false;
	}
	if (!UTAGeoSubsystem::IsValidLatLon(InOrigin.Lat, InOrigin.Lon))
	{
		Error = TEXT("The grid origin is not a valid location");
		return false;
	}
	for (const float H : InGround)
	{
		if (!FMath::IsFinite(H))
		{
			Error = TEXT("The ground contains a number that is not finite");
			return false;
		}
	}
	Nx = InNx;
	Ny = InNy;
	CellM = InCellM;
	Origin = InOrigin;
	SeaLevelM = InSeaLevelM;
	Ground = InGround;
	Reset();
	return true;
}

void FTAFloodModel::Reset()
{
	Water.Init(0.f, Nx * Ny);
	Next.Init(0.f, Nx * Ny);
	RainInM3 = DrainedM3 = LostToSeaM3 = 0.0;
	ElapsedSec = 0.0;
}

void FTAFloodModel::AddWater(int32 X, int32 Y, float DepthM)
{
	if (!IsReady() || X < 0 || X >= Nx || Y < 0 || Y >= Ny || !FMath::IsFinite(DepthM) || DepthM <= 0.f || Ground[Index(X, Y)] <= SeaLevelM)
	{
		return;
	}
	Water[Index(X, Y)] += DepthM;
}

void FTAFloodModel::SubStep(float Dt, float RainMmPerHour, float DrainMmPerHour)
{
	const float RainDepth = RainMmPerHour * 0.001f / 3600.f * Dt;   // metres per sub-step
	const float DrainDepth = DrainMmPerHour * 0.001f / 3600.f * Dt;
	const double CellArea = static_cast<double>(CellM) * CellM;

	// 1. Rain and drainage on land.
	for (int32 i = 0; i < Nx * Ny; ++i)
	{
		if (Ground[i] <= SeaLevelM)
		{
			Water[i] = 0.f; // open sea: holds nothing
			continue;
		}
		Water[i] += RainDepth;
		RainInM3 += RainDepth * CellArea;
		const float Removed = FMath::Min(Water[i], DrainDepth);
		Water[i] -= Removed;
		DrainedM3 += Removed * CellArea;
	}

	// 2. Flow to lower neighbours (head = ground + depth). Each cell sends at most what it holds, split by head difference.
	FMemory::Memcpy(Next.GetData(), Water.GetData(), sizeof(float) * Next.Num());
	constexpr float Rate = 0.5f; // share of the head difference that moves per sub-step (< 1 keeps it stable)
	static const int32 DX[4] = { 1, -1, 0, 0 };
	static const int32 DY[4] = { 0, 0, 1, -1 };
	for (int32 Y = 0; Y < Ny; ++Y)
	{
		for (int32 X = 0; X < Nx; ++X)
		{
			const int32 I = Index(X, Y);
			const float D = Water[I];
			if (D <= 0.f || Ground[I] <= SeaLevelM)
			{
				continue;
			}
			const float Head = Ground[I] + D;
			float Drop[4] = { 0.f, 0.f, 0.f, 0.f };
			float TotalDrop = 0.f;
			for (int32 K = 0; K < 4; ++K)
			{
				const int32 NX = X + DX[K];
				const int32 NY = Y + DY[K];
				if (NX < 0 || NX >= Nx || NY < 0 || NY >= Ny)
				{
					continue; // the edge of the grid is a wall
				}
				const int32 J = Index(NX, NY);
				const float NeighbourHead = Ground[J] <= SeaLevelM ? SeaLevelM : Ground[J] + Water[J];
				if (NeighbourHead < Head)
				{
					Drop[K] = Head - NeighbourHead;
					TotalDrop += Drop[K];
				}
			}
			if (TotalDrop <= 0.f)
			{
				continue;
			}
			// The volume that leaves: a share of the largest drop, split among the lower neighbours, never more than the cell holds.
			const float MaxDrop = FMath::Max(FMath::Max(Drop[0], Drop[1]), FMath::Max(Drop[2], Drop[3]));
			const float Leaves = FMath::Min(D, Rate * MaxDrop * 0.5f);
			for (int32 K = 0; K < 4; ++K)
			{
				if (Drop[K] <= 0.f)
				{
					continue;
				}
				const float Share = Leaves * (Drop[K] / TotalDrop);
				const int32 J = Index(X + DX[K], Y + DY[K]);
				Next[I] -= Share;
				if (Ground[J] <= SeaLevelM)
				{
					LostToSeaM3 += Share * CellArea;
				}
				else
				{
					Next[J] += Share;
				}
			}
		}
	}
	for (int32 i = 0; i < Nx * Ny; ++i)
	{
		Water[i] = FMath::Max(0.f, Next[i]);
	}
}

void FTAFloodModel::Step(float DtSec, float RainMmPerHour, float DrainMmPerHour)
{
	if (!IsReady() || !FMath::IsFinite(DtSec) || DtSec <= 0.f)
	{
		return;
	}
	const float Rain = FMath::Clamp(FMath::IsFinite(RainMmPerHour) ? RainMmPerHour : 0.f, 0.f, 500.f);
	const float Drain = FMath::Clamp(FMath::IsFinite(DrainMmPerHour) ? DrainMmPerHour : 0.f, 0.f, 200.f);
	float Left = FMath::Min(DtSec, 3600.f); // one call never simulates more than an hour
	while (Left > 1e-4f)
	{
		const float Dt = FMath::Min(Left, SubStepSec);
		SubStep(Dt, Rain, Drain);
		ElapsedSec += Dt;
		Left -= Dt;
	}
}

bool FTAFloodModel::ToGrid(double Lat, double Lon, double& OutX, double& OutY) const
{
	if (!IsReady())
	{
		return false;
	}
	const double CosLat = FMath::Cos(FMath::DegreesToRadians(Origin.Lat));
	OutX = (Lon - Origin.Lon) * MetresPerDegree * CosLat / CellM;
	OutY = (Lat - Origin.Lat) * MetresPerDegree / CellM;
	return OutX >= 0.0 && OutY >= 0.0 && OutX <= Nx - 1 && OutY <= Ny - 1;
}

bool FTAFloodModel::Contains(double Lat, double Lon) const
{
	double X, Y;
	return ToGrid(Lat, Lon, X, Y);
}

float FTAFloodModel::DepthAt(double Lat, double Lon) const
{
	double X, Y;
	if (!ToGrid(Lat, Lon, X, Y))
	{
		return 0.f;
	}
	const int32 X0 = FMath::Min(static_cast<int32>(X), Nx - 2);
	const int32 Y0 = FMath::Min(static_cast<int32>(Y), Ny - 2);
	const float Fx = static_cast<float>(X - X0);
	const float Fy = static_cast<float>(Y - Y0);
	const float A = FMath::Lerp(Water[Index(X0, Y0)], Water[Index(X0 + 1, Y0)], Fx);
	const float B = FMath::Lerp(Water[Index(X0, Y0 + 1)], Water[Index(X0 + 1, Y0 + 1)], Fx);
	return FMath::Lerp(A, B, Fy);
}

float FTAFloodModel::GroundAt(double Lat, double Lon) const
{
	double X, Y;
	if (!ToGrid(Lat, Lon, X, Y))
	{
		return 0.f;
	}
	const int32 X0 = FMath::Min(static_cast<int32>(X), Nx - 2);
	const int32 Y0 = FMath::Min(static_cast<int32>(Y), Ny - 2);
	const float Fx = static_cast<float>(X - X0);
	const float Fy = static_cast<float>(Y - Y0);
	const float A = FMath::Lerp(Ground[Index(X0, Y0)], Ground[Index(X0 + 1, Y0)], Fx);
	const float B = FMath::Lerp(Ground[Index(X0, Y0 + 1)], Ground[Index(X0 + 1, Y0 + 1)], Fx);
	return FMath::Lerp(A, B, Fy);
}

float FTAFloodModel::GetMaxDepth() const
{
	float M = 0.f;
	for (const float D : Water)
	{
		M = FMath::Max(M, D);
	}
	return M;
}

double FTAFloodModel::GetVolumeM3() const
{
	double V = 0.0;
	for (const float D : Water)
	{
		V += D;
	}
	return V * static_cast<double>(CellM) * CellM;
}

int32 FTAFloodModel::CountWetCells() const
{
	int32 N = 0;
	for (const float D : Water)
	{
		N += D > 0.05f ? 1 : 0;
	}
	return N;
}
