#include "Rules/TARuleEvaluator.h"

namespace TARuleEvalPrivate
{
	static FString Num(double V)
	{
		// 18 -> "18", 18.4 -> "18.4", 0.125 -> "0.13": at most 2 decimals, no trailing zeros.
		FString S = FString::Printf(TEXT("%.2f"), V);
		while (S.EndsWith(TEXT("0")) && S.Contains(TEXT("."))) { S.LeftChopInline(1); }
		if (S.EndsWith(TEXT("."))) { S.LeftChopInline(1); }
		return S;
	}

	static FString WithUnit(double V, const FString& Unit)
	{
		return Unit.IsEmpty() ? Num(V) : Num(V) + TEXT(" ") + Unit;
	}
}

bool FTARuleEvaluator::Compare(ETARuleOperator Op, double Value, double A, double B)
{
	if (!FMath::IsFinite(Value) || !FMath::IsFinite(A))
	{
		return false;
	}
	switch (Op)
	{
	case ETARuleOperator::RisesAbove:
	case ETARuleOperator::IsAbove:
	case ETARuleOperator::Crosses:
		return Value > A;
	case ETARuleOperator::FallsBelow:
	case ETARuleOperator::IsBelow:
		return Value < A;
	case ETARuleOperator::Equals:
		return FMath::Abs(Value - A) <= FMath::Max(1.0e-9, 1.0e-6 * FMath::Abs(A));
	case ETARuleOperator::Between:
		return Value >= FMath::Min(A, B) && Value <= FMath::Max(A, B);
	case ETARuleOperator::RiseInWindow:
	default:
		return false;
	}
}

double FTARuleEvaluator::Hysteresis(double Threshold)
{
	return FMath::Max(0.01, 0.02 * FMath::Abs(Threshold));
}

FString FTARuleEvaluator::DescribeOperator(ETARuleOperator Op)
{
	switch (Op)
	{
	case ETARuleOperator::RisesAbove: return TEXT("rose above");
	case ETARuleOperator::FallsBelow: return TEXT("fell below");
	case ETARuleOperator::Crosses: return TEXT("crossed");
	case ETARuleOperator::IsAbove: return TEXT("is above");
	case ETARuleOperator::IsBelow: return TEXT("is below");
	case ETARuleOperator::Equals: return TEXT("equals");
	case ETARuleOperator::Between: return TEXT("is between");
	case ETARuleOperator::RiseInWindow: return TEXT("rose within the window by");
	}
	return TEXT("");
}

ETATriggerEdge FTARuleEvaluator::EvaluateThreshold(const FTARuleTrigger& T, const ITARuleDataSource& Data, FTATriggerState& S)
{
	FTARuleSourceSample Sample;
	if (!Data.GetLatest(T.SourceId, Sample) || !Sample.bValid || !FMath::IsFinite(Sample.Value))
	{
		return ETATriggerEdge::None; // offline or NaN / Inf: ignored (the engine logs "source offline" at most once a minute)
	}
	const double V = Sample.Value;
	const double H = Hysteresis(T.Value);

	if (T.Operator == ETARuleOperator::Crosses)
	{
		// Both directions: the side only changes once the value is clearly (beyond the margin) on the other side.
		if (!S.bInitialised)
		{
			S.bWasAbove = V > T.Value;
			S.bInitialised = true;
			return ETATriggerEdge::None;
		}
		const bool bNowAbove = S.bWasAbove ? !(V < T.Value - H) : (V > T.Value);
		const bool bFired = bNowAbove != S.bWasAbove;
		S.bWasAbove = bNowAbove;
		return bFired ? ETATriggerEdge::Fired : ETATriggerEdge::None;
	}

	bool bCondition = false; // the condition is true now
	bool bClear = false;     // the value is clearly back out of it (re-arm)
	switch (T.Operator)
	{
	case ETARuleOperator::RisesAbove:
	case ETARuleOperator::IsAbove:
		bCondition = V > T.Value;
		bClear = V < T.Value - H;
		break;
	case ETARuleOperator::FallsBelow:
	case ETARuleOperator::IsBelow:
		bCondition = V < T.Value;
		bClear = V > T.Value + H;
		break;
	case ETARuleOperator::Equals:
		bCondition = Compare(T.Operator, V, T.Value, T.Value2);
		bClear = FMath::Abs(V - T.Value) > H;
		break;
	case ETARuleOperator::Between:
		bCondition = Compare(T.Operator, V, T.Value, T.Value2);
		bClear = V < FMath::Min(T.Value, T.Value2) - H || V > FMath::Max(T.Value, T.Value2) + H;
		break;
	case ETARuleOperator::RiseInWindow:
	{
		double Min = V;
		if (!Data.GetMinInWindow(T.SourceId, FTimespan::FromMinutes(FMath::Clamp(T.WindowMin, 1, 180)), Min))
		{
			return ETATriggerEdge::None;
		}
		const double Delta = V - Min;
		bCondition = Delta >= T.Value;
		bClear = Delta < T.Value - H;
		break;
	}
	default:
		return ETATriggerEdge::None;
	}

	if (!S.bInitialised)
	{
		S.bWasAbove = bCondition; // never fire on the first sample
		S.bInitialised = true;
		return ETATriggerEdge::None;
	}
	if (S.bWasAbove)
	{
		if (bClear)
		{
			S.bWasAbove = false;
		}
		return ETATriggerEdge::None;
	}
	if (bCondition)
	{
		S.bWasAbove = true;
		return ETATriggerEdge::Fired;
	}
	return ETATriggerEdge::None;
}

bool FTARuleEvaluator::ParseDailyAt(const FString& Text, int32& OutMinutes)
{
	FString L, R;
	if (!Text.Split(TEXT(":"), &L, &R) || L.Len() < 1 || L.Len() > 2 || R.Len() != 2 || !L.IsNumeric() || !R.IsNumeric())
	{
		return false;
	}
	const int32 H = FCString::Atoi(*L);
	const int32 M = FCString::Atoi(*R);
	if (H < 0 || H > 23 || M < 0 || M > 59)
	{
		return false;
	}
	OutMinutes = H * 60 + M;
	return true;
}

ETATriggerEdge FTARuleEvaluator::EvaluateSchedule(const FTARuleTrigger& T, const FDateTime& NowLocal, FTATriggerState& S)
{
	if (!S.bInitialised || S.LastScheduleUtc.GetTicks() == 0 || NowLocal < S.LastScheduleUtc)
	{
		// First look, or the clock jumped backwards: re-baseline without firing.
		S.bInitialised = true;
		S.LastScheduleUtc = NowLocal;
		return ETATriggerEdge::None;
	}
	if (T.ScheduleKind == ETAScheduleKind::EveryNMinutes)
	{
		const int32 N = FMath::Max(1, T.EveryMin);
		if ((NowLocal - S.LastScheduleUtc).GetTotalMinutes() >= N)
		{
			S.LastScheduleUtc = NowLocal;
			return ETATriggerEdge::Fired;
		}
		return ETATriggerEdge::None;
	}
	int32 Minutes = 0;
	if (!ParseDailyAt(T.DailyAt, Minutes))
	{
		S.LastScheduleUtc = NowLocal;
		return ETATriggerEdge::None;
	}
	// Fire once when the clock passes HH:MM since the previous check (midnight rollover included: check both days).
	bool bFired = false;
	for (int32 DayOffset = 0; DayOffset <= 1 && !bFired; ++DayOffset)
	{
		const FDateTime Day = S.LastScheduleUtc.GetDate() + FTimespan::FromDays(DayOffset);
		const FDateTime At = Day + FTimespan::FromMinutes(Minutes);
		if (At > S.LastScheduleUtc && At <= NowLocal)
		{
			bFired = true;
		}
	}
	S.LastScheduleUtc = NowLocal;
	return bFired ? ETATriggerEdge::Fired : ETATriggerEdge::None;
}

bool FTARuleEvaluator::EvaluateConditions(const FTAConditionGroup& Group, const ITARuleDataSource& Data, TArray<FString>& OutExplain)
{
	using namespace TARuleEvalPrivate;
	if (Group.Conditions.Num() == 0)
	{
		return true;
	}
	bool bAny = false;
	bool bAll = true;
	for (const FTARuleCondition& C : Group.Conditions)
	{
		FTARuleSourceSample S;
		const FString Name = Data.GetDisplayName(C.SourceId);
		const FString Unit = C.Unit.IsEmpty() ? Data.GetUnit(C.SourceId) : C.Unit;
		if (!Data.GetLatest(C.SourceId, S) || !S.bValid || !FMath::IsFinite(S.Value))
		{
			OutExplain.Add(FString::Printf(TEXT("%s offline"), *Name));
			bAll = false;
			continue;
		}
		const bool bPass = Compare(C.Operator, S.Value, C.Value, C.Value2);
		FString Rel;
		switch (C.Operator)
		{
		case ETARuleOperator::IsBelow:
		case ETARuleOperator::FallsBelow: Rel = bPass ? TEXT("<") : TEXT("≥"); break;
		case ETARuleOperator::Equals: Rel = bPass ? TEXT("=") : TEXT("≠"); break;
		case ETARuleOperator::Between: Rel = bPass ? TEXT("in") : TEXT("outside"); break;
		default: Rel = bPass ? TEXT(">") : TEXT("≤"); break;
		}
		const FString Limit = C.Operator == ETARuleOperator::Between ? FString::Printf(TEXT("%s..%s"), *Num(C.Value), *WithUnit(C.Value2, Unit)) : WithUnit(C.Value, Unit);
		OutExplain.Add(FString::Printf(TEXT("%s %s %s %s"), *Name, *WithUnit(S.Value, Unit), *Rel, *Limit));
		bAny |= bPass;
		bAll &= bPass;
	}
	return Group.Logic == ETAConditionLogic::Any ? bAny : bAll;
}

FTATriggerProgress FTARuleEvaluator::GetProgress(const FTARuleTrigger& T, const ITARuleDataSource& Data)
{
	using namespace TARuleEvalPrivate;
	FTATriggerProgress P;
	P.Threshold = T.Value;
	FTARuleSourceSample S;
	if (T.Kind != ETARuleTriggerKind::SensorThreshold || !Data.GetLatest(T.SourceId, S) || !S.bValid || !FMath::IsFinite(S.Value))
	{
		return P;
	}
	const FString Unit = T.Unit.IsEmpty() ? Data.GetUnit(T.SourceId) : T.Unit;
	P.Current = S.Value;
	if (T.Operator == ETARuleOperator::RiseInWindow)
	{
		double Min = S.Value;
		Data.GetMinInWindow(T.SourceId, FTimespan::FromMinutes(FMath::Clamp(T.WindowMin, 1, 180)), Min);
		const double Delta = S.Value - Min;
		P.Current = Delta;
		P.Fraction01 = T.Value > 0.0 ? FMath::Clamp(Delta / T.Value, 0.0, 1.0) : 0.0;
		P.bBreached = Delta >= T.Value;
		P.Text = FString::Printf(TEXT("+%s / %d min"), *WithUnit(Delta, Unit), FMath::Clamp(T.WindowMin, 1, 180));
		return P;
	}
	const bool bFalling = T.Operator == ETARuleOperator::FallsBelow || T.Operator == ETARuleOperator::IsBelow;
	P.bBreached = bFalling ? S.Value < T.Value : S.Value > T.Value;
	if (bFalling)
	{
		P.Fraction01 = S.Value <= T.Value ? 1.0 : (S.Value > 0.0 && T.Value > 0.0 ? FMath::Clamp(T.Value / S.Value, 0.0, 1.0) : 0.0);
	}
	else
	{
		P.Fraction01 = T.Value > 0.0 ? FMath::Clamp(S.Value / T.Value, 0.0, 1.0) : (S.Value > T.Value ? 1.0 : 0.0);
	}
	P.Text = FString::Printf(TEXT("%s / %s"), *Num(S.Value), *WithUnit(T.Value, Unit));
	return P;
}

bool FTARuleEvaluator::IsInCooldown(const FTAUseCaseDef& UseCase, const FTATriggerState& State, const FDateTime& NowUtc, int32& OutMinutesLeft)
{
	OutMinutesLeft = 0;
	if (State.LastFireUtc.GetTicks() == 0 || UseCase.CooldownMin <= 0)
	{
		return false;
	}
	const double ElapsedMin = (NowUtc - State.LastFireUtc).GetTotalMinutes();
	if (ElapsedMin >= UseCase.CooldownMin || ElapsedMin < 0.0)
	{
		return false;
	}
	OutMinutesLeft = FMath::Max(1, FMath::CeilToInt(UseCase.CooldownMin - ElapsedMin));
	return true;
}
