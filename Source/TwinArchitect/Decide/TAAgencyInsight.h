#pragma once

#include "CoreMinimal.h"
#include "Twin/TASimDriver.h"

/**
 * G3 agency insight generator (BT-84): one flood run becomes one tailored brief per authority, driven by Content/Data/Twin/agencies.json.
 * Pure (no world, no widgets). Every brief carries "SIMULATION - not an official alert": the figures are simulated, the agencies are real,
 * and nothing is sent to any agency endpoint (BT-89 only writes files and posts text to the app's own mailbox).
 */
enum class ETABriefSeverity : uint8
{
	Normal,
	Medium,
	High,
	Critical
};

struct TWINARCHITECT_API FTAKpiBinding
{
	FString Key;
	FString Caption;
	/** "int", "m1" (one decimal, metres), "ha0", "ratio" (a/b is already in the text), "state", "sec0". */
	FString Format;
};

struct TWINARCHITECT_API FTASeverityRule
{
	FString Key;
	/** ">", ">=", "<", "<=", "==". */
	FString Op;
	double Value = 0.0;
	ETABriefSeverity Level = ETABriefSeverity::Normal;
};

struct TWINARCHITECT_API FTAAgencyDef
{
	FString Id;
	FString DisplayName;
	FString ShortName;
	FString Action;
	bool bDraft = false;
	bool bEnabled = true;
	TArray<FTAKpiBinding> Kpis;
	TArray<FTASeverityRule> SeverityRules;
	TArray<FString> FacilityTypes;
	/** e.g. "tallest_exposed:8", "closed_links_by_class", "facilities", "breached_gauges", "lowest_ponding:10". */
	TArray<FString> Lists;
};

struct TWINARCHITECT_API FTABriefKpi
{
	FString Caption;
	FString ValueText;
	double Value = 0.0;
};

struct TWINARCHITECT_API FTABriefEntity
{
	FString Kind;
	FString Id;
	FString Label;
	FString Sub;
	double DepthM = 0.0;
	/** Where it is (facilities, sensors, ponding), so a dashboard row can fly there. */
	bool bHasPoint = false;
	double Lat = 0.0;
	double Lon = 0.0;
};

struct TWINARCHITECT_API FTAAgencyBrief
{
	FString AgencyId;
	FString AgencyName;
	bool bDraftAgency = false;
	ETABriefSeverity Severity = ETABriefSeverity::Normal;
	FString Action;
	TArray<FTABriefKpi> Kpis;
	TMap<FString, TArray<FTABriefEntity>> Lists;
	FString RunId;
	FString RunLabel;
	FDateTime CreatedUtc;
	bool bSimulation = true;

	static FString SimulationLabel() { return TEXT("SIMULATION - not an official alert"); }
	static const TCHAR* SeverityLabel(ETABriefSeverity S);
};

/** A flooded building with what the briefs need. */
struct TWINARCHITECT_API FTAExposedBuilding
{
	FString Id;
	FString Name;
	int32 Levels = 0;
	float HeightM = 0.f;
	bool bHeightEstimated = false;
	float DepthM = 0.f;
};

/** Everything the generator reads, once per run (a thin view, nothing copied but the snapshot). */
struct TWINARCHITECT_API FTAAgencyContext
{
	FTASimSnapshot Snapshot;
	const FTATwinDataset* Data = nullptr;
	const FTAFloodModel* Model = nullptr;
	const FTARoadGraph* Graph = nullptr;
	const TSet<int32>* Closed = nullptr;
	const FTASensorRegistry* Sensors = nullptr;
	/** How many agencies the briefs were sent to (0 until disseminated). */
	int32 AgenciesNotified = 0;
};

/** Numbers derived once from a context (the KPI catalogue and the lists read these). */
struct TWINARCHITECT_API FTAAgencyFacts
{
	TArray<FTAExposedBuilding> Exposed;
	int32 BuildingsGt15 = 0;
	int32 HighRiseHit = 0;
	int32 SensorsTotal = 0;
	int32 SensorsBreached = 0;
	TArray<FString> BreachedSensorNames;
	/** Every sensor with its simulated state (Id is the real sensor id). */
	TArray<FTABriefEntity> SensorEntities;
	TMap<ETATwinRoadClass, int32> ClosedByClass;
	int32 MajorClosed = 0;
	int32 LocalClosed = 0;
	/** "Open", "Closed" or "No data" (no road named Corniche in the data). */
	FString CornicheState;
	int32 FacilitiesAffected = 0;
	/** Deepest ground cells (lat, lon, depth), deepest first, at most 20. */
	TArray<FTABriefEntity> Ponding;

	static constexpr float BreachWaterLevelM = 0.30f;
	static constexpr float BreachRainMmPerHour = 30.f;
	static constexpr int32 HighRiseLevels = 15;
	static constexpr float DeepM = 1.5f;
};

struct TWINARCHITECT_API FTAAgencyInsights
{
	static bool LoadDefs(const FString& JsonText, TArray<FTAAgencyDef>& Out, FString& OutError);
	static bool LoadDefsFile(const FString& Path, TArray<FTAAgencyDef>& Out, FString& OutError);
	static FString GetDefaultDefsPath();

	static FTAAgencyFacts ComputeFacts(const FTAAgencyContext& Ctx);
	static bool IsKnownKpiKey(const FString& Key);
	static bool ResolveKpi(const FString& Key, const FString& Format, const FTAAgencyContext& Ctx, const FTAAgencyFacts& Facts, double& OutValue, FString& OutText);
	static ETABriefSeverity EvaluateSeverity(const FTAAgencyDef& Def, const FTAAgencyContext& Ctx, const FTAAgencyFacts& Facts);
	static TArray<FTAAgencyBrief> Generate(const TArray<FTAAgencyDef>& Defs, const FTAAgencyContext& Ctx, const FString& RunId, const FString& RunLabel);
};
