#pragma once

#include "CoreMinimal.h"
#include "Twin/TASensors.h"
#include "Twin/TATwinData.h"
#include "Twin/TAFloodModel.h"
#include "Twin/TAImpactAnalysis.h"
#include "Twin/TARoadGraph.h"

/**
 * G3 simulation driver (BT-80, BT-78, BT-79): the clock and the bookkeeping around the pure cores. A dataset, a terrain grid and a
 * scenario go in; each Advance() moves the storm forward, and a snapshot of the flood, its impact and the rerouting comes out.
 * Pure (no world, no widgets): the world service (UTATwinSimService) only feeds it real time and draws what it reports.
 *
 * Everything it reports is a SIMULATION. Views must label it "SIMULATION - not an official alert".
 */
struct TWINARCHITECT_API FTASimTerrain
{
	int32 Nx = 0;
	int32 Ny = 0;
	float CellM = 40.f;
	FTAGeoPoint Origin;
	TArray<float> Ground;
	/** How many cells got a real elevation (the rest are estimated). */
	int32 RealCells = 0;
	bool bEstimated = true;

	/** Cells for an area: the cell size grows until the grid has at most MaxCells cells (never below 20 m). */
	static bool Plan(const FTATwinManifest& Area, int32 MaxCells, int32& OutNx, int32& OutNy, float& OutCellM, FTAGeoPoint& OutOrigin);

	/** Fills Ground from AltFn (lat, lon -> metres; false = unknown). Real heights are shifted so the lowest known cell is sea level (0). */
	bool Build(const FTATwinManifest& Area, int32 MaxCells, TFunctionRef<bool(double, double, double&)> AltFn, FString& Error);

	/** A plain estimate used where no elevation is known: a gentle slope up from the east (the Gulf). Labelled "estimated". */
	static float EstimatedGround(const FTATwinManifest& Area, double Lat, double Lon);

	/** Lat/lon of a cell centre. */
	FTAGeoPoint CellCentre(int32 X, int32 Y) const;
};

/** Pure helpers for showing the water smoothly between two simulated minutes (BT-77). */
struct TWINARCHITECT_API FTAFloodInterp
{
	/** Linear blend of two depths, Alpha clamped 0..1. */
	static float Lerp(float Prev, float Cur, float Alpha) { return FMath::Lerp(Prev, Cur, FMath::Clamp(FMath::IsFinite(Alpha) ? Alpha : 1.f, 0.f, 1.f)); }
	/** Water shallower than this is not drawn (a film of water, not a flood). */
	static constexpr float HideBelowM = 0.05f;
	static bool IsVisible(float DepthM) { return DepthM >= HideBelowM; }
};

/** Waits until a value has stopped changing for Delay seconds, then fires once (the rainfall slider re-runs the model 300 ms after you let go). */
struct TWINARCHITECT_API FTADebounce
{
	static constexpr float DefaultDelaySec = 0.3f;
	/** (Re)starts the wait with this value. */
	void Request(float Value) { PendingValue = Value; Waited = 0.f; bPending = true; }
	/** Advances the wait; true exactly once when the delay has passed (OutValue is the last requested value). */
	bool Poll(float DeltaSec, float& OutValue, float Delay = DefaultDelaySec)
	{
		if (!bPending) { return false; }
		Waited += DeltaSec;
		if (Waited < Delay) { return false; }
		bPending = false;
		OutValue = PendingValue;
		return true;
	}
	void Cancel() { bPending = false; }
	bool IsPending() const { return bPending; }
private:
	float PendingValue = 0.f;
	float Waited = 0.f;
	bool bPending = false;
};

struct TWINARCHITECT_API FTASimSnapshot
{
	float TimeMin = 0.f;
	float DurationMin = 0.f;
	float RainMmPerHour = 0.f;
	float MaxDepthM = 0.f;
	/** Land under more than 5 cm of water, hectares. */
	float WetAreaHa = 0.f;
	FTAFloodImpact Impact;
	int32 ClosedLinks = 0;
	FTARerouteStats Reroutes;
	bool bFinished = false;
	bool bTerrainEstimated = true;
	/** "Open", "Closed" or "No data" (no road named Corniche in the data). */
	FString CornicheState = TEXT("No data");
};

class TWINARCHITECT_API FTASimDriver
{
public:
	/** Minutes of storm simulated per call to the flood model (the model sub-steps itself every 5 s). */
	static constexpr float ChunkMin = 1.f;
	static constexpr float MinSpeed = 1.f;
	static constexpr float MaxSpeed = 60.f;
	static constexpr int32 ReroutePairs = 80;
	static constexpr int32 RerouteSeed = 7;
	/** While playing, the heavy numbers (impact, closed roads) are refreshed at most this often (seconds of real time): 5 times a second. */
	static constexpr float MinRefreshSec = 0.2f;
	/** Detours and trip statistics are recomputed when the closed roads change by at least this share (and at least 10 links), and at the end. */
	static constexpr float DetourRecomputeShare = 0.05f;

	/** Takes the data and terrain and builds the road graph. False (Error says why) when the terrain is not usable. */
	bool Setup(TSharedPtr<const FTATwinDataset> InData, const FTASimTerrain& InTerrain, const FTAScenario& InScenario, FString& Error);
	bool IsReady() const { return Data.IsValid() && Model.IsReady(); }

	/** Back to minute 0 with no water; stops playing. */
	void Restart();
	void Play() { if (IsReady()) { bPlaying = !Snapshot.bFinished; } }
	void Pause() { bPlaying = false; }
	bool IsPlaying() const { return bPlaying; }
	/** Storm minutes per real second, clamped to MinSpeed..MaxSpeed. */
	void SetSpeed(float MinPerSec) { SpeedMinPerSec = FMath::Clamp(FMath::IsFinite(MinPerSec) ? MinPerSec : 6.f, MinSpeed, MaxSpeed); }
	float GetSpeed() const { return SpeedMinPerSec; }

	/** Moves the clock by real seconds while playing (whole chunks). True when the storm advanced. */
	bool Advance(float RealDtSec);
	/** Total rainfall of the storm now in mm, and of the data's own storm. */
	float GetRainfallTotalMm() const { return Scenario.TotalRainMm(); }
	float GetBaseRainfallTotalMm() const { return BaseScenario.TotalRainMm(); }
	/** The slider's chip: current total / base total ("x1.00"). */
	float GetRainMultiplier() const { const float B = BaseScenario.TotalRainMm(); return B > KINDA_SMALL_NUMBER ? Scenario.TotalRainMm() / B : 1.f; }
	static constexpr float MinRainfallMm = 25.f;
	static constexpr float MaxRainfallMm = 300.f;
	/** Re-runs the storm with this much total rain (clamped to 25..300 mm): back to minute 0, stopped, no water. */
	void SetRainfallTotal(float TotalMm);
	/** The depth to draw at a cell: between the previous minute and the current one while the storm plays, so the water spreads smoothly. */
	float GetShownDepth(int32 X, int32 Y) const;
	/** Jumps to a storm time (re-simulates from 0 when asked to go back). */
	void SeekTo(float TimeMin);

	const FTASimSnapshot& GetSnapshot() const { return Snapshot; }
	const FTAFloodModel& GetModel() const { return Model; }
	const FTARoadGraph& GetGraph() const { return Graph; }
	const FTAScenario& GetScenario() const { return Scenario; }
	const FTASensorRegistry& GetSensors() const { return Sensors; }
	const TSet<int32>& GetClosedLinks() const { return Closed; }
	const FTATwinDataset* GetData() const { return Data.Get(); }
	const FTASimTerrain& GetTerrain() const { return Terrain; }

	/** Trips that have to detour right now (re-sampled when the closures change). */
	const TArray<FTADetour>& GetDetours() const { return Detours; }
	/** Bumps whenever the closed links or the detours changed (views redraw on it). */
	uint32 GetRoadRevision() const { return RoadRevision; }

private:
	void StepChunk();
	/** bForce: also recompute detours and trip statistics now (seeks, restarts, the end of the storm). */
	void Refresh(bool bForce = true);

	TSharedPtr<const FTATwinDataset> Data;
	FTASimTerrain Terrain;
	FTAScenario Scenario;
	FTAScenario BaseScenario;
	TArray<float> PrevWater;
	bool bHasPrev = false;
	bool bCornicheExists = false;
	FTAFloodModel Model;
	FTARoadGraph Graph;
	FTASensorRegistry Sensors;
	FTASimSnapshot Snapshot;
	TSet<int32> Closed;
	TArray<FTADetour> Detours;
	uint32 RoadRevision = 0;
	bool bPlaying = false;
	float SpeedMinPerSec = 6.f;
	float Carry = 0.f;
	float RefreshAccum = 0.f;
	bool bDirty = false;
	int32 DetourBaseCount = -1;
};
