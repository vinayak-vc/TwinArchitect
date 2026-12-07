#pragma once

#include "CoreMinimal.h"
#include "Twin/TASensors.h"
#include "Twin/TATwinData.h"

/**
 * The flood use-case wizard (BT-70, BT-71, BT-73): the pure parts. Five showcase sensors with SIMULATED live values, the watch meter that
 * answers "did the water rise 18 cm in 30 minutes?", the step flow with its gating, and its small saved state.
 * Every value here is simulated (there is no real sensor feed); the views say so.
 */
enum class ETAFlowStep : uint8
{
	Build,
	ViewSensors,
	Configure,
	Simulate,
	Decide
};

/** A sensor of the wizard's showcase set. */
struct TWINARCHITECT_API FTAWizardSensor
{
	FString Id;
	FString Name;
	ETASensorType Type = ETASensorType::RainGauge;
	FTAGeoPoint Point;
	FLinearColor Colour = FLinearColor::White;
	FString Unit;
	/** "water level at the Corniche gauge": used in the Configure text. */
	FString ObjectivePhrase;
	/** A fixed offset (cm) so the water-level sensors do not read exactly alike. */
	float BiasCm = 0.f;
};

struct TWINARCHITECT_API FTALiveFeed
{
	static constexpr int32 ShowcaseCount = 5;
	/** The wizard's live clock starts here (storm minute): calm, before the rain begins. */
	static constexpr float StartMinute = 8.f;

	/** Two rain gauges and the first three water-level sensors (by id) of the registry: five, fewer when the registry has fewer. */
	static TArray<FTAWizardSensor> PickShowcase(const FTASensorRegistry& Registry);
	static FLinearColor ColourFor(ETASensorType Type);
	/**
	 * Simulated water level at a storm minute (cm): a dry-weather base plus 0.9 cm per mm of rain that fell in the last hour, so the level
	 * rises fast in a cloudburst. Deterministic. Returns the base for negative times.
	 */
	static float WaterLevelCm(const FTAScenario& Scenario, float TimeMin, float BiasCm);
	/** The sensor's simulated value in its own unit as text-ready numbers: rain mm/h, level cm, flow L/s. */
	static float Value(const FTAWizardSensor& Sensor, const FTAScenario& Scenario, float TimeMin);
	static FString FormatValue(const FTAWizardSensor& Sensor, float Value);
};

enum class ETAWatchState : uint8
{
	/** No watched water-level sensor is on. */
	Disarmed,
	Watching,
	Breached
};

/** "Rise of at least ThresholdCm within WindowMin minutes", latched once reached (until Reset). */
class TWINARCHITECT_API FTAWatchMeter
{
public:
	static constexpr float DefaultThresholdCm = 18.f;
	static constexpr float DefaultWindowMin = 30.f;

	/** False (OutError says why) for a threshold <= 0 or a window outside 1..180; nothing changes then. */
	bool SetThreshold(float ThresholdCm, float WindowMin, FString* OutError = nullptr);
	float GetThreshold() const { return Threshold; }
	float GetWindow() const { return Window; }

	/** Armed = a watched sensor is on. Disarming clears the readings. */
	void SetArmed(bool bArmed);
	bool IsArmed() const { return bArmed; }
	/** Clears the readings and the latch (the threshold stays). */
	void Reset();
	/** Adds a reading (TimeMin must not go backwards; older ones are ignored). */
	void Feed(float TimeMin, float ValueCm);

	/** The largest rise (cm) between the lowest reading in the window and the latest one. 0 with fewer than two readings. */
	float GetRiseCm() const;
	/** GetRiseCm / threshold, clamped 0..1. */
	float GetFraction() const;
	ETAWatchState GetState() const;

	static FString FormatThreshold(float ThresholdCm, float WindowMin);
	/** "+13 cm / 30 min": one decimal below 10, whole numbers above. */
	static FString FormatProgress(float RiseCm, float WindowMin);
	static FString StatusText(ETAWatchState State);

private:
	struct FSample { float TimeMin; float ValueCm; };
	TArray<FSample> Samples;
	float Threshold = DefaultThresholdCm;
	float Window = DefaultWindowMin;
	bool bArmed = false;
	bool bBreached = false;
};

/** Which step the wizard is on, what lets it move on, and what is saved. */
struct TWINARCHITECT_API FTAUseCaseFlow
{
	ETAFlowStep Step = ETAFlowStep::Build;
	/** Indices (into the showcase list) of the sensors switched on. */
	TSet<int32> EnabledSensors;
	/** Which switched-on sensor the trigger watches (an index into the showcase list; INDEX_NONE = the first water-level one that is on). */
	int32 WatchedSensor = INDEX_NONE;
	float ThresholdCm = FTAWatchMeter::DefaultThresholdCm;
	float WindowMin = FTAWatchMeter::DefaultWindowMin;
	bool bBreached = false;

	/** Can the wizard leave the current step? Build: always. View sensors: at least one sensor on. Configure: the trigger breached. */
	bool CanAdvance() const;
	/** Moves to the next step when allowed; false when it is not. */
	bool Advance();
	void Back();
	void GoTo(ETAFlowStep NewStep);

	static const TCHAR* StepTitle(ETAFlowStep S);
	static const TCHAR* StepText(ETAFlowStep S);
	static const TCHAR* CtaLabel(ETAFlowStep S);
	/** "IOT SENSORS 2/5" */
	FString CounterText(int32 Total) const;

	// ---- Saved state (a small file per project, so the project format stays as it is) ----
	FString ToJson(const FString& ProjectId) const;
	static bool FromJson(const FString& Json, FString& OutProjectId, FTAUseCaseFlow& Out);
	static FString GetStateDir();
	static FString GetStatePath(const FString& ProjectId);
	bool Save(const FString& ProjectId, const FString& Dir = FString()) const;
	static bool Load(const FString& ProjectId, FTAUseCaseFlow& Out, const FString& Dir = FString());
	/** Marks a project as a flood use-case project (a fresh flow at Build). */
	static bool MarkProject(const FString& ProjectId, const FString& Dir = FString());
	static bool HasUseCase(const FString& ProjectId, const FString& Dir = FString());
};
