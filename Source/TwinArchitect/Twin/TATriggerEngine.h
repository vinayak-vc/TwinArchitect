#pragma once

#include "CoreMinimal.h"

/**
 * G3 no-code trigger engine (BT-72): rules of the form  WHEN <sensor> is above/below <threshold> FOR <n minutes> THEN <action>.
 * Pure and deterministic: feed it the readings of each step and it says which rules fired or cleared.
 *
 * A rule fires once, after its condition has held continuously for ForMin minutes, and stays active until the value moves back past the
 * threshold by the hysteresis margin (so a value hovering at the threshold does not flicker). Actions are plain text for the views
 * ("alert", "close roads", "notify Civil Defense"); the engine never sends anything anywhere.
 */
enum class ETATriggerComparator : uint8
{
	Above,
	Below
};

struct TWINARCHITECT_API FTATriggerRule
{
	FString Id;
	FString Name;
	FString SensorId;
	ETATriggerComparator Comparator = ETATriggerComparator::Above;
	float Threshold = 0.f;
	/** The condition has to hold this long (minutes) before the rule fires. 0 = at once. */
	float ForMin = 0.f;
	/** Clear margin as a fraction of |Threshold| (0.1 = 10 %). */
	float Hysteresis = 0.1f;
	FString Action;
};

struct TWINARCHITECT_API FTATriggerEvent
{
	FString RuleId;
	FString Action;
	float TimeMin = 0.f;
	float Value = 0.f;
	/** True = the rule fired, false = it cleared. */
	bool bFired = true;
};

class TWINARCHITECT_API FTATriggerEngine
{
public:
	static constexpr int32 MaxRules = 100;

	/** False (Error says why) for a duplicate / empty id, an empty sensor, a non-finite number, or too many rules. */
	bool SetRules(const TArray<FTATriggerRule>& InRules, FString& Error);
	const TArray<FTATriggerRule>& GetRules() const { return Rules; }

	/** Forgets all state (nothing active, no timers). */
	void Reset();

	/**
	 * One step: Values = the latest reading per sensor id at TimeMin (minutes, must not go backwards). A sensor with no value this
	 * step leaves its rules unchanged. Returns the rules that fired or cleared now.
	 */
	TArray<FTATriggerEvent> Step(float TimeMin, const TMap<FString, float>& Values);

	bool IsActive(const FString& RuleId) const;
	/** Every event so far, in order (capped at 1000). */
	const TArray<FTATriggerEvent>& GetLog() const { return Log; }

	/** Parses {"rules":[{id,name,sensor,above|below,forMin,hysteresis,action}]}. */
	static bool ParseRules(const FString& Json, TArray<FTATriggerRule>& Out, FString& Error);

private:
	struct FState
	{
		bool bActive = false;
		/** Time the condition became true (-1 = it is not true). */
		float TrueSince = -1.f;
	};
	TArray<FTATriggerRule> Rules;
	TArray<FState> States;
	TArray<FTATriggerEvent> Log;
	float LastTime = -1.f;
};
