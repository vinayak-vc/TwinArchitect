#include "Decide/TAAgencyInsight.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace TAAgencyPrivate
{
	static const TCHAR* const KnownKeys[] = {
		TEXT("buildings_exposed"), TEXT("peak_depth_m"), TEXT("buildings_gt_1_5"), TEXT("area_ha"), TEXT("links_closed"),
		TEXT("reroutes"), TEXT("trips_cut"), TEXT("network_state"), TEXT("sensors_breached"), TEXT("sensors_online"),
		TEXT("corniche_state"), TEXT("facilities_affected"), TEXT("agencies_notified"), TEXT("highrise_hit_15fl"),
		TEXT("major_closed"), TEXT("local_closed") };
	static const TCHAR* const KnownFormats[] = { TEXT("int"), TEXT("m1"), TEXT("ha0"), TEXT("ratio"), TEXT("state"), TEXT("sec0") };
	static const TCHAR* const KnownOps[] = { TEXT(">"), TEXT(">="), TEXT("<"), TEXT("<="), TEXT("==") };

	template <typename T, int32 N>
	static bool InList(const T* const (&List)[N], const FString& S)
	{
		for (const T* Item : List) { if (S == Item) { return true; } }
		return false;
	}

	static bool ParseLevel(const FString& S, ETABriefSeverity& Out)
	{
		if (S.Equals(TEXT("Critical"), ESearchCase::IgnoreCase)) { Out = ETABriefSeverity::Critical; return true; }
		if (S.Equals(TEXT("High"), ESearchCase::IgnoreCase)) { Out = ETABriefSeverity::High; return true; }
		if (S.Equals(TEXT("Medium"), ESearchCase::IgnoreCase)) { Out = ETABriefSeverity::Medium; return true; }
		if (S.Equals(TEXT("Normal"), ESearchCase::IgnoreCase)) { Out = ETABriefSeverity::Normal; return true; }
		return false;
	}

	static bool Compare(double A, const FString& Op, double B)
	{
		if (Op == TEXT(">")) { return A > B; }
		if (Op == TEXT(">=")) { return A >= B; }
		if (Op == TEXT("<")) { return A < B; }
		if (Op == TEXT("<=")) { return A <= B; }
		return FMath::IsNearlyEqual(A, B);
	}

	/** The json facilityTypes tokens: Hospital, Clinic, School, University, FireStation (also CivilDefense), Police, PumpingStation, Substation. */
	static bool FacilityTypeMatches(const FString& Token, ETATwinFacilityKind Kind)
	{
		switch (Kind)
		{
		case ETATwinFacilityKind::Hospital: return Token.Equals(TEXT("Hospital"), ESearchCase::IgnoreCase);
		case ETATwinFacilityKind::Clinic: return Token.Equals(TEXT("Clinic"), ESearchCase::IgnoreCase);
		case ETATwinFacilityKind::School: return Token.Equals(TEXT("School"), ESearchCase::IgnoreCase);
		case ETATwinFacilityKind::University: return Token.Equals(TEXT("University"), ESearchCase::IgnoreCase);
		case ETATwinFacilityKind::FireStation: return Token.Equals(TEXT("FireStation"), ESearchCase::IgnoreCase) || Token.Equals(TEXT("CivilDefense"), ESearchCase::IgnoreCase);
		case ETATwinFacilityKind::Police: return Token.Equals(TEXT("Police"), ESearchCase::IgnoreCase);
		case ETATwinFacilityKind::PumpingStation: return Token.Equals(TEXT("PumpingStation"), ESearchCase::IgnoreCase);
		case ETATwinFacilityKind::Substation: return Token.Equals(TEXT("Substation"), ESearchCase::IgnoreCase);
		}
		return false;
	}

	/** "name:N" -> name and N (N = Default when absent or bad). */
	static void SplitList(const FString& Spec, FString& OutName, int32& OutN, int32 Default)
	{
		FString Left, Right;
		if (Spec.Split(TEXT(":"), &Left, &Right))
		{
			OutName = Left;
			OutN = (Right.IsNumeric() && FCString::Atoi(*Right) > 0) ? FMath::Min(FCString::Atoi(*Right), 50) : Default;
		}
		else
		{
			OutName = Spec;
			OutN = Default;
		}
	}
}

const TCHAR* FTAAgencyBrief::SeverityLabel(ETABriefSeverity S)
{
	switch (S)
	{
	case ETABriefSeverity::Critical: return TEXT("CRITICAL");
	case ETABriefSeverity::High: return TEXT("HIGH");
	case ETABriefSeverity::Medium: return TEXT("MEDIUM");
	default: return TEXT("NORMAL");
	}
}

FString FTAAgencyInsights::GetDefaultDefsPath()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Data") / TEXT("Twin") / TEXT("agencies.json"));
}

bool FTAAgencyInsights::IsKnownKpiKey(const FString& Key)
{
	return TAAgencyPrivate::InList(TAAgencyPrivate::KnownKeys, Key);
}

bool FTAAgencyInsights::LoadDefsFile(const FString& Path, TArray<FTAAgencyDef>& Out, FString& OutError)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		OutError = TEXT("Agency definitions could not be loaded (file missing).");
		return false;
	}
	return LoadDefs(Text, Out, OutError);
}

bool FTAAgencyInsights::LoadDefs(const FString& JsonText, TArray<FTAAgencyDef>& Out, FString& OutError)
{
	using namespace TAAgencyPrivate;
	Out.Reset();
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonText), Root) || !Root.IsValid())
	{
		OutError = TEXT("Agency definitions are not valid JSON.");
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Agencies = nullptr;
	if (!Root->TryGetArrayField(TEXT("agencies"), Agencies) || Agencies->Num() == 0 || Agencies->Num() > 20)
	{
		OutError = TEXT("Agency definitions need an \"agencies\" list of 1 to 20 entries.");
		return false;
	}
	TArray<FTAAgencyDef> Result;
	TSet<FString> Ids;
	for (const TSharedPtr<FJsonValue>& V : *Agencies)
	{
		const TSharedPtr<FJsonObject>* O = nullptr;
		if (!V.IsValid() || !V->TryGetObject(O))
		{
			OutError = TEXT("An agency entry is not an object.");
			return false;
		}
		FTAAgencyDef D;
		(*O)->TryGetStringField(TEXT("id"), D.Id);
		(*O)->TryGetStringField(TEXT("displayName"), D.DisplayName);
		(*O)->TryGetStringField(TEXT("shortName"), D.ShortName);
		(*O)->TryGetStringField(TEXT("action"), D.Action);
		(*O)->TryGetBoolField(TEXT("draft"), D.bDraft);
		(*O)->TryGetBoolField(TEXT("enabled"), D.bEnabled);
		if (D.ShortName.IsEmpty()) { D.ShortName = D.DisplayName; }
		if (D.Id.IsEmpty() || D.DisplayName.IsEmpty() || D.Action.IsEmpty())
		{
			OutError = TEXT("Every agency needs an id, a displayName and an action.");
			return false;
		}
		if (Ids.Contains(D.Id))
		{
			OutError = FString::Printf(TEXT("Duplicate agency id '%s'."), *D.Id);
			return false;
		}
		Ids.Add(D.Id);

		const TArray<TSharedPtr<FJsonValue>>* Kpis = nullptr;
		if (!(*O)->TryGetArrayField(TEXT("kpis"), Kpis) || Kpis->Num() < 3 || Kpis->Num() > 4)
		{
			OutError = FString::Printf(TEXT("Agency '%s' needs 3 or 4 KPIs."), *D.Id);
			return false;
		}
		for (const TSharedPtr<FJsonValue>& KV : *Kpis)
		{
			const TSharedPtr<FJsonObject>* KO = nullptr;
			FTAKpiBinding B;
			if (!KV.IsValid() || !KV->TryGetObject(KO) || !(*KO)->TryGetStringField(TEXT("key"), B.Key) || !IsKnownKpiKey(B.Key))
			{
				OutError = FString::Printf(TEXT("Agency '%s' has an unknown or missing KPI key."), *D.Id);
				return false;
			}
			(*KO)->TryGetStringField(TEXT("caption"), B.Caption);
			(*KO)->TryGetStringField(TEXT("format"), B.Format);
			if (!B.Format.IsEmpty() && !InList(KnownFormats, B.Format))
			{
				OutError = FString::Printf(TEXT("Agency '%s': unknown KPI format '%s'."), *D.Id, *B.Format);
				return false;
			}
			D.Kpis.Add(B);
		}
		const TArray<TSharedPtr<FJsonValue>>* Rules = nullptr;
		if ((*O)->TryGetArrayField(TEXT("severity"), Rules))
		{
			for (const TSharedPtr<FJsonValue>& RV : *Rules)
			{
				const TSharedPtr<FJsonObject>* RO = nullptr;
				FTASeverityRule R;
				FString Level;
				if (!RV.IsValid() || !RV->TryGetObject(RO) || !(*RO)->TryGetStringField(TEXT("key"), R.Key) || !IsKnownKpiKey(R.Key)
					|| !(*RO)->TryGetStringField(TEXT("op"), R.Op) || !InList(KnownOps, R.Op)
					|| !(*RO)->TryGetNumberField(TEXT("value"), R.Value) || !(*RO)->TryGetStringField(TEXT("level"), Level) || !ParseLevel(Level, R.Level))
				{
					OutError = FString::Printf(TEXT("Agency '%s' has a bad severity rule (key, op, value and level are all required)."), *D.Id);
					return false;
				}
				D.SeverityRules.Add(R);
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* Types = nullptr;
		if ((*O)->TryGetArrayField(TEXT("facilityTypes"), Types))
		{
			for (const TSharedPtr<FJsonValue>& T : *Types) { D.FacilityTypes.Add(T->AsString()); }
		}
		const TArray<TSharedPtr<FJsonValue>>* Lists = nullptr;
		if ((*O)->TryGetArrayField(TEXT("lists"), Lists))
		{
			for (const TSharedPtr<FJsonValue>& L : *Lists) { D.Lists.Add(L->AsString()); }
		}
		Result.Add(MoveTemp(D));
	}
	Out = MoveTemp(Result);
	return true;
}

FTAAgencyFacts FTAAgencyInsights::ComputeFacts(const FTAAgencyContext& Ctx)
{
	FTAAgencyFacts F;
	F.CornicheState = TEXT("No data");
	if (!Ctx.Data || !Ctx.Model || !Ctx.Model->IsReady())
	{
		return F;
	}
	for (const FTATwinBuilding& B : Ctx.Data->Buildings)
	{
		float Depth = Ctx.Model->DepthAt(B.Centroid.Lat, B.Centroid.Lon);
		for (const FTAGeoPoint& P : B.Footprint)
		{
			Depth = FMath::Max(Depth, Ctx.Model->DepthAt(P.Lat, P.Lon));
		}
		if (FTAImpactAnalysis::ClassifyDepth(Depth) == ETAFloodClass::None)
		{
			continue;
		}
		FTAExposedBuilding E;
		E.Id = B.Id;
		E.Name = B.Name;
		E.Levels = B.Levels;
		E.HeightM = B.HeightM;
		E.bHeightEstimated = B.bHeightEstimated;
		E.DepthM = Depth;
		F.Exposed.Add(E);
		if (Depth > FTAAgencyFacts::DeepM) { ++F.BuildingsGt15; }
		if (B.Levels >= FTAAgencyFacts::HighRiseLevels) { ++F.HighRiseHit; }
	}
	F.FacilitiesAffected = Ctx.Snapshot.Impact.FloodedFacilityIds.Num();

	// Sensors: simulated readings against fixed limits.
	if (Ctx.Sensors)
	{
		const FTAScenario Scenario = FTAScenarios::MakeDohaFlashFlood();
		for (const FTASensor& S : Ctx.Sensors->GetSensors())
		{
			const float Depth = Ctx.Model->DepthAt(S.Point.Lat, S.Point.Lon);
			const FTASensorReading R = Ctx.Sensors->Sample(S, Scenario, Ctx.Snapshot.TimeMin, Depth);
			++F.SensorsTotal;
			bool bBreached = false;
			if (S.Type == ETASensorType::WaterLevel) { bBreached = R.Value >= FTAAgencyFacts::BreachWaterLevelM; }
			else if (S.Type == ETASensorType::RainGauge) { bBreached = R.Value >= FTAAgencyFacts::BreachRainMmPerHour; }
			if (bBreached)
			{
				++F.SensorsBreached;
				F.BreachedSensorNames.Add(S.Name);
			}
			FTABriefEntity SE;
			SE.Kind = TEXT("sensor");
			SE.Id = S.Id;
			SE.Label = S.Name;
			SE.Sub = FString::Printf(TEXT("%s - %.1f %s (simulated)"), bBreached ? TEXT("Breached") : TEXT("Online"), R.Value, S.GetUnit());
			SE.DepthM = Depth;
			SE.bHasPoint = true;
			SE.Lat = S.Point.Lat;
			SE.Lon = S.Point.Lon;
			F.SensorEntities.Add(SE);
		}
	}

	// Closed links by class, and the Corniche.
	bool bCornicheExists = false;
	if (Ctx.Graph)
	{
		for (int32 i = 0; i < Ctx.Graph->GetLinkCount(); ++i)
		{
			if (Ctx.Graph->GetLink(i).Name.Contains(TEXT("Corniche"), ESearchCase::IgnoreCase)) { bCornicheExists = true; break; }
		}
		bool bCornicheClosed = false;
		if (Ctx.Closed)
		{
			for (const int32 L : *Ctx.Closed)
			{
				const FTARoadLink& Link = Ctx.Graph->GetLink(L);
				++F.ClosedByClass.FindOrAdd(Link.Class);
				if (Link.Class <= ETATwinRoadClass::Primary) { ++F.MajorClosed; }
				else if (Link.Class >= ETATwinRoadClass::Local) { ++F.LocalClosed; }
				if (Link.Name.Contains(TEXT("Corniche"), ESearchCase::IgnoreCase)) { bCornicheClosed = true; }
			}
		}
		if (bCornicheExists) { F.CornicheState = bCornicheClosed ? TEXT("Closed") : TEXT("Open"); }
	}

	// Deepest cells ("lowest ponding").
	struct FCell { float Depth; int32 X, Y; };
	TArray<FCell> Cells;
	for (int32 Y = 0; Y < Ctx.Model->GetNy(); ++Y)
	{
		for (int32 X = 0; X < Ctx.Model->GetNx(); ++X)
		{
			const float D = Ctx.Model->GetDepth(X, Y);
			if (D >= 0.30f && !Ctx.Model->IsSea(X, Y)) { Cells.Add({ D, X, Y }); }
		}
	}
	Cells.Sort([](const FCell& A, const FCell& B) { return A.Depth != B.Depth ? A.Depth > B.Depth : (A.Y != B.Y ? A.Y < B.Y : A.X < B.X); });
	for (int32 i = 0; i < FMath::Min(Cells.Num(), 20); ++i)
	{
		const double Lat = Ctx.Model->GetOrigin().Lat + (Cells[i].Y + 0.5) * Ctx.Model->GetCellM() / 111320.0;
		const double Lon = Ctx.Model->GetOrigin().Lon + (Cells[i].X + 0.5) * Ctx.Model->GetCellM() / (111320.0 * FMath::Max(0.2, FMath::Cos(FMath::DegreesToRadians(Lat))));
		// The nearest real road name (from the road graph), if any road is within 250 m.
		FString RoadName;
		if (Ctx.Graph)
		{
			double Best = 250.0;
			for (int32 L = 0; L < Ctx.Graph->GetLinkCount(); ++L)
			{
				const FTARoadLink& Link = Ctx.Graph->GetLink(L);
				if (Link.Name.IsEmpty()) { continue; }
				for (const FTAGeoPoint& P : Link.Points)
				{
					const double D = FTATwinData::DistanceM(P, FTAGeoPoint{ Lat, Lon, 0.0 });
					if (D < Best) { Best = D; RoadName = Link.Name; }
				}
			}
		}
		FTABriefEntity E;
		E.Kind = TEXT("ponding");
		E.Id = FString::Printf(TEXT("cell_%d_%d"), Cells[i].X, Cells[i].Y);
		E.Label = FString::Printf(TEXT("%.5f, %.5f"), Lat, Lon);
		E.Sub = FString::Printf(TEXT("%scell of %.0f m2 (simulated)"), RoadName.IsEmpty() ? TEXT("") : *FString::Printf(TEXT("near %s · "), *RoadName), Ctx.Model->GetCellM() * Ctx.Model->GetCellM());
		E.DepthM = Cells[i].Depth;
		E.bHasPoint = true;
		E.Lat = Lat;
		E.Lon = Lon;
		F.Ponding.Add(E);
	}
	return F;
}

bool FTAAgencyInsights::ResolveKpi(const FString& Key, const FString& Format, const FTAAgencyContext& Ctx, const FTAAgencyFacts& Facts, double& OutValue, FString& OutText)
{
	const FTASimSnapshot& S = Ctx.Snapshot;
	auto Int = [&](double V) { OutValue = V; OutText = FString::Printf(TEXT("%d"), FMath::RoundToInt(V)); return true; };
	auto Metres = [&](double V) { OutValue = V; OutText = FString::Printf(TEXT("%.1f m"), V); return true; };
	auto Ratio = [&](int32 A, int32 B) { OutValue = A; OutText = FString::Printf(TEXT("%d/%d"), A, B); return true; };
	auto State = [&](double V, const FString& Text) { OutValue = V; OutText = Text; return true; };

	if (Key == TEXT("buildings_exposed")) { return Int(S.Impact.BuildingsAffected); }
	if (Key == TEXT("peak_depth_m")) { return Metres(S.MaxDepthM); }
	if (Key == TEXT("buildings_gt_1_5")) { return Int(Facts.BuildingsGt15); }
	if (Key == TEXT("area_ha")) { OutValue = S.WetAreaHa; OutText = FString::Printf(TEXT("%.0f ha"), S.WetAreaHa); return true; }
	if (Key == TEXT("links_closed")) { return Int(S.ClosedLinks); }
	if (Key == TEXT("reroutes")) { return Int(S.Reroutes.Rerouted); }
	if (Key == TEXT("trips_cut")) { return Int(S.Reroutes.Cut); }
	if (Key == TEXT("network_state")) { return State(S.ClosedLinks > 0 ? 1.0 : 0.0, S.ClosedLinks > 0 ? TEXT("Disrupted") : TEXT("Normal")); }
	if (Key == TEXT("sensors_breached")) { return Ratio(Facts.SensorsBreached, Facts.SensorsTotal); }
	if (Key == TEXT("sensors_online")) { return Ratio(Facts.SensorsTotal - Facts.SensorsBreached, Facts.SensorsTotal); }
	if (Key == TEXT("corniche_state")) { return State(Facts.CornicheState == TEXT("Closed") ? 1.0 : 0.0, Facts.CornicheState); }
	if (Key == TEXT("facilities_affected")) { return Int(Facts.FacilitiesAffected); }
	if (Key == TEXT("agencies_notified")) { return Int(Ctx.AgenciesNotified); }
	if (Key == TEXT("highrise_hit_15fl")) { return Int(Facts.HighRiseHit); }
	if (Key == TEXT("major_closed")) { return Int(Facts.MajorClosed); }
	if (Key == TEXT("local_closed")) { return Int(Facts.LocalClosed); }
	return false;
}

ETABriefSeverity FTAAgencyInsights::EvaluateSeverity(const FTAAgencyDef& Def, const FTAAgencyContext& Ctx, const FTAAgencyFacts& Facts)
{
	for (const FTASeverityRule& R : Def.SeverityRules)
	{
		double Value = 0.0;
		FString Text;
		if (ResolveKpi(R.Key, FString(), Ctx, Facts, Value, Text) && TAAgencyPrivate::Compare(Value, R.Op, R.Value))
		{
			return R.Level;
		}
	}
	return ETABriefSeverity::Normal;
}

TArray<FTAAgencyBrief> FTAAgencyInsights::Generate(const TArray<FTAAgencyDef>& Defs, const FTAAgencyContext& Ctx, const FString& RunId, const FString& RunLabel)
{
	using namespace TAAgencyPrivate;
	TArray<FTAAgencyBrief> Out;
	const FTAAgencyFacts Facts = ComputeFacts(Ctx);
	const FDateTime Now = FDateTime::UtcNow();

	// Tallest exposed first (tie: deeper first, then id).
	TArray<FTAExposedBuilding> ByHeight = Facts.Exposed;
	ByHeight.Sort([](const FTAExposedBuilding& A, const FTAExposedBuilding& B)
	{
		if (!FMath::IsNearlyEqual(A.HeightM, B.HeightM)) { return A.HeightM > B.HeightM; }
		if (!FMath::IsNearlyEqual(A.DepthM, B.DepthM)) { return A.DepthM > B.DepthM; }
		return A.Id < B.Id;
	});

	auto BuildingLabel = [](const FTAExposedBuilding& B, int32 Rank) { return B.Name.IsEmpty() ? FString::Printf(TEXT("Building #%s · #%d tallest"), *B.Id, Rank) : FString::Printf(TEXT("%s · #%d tallest"), *B.Name, Rank); };

	for (const FTAAgencyDef& Def : Defs)
	{
		if (!Def.bEnabled) { continue; }
		FTAAgencyBrief B;
		B.AgencyId = Def.Id;
		B.AgencyName = Def.DisplayName;
		B.bDraftAgency = Def.bDraft;
		B.Action = Def.Action;
		B.RunId = RunId;
		B.RunLabel = RunLabel;
		B.CreatedUtc = Now;
		B.bSimulation = true;
		for (const FTAKpiBinding& K : Def.Kpis)
		{
			FTABriefKpi Kpi;
			Kpi.Caption = K.Caption;
			ResolveKpi(K.Key, K.Format, Ctx, Facts, Kpi.Value, Kpi.ValueText);
			B.Kpis.Add(Kpi);
		}
		B.Severity = EvaluateSeverity(Def, Ctx, Facts);

		for (const FString& Spec : Def.Lists)
		{
			FString Name;
			int32 N = 8;
			SplitList(Spec, Name, N, 8);
			TArray<FTABriefEntity> List;
			if (Name == TEXT("tallest_exposed"))
			{
				for (int32 i = 0; i < FMath::Min(N, ByHeight.Num()); ++i)
				{
					const FTAExposedBuilding& E = ByHeight[i];
					FTABriefEntity Ent;
					Ent.Kind = TEXT("building");
					Ent.Id = E.Id;
					Ent.Label = BuildingLabel(E, i + 1);
					Ent.Sub = FString::Printf(TEXT("%d floors · %s%.0f m tall"), E.Levels, E.bHeightEstimated ? TEXT("≈") : TEXT(""), E.HeightM);
					Ent.DepthM = E.DepthM;
					List.Add(Ent);
				}
			}
			else if (Name == TEXT("closed_links_by_class"))
			{
				for (const TPair<ETATwinRoadClass, int32>& P : Facts.ClosedByClass)
				{
					FTABriefEntity Ent;
					Ent.Kind = TEXT("road_class");
					Ent.Id = FTATwinData::RoadClassLabel(P.Key);
					Ent.Label = FTATwinData::RoadClassLabel(P.Key);
					Ent.Sub = FString::Printf(TEXT("%d links closed"), P.Value);
					List.Add(Ent);
				}
				List.Sort([](const FTABriefEntity& A, const FTABriefEntity& C) { return A.Id < C.Id; });
			}
			else if ((Name == TEXT("facilities") || Name == TEXT("facilities_flooded")) && Ctx.Data)
			{
				for (const FTATwinFacility& Fac : Ctx.Data->Facilities)
				{
					bool bTypeOk = Def.FacilityTypes.Num() == 0;
					for (const FString& T : Def.FacilityTypes)
					{
						if (FacilityTypeMatches(T, Fac.Kind)) { bTypeOk = true; }
					}
					if (!bTypeOk) { continue; }
					const float Depth = Ctx.Model ? Ctx.Model->DepthAt(Fac.Point.Lat, Fac.Point.Lon) : 0.f;
					if (Name == TEXT("facilities_flooded") && Depth < FTAImpactAnalysis::FacilityFloodedDepthM) { continue; }
					FTABriefEntity Ent;
					Ent.bHasPoint = true;
					Ent.Lat = Fac.Point.Lat;
					Ent.Lon = Fac.Point.Lon;
					Ent.Kind = TEXT("facility");
					Ent.Id = Fac.Id;
					Ent.Label = Fac.Name;
					Ent.Sub = Depth >= FTAImpactAnalysis::FacilityFloodedDepthM ? FString::Printf(TEXT("%.1f m"), Depth) : FString(TEXT("SAFE"));
					Ent.DepthM = Depth;
					List.Add(Ent);
				}
				List.Sort([](const FTABriefEntity& A, const FTABriefEntity& C) { return A.DepthM != C.DepthM ? A.DepthM > C.DepthM : A.Label < C.Label; });
			}
			else if (Name == TEXT("breached_gauges"))
			{
				for (const FTABriefEntity& SE : Facts.SensorEntities)
				{
					if (SE.Sub.StartsWith(TEXT("Breached"))) { List.Add(SE); }
				}
			}
			else if (Name == TEXT("lowest_ponding"))
			{
				for (int32 i = 0; i < FMath::Min(N, Facts.Ponding.Num()); ++i) { List.Add(Facts.Ponding[i]); }
			}
			else if (Name == TEXT("inspection"))
			{
				// Buildings under more than 80 cm of water, deepest first.
				TArray<FTAExposedBuilding> Wet = Facts.Exposed;
				Wet.RemoveAll([](const FTAExposedBuilding& E) { return E.DepthM <= 0.8f; });
				Wet.Sort([](const FTAExposedBuilding& A, const FTAExposedBuilding& C) { return A.DepthM != C.DepthM ? A.DepthM > C.DepthM : A.Id < C.Id; });
				for (int32 i = 0; i < FMath::Min(10, Wet.Num()); ++i)
				{
					FTABriefEntity Ent;
					Ent.Kind = TEXT("building");
					Ent.Id = Wet[i].Id;
					Ent.Label = Wet[i].Name.IsEmpty() ? FString::Printf(TEXT("Building #%s"), *Wet[i].Id) : Wet[i].Name;
					Ent.Sub = TEXT("inspect after the water recedes");
					Ent.DepthM = Wet[i].DepthM;
					List.Add(Ent);
				}
			}
			else if (Name == TEXT("sensors"))
			{
				List = Facts.SensorEntities;
				List.Sort([](const FTABriefEntity& A, const FTABriefEntity& C)
				{
					const bool bA = A.Sub.StartsWith(TEXT("Breached"));
					const bool bC = C.Sub.StartsWith(TEXT("Breached"));
					return bA != bC ? bA : A.Label < C.Label;
				});
			}
			else if (Name == TEXT("sensor_network"))
			{
				FTABriefEntity Ent;
				Ent.Kind = TEXT("sensor_network");
				Ent.Id = TEXT("sensors");
				Ent.Label = FString::Printf(TEXT("%d sensors, %d breached"), Facts.SensorsTotal, Facts.SensorsBreached);
				Ent.Sub = TEXT("all readings are simulated");
				List.Add(Ent);
			}
			B.Lists.Add(Name, MoveTemp(List));
		}
		Out.Add(MoveTemp(B));
	}
	return Out;
}
