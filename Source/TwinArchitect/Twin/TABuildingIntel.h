#pragma once

#include "CoreMinimal.h"
#include "Twin/TATwinData.h"

/**
 * Building intelligence (BT-90): the pure core of the twin-mode building screen. Aggregates and colour-by modes over the REAL building
 * inventory (OpenStreetMap): land use, height, floors, footprint area and whether the height was measured or estimated are REAL.
 * Approval status, master-plan zone and BIM exist in no real data we have; at the owner's request they are SYNTHETIC demo values,
 * derived from the building id (the same building always gets the same value), and every view tags them SYN.
 */
enum class ETAIntelGroup : uint8
{
	LandUse,
	HeightBand,
	FloorBand,
	FootprintBand,
	HeightSource,
	/** SYNTHETIC demo values (the owner asked for them): no real data has these three. Always flagged SYN. */
	ApprovalStatus,
	MasterPlanZone,
	Bim
};

struct TWINARCHITECT_API FTAIntelBucket
{
	FString Label;
	FLinearColor Colour = FLinearColor::White;
	int32 Count = 0;
};

struct TWINARCHITECT_API FTAIntelGroupModel
{
	ETAIntelGroup Group = ETAIntelGroup::LandUse;
	FString Title;
	TArray<FTAIntelBucket> Buckets;
	/** Buildings whose value in this group rests on an estimate (a default height or floor count). */
	int32 EstimatedCount = 0;
	/** True for the groups whose values are synthetic demo data. */
	bool bSynthetic = false;
};

struct TWINARCHITECT_API FTAIntelFacilityRow
{
	FString Id;
	FString Name;
	FString TypeLabel;
	FTAGeoPoint Point;
};

struct TWINARCHITECT_API FTAIntelModel
{
	int32 BuildingCount = 0;
	int32 FacilityCount = 0;
	int32 NamedCount = 0;
	/** Average height in metres, estimates included (and says so). */
	float AverageHeightM = 0.f;
	/** Share of buildings whose height comes from the data (0..1); the rest is estimated. */
	float MeasuredHeightShare = 0.f;
	/** Share of buildings with a (synthetic) BIM model, 0..1. */
	float BimShare = 0.f;
	TArray<FTAIntelGroupModel> Groups;
	TArray<FTAIntelFacilityRow> Facilities;
	const FTAIntelGroupModel* Find(ETAIntelGroup G) const;
};

/** A selected row: one bucket of one group. */
struct TWINARCHITECT_API FTAIntelSelection
{
	ETAIntelGroup Group = ETAIntelGroup::LandUse;
	int32 Bucket = 0;
	bool operator==(const FTAIntelSelection& O) const { return Group == O.Group && Bucket == O.Bucket; }
};

/** The facts of one building for the info card, each with its estimate flag. */
struct TWINARCHITECT_API FTAIntelInfoLine
{
	FString Caption;
	FString Value;
	/** "EST" when the value is an estimate, else empty. */
	FString Flag;
};

struct TWINARCHITECT_API FTABuildingIntel
{
	static constexpr int32 HeightBands = 5;
	static constexpr int32 FloorBands = 5;
	static constexpr int32 FootprintBands = 5;

	static constexpr int32 GroupCount = 8;
	/** True for the groups with synthetic demo values (approval status, master-plan zone, BIM). */
	static bool IsSynthetic(ETAIntelGroup G);
	/** The synthetic value of a building: a bucket 0..Buckets-1 from a stable hash of its id (FNV-1a), weighted per group. */
	static int32 SyntheticBucket(ETAIntelGroup G, const FString& BuildingId);
	static const TCHAR* GroupTitle(ETAIntelGroup G);
	static FString LandUseLabel(const FString& Use);

	/** Which bucket of a group a building falls in (always valid: every building is in exactly one bucket per group). */
	static int32 BucketOf(ETAIntelGroup G, const FTATwinBuilding& B);
	/** The legend / palette of a group: label and colour per bucket (counts are 0). */
	static TArray<FTAIntelBucket> Legend(ETAIntelGroup G);
	static FLinearColor ColourOf(ETAIntelGroup G, const FTATwinBuilding& B);
	/** The colour of a building that does not match the current isolation (dark navy). */
	static FLinearColor DimColour() { return FLinearColor(0.04f, 0.07f, 0.14f, 1.f); }

	static FTAIntelModel Build(const FTATwinDataset& Data);
	/** Indices of the buildings matching ANY of the selections (empty selection: none). */
	static TArray<int32> MatchingIndices(const FTATwinDataset& Data, const TArray<FTAIntelSelection>& Selections);
	/** The info card lines of a building. */
	static TArray<FTAIntelInfoLine> InfoFor(const FTATwinBuilding& B);
};
