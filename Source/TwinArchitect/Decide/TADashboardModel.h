#pragma once

#include "CoreMinimal.h"
#include "Decide/TABriefExport.h"
#include "Decide/TADecideModel.h"

/**
 * Agency dashboards (BT-86, BT-87): what the dashboard modal of one agency shows, built from ONE brief only (plus, for ICCC, the
 * delivery status of every agency). Pure, so the same view can later be exported. Every dashboard says
 * "SIMULATION - not an official alert"; MME and MCIT are drafts and say so.
 */
enum class ETADashAction : uint8
{
	None,
	FocusBuilding,
	FocusFacility,
	FocusSensor,
	FocusPoint,
	HighlightRoadClass
};

struct TWINARCHITECT_API FTADashRow
{
	FString Label;
	FString Sub;
	/** The right-hand badge: "1.2 m", "SAFE", "65 CLOSED", "BREACHED", "SENT". Empty for none. */
	FString Badge;
	FLinearColor BadgeColour = FLinearColor::White;
	ETADashAction Action = ETADashAction::None;
	FString TargetId;
	/** For HighlightRoadClass: the group (0 Major, 1 Secondary, 2 Local). */
	int32 Group = INDEX_NONE;
	bool bHasPoint = false;
	double Lat = 0.0;
	double Lon = 0.0;
};

struct TWINARCHITECT_API FTADashSection
{
	FString Title;
	/** Shown when there are no rows ("No police station is in the data for this area."). */
	FString EmptyText;
	TArray<FTADashRow> Rows;
};

struct TWINARCHITECT_API FTADashboardModel
{
	FString AgencyId;
	FString Title;
	FString Subtitle;
	TArray<FTABriefKpi> Tiles;
	TArray<FTADashSection> Sections;
	FString Banner;
	FString Footer;
	bool bDraft = false;
};

struct TWINARCHITECT_API FTADashboardBuilder
{
	/** Depth badge colour: SAFE green, up to 1.5 m amber, deeper red. */
	static FLinearColor DepthBadgeColour(double DepthM, bool bSafe);
	/** Count badge colour for closed roads: major red, anything else amber. */
	static FLinearColor RoadBadgeColour(bool bMajor);
	static FLinearColor SensorBadgeColour(bool bBreached);

	/** Delivery rows (ICCC's AGENCY STATUS) come from the disseminator; pass null before anything was sent. */
	static FTADashboardModel Build(const FTAAgencyBrief& Brief, const FTADisseminator* Delivery);
};
