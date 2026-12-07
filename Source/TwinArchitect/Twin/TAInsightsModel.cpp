#include "Twin/TAInsightsModel.h"

namespace TAInsightsPrivate
{
	static const FLinearColor BandColours[4] = {
		FLinearColor(0.95f, 0.80f, 0.35f, 1.f), FLinearColor(0.91f, 0.64f, 0.24f, 1.f),
		FLinearColor(0.89f, 0.38f, 0.23f, 1.f), FLinearColor(0.78f, 0.13f, 0.23f, 1.f) };
	static const FLinearColor RoadColours[3] = {
		FLinearColor(0.78f, 0.13f, 0.23f, 1.f), FLinearColor(0.89f, 0.38f, 0.23f, 1.f), FLinearColor(0.91f, 0.64f, 0.24f, 1.f) };
	static const FLinearColor Red(0.78f, 0.13f, 0.23f, 1.f);
	static const FLinearColor Green(0.20f, 0.70f, 0.40f, 1.f);

	static bool AddBounds(double Lat, double Lon, bool& bAny, double& S, double& W, double& N, double& E)
	{
		if (!bAny) { S = N = Lat; W = E = Lon; bAny = true; return true; }
		S = FMath::Min(S, Lat); N = FMath::Max(N, Lat); W = FMath::Min(W, Lon); E = FMath::Max(E, Lon);
		return true;
	}
}

int32 FTAInsightsModel::TabCount(ETAInsightsTab Tab) const
{
	switch (Tab)
	{
	case ETAInsightsTab::Buildings: return Buildings.CentreValue;
	case ETAInsightsTab::Roads: return Roads.CentreValue;
	case ETAInsightsTab::Facilities: return Facilities.Num();
	case ETAInsightsTab::Sensors: return Sensors.CentreValue;
	}
	return 0;
}

int32 FTAInsightsModelBuilder::BuildingSliceForDepth(float DepthM)
{
	return DepthM < 0.30f ? 0 : (DepthM < 0.80f ? 1 : (DepthM < 1.50f ? 2 : 3));
}

const TCHAR* FTAInsightsModelBuilder::BuildingSliceLabel(int32 Slice)
{
	switch (Slice)
	{
	case 0: return TEXT("< 0.3 m");
	case 1: return TEXT("0.3-0.8 m");
	case 2: return TEXT("0.8-1.5 m");
	case 3: return TEXT("> 1.5 m");
	}
	return TEXT("");
}

ETARoadGroup FTAInsightsModelBuilder::RoadGroupFor(ETATwinRoadClass Class)
{
	if (Class <= ETATwinRoadClass::Primary) { return ETARoadGroup::Major; }
	if (Class <= ETATwinRoadClass::Tertiary) { return ETARoadGroup::Secondary; }
	return ETARoadGroup::Local;
}

FTAInsightsModel FTAInsightsModelBuilder::Build(const FTAAgencyContext& Ctx)
{
	using namespace TAInsightsPrivate;
	FTAInsightsModel M;
	M.bHasRun = Ctx.Data != nullptr && Ctx.Model != nullptr && Ctx.Model->IsReady();
	M.PeakDepthM = Ctx.Snapshot.MaxDepthM;
	M.FloodedAreaHa = Ctx.Snapshot.WetAreaHa;
	M.RoadsClosed = Ctx.Snapshot.ClosedLinks;
	M.Reroutes = Ctx.Snapshot.Reroutes.Rerouted;
	if (!M.bHasRun)
	{
		return M;
	}
	const FTAAgencyFacts Facts = FTAAgencyInsights::ComputeFacts(Ctx);

	// Buildings.
	M.Buildings.Caption = TEXT("FLOODED BUILDINGS BY DEPTH");
	M.Buildings.CentreCaption = TEXT("BLDGS");
	for (int32 i = 0; i < 4; ++i) { M.Buildings.Slices.Add({ BuildingSliceLabel(i), 0, BandColours[i] }); }
	for (const FTAExposedBuilding& B : Facts.Exposed) { ++M.Buildings.Slices[BuildingSliceForDepth(B.DepthM)].Count; }
	M.Buildings.CentreValue = Facts.Exposed.Num();

	// Roads: closed links by class group.
	M.Roads.Caption = TEXT("CLOSED ROAD LINKS BY CLASS");
	M.Roads.CentreCaption = TEXT("LINKS");
	M.Roads.Slices = { { TEXT("Major"), 0, RoadColours[0] }, { TEXT("Secondary"), 0, RoadColours[1] }, { TEXT("Local"), 0, RoadColours[2] } };
	if (Ctx.Graph && Ctx.Closed)
	{
		for (const int32 L : *Ctx.Closed)
		{
			++M.Roads.Slices[static_cast<int32>(RoadGroupFor(Ctx.Graph->GetLink(L).Class))].Count;
		}
		M.Roads.CentreValue = Ctx.Closed->Num();
	}

	// Facilities: deepest first.
	for (const FTATwinFacility& F : Ctx.Data->Facilities)
	{
		FTAInsightsRow Row;
		Row.Id = F.Id;
		Row.Name = F.Name;
		Row.Sub = FTATwinData::FacilityKindLabel(F.Kind);
		Row.DepthM = Ctx.Model->DepthAt(F.Point.Lat, F.Point.Lon);
		Row.bAlert = Row.DepthM >= FTAImpactAnalysis::FacilityFloodedDepthM;
		Row.Badge = Row.bAlert ? FString::Printf(TEXT("%.1f m"), Row.DepthM) : FString(TEXT("SAFE"));
		Row.Point = F.Point;
		M.Facilities.Add(Row);
	}
	M.Facilities.Sort([](const FTAInsightsRow& A, const FTAInsightsRow& B) { return A.DepthM != B.DepthM ? A.DepthM > B.DepthM : A.Name < B.Name; });

	// Sensors: simulated readings against the same limits the briefs use.
	M.Sensors.Caption = TEXT("GAUGES BY STATUS");
	M.Sensors.CentreCaption = TEXT("GAUGES");
	M.Sensors.Slices = { { TEXT("Breached"), 0, Red }, { TEXT("Online"), 0, Green } };
	if (Ctx.Sensors)
	{
		const FTAScenario Scenario = FTAScenarios::MakeDohaFlashFlood();
		for (const FTASensor& S : Ctx.Sensors->GetSensors())
		{
			const float Depth = Ctx.Model->DepthAt(S.Point.Lat, S.Point.Lon);
			const FTASensorReading R = Ctx.Sensors->Sample(S, Scenario, Ctx.Snapshot.TimeMin, Depth);
			bool bBreached = false;
			if (S.Type == ETASensorType::WaterLevel) { bBreached = R.Value >= FTAAgencyFacts::BreachWaterLevelM; }
			else if (S.Type == ETASensorType::RainGauge) { bBreached = R.Value >= FTAAgencyFacts::BreachRainMmPerHour; }
			++M.Sensors.Slices[bBreached ? 0 : 1].Count;
			FTAInsightsRow Row;
			Row.Id = S.Id;
			Row.Name = S.Name;
			Row.Sub = FString::Printf(TEXT("%.1f %s (simulated)"), R.Value, S.GetUnit());
			Row.Badge = bBreached ? TEXT("BREACHED") : TEXT("ONLINE");
			Row.bAlert = bBreached;
			Row.DepthM = Depth;
			Row.Point = S.Point;
			M.SensorRows.Add(Row);
		}
		M.Sensors.CentreValue = M.SensorRows.Num();
		M.SensorRows.Sort([](const FTAInsightsRow& A, const FTAInsightsRow& B) { return A.bAlert != B.bAlert ? A.bAlert : A.Name < B.Name; });
	}
	return M;
}

TArray<FString> FTAInsightsModelBuilder::BuildingIdsForSlice(const FTAAgencyContext& Ctx, int32 Slice)
{
	TArray<FString> Ids;
	if (!Ctx.Data || !Ctx.Model || !Ctx.Model->IsReady() || Slice < 0 || Slice > 3)
	{
		return Ids;
	}
	for (const FTAExposedBuilding& B : FTAAgencyInsights::ComputeFacts(Ctx).Exposed)
	{
		if (BuildingSliceForDepth(B.DepthM) == Slice) { Ids.Add(B.Id); }
	}
	return Ids;
}

TArray<int32> FTAInsightsModelBuilder::RoadLinkIdsForSlice(const FTAAgencyContext& Ctx, int32 Slice)
{
	TArray<int32> Out;
	if (!Ctx.Graph || !Ctx.Closed || Slice < 0 || Slice > 2)
	{
		return Out;
	}
	for (const int32 L : *Ctx.Closed)
	{
		if (static_cast<int32>(RoadGroupFor(Ctx.Graph->GetLink(L).Class)) == Slice) { Out.Add(L); }
	}
	Out.Sort();
	return Out;
}

bool FTAInsightsModelBuilder::BoundsOfBuildings(const FTATwinDataset& Data, const TSet<FString>& Ids, double& S, double& W, double& N, double& E)
{
	bool bAny = false;
	for (const FTATwinBuilding& B : Data.Buildings)
	{
		if (Ids.Contains(B.Id)) { TAInsightsPrivate::AddBounds(B.Centroid.Lat, B.Centroid.Lon, bAny, S, W, N, E); }
	}
	return bAny;
}

bool FTAInsightsModelBuilder::BoundsOfLinks(const FTARoadGraph& Graph, const TArray<int32>& Links, double& S, double& W, double& N, double& E)
{
	bool bAny = false;
	for (const int32 L : Links)
	{
		for (const FTAGeoPoint& P : Graph.GetLink(L).Points) { TAInsightsPrivate::AddBounds(P.Lat, P.Lon, bAny, S, W, N, E); }
	}
	return bAny;
}
