#include "Decide/TADecideModel.h"

FLinearColor FTADecideModelBuilder::SeverityColour(ETABriefSeverity Severity)
{
	switch (Severity)
	{
	case ETABriefSeverity::Critical: return FLinearColor(0.78f, 0.13f, 0.23f, 1.f);
	case ETABriefSeverity::High: return FLinearColor(0.91f, 0.64f, 0.24f, 1.f);
	case ETABriefSeverity::Medium: return FLinearColor(0.95f, 0.85f, 0.30f, 1.f);
	default: return FLinearColor(0.20f, 0.70f, 0.40f, 1.f);
	}
}

FString FTADecideModelBuilder::StatusLabel(ETADisseminateStatus Status)
{
	switch (Status)
	{
	case ETADisseminateStatus::Queued: return TEXT("QUEUED");
	case ETADisseminateStatus::Writing: return TEXT("WRITING");
	case ETADisseminateStatus::Sending: return TEXT("SENDING");
	case ETADisseminateStatus::Sent: return TEXT("SENT");
	case ETADisseminateStatus::Saved: return TEXT("SAVED");
	case ETADisseminateStatus::Failed: return TEXT("FAILED");
	}
	return TEXT("READY");
}

FTADecideModel FTADecideModelBuilder::Build(const TArray<FTAAgencyBrief>& Briefs, const FTAInsightsModel& Insights, const FTASimSnapshot& Snapshot, const FTADisseminator* Delivery)
{
	FTADecideModel M;
	M.bHasRun = Insights.bHasRun;
	if (!M.bHasRun)
	{
		return M;
	}
	M.RunLabel = Briefs.Num() > 0 ? Briefs[0].RunLabel : FString::Printf(TEXT("t+%.0f min of %.0f"), Snapshot.TimeMin, Snapshot.DurationMin);
	M.Buildings = Insights.Buildings;

	auto Frac = [](float V, float Scale) { return Scale > 0.f ? FMath::Clamp(V / Scale, 0.f, 1.f) : 0.f; };
	const FLinearColor Blue(0.16f, 0.46f, 0.92f, 1.f);
	M.Bars.Add({ TEXT("PEAK DEPTH"), FString::Printf(TEXT("%.1f m"), Snapshot.MaxDepthM), Frac(Snapshot.MaxDepthM, PeakDepthScaleM), Blue });
	M.Bars.Add({ TEXT("AREA FLOODED"), FString::Printf(TEXT("%.0f ha"), Snapshot.WetAreaHa), Frac(Snapshot.WetAreaHa, FloodedAreaScaleHa), Blue });
	const double RoadShare = Snapshot.Impact.RoadsTotalM > 0.0 ? Snapshot.Impact.RoadsClosedM / Snapshot.Impact.RoadsTotalM : 0.0;
	M.Bars.Add({ TEXT("ROADS CLOSED"), FString::Printf(TEXT("%d links · %d reroutes"), Snapshot.ClosedLinks, Snapshot.Reroutes.Rerouted), FMath::Clamp(static_cast<float>(RoadShare) * 8.f, 0.f, 1.f), FLinearColor(0.89f, 0.38f, 0.23f, 1.f) });
	const int32 Breached = Insights.Sensors.Slices.Num() > 0 ? Insights.Sensors.Slices[0].Count : 0;
	const int32 Total = Insights.Sensors.CentreValue;
	M.Bars.Add({ TEXT("SENSORS BREACHED"), FString::Printf(TEXT("%d/%d"), Breached, Total), Total > 0 ? Frac(static_cast<float>(Breached), static_cast<float>(Total)) : 0.f, FLinearColor(0.78f, 0.13f, 0.23f, 1.f) });

	for (const FTAAgencyBrief& B : Briefs)
	{
		FTADecideCard C;
		C.AgencyId = B.AgencyId;
		C.Name = B.AgencyName;
		C.Action = B.Action;
		C.bDraft = B.bDraftAgency;
		C.Severity = B.Severity;
		C.SeverityLabel = FTAAgencyBrief::SeverityLabel(B.Severity);
		C.SeverityColour = SeverityColour(B.Severity);
		C.Kpis = B.Kpis;
		C.StatusLabel = TEXT("READY");
		if (Delivery)
		{
			for (const FTADisseminateItem& I : Delivery->GetItems())
			{
				if (I.AgencyId == B.AgencyId)
				{
					C.StatusLabel = StatusLabel(I.Status);
					C.StatusDetail = I.Detail;
					C.bHasDeliveryStatus = true;
					M.bAnyDelivery = true;
					break;
				}
			}
		}
		M.Cards.Add(MoveTemp(C));
	}
	return M;
}
