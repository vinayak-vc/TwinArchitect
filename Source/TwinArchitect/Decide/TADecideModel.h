#pragma once

#include "CoreMinimal.h"
#include "Decide/TABriefExport.h"
#include "Twin/TAInsightsModel.h"

/**
 * The Decide step (BT-85): "model to decision on one screen". The pure view-model behind the Decide drawer: the run label, the
 * buildings-by-depth breakdown, four KPI bars and one card per agency brief with its severity colour and delivery status.
 * Everything is a SIMULATION and the drawer says so.
 */
struct TWINARCHITECT_API FTADecideKpiBar
{
	FString Caption;
	FString ValueText;
	/** 0..1 of the bar's scale (peak depth 3 m, flooded land 400 ha, roads closed share, sensors breached share). */
	float Fraction = 0.f;
	FLinearColor Colour = FLinearColor::White;
};

struct TWINARCHITECT_API FTADecideCard
{
	FString AgencyId;
	FString Name;
	FString Action;
	bool bDraft = false;
	ETABriefSeverity Severity = ETABriefSeverity::Normal;
	FString SeverityLabel;
	FLinearColor SeverityColour = FLinearColor::White;
	TArray<FTABriefKpi> Kpis;
	/** "READY" before dissemination, then QUEUED / SENDING / SENT / SAVED / FAILED. */
	FString StatusLabel;
	FString StatusDetail;
	bool bHasDeliveryStatus = false;
};

struct TWINARCHITECT_API FTADecideModel
{
	bool bHasRun = false;
	FString RunLabel;
	FTAInsightsTabModel Buildings;
	TArray<FTADecideKpiBar> Bars;
	TArray<FTADecideCard> Cards;
	bool bAnyDelivery = false;
};

struct TWINARCHITECT_API FTADecideModelBuilder
{
	/** Critical red, High amber, Medium yellow, Normal green. */
	static FLinearColor SeverityColour(ETABriefSeverity Severity);
	static FString StatusLabel(ETADisseminateStatus Status);
	static constexpr float PeakDepthScaleM = 3.f;
	static constexpr float FloodedAreaScaleHa = 400.f;

	/** Items may be null (nothing disseminated yet): every card then reads READY. */
	static FTADecideModel Build(const TArray<FTAAgencyBrief>& Briefs, const FTAInsightsModel& Insights, const FTASimSnapshot& Snapshot, const FTADisseminator* Delivery);
};
