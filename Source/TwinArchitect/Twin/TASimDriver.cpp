#include "Twin/TASimDriver.h"

namespace
{
	constexpr double MetresPerDegLat = 111320.0;
}

bool FTASimTerrain::Plan(const FTATwinManifest& Area, int32 MaxCells, int32& OutNx, int32& OutNy, float& OutCellM, FTAGeoPoint& OutOrigin)
{
	if (!(Area.North > Area.South) || !(Area.East > Area.West) || MaxCells < 4)
	{
		return false;
	}
	const double MidLat = 0.5 * (Area.North + Area.South);
	const double HeightM = (Area.North - Area.South) * MetresPerDegLat;
	const double WidthM = (Area.East - Area.West) * MetresPerDegLat * FMath::Cos(FMath::DegreesToRadians(MidLat));
	if (!(HeightM > 1.0) || !(WidthM > 1.0))
	{
		return false;
	}
	const int32 Limit = FMath::Min(MaxCells, FTAFloodModel::MaxCells);
	double Cell = 20.0;
	while (true)
	{
		const int64 Nx = static_cast<int64>(FMath::CeilToDouble(WidthM / Cell));
		const int64 Ny = static_cast<int64>(FMath::CeilToDouble(HeightM / Cell));
		if (Nx * Ny <= Limit || Cell >= FTAFloodModel::MaxCellM)
		{
			OutNx = static_cast<int32>(FMath::Max<int64>(Nx, FTAFloodModel::MinSide));
			OutNy = static_cast<int32>(FMath::Max<int64>(Ny, FTAFloodModel::MinSide));
			break;
		}
		Cell *= 1.15;
	}
	OutCellM = static_cast<float>(Cell);
	OutOrigin = FTAGeoPoint{ Area.South, Area.West, 0.0 };
	return static_cast<int64>(OutNx) * OutNy <= FTAFloodModel::MaxCells;
}

FTAGeoPoint FTASimTerrain::CellCentre(int32 X, int32 Y) const
{
	const double DLat = (Y + 0.5) * CellM / MetresPerDegLat;
	const double CosLat = FMath::Max(0.2, FMath::Cos(FMath::DegreesToRadians(Origin.Lat + DLat)));
	const double DLon = (X + 0.5) * CellM / (MetresPerDegLat * CosLat);
	return FTAGeoPoint{ Origin.Lat + DLat, Origin.Lon + DLon, 0.0 };
}

float FTASimTerrain::EstimatedGround(const FTATwinManifest& Area, double Lat, double Lon)
{
	// Rises 3 m per kilometre going west from the east edge; the last 150 m at the shore are just under sea level.
	const double CosLat = FMath::Max(0.2, FMath::Cos(FMath::DegreesToRadians(Lat)));
	const double KmFromEast = (Area.East - Lon) * MetresPerDegLat * CosLat / 1000.0;
	if (KmFromEast <= 0.15)
	{
		return -0.5f;
	}
	return static_cast<float>(0.5 + (KmFromEast - 0.15) * 3.0);
}

bool FTASimTerrain::Build(const FTATwinManifest& Area, int32 MaxCells, TFunctionRef<bool(double, double, double&)> AltFn, FString& Error)
{
	if (!Plan(Area, MaxCells, Nx, Ny, CellM, Origin))
	{
		Error = TEXT("The data has no usable area for a terrain grid.");
		return false;
	}
	const int32 Count = Nx * Ny;
	Ground.Init(0.f, Count);
	TArray<float> Alt;
	Alt.Init(0.f, Count);
	TArray<uint8> Known;
	Known.Init(0, Count);
	RealCells = 0;
	double MinAlt = TNumericLimits<double>::Max();
	for (int32 Y = 0; Y < Ny; ++Y)
	{
		for (int32 X = 0; X < Nx; ++X)
		{
			const FTAGeoPoint C = CellCentre(X, Y);
			double A = 0.0;
			if (AltFn(C.Lat, C.Lon, A) && FMath::IsFinite(A))
			{
				Alt[Y * Nx + X] = static_cast<float>(A);
				Known[Y * Nx + X] = 1;
				++RealCells;
				MinAlt = FMath::Min(MinAlt, A);
			}
		}
	}
	// Mostly real elevation: use it. Otherwise everything is estimated and says so.
	bEstimated = RealCells < Count * 6 / 10;
	for (int32 Y = 0; Y < Ny; ++Y)
	{
		for (int32 X = 0; X < Nx; ++X)
		{
			const int32 I = Y * Nx + X;
			const FTAGeoPoint C = CellCentre(X, Y);
			if (!bEstimated && Known[I])
			{
				Ground[I] = static_cast<float>(Alt[I] - MinAlt);
			}
			else
			{
				Ground[I] = EstimatedGround(Area, C.Lat, C.Lon) + (bEstimated ? 0.f : 1.f);
			}
		}
	}
	return true;
}

bool FTASimDriver::Setup(TSharedPtr<const FTATwinDataset> InData, const FTASimTerrain& InTerrain, const FTAScenario& InScenario, FString& Error)
{
	bPlaying = false;
	Carry = 0.f;
	Snapshot = FTASimSnapshot();
	Closed.Reset();
	Detours.Reset();
	if (!InData.IsValid())
	{
		Error = TEXT("No city data.");
		return false;
	}
	Data = InData;
	Terrain = InTerrain;
	Scenario = InScenario;
	BaseScenario = InScenario;
	bHasPrev = false;
	if (!Model.Init(Terrain.Nx, Terrain.Ny, Terrain.CellM, Terrain.Origin, Terrain.Ground, Error))
	{
		Data.Reset();
		return false;
	}
	if (!Graph.Build(*Data, Error))
	{
		Data.Reset();
		return false;
	}
	Sensors = FTASensorRegistry::MakeDefault(*Data);
	bCornicheExists = false;
	for (int32 L = 0; L < Graph.GetLinkCount() && !bCornicheExists; ++L) { bCornicheExists = Graph.GetLink(L).Name.Contains(TEXT("Corniche"), ESearchCase::IgnoreCase); }
	Snapshot.bTerrainEstimated = Terrain.bEstimated;
	Snapshot.DurationMin = Scenario.DurationMin;
	++RoadRevision;
	Refresh();
	return true;
}

void FTASimDriver::Restart()
{
	if (!IsReady())
	{
		return;
	}
	bPlaying = false;
	Carry = 0.f;
	RefreshAccum = 0.f;
	bDirty = false;
	DetourBaseCount = -1;
	Model.Reset();
	bHasPrev = false;
	Snapshot = FTASimSnapshot();
	Snapshot.bTerrainEstimated = Terrain.bEstimated;
	Closed.Reset();
	Detours.Reset();
	++RoadRevision;
	Refresh();
}

void FTASimDriver::StepChunk()
{
	const float T = Snapshot.TimeMin;
	const float Len = FMath::Min(ChunkMin, Scenario.DurationMin - T);
	if (Len <= 0.f)
	{
		return;
	}
	Model.Step(Len * 60.f, Scenario.RainAt(T + 0.5f * Len), Scenario.DrainageMmPerHour);
	Snapshot.TimeMin = T + Len;
}

bool FTASimDriver::Advance(float RealDtSec)
{
	if (!IsReady() || !bPlaying || !(RealDtSec > 0.f) || !FMath::IsFinite(RealDtSec))
	{
		return false;
	}
	Carry += FMath::Min(RealDtSec, 0.5f) * SpeedMinPerSec;
	bool bMoved = false;
	int32 Guard = 0;
	while (Carry >= ChunkMin && Snapshot.TimeMin < Scenario.DurationMin && Guard++ < 90)
	{
		PrevWater = Model.GetWaterArray();
		bHasPrev = true;
		StepChunk();
		Carry -= ChunkMin;
		bMoved = true;
	}
	if (Snapshot.TimeMin >= Scenario.DurationMin - KINDA_SMALL_NUMBER)
	{
		bPlaying = false;
		Carry = 0.f;
	}
	// The clock moves every chunk (cheap); the impact analysis, closed roads and detours are the costly part, so they are refreshed
	// at most MinRefreshSec apart, and always at the end of the storm.
	RefreshAccum += FMath::Min(RealDtSec, 0.5f);
	if (bMoved)
	{
		bDirty = true;
	}
	const bool bAtEnd = Snapshot.TimeMin >= Scenario.DurationMin - KINDA_SMALL_NUMBER;
	if (bDirty && (RefreshAccum >= MinRefreshSec || bAtEnd))
	{
		Refresh(/*bForce=*/bAtEnd);
		RefreshAccum = 0.f;
		bDirty = false;
	}
	return bMoved;
}

void FTASimDriver::SeekTo(float TimeMin)
{
	if (!IsReady())
	{
		return;
	}
	bHasPrev = false; // a jump shows the exact state
	const float Target = FMath::Clamp(FMath::IsFinite(TimeMin) ? TimeMin : 0.f, 0.f, Scenario.DurationMin);
	if (Target < Snapshot.TimeMin)
	{
		const bool bWas = bPlaying;
		Restart();
		bPlaying = bWas;
	}
	int32 Guard = 0;
	while (Snapshot.TimeMin < Target - KINDA_SMALL_NUMBER && Guard++ < 2000)
	{
		StepChunk();
	}
	Refresh();
}

void FTASimDriver::Refresh(bool bForce)
{
	Snapshot.DurationMin = Scenario.DurationMin;
	Snapshot.RainMmPerHour = Scenario.RainAt(Snapshot.TimeMin);
	Snapshot.MaxDepthM = Model.GetMaxDepth();
	const float CellHa = Model.GetCellM() * Model.GetCellM() / 10000.f;
	Snapshot.WetAreaHa = Model.CountWetCells() * CellHa;
	Snapshot.Impact = FTAImpactAnalysis::Analyse(*Data, Model);
	Snapshot.bFinished = Snapshot.TimeMin >= Scenario.DurationMin - KINDA_SMALL_NUMBER;

	TSet<int32> NewClosed = Graph.ClosedLinksForFlood(Model);
	Snapshot.ClosedLinks = NewClosed.Num();
	if (!bCornicheExists) { Snapshot.CornicheState = TEXT("No data"); }
	else
	{
		bool bClosed = false;
		for (const int32 L : NewClosed) { if (Graph.GetLink(L).Name.Contains(TEXT("Corniche"), ESearchCase::IgnoreCase)) { bClosed = true; break; } }
		Snapshot.CornicheState = bClosed ? TEXT("Closed") : TEXT("Open");
	}
	if (!(NewClosed.Num() == Closed.Num() && NewClosed.Includes(Closed)))
	{
		Closed = MoveTemp(NewClosed);
		++RoadRevision;
		const int32 Base = FMath::Max(DetourBaseCount, 0);
		const bool bChangedEnough = DetourBaseCount < 0 || FMath::Abs(Closed.Num() - Base) >= FMath::Max(10, FMath::CeilToInt(Base * DetourRecomputeShare));
		if (bForce || bChangedEnough)
		{
			Detours = Graph.SampleDetours(Closed, 80, RerouteSeed, 14);
			Snapshot.Reroutes = Graph.Reroute(Closed, ReroutePairs, RerouteSeed);
			DetourBaseCount = Closed.Num();
		}
	}
}

void FTASimDriver::SetRainfallTotal(float TotalMm)
{
	if (!IsReady())
	{
		return;
	}
	const float Clamped = FMath::Clamp(FMath::IsFinite(TotalMm) ? TotalMm : BaseScenario.TotalRainMm(), MinRainfallMm, MaxRainfallMm);
	Scenario = BaseScenario.ScaledToTotal(Clamped);
	Restart();
}

float FTASimDriver::GetShownDepth(int32 X, int32 Y) const
{
	const float Cur = Model.GetDepth(X, Y);
	if (!bHasPrev || !bPlaying)
	{
		return Cur;
	}
	const int32 I = Y * Model.GetNx() + X;
	return PrevWater.IsValidIndex(I) ? FTAFloodInterp::Lerp(PrevWater[I], Cur, Carry / ChunkMin) : Cur;
}
