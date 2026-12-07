#pragma once

#include "CoreMinimal.h"
#include "Twin/TATwinData.h"

class FTAFloodModel;

/**
 * G3 impact analysis (BT-78): what a flood does to the real buildings, roads and facilities. Pure: a dataset and a flood model in,
 * numbers out. Everything is derived from a SIMULATION, so views must label it "SIMULATION - not an official alert".
 */
enum class ETAFloodClass : uint8
{
	None,
	Minor,
	Moderate,
	Severe
};

struct TWINARCHITECT_API FTAFloodImpact
{
	int32 BuildingsTotal = 0;
	/** Index with ETAFloodClass. */
	int32 BuildingsByClass[4] = { 0, 0, 0, 0 };
	int32 BuildingsAffected = 0;
	float MaxBuildingDepthM = 0.f;
	/** The most flooded buildings (deepest first, at most 10). */
	TArray<FString> WorstBuildingIds;

	double RoadsTotalM = 0.0;
	double RoadsClosedM = 0.0;
	int32 RoadSegmentsClosed = 0;
	TMap<ETATwinRoadClass, double> ClosedByClass;

	int32 FacilitiesTotal = 0;
	TArray<FString> FloodedFacilityIds;
	TArray<FString> FloodedFacilityNames;
};

struct TWINARCHITECT_API FTAImpactAnalysis
{
	/** Depth classes: < 5 cm none, < 30 cm minor, < 1 m moderate, else severe. */
	static ETAFloodClass ClassifyDepth(float DepthM);
	static const TCHAR* ClassLabel(ETAFloodClass Class);
	/** A road edge is closed to traffic from this depth (30 cm: the usual limit for cars). */
	static constexpr float DefaultRoadClosureDepthM = 0.30f;
	/** A facility counts as flooded from this depth at its position. */
	static constexpr float FacilityFloodedDepthM = 0.15f;

	static FTAFloodImpact Analyse(const FTATwinDataset& Data, const FTAFloodModel& Model, float RoadClosureDepthM = DefaultRoadClosureDepthM);
};
