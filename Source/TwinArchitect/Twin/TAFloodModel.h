#pragma once

#include "CoreMinimal.h"
#include "Core/TAProjectTypes.h"

/**
 * G3 flood model core (BT-76): a grid water simulation over a terrain grid. Pure and deterministic: no world, no ArcGIS, no widgets.
 *
 * Per step: rain adds water to every land cell, drainage removes some, then water flows to lower neighbours in proportion to the
 * head difference (ground + depth), never moving more than a cell holds, so depths stay >= 0 and the scheme is stable at any rain
 * rate. Cells at or below sea level are open boundaries (water that reaches them leaves the model). Volume is conserved apart from
 * rain in, drainage out and the sea boundary, which the model reports.
 *
 * This is a SIMULATION for a demonstration: depths are indicative, never an official forecast.
 */
class TWINARCHITECT_API FTAFloodModel
{
public:
	static constexpr int32 MaxCells = 640 * 640;
	static constexpr int32 MinSide = 2;
	static constexpr float MinCellM = 1.f;
	static constexpr float MaxCellM = 500.f;
	/** Ground at or below this height (metres, the terrain datum) is open sea. */
	static constexpr float DefaultSeaLevelM = 0.f;

	/**
	 * Sets up the grid. Ground has Nx*Ny heights (metres), row-major from the south-west corner (row 0 = south). Origin = the
	 * south-west corner of the grid. False (Error says why) for a bad size, a bad cell size, non-finite ground, or too many cells.
	 */
	bool Init(int32 InNx, int32 InNy, float InCellM, const FTAGeoPoint& InOrigin, const TArray<float>& InGround, FString& Error, float InSeaLevelM = DefaultSeaLevelM);

	/** Forgets all water (the terrain stays). */
	void Reset();

	/** Adds water to one cell (a scenario source, or a test). Ignored outside the grid, for sea cells and for non-finite / negative depths. */
	void AddWater(int32 X, int32 Y, float DepthM);

	/**
	 * Advances DtSec seconds. RainMmPerHour 0..500, DrainMmPerHour 0..200. Internally split into steps small enough to stay stable
	 * (fixed sub-step), so the same inputs always give the same water.
	 */
	void Step(float DtSec, float RainMmPerHour, float DrainMmPerHour);

	bool IsReady() const { return Nx > 0; }
	int32 GetNx() const { return Nx; }
	int32 GetNy() const { return Ny; }
	float GetCellM() const { return CellM; }
	const FTAGeoPoint& GetOrigin() const { return Origin; }
	float GetGround(int32 X, int32 Y) const { return Ground[Index(X, Y)]; }
	float GetDepth(int32 X, int32 Y) const { return Water[Index(X, Y)]; }
	bool IsSea(int32 X, int32 Y) const { return Ground[Index(X, Y)] <= SeaLevelM; }

	/** Depth (m) at a point, bilinear between the four nearest cells. 0 outside the grid. */
	float DepthAt(double Lat, double Lon) const;
	/** Ground height (m) at a point, bilinear. 0 outside the grid. */
	float GroundAt(double Lat, double Lon) const;
	/** True when the point is inside the grid. */
	bool Contains(double Lat, double Lon) const;

	/** All water depths, row-major from the south-west corner (for interpolating between two steps). */
	const TArray<float>& GetWaterArray() const { return Water; }
	float GetMaxDepth() const;
	/** Water currently held on land, cubic metres. */
	double GetVolumeM3() const;
	double GetRainInM3() const { return RainInM3; }
	double GetDrainedM3() const { return DrainedM3; }
	double GetLostToSeaM3() const { return LostToSeaM3; }
	/** Cells with more than 5 cm of water. */
	int32 CountWetCells() const;
	/** Seconds simulated so far. */
	double GetElapsedSec() const { return ElapsedSec; }

	/** One fixed sub-step used inside Step (seconds). */
	static constexpr float SubStepSec = 5.f;

private:
	int32 Index(int32 X, int32 Y) const { return Y * Nx + X; }
	/** Cell coordinates (fractional) of a point; false when outside. */
	bool ToGrid(double Lat, double Lon, double& OutX, double& OutY) const;
	void SubStep(float Dt, float RainMmPerHour, float DrainMmPerHour);

	int32 Nx = 0;
	int32 Ny = 0;
	float CellM = 10.f;
	float SeaLevelM = DefaultSeaLevelM;
	FTAGeoPoint Origin;
	TArray<float> Ground;
	TArray<float> Water;
	TArray<float> Next;
	double RainInM3 = 0.0;
	double DrainedM3 = 0.0;
	double LostToSeaM3 = 0.0;
	double ElapsedSec = 0.0;
};
