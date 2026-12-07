#pragma once

#include "CoreMinimal.h"
#include "Rules/TARuleTypes.h"

/**
 * G2-01 (BT-96): the pure part of the rule engine. No UObjects, no clock, no data of its own: tests feed it a fake data source
 * and fake times.
 */

/** One reading of a sensor or feed. */
struct TWINARCHITECT_API FTARuleSourceSample
{
	double Value = 0.0;
	FDateTime Time;
	bool bValid = false;
};

/** What the evaluator needs from the live data (sensors, SYN feeds), abstracted so tests can fake it. */
class TWINARCHITECT_API ITARuleDataSource
{
public:
	virtual ~ITARuleDataSource() = default;
	virtual bool GetLatest(const FString& SourceId, FTARuleSourceSample& Out) const = 0;
	/** The lowest value in the last Window (RiseInWindow). A window longer than the history uses the history that exists. */
	virtual bool GetMinInWindow(const FString& SourceId, FTimespan Window, double& OutMin) const = 0;
	virtual FString GetDisplayName(const FString& SourceId) const = 0;
	virtual bool HasSource(const FString& SourceId) const = 0;
	/** The source's unit when the rule did not carry one. */
	virtual FString GetUnit(const FString& SourceId) const { return FString(); }
	/** True for a synthetic (SYN) feed. */
	virtual bool IsSynthetic(const FString& SourceId) const { return false; }
};

/** The "meter" of a trigger (G3-09): how close the source is to firing. */
struct TWINARCHITECT_API FTATriggerProgress
{
	double Current = 0.0;
	double Threshold = 0.0;
	double Fraction01 = 0.0;
	bool bBreached = false;
	/** "18.4 / 18 cm" or "+13 cm / 30 min". Empty when there is no sample. */
	FString Text;
};

enum class ETATriggerEdge : uint8 { None, Fired };

struct TWINARCHITECT_API FTATriggerState
{
	bool bWasAbove = false;
	bool bInitialised = false;
	FDateTime LastFireUtc;
	/** Schedules: the time of the previous check (EveryNMinutes: of the last run). */
	FDateTime LastScheduleUtc;
};

struct TWINARCHITECT_API FTARuleEvaluator
{
	/** Equal is NOT above. Operators that need no second value ignore B. RiseInWindow is not a plain comparison (false). */
	static bool Compare(ETARuleOperator Op, double Value, double A, double B);

	/** Hysteresis margin of a threshold: 2 % of |T|, at least 0.01 units. */
	static double Hysteresis(double Threshold);

	/**
	 * Edge-triggered: a level operator fires on ENTERING the true state; the first sample only initialises (never fires); to re-arm the
	 * value has to go back past the threshold by the hysteresis margin; Crosses fires in both directions.
	 */
	static ETATriggerEdge EvaluateThreshold(const FTARuleTrigger& Trigger, const ITARuleDataSource& Data, FTATriggerState& InOut);

	/** NowLocal is the project's local time. A clock that jumps backwards re-baselines without firing. */
	static ETATriggerEdge EvaluateSchedule(const FTARuleTrigger& Trigger, const FDateTime& NowLocal, FTATriggerState& InOut);

	/** Any = OR, All = AND; OutExplain gets one line per condition ("Tide gauge 2.1 m > 1.8 m" / "Tide gauge 1.2 m <= 1.8 m"). Empty group = pass. */
	static bool EvaluateConditions(const FTAConditionGroup& Group, const ITARuleDataSource& Data, TArray<FString>& OutExplain);

	static FTATriggerProgress GetProgress(const FTARuleTrigger& Trigger, const ITARuleDataSource& Data);

	static bool IsInCooldown(const FTAUseCaseDef& UseCase, const FTATriggerState& State, const FDateTime& NowUtc, int32& OutMinutesLeft);

	/** "HH:MM" -> minutes after midnight; false for anything else. */
	static bool ParseDailyAt(const FString& Text, int32& OutMinutes);

	/** Short operator words for log lines: "rose above", "fell below", ... */
	static FString DescribeOperator(ETARuleOperator Op);
};
