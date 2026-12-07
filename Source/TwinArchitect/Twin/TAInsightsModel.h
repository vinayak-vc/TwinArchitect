#pragma once

#include "CoreMinimal.h"
#include "Decide/TAAgencyInsight.h"

/**
 * G3 flood insights view-model (BT-83): what the Flood insights drawer shows, built from one run. Pure (no widgets, no world), so
 * it is tested headless. Every number comes from the simulation and must be shown with "SIMULATION - not an official alert".
 */
enum class ETAInsightsTab : uint8
{
	Buildings,
	Roads,
	Facilities,
	Sensors
};

/** Road class groups used by the Roads tab (spec: Major / Secondary / Local). */
enum class ETARoadGroup : uint8
{
	Major,
	Secondary,
	Local
};

struct TWINARCHITECT_API FTAInsightsSlice
{
	FString Label;
	int32 Count = 0;
	FLinearColor Colour = FLinearColor::White;
};

struct TWINARCHITECT_API FTAInsightsTabModel
{
	FString Caption;
	int32 CentreValue = 0;
	FString CentreCaption;
	/** Donut segments, filter chips and distribution bars share these. */
	TArray<FTAInsightsSlice> Slices;
};

struct TWINARCHITECT_API FTAInsightsRow
{
	FString Id;
	FString Name;
	FString Sub;
	/** The badge: "SAFE", "1.2 m", "BREACHED", "ONLINE". */
	FString Badge;
	float DepthM = 0.f;
	bool bAlert = false;
	FTAGeoPoint Point;
};

struct TWINARCHITECT_API FTAInsightsModel
{
	bool bHasRun = false;
	FTAInsightsTabModel Buildings;
	FTAInsightsTabModel Roads;
	FTAInsightsTabModel Sensors;
	TArray<FTAInsightsRow> Facilities;
	TArray<FTAInsightsRow> SensorRows;
	float PeakDepthM = 0.f;
	float FloodedAreaHa = 0.f;
	int32 RoadsClosed = 0;
	int32 Reroutes = 0;

	int32 TabCount(ETAInsightsTab Tab) const;
};

struct TWINARCHITECT_API FTAInsightsFilter
{
	ETAInsightsTab Tab = ETAInsightsTab::Buildings;
	int32 SliceIndex = INDEX_NONE;
	bool IsActive() const { return SliceIndex != INDEX_NONE; }
};

struct TWINARCHITECT_API FTAInsightsModelBuilder
{
	/** Building depth bands: slice 0 < 0.3 m, 1 = 0.3-0.8 m, 2 = 0.8-1.5 m, 3 = > 1.5 m. */
	static int32 BuildingSliceForDepth(float DepthM);
	static ETARoadGroup RoadGroupFor(ETATwinRoadClass Class);
	static const TCHAR* BuildingSliceLabel(int32 Slice);

	static FTAInsightsModel Build(const FTAAgencyContext& Ctx);
	/** Ids of the flooded buildings in a band. */
	static TArray<FString> BuildingIdsForSlice(const FTAAgencyContext& Ctx, int32 Slice);
	/** Closed link indices of a road group (slice 0 Major, 1 Secondary, 2 Local). */
	static TArray<int32> RoadLinkIdsForSlice(const FTAAgencyContext& Ctx, int32 Slice);
	/** South/west/north/east of the buildings with these ids (false when none are found). */
	static bool BoundsOfBuildings(const FTATwinDataset& Data, const TSet<FString>& Ids, double& South, double& West, double& North, double& East);
	/** Bounds of the given closed links. */
	static bool BoundsOfLinks(const FTARoadGraph& Graph, const TArray<int32>& Links, double& South, double& West, double& North, double& East);
};
