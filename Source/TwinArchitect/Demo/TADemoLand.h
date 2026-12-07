#pragma once

#include "CoreMinimal.h"

/**
 * BT-127: the REAL map the demo preset is built on. Loaded from Content/Data/Demo/district_source.json, written by
 * Tools/FetchDemoDistrict.py from OpenStreetMap (ODbL, (c) OpenStreetMap contributors): the roads, the building footprints,
 * the parks, the water and the coastline of the demo district. All coordinates are metres east / north of the demo's map
 * centre (FTADemoPreset::CentreLat / CentreLon).
 *
 * The preset builder asks it where things may stand: never in the sea, never inside a real building footprint, never on a
 * road. Pure data and geometry (no engine world), so it is tested headlessly.
 *
 * Assumption: in OSM the land is on the LEFT of a coastline way's direction (the sea on the right). A point is sea when it is
 * on the right of the NEAREST coastline segment, or inside a water polygon.
 */
class TWINARCHITECT_API FTADemoLand
{
public:
	struct FRoad
	{
		FString Class;
		FString Name;
		float WidthM = 9.f;
		TArray<FVector2D> Pts;
		FBox2D Bounds;
	};

	struct FRing
	{
		TArray<FVector2D> Pts;
		FBox2D Bounds;
	};

	/** Content/Data/Demo/district_source.json */
	static FString GetSourcePath();
	/** The file, read once and kept (null if missing or broken). Thread-safe enough for the game thread / tests. */
	static TSharedPtr<const FTADemoLand> GetShared();

	/** Parses the JSON text; false (and an empty object) if it is not a valid district file. */
	bool LoadFromJson(const FString& Json);
	bool IsLoaded() const { return Roads.Num() > 0 || Buildings.Num() > 0; }

	FVector2D GetDistrictCentre() const { return Centre; }
	double GetRadiusM() const { return RadiusM; }
	const TArray<FRoad>& GetRoads() const { return Roads; }
	const TArray<FRing>& GetBuildings() const { return Buildings; }
	const TArray<FRing>& GetParks() const { return Parks; }
	int32 GetCoastSegmentCount() const { return CoastSegments.Num(); }

	/** True when P is in the sea (right of the nearest coastline segment) or inside a water polygon. */
	bool IsSea(const FVector2D& P) const;
	/** Metres from P to the nearest coastline (a large number if the file has none). */
	double DistanceToCoast(const FVector2D& P) const;
	/** 0 when P is inside a real building footprint, else metres to the nearest footprint edge (only footprints within Limit are looked at). */
	double DistanceToBuilding(const FVector2D& P, double Limit = 200.0) const;
	/** Metres from P to the nearest road EDGE (centreline distance minus half the width); negative on the carriageway. Only roads within Limit. */
	double DistanceToRoadEdge(const FVector2D& P, double Limit = 200.0) const;
	bool InPark(const FVector2D& P) const;

	/** Land that is free to build on: in the district, not sea (CoastClear from the shore), BuildingClear from every footprint, RoadClear from every road edge. */
	bool IsFree(const FVector2D& P, double BuildingClear, double RoadClear, double CoastClear) const;

	// Geometry helpers (public for the tests).
	static double DistanceToSegment(const FVector2D& P, const FVector2D& A, const FVector2D& B);
	static bool PointInRing(const FVector2D& P, const TArray<FVector2D>& Ring);
	static double RingArea(const TArray<FVector2D>& Ring);

private:
	struct FSegment { FVector2D A; FVector2D B; };

	FVector2D Centre = FVector2D::ZeroVector;
	double RadiusM = 0.0;
	TArray<FRoad> Roads;
	TArray<FRing> Buildings;
	TArray<FRing> Parks;
	TArray<FRing> Water;
	TArray<FSegment> CoastSegments;
};
