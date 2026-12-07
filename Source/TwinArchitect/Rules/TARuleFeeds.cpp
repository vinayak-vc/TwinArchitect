#include "Rules/TARuleFeeds.h"

static FTAFeedDef Feed(const TCHAR* Id, const TCHAR* Name, const TCHAR* Brick, const TCHAR* Unit, double Baseline, double Noise, double Daily, double PeakHour,
	double Lat, double Lon, const TCHAR* District, bool bFlag = false)
{
	FTAFeedDef F;
	F.Id = Id; F.Name = Name; F.BrickClass = Brick; F.Unit = Unit;
	F.Baseline = Baseline; F.Noise = Noise; F.DailyAmplitude = Daily; F.PeakHour = PeakHour;
	F.Lat = Lat; F.Lon = Lon; F.DistrictId = District; F.bFlag = bFlag;
	return F;
}

const TArray<FTAFeedDef>& FTAFeeds::GetDefaults()
{
	// Real places in West Bay / Doha (corniche, port, districts); synthetic values (SYN).
	static const TArray<FTAFeedDef> Defs = {
		Feed(TEXT("wl_corniche"), TEXT("Water-level sensor"), TEXT("brick:Water_Level_Sensor"), TEXT("cm"), 6.0, 1.2, 0.0, 15.0, 25.3187, 51.5290, TEXT("district:west-bay")),
		Feed(TEXT("tide_offshore"), TEXT("Tide gauge"), TEXT("brick:Water_Level_Sensor"), TEXT("m"), 1.1, 0.05, 0.45, 9.0, 25.3250, 51.5400, TEXT("district:west-bay")),
		Feed(TEXT("wx_forecast_rain"), TEXT("Weather forecast"), TEXT(""), TEXT("% rain"), 25.0, 4.0, 15.0, 16.0, 25.3060, 51.5216, TEXT("district:west-bay")),
		Feed(TEXT("traffic_flow_kmh"), TEXT("Corridor traffic speed"), TEXT("brick:Speed_Sensor"), TEXT("km/h"), 52.0, 4.0, -14.0, 8.0, 25.3190, 51.5240, TEXT("district:west-bay")),
		Feed(TEXT("traffic_volume_vph"), TEXT("Corridor traffic volume"), TEXT("brick:Flow_Sensor"), TEXT("veh/h"), 2600.0, 150.0, 1400.0, 8.0, 25.3190, 51.5240, TEXT("district:west-bay")),
		Feed(TEXT("traffic_incident"), TEXT("Incident or event active"), TEXT(""), TEXT(""), 0.0, 0.0, 0.0, 12.0, 25.3190, 51.5240, TEXT("district:west-bay"), true),
		Feed(TEXT("energy_load_mw"), TEXT("District electrical load"), TEXT("brick:Electric_Power_Sensor"), TEXT("MW"), 34.0, 1.5, 9.0, 15.0, 25.3100, 51.5300, TEXT("district:west-bay")),
		Feed(TEXT("peak_window"), TEXT("Peak tariff window"), TEXT(""), TEXT(""), 0.0, 0.0, 0.0, 15.0, 25.3100, 51.5300, TEXT("district:west-bay"), true),
		Feed(TEXT("aqi_west_bay"), TEXT("Air quality index"), TEXT("brick:Air_Quality_Sensor"), TEXT("AQI"), 70.0, 6.0, 20.0, 13.0, 25.3220, 51.5260, TEXT("district:west-bay")),
		Feed(TEXT("wind_speed"), TEXT("Wind speed"), TEXT("brick:Wind_Speed_Sensor"), TEXT("m/s"), 4.5, 0.8, 2.0, 14.0, 25.3220, 51.5260, TEXT("district:west-bay")),
		Feed(TEXT("crowd_density"), TEXT("Crowd density (event zone)"), TEXT("brick:Occupancy_Sensor"), TEXT("p/m2"), 1.2, 0.3, 1.5, 19.0, 25.3200, 51.5310, TEXT("district:west-bay")),
		Feed(TEXT("night_flow_anomaly"), TEXT("Night flow anomaly"), TEXT("brick:Water_Flow_Sensor"), TEXT("%"), 4.0, 1.5, 0.0, 3.0, 25.2990, 51.5150, TEXT("district:west-bay")),
		Feed(TEXT("bin_fill_pct"), TEXT("Bin fill level"), TEXT("brick:Level_Sensor"), TEXT("%"), 55.0, 4.0, 30.0, 4.0, 25.3030, 51.5190, TEXT("district:west-bay")),
	};
	return Defs;
}

const FTAFeedDef* FTAFeeds::Find(const FString& Id)
{
	return GetDefaults().FindByPredicate([&Id](const FTAFeedDef& D) { return D.Id == Id; });
}

double FTAFeeds::ValueAt(const FTAFeedDef& Def, const FDateTime& Local, int32 Seed)
{
	const double Hour = Local.GetHour() + Local.GetMinute() / 60.0 + Local.GetSecond() / 3600.0;
	// A smooth daily cycle peaking at PeakHour.
	const double Cycle = FMath::Cos(2.0 * PI * (Hour - Def.PeakHour) / 24.0);
	// Deterministic noise: a hash of (feed, whole second, seed) mapped to [-1, 1].
	const uint32 H = HashCombineFast(HashCombineFast(GetTypeHash(Def.Id), static_cast<uint32>(Local.ToUnixTimestamp() & 0xFFFFFFFF)), static_cast<uint32>(Seed));
	const double Unit = (static_cast<double>(H % 20001) / 10000.0) - 1.0;
	double V = Def.Baseline + Def.DailyAmplitude * 0.5 * Cycle + Def.Noise * Unit;
	if (Def.bFlag)
	{
		// Peak-window style flag: on in the 4 hours around the peak hour (the incident flag stays off by default).
		const bool bPeakFlag = Def.Id == TEXT("peak_window");
		const double Dist = FMath::Abs(FMath::FindDeltaAngleDegrees(static_cast<float>(Hour * 15.0), static_cast<float>(Def.PeakHour * 15.0))) / 15.0;
		return (bPeakFlag && Dist <= 2.0) ? 1.0 : 0.0;
	}
	return FMath::Max(0.0, V);
}

// ---- history ----

void FTAFeedHistory::SetDefinitions(const TArray<FTAFeedDef>& InDefs)
{
	for (const FTAFeedDef& D : InDefs)
	{
		FSource& S = Sources.FindOrAdd(D.Id);
		S.Name = D.Name;
		S.Unit = D.Unit;
		S.bSynthetic = D.bSynthetic;
	}
}

void FTAFeedHistory::AddSource(const FString& Id, const FString& Name, const FString& Unit, bool bSynthetic)
{
	FSource& S = Sources.FindOrAdd(Id);
	S.Name = Name;
	S.Unit = Unit;
	S.bSynthetic = bSynthetic;
}

void FTAFeedHistory::RemoveSource(const FString& Id)
{
	Sources.Remove(Id);
}

void FTAFeedHistory::Record(const FString& Id, const FDateTime& Time, double Value)
{
	FSource* S = Sources.Find(Id);
	if (!S || !FMath::IsFinite(Value))
	{
		return;
	}
	if (S->Samples.Num() > 0 && Time < S->Samples.Last().Key)
	{
		return; // out of order: ignore
	}
	S->Samples.Add(TPair<FDateTime, double>(Time, Value));
	const FDateTime Oldest = Time - FTimespan::FromMinutes(HistoryMinutes);
	int32 Drop = 0;
	while (Drop < S->Samples.Num() && S->Samples[Drop].Key < Oldest) { ++Drop; }
	Drop = FMath::Max(Drop, S->Samples.Num() - MaxSamplesPerSource);
	if (Drop > 0)
	{
		S->Samples.RemoveAt(0, Drop, EAllowShrinking::No);
	}
}

void FTAFeedHistory::SetOnline(const FString& Id, bool bOnline)
{
	if (FSource* S = Sources.Find(Id)) { S->bOnline = bOnline; }
}

void FTAFeedHistory::ClearHistory()
{
	for (TPair<FString, FSource>& P : Sources) { P.Value.Samples.Reset(); }
}

bool FTAFeedHistory::GetLatest(const FString& Id, FTARuleSourceSample& Out) const
{
	const FSource* S = Sources.Find(Id);
	if (!S || !S->bOnline || S->Samples.Num() == 0)
	{
		Out = FTARuleSourceSample();
		return false;
	}
	Out.Value = S->Samples.Last().Value;
	Out.Time = S->Samples.Last().Key;
	Out.bValid = true;
	return true;
}

bool FTAFeedHistory::GetMinInWindow(const FString& Id, FTimespan Window, double& OutMin) const
{
	const FSource* S = Sources.Find(Id);
	if (!S || !S->bOnline || S->Samples.Num() == 0)
	{
		return false;
	}
	const FDateTime From = S->Samples.Last().Key - Window; // a window longer than the history simply uses the history there is
	double Min = TNumericLimits<double>::Max();
	for (const TPair<FDateTime, double>& P : S->Samples)
	{
		if (P.Key >= From) { Min = FMath::Min(Min, P.Value); }
	}
	OutMin = Min;
	return Min != TNumericLimits<double>::Max();
}

FString FTAFeedHistory::GetDisplayName(const FString& Id) const
{
	const FSource* S = Sources.Find(Id);
	return S && !S->Name.IsEmpty() ? S->Name : Id;
}

bool FTAFeedHistory::HasSource(const FString& Id) const { return Sources.Contains(Id); }

FString FTAFeedHistory::GetUnit(const FString& Id) const
{
	const FSource* S = Sources.Find(Id);
	return S ? S->Unit : FString();
}

bool FTAFeedHistory::IsSynthetic(const FString& Id) const
{
	const FSource* S = Sources.Find(Id);
	return !S || S->bSynthetic;
}

double FTAFeedHistory::GetOnlineRatio(const FString& Id) const
{
	const FSource* S = Sources.Find(Id);
	if (!S || S->Samples.Num() < 2)
	{
		return S && S->bOnline && S->Samples.Num() == 1 ? 1.0 : 0.0;
	}
	// Seconds covered by gaps of at most 2 minutes, over the whole span.
	double Covered = 0.0;
	for (int32 I = 1; I < S->Samples.Num(); ++I)
	{
		const double Gap = (S->Samples[I].Key - S->Samples[I - 1].Key).GetTotalSeconds();
		if (Gap <= 120.0) { Covered += Gap; }
	}
	const double Span = (S->Samples.Last().Key - S->Samples[0].Key).GetTotalSeconds();
	return Span > 0.0 ? FMath::Clamp(Covered / Span, 0.0, 1.0) : 1.0;
}
