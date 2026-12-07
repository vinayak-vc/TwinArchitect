#pragma once

#include "CoreMinimal.h"
#include "Core/TAProjectTypes.h"
#include "Twin/TATwinData.h"

/**
 * G3 sensors and scenarios (BT-69, BT-82): a deterministic rain scenario and simulated sensors fed from it. Every reading is
 * SIMULATED and says so (bSimulated): the owner decided that live sensor values are the one thing we do not have real data for.
 */
struct TWINARCHITECT_API FTARainPoint
{
	float TimeMin = 0.f;
	float MmPerHour = 0.f;
};

struct TWINARCHITECT_API FTAScenario
{
	static constexpr int32 MaxRainPoints = 200;
	static constexpr float MaxDurationMin = 24.f * 60.f;

	FString Name = TEXT("Scenario");
	int32 Seed = 1;
	float DurationMin = 180.f;
	TArray<FTARainPoint> Rain;
	float DrainageMmPerHour = 12.f;

	/** Rain intensity at a time (piecewise linear between the points; before the first = the first; after the last = the last). */
	float RainAt(float TimeMin) const;
	/** Total rain that falls over the whole scenario, mm. */
	float TotalRainMm() const;
	/** The same storm with every rain rate scaled so the total is TotalMm (the shape stays). Unchanged when this scenario has no rain or TotalMm is not positive. */
	FTAScenario ScaledToTotal(float TotalMm) const;
};

struct TWINARCHITECT_API FTAScenarios
{
	static bool Parse(const FString& Json, FTAScenario& Out, FString& Error);
	/** The built-in "Doha flash flood": a 3 hour storm with a 60 mm/h peak. */
	static FTAScenario MakeDohaFlashFlood();
};

enum class ETASensorType : uint8
{
	RainGauge,
	WaterLevel,
	FlowRate
};

struct TWINARCHITECT_API FTASensor
{
	FString Id;
	FString Name;
	ETASensorType Type = ETASensorType::RainGauge;
	FTAGeoPoint Point;
	/** Always true today: there are no live feeds. */
	bool bSimulated = true;

	const TCHAR* GetUnit() const;
};

struct TWINARCHITECT_API FTASensorReading
{
	FString SensorId;
	float TimeMin = 0.f;
	float Value = 0.f;
	bool bSimulated = true;
};

class TWINARCHITECT_API FTASensorRegistry
{
public:
	static constexpr int32 MaxSensors = 500;

	void Clear() { Sensors.Reset(); }
	/** False for a duplicate id, an invalid location or when full. */
	bool Add(const FTASensor& Sensor, FString* OutError = nullptr);
	const TArray<FTASensor>& GetSensors() const { return Sensors; }
	const FTASensor* Find(const FString& Id) const;

	/**
	 * A simulated reading. RainGauge: the scenario's intensity with a small deterministic wobble (seeded by the sensor and the
	 * minute). WaterLevel: the flood depth at the sensor (metres, given). FlowRate: grows with the rain (L/s).
	 */
	FTASensorReading Sample(const FTASensor& Sensor, const FTAScenario& Scenario, float TimeMin, float FloodDepthM) const;

	/**
	 * A default set for a dataset: 3 rain gauges across the area, a water-level sensor at every hospital, fire station and
	 * pumping station (real positions, simulated values). Capped at MaxSensors.
	 */
	static FTASensorRegistry MakeDefault(const FTATwinDataset& Data);

private:
	TArray<FTASensor> Sensors;
};
