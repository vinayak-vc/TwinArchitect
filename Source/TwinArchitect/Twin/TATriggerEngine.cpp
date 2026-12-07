#include "Twin/TATriggerEngine.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

bool FTATriggerEngine::SetRules(const TArray<FTATriggerRule>& InRules, FString& Error)
{
	if (InRules.Num() > MaxRules)
	{
		Error = FString::Printf(TEXT("Too many rules (%d, the limit is %d)"), InRules.Num(), MaxRules);
		return false;
	}
	TSet<FString> Ids;
	for (const FTATriggerRule& R : InRules)
	{
		if (R.Id.IsEmpty() || R.SensorId.IsEmpty())
		{
			Error = TEXT("Every rule needs an id and a sensor");
			return false;
		}
		if (Ids.Contains(R.Id))
		{
			Error = FString::Printf(TEXT("Two rules share the id '%s'"), *R.Id);
			return false;
		}
		Ids.Add(R.Id);
		if (!FMath::IsFinite(R.Threshold) || !FMath::IsFinite(R.ForMin) || !FMath::IsFinite(R.Hysteresis) || R.ForMin < 0.f || R.Hysteresis < 0.f)
		{
			Error = FString::Printf(TEXT("Rule '%s' has a number that is not valid"), *R.Id);
			return false;
		}
	}
	Rules = InRules;
	Reset();
	return true;
}

void FTATriggerEngine::Reset()
{
	States.Reset();
	States.SetNum(Rules.Num());
	Log.Reset();
	LastTime = -1.f;
}

TArray<FTATriggerEvent> FTATriggerEngine::Step(float TimeMin, const TMap<FString, float>& Values)
{
	TArray<FTATriggerEvent> Events;
	if (!FMath::IsFinite(TimeMin) || TimeMin < LastTime)
	{
		return Events; // time never goes backwards; ignore a bad step
	}
	LastTime = TimeMin;
	for (int32 i = 0; i < Rules.Num(); ++i)
	{
		const FTATriggerRule& Rule = Rules[i];
		FState& State = States[i];
		const float* Value = Values.Find(Rule.SensorId);
		if (!Value || !FMath::IsFinite(*Value))
		{
			continue;
		}
		const bool bCondition = Rule.Comparator == ETATriggerComparator::Above ? (*Value > Rule.Threshold) : (*Value < Rule.Threshold);
		const float Margin = FMath::Abs(Rule.Threshold) * Rule.Hysteresis;
		const bool bClear = Rule.Comparator == ETATriggerComparator::Above ? (*Value <= Rule.Threshold - Margin) : (*Value >= Rule.Threshold + Margin);

		if (!State.bActive)
		{
			if (bCondition)
			{
				if (State.TrueSince < 0.f)
				{
					State.TrueSince = TimeMin;
				}
				if (TimeMin - State.TrueSince >= Rule.ForMin)
				{
					State.bActive = true;
					Events.Add(FTATriggerEvent{ Rule.Id, Rule.Action, TimeMin, *Value, true });
				}
			}
			else
			{
				State.TrueSince = -1.f; // the condition broke before the time was up
			}
		}
		else if (bClear)
		{
			State.bActive = false;
			State.TrueSince = -1.f;
			Events.Add(FTATriggerEvent{ Rule.Id, Rule.Action, TimeMin, *Value, false });
		}
	}
	for (const FTATriggerEvent& E : Events)
	{
		if (Log.Num() < 1000)
		{
			Log.Add(E);
		}
	}
	return Events;
}

bool FTATriggerEngine::IsActive(const FString& RuleId) const
{
	for (int32 i = 0; i < Rules.Num(); ++i)
	{
		if (Rules[i].Id == RuleId)
		{
			return States.IsValidIndex(i) && States[i].bActive;
		}
	}
	return false;
}

bool FTATriggerEngine::ParseRules(const FString& Json, TArray<FTATriggerRule>& Out, FString& Error)
{
	Out.Reset();
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		Error = TEXT("The rules are not valid JSON");
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
	if (!Root->TryGetArrayField(TEXT("rules"), Arr))
	{
		Error = TEXT("\"rules\" must be a list");
		return false;
	}
	for (int32 i = 0; i < Arr->Num(); ++i)
	{
		const TSharedPtr<FJsonObject>* O = nullptr;
		if (!(*Arr)[i]->TryGetObject(O))
		{
			Error = FString::Printf(TEXT("rule %d is not an object"), i);
			return false;
		}
		FTATriggerRule R;
		(*O)->TryGetStringField(TEXT("id"), R.Id);
		(*O)->TryGetStringField(TEXT("name"), R.Name);
		(*O)->TryGetStringField(TEXT("sensor"), R.SensorId);
		(*O)->TryGetStringField(TEXT("action"), R.Action);
		double V = 0.0;
		const bool bAbove = (*O)->TryGetNumberField(TEXT("above"), V);
		if (bAbove)
		{
			R.Comparator = ETATriggerComparator::Above;
			R.Threshold = static_cast<float>(V);
		}
		else if ((*O)->TryGetNumberField(TEXT("below"), V))
		{
			R.Comparator = ETATriggerComparator::Below;
			R.Threshold = static_cast<float>(V);
		}
		else
		{
			Error = FString::Printf(TEXT("rule %d needs \"above\" or \"below\""), i);
			return false;
		}
		if ((*O)->TryGetNumberField(TEXT("forMin"), V)) { R.ForMin = static_cast<float>(FMath::Max(0.0, V)); }
		if ((*O)->TryGetNumberField(TEXT("hysteresis"), V)) { R.Hysteresis = static_cast<float>(FMath::Clamp(V, 0.0, 1.0)); }
		Out.Add(MoveTemp(R));
	}
	FTATriggerEngine Check;
	return Check.SetRules(Out, Error);
}
