#pragma once

#include "CoreMinimal.h"
#include "Rules/TARuleEvaluator.h"

/**
 * G2-10 (BT-105): the data feeds the urban blueprints read, and a history-keeping data source for the rule engine.
 *
 * Every feed here is SYNTHETIC (flagged SYN): a realistic baseline with deterministic noise at a REAL place. Real values need a
 * real integration (owner decision 2026-12-04: weather forecast and the other feeds are simulated for now). Sensor classes carry
 * Brick Schema ids where one exists.
 */
struct TWINARCHITECT_API FTAFeedDef
{
	FString Id;
	FString Name;
	/** Brick Schema class (CURIE) where one exists, e.g. "brick:Water_Level_Sensor"; empty otherwise. */
	FString BrickClass;
	FString Unit;
	double Baseline = 0.0;
	/** Peak noise around the baseline (same unit). */
	double Noise = 0.0;
	/** Daily swing (same unit), a smooth 24 h cycle peaking at PeakHour. */
	double DailyAmplitude = 0.0;
	double PeakHour = 15.0;
	/** Always true in v1. */
	bool bSynthetic = true;
	/** A real place (West Bay, Doha), synthetic value. */
	double Lat = 0.0;
	double Lon = 0.0;
	FString DistrictId;
	/** A 0/1 flag feed (incident active, peak window). */
	bool bFlag = false;
};

struct TWINARCHITECT_API FTAFeeds
{
	/** The synthetic feeds all 7 blueprints need (water level, tide, forecast, traffic, energy, air, wind, crowd, flow, bins, flags). */
	static const TArray<FTAFeedDef>& GetDefaults();
	static const FTAFeedDef* Find(const FString& Id);

	/** The deterministic value of a feed at a time (UTC + local offset decides the daily cycle). Same inputs, same output. */
	static double ValueAt(const FTAFeedDef& Def, const FDateTime& LocalTime, int32 Seed = 1);
};

/**
 * A rolling history of samples per source (180 minutes) that implements ITARuleDataSource, so the engine can evaluate
 * RiseInWindow. Feed it with Record(); a source never recorded is "offline" (no sample), a source in the definitions is "known".
 */
class TWINARCHITECT_API FTAFeedHistory : public ITARuleDataSource
{
public:
	static constexpr double HistoryMinutes = 180.0;
	static constexpr int32 MaxSamplesPerSource = 4000;

	void SetDefinitions(const TArray<FTAFeedDef>& InDefs);
	/** Adds a source that is not a built-in feed (a G3 sensor), so Validate / "source does not exist" know it. */
	void AddSource(const FString& Id, const FString& Name, const FString& Unit, bool bSynthetic);
	void RemoveSource(const FString& Id);
	void Record(const FString& Id, const FDateTime& Time, double Value);
	/** A source that stops answering: GetLatest reports no sample. */
	void SetOnline(const FString& Id, bool bOnline);
	void ClearHistory();

	// ITARuleDataSource
	bool GetLatest(const FString& SourceId, FTARuleSourceSample& Out) const override;
	bool GetMinInWindow(const FString& SourceId, FTimespan Window, double& OutMin) const override;
	FString GetDisplayName(const FString& SourceId) const override;
	bool HasSource(const FString& SourceId) const override;
	FString GetUnit(const FString& SourceId) const override;
	bool IsSynthetic(const FString& SourceId) const override;

	/** Fraction of the last Window (default the whole history) in which the source had a sample at least every 2 minutes: "sensor uptime". */
	double GetOnlineRatio(const FString& SourceId) const;

private:
	struct FSource
	{
		FString Name;
		FString Unit;
		bool bSynthetic = true;
		bool bOnline = true;
		TArray<TPair<FDateTime, double>> Samples;
	};
	TMap<FString, FSource> Sources;
};
