#include "Twin/TASensors.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Geo/TAGeoSubsystem.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

// ---------------------------------------------------------------------------------------------
// Scenario
// ---------------------------------------------------------------------------------------------

float FTAScenario::RainAt(float TimeMin) const
{
	if (Rain.Num() == 0)
	{
		return 0.f;
	}
	if (TimeMin <= Rain[0].TimeMin)
	{
		return Rain[0].MmPerHour;
	}
	for (int32 i = 1; i < Rain.Num(); ++i)
	{
		if (TimeMin <= Rain[i].TimeMin)
		{
			const float Span = Rain[i].TimeMin - Rain[i - 1].TimeMin;
			const float A = Span > 0.f ? (TimeMin - Rain[i - 1].TimeMin) / Span : 1.f;
			return FMath::Lerp(Rain[i - 1].MmPerHour, Rain[i].MmPerHour, A);
		}
	}
	return Rain.Last().MmPerHour;
}

float FTAScenario::TotalRainMm() const
{
	// Integrate the piecewise-linear intensity (mm/h over minutes) with the trapezoid rule on a fine grid.
	double Total = 0.0;
	const float End = FMath::Max(DurationMin, 0.f);
	constexpr float Step = 0.5f;
	for (float T = 0.f; T < End; T += Step)
	{
		const float Dt = FMath::Min(Step, End - T);
		Total += 0.5 * (RainAt(T) + RainAt(T + Dt)) * (Dt / 60.0);
	}
	return static_cast<float>(Total);
}

FTAScenario FTAScenario::ScaledToTotal(float TotalMm) const
{
	FTAScenario Out = *this;
	const float Total = TotalRainMm();
	if (!(Total > KINDA_SMALL_NUMBER) || !FMath::IsFinite(TotalMm) || !(TotalMm > 0.f))
	{
		return Out;
	}
	const float K = TotalMm / Total;
	for (FTARainPoint& P : Out.Rain) { P.MmPerHour = FMath::Min(P.MmPerHour * K, 500.f); } // the flood model accepts up to 500 mm/h
	return Out;
}

bool FTAScenarios::Parse(const FString& Json, FTAScenario& Out, FString& Error)
{
	Out = FTAScenario();
	if (Json.Len() > 100000)
	{
		Error = TEXT("The scenario file is too large");
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		Error = TEXT("The scenario is not valid JSON");
		return false;
	}
	FString Name;
	if (Root->TryGetStringField(TEXT("name"), Name) && !Name.TrimStartAndEnd().IsEmpty())
	{
		Out.Name = Name.Left(60);
	}
	double V = 0.0;
	if (Root->TryGetNumberField(TEXT("seed"), V) && FMath::IsFinite(V)) { Out.Seed = static_cast<int32>(FMath::Clamp(V, 0.0, 1.0e9)); }
	if (Root->TryGetNumberField(TEXT("durationMin"), V) && FMath::IsFinite(V)) { Out.DurationMin = static_cast<float>(FMath::Clamp(V, 1.0, static_cast<double>(FTAScenario::MaxDurationMin))); }
	if (Root->TryGetNumberField(TEXT("drainageMmPerHour"), V) && FMath::IsFinite(V)) { Out.DrainageMmPerHour = static_cast<float>(FMath::Clamp(V, 0.0, 200.0)); }

	const TArray<TSharedPtr<FJsonValue>>* Rain = nullptr;
	if (!Root->TryGetArrayField(TEXT("rain"), Rain) || Rain->Num() == 0)
	{
		Error = TEXT("\"rain\" must be a non-empty list of { tMin, mmPerHour }");
		return false;
	}
	if (Rain->Num() > FTAScenario::MaxRainPoints)
	{
		Error = FString::Printf(TEXT("Too many rain points (%d, the limit is %d)"), Rain->Num(), FTAScenario::MaxRainPoints);
		return false;
	}
	float LastTime = -1.f;
	for (int32 i = 0; i < Rain->Num(); ++i)
	{
		const TSharedPtr<FJsonObject>* P = nullptr;
		double T = 0.0, R = 0.0;
		if (!(*Rain)[i]->TryGetObject(P) || !(*P)->TryGetNumberField(TEXT("tMin"), T) || !(*P)->TryGetNumberField(TEXT("mmPerHour"), R) || !FMath::IsFinite(T) || !FMath::IsFinite(R))
		{
			Error = FString::Printf(TEXT("rain point %d needs numeric tMin and mmPerHour"), i);
			return false;
		}
		if (T < 0.0 || T < LastTime)
		{
			Error = FString::Printf(TEXT("rain point %d: tMin must not go backwards"), i);
			return false;
		}
		LastTime = static_cast<float>(T);
		Out.Rain.Add(FTARainPoint{ static_cast<float>(T), static_cast<float>(FMath::Clamp(R, 0.0, 500.0)) });
	}
	return true;
}

FTAScenario FTAScenarios::MakeDohaFlashFlood()
{
	FTAScenario S;
	S.Name = TEXT("Doha flash flood");
	S.Seed = 7;
	S.DurationMin = 180.f;
	S.DrainageMmPerHour = 12.f;
	S.Rain = { { 0.f, 0.f }, { 20.f, 5.f }, { 35.f, 60.f }, { 70.f, 45.f }, { 110.f, 15.f }, { 150.f, 3.f }, { 180.f, 0.f } };
	return S;
}

// ---------------------------------------------------------------------------------------------
// Sensors
// ---------------------------------------------------------------------------------------------

const TCHAR* FTASensor::GetUnit() const
{
	switch (Type)
	{
	case ETASensorType::RainGauge: return TEXT("mm/h");
	case ETASensorType::WaterLevel: return TEXT("m");
	case ETASensorType::FlowRate: return TEXT("L/s");
	}
	return TEXT("");
}

bool FTASensorRegistry::Add(const FTASensor& Sensor, FString* OutError)
{
	auto Fail = [OutError](const TCHAR* Why)
	{
		if (OutError) { *OutError = Why; }
		return false;
	};
	if (Sensors.Num() >= MaxSensors) { return Fail(TEXT("Too many sensors")); }
	if (Sensor.Id.IsEmpty() || Find(Sensor.Id)) { return Fail(TEXT("A sensor needs a unique id")); }
	if (!UTAGeoSubsystem::IsValidLatLon(Sensor.Point.Lat, Sensor.Point.Lon)) { return Fail(TEXT("The sensor location is not valid")); }
	Sensors.Add(Sensor);
	return true;
}

const FTASensor* FTASensorRegistry::Find(const FString& Id) const
{
	return Sensors.FindByPredicate([&Id](const FTASensor& S) { return S.Id == Id; });
}

FTASensorReading FTASensorRegistry::Sample(const FTASensor& Sensor, const FTAScenario& Scenario, float TimeMin, float FloodDepthM) const
{
	FTASensorReading R;
	R.SensorId = Sensor.Id;
	R.TimeMin = TimeMin;
	R.bSimulated = true;
	const float Rain = Scenario.RainAt(TimeMin);
	switch (Sensor.Type)
	{
	case ETASensorType::RainGauge:
	{
		// A small repeatable wobble (+-5 %): a hash of the seed, the sensor and the whole minute, so a replay is identical.
		const uint32 H = HashCombineFast(HashCombineFast(GetTypeHash(Scenario.Seed), GetTypeHash(Sensor.Id)), GetTypeHash(FMath::FloorToInt(TimeMin)));
		const float Wobble = (static_cast<float>(H % 1000u) / 999.f - 0.5f) * 0.10f;
		R.Value = FMath::Max(0.f, Rain * (1.f + Wobble));
		break;
	}
	case ETASensorType::WaterLevel:
		R.Value = FMath::Max(0.f, FloodDepthM);
		break;
	case ETASensorType::FlowRate:
		R.Value = FMath::Max(0.f, Rain * 3.5f);
		break;
	}
	return R;
}

FTASensorRegistry FTASensorRegistry::MakeDefault(const FTATwinDataset& Data)
{
	FTASensorRegistry Reg;
	double South = Data.Manifest.South, West = Data.Manifest.West, North = Data.Manifest.North, East = Data.Manifest.East;
	if (North > South && East > West)
	{
		const double Lats[3] = { South + (North - South) * 0.25, South + (North - South) * 0.5, South + (North - South) * 0.75 };
		const double Lons[3] = { West + (East - West) * 0.3, West + (East - West) * 0.5, West + (East - West) * 0.7 };
		for (int32 i = 0; i < 3; ++i)
		{
			FTASensor S;
			S.Id = FString::Printf(TEXT("rain_gauge_%d"), i + 1);
			S.Name = FString::Printf(TEXT("Rain gauge %d"), i + 1);
			S.Type = ETASensorType::RainGauge;
			S.Point = FTAGeoPoint{ Lats[i], Lons[i], 0.0 };
			Reg.Add(S);
		}
	}
	for (const FTATwinFacility& F : Data.Facilities)
	{
		if (F.Kind != ETATwinFacilityKind::Hospital && F.Kind != ETATwinFacilityKind::FireStation && F.Kind != ETATwinFacilityKind::PumpingStation)
		{
			continue;
		}
		FTASensor S;
		S.Id = FString::Printf(TEXT("level_%s"), *F.Id);
		S.Name = F.Name.IsEmpty() ? FString(FTATwinData::FacilityKindLabel(F.Kind)) : F.Name;
		S.Type = ETASensorType::WaterLevel;
		S.Point = F.Point;
		Reg.Add(S);
	}
	return Reg;
}
