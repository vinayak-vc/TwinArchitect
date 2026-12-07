#pragma once

#include "CoreMinimal.h"
#include "Core/TAProjectTypes.h"

/**
 * G3 (digital twin) data model: the REAL city data fetched by Tools/FetchTwinData.py (BT-94) - buildings, classified roads and
 * critical facilities - loaded from Content/Data/Twin/<area>_*.geojson. Nothing here is invented: a facility without a real name is
 * not in the file, and a building without a height is flagged bHeightEstimated.
 */
enum class ETATwinFacilityKind : uint8
{
	Hospital,
	Clinic,
	School,
	University,
	FireStation,
	Police,
	PumpingStation,
	Substation
};

enum class ETATwinRoadClass : uint8
{
	Motorway,
	Trunk,
	Primary,
	Secondary,
	Tertiary,
	Local,
	Service
};

struct TWINARCHITECT_API FTATwinBuilding
{
	FString Id;
	FString Name;
	FString Use;
	/** Outer ring, WGS84, not closed (first point not repeated). */
	TArray<FTAGeoPoint> Footprint;
	FTAGeoPoint Centroid;
	int32 Levels = 0;
	float HeightM = 0.f;
	/** True when OSM had neither a height nor a level count (a default is used): dashboards must say "estimated". */
	bool bHeightEstimated = false;
	double FootprintAreaM2 = 0.0;
};

struct TWINARCHITECT_API FTATwinFacility
{
	FString Id;
	FString Name;
	ETATwinFacilityKind Kind = ETATwinFacilityKind::Hospital;
	FTAGeoPoint Point;
};

struct TWINARCHITECT_API FTATwinRoad
{
	FString Id;
	FString Name;
	ETATwinRoadClass Class = ETATwinRoadClass::Local;
	TArray<FTAGeoPoint> Points;
	bool bOneWay = false;
	/** 0 when unknown. */
	float MaxSpeedKph = 0.f;
	int32 Lanes = 0;
	bool bBridge = false;
	bool bTunnel = false;
	double LengthM = 0.0;
};

struct TWINARCHITECT_API FTATwinManifest
{
	FString Area;
	FString Source;
	FString Licence;
	FString FetchedUtc;
	double South = 0.0, West = 0.0, North = 0.0, East = 0.0;
};

struct TWINARCHITECT_API FTATwinDataset
{
	FTATwinManifest Manifest;
	TArray<FTATwinBuilding> Buildings;
	TArray<FTATwinFacility> Facilities;
	TArray<FTATwinRoad> Roads;

	int32 CountEstimatedHeights() const;
	double TotalRoadLengthM() const;
	/** Road length by class, metres. */
	TMap<ETATwinRoadClass, double> RoadLengthByClass() const;
	const FTATwinBuilding* FindBuilding(const FString& Id) const;
	const FTATwinFacility* FindFacility(const FString& Id) const;
	/** Index of the building whose footprint contains the point, or INDEX_NONE. */
	int32 FindBuildingAt(const FTAGeoPoint& Point) const;
	/** The facility nearest to the point and its distance in metres (nullptr when there are none). */
	const FTATwinFacility* FindNearestFacility(const FTAGeoPoint& Point, double& OutDistanceM) const;
};

struct TWINARCHITECT_API FTATwinData
{
	static constexpr int64 MaxFileBytes = 64LL * 1024 * 1024;
	static constexpr int32 MaxFeaturesPerFile = 100000;

	/** Content/Data/Twin. */
	static FString GetDefaultDir();

	/** Loads <Dir>/<Area>_buildings|roads|facilities.geojson and the manifest. A missing optional file is an empty list, not an error. */
	static bool LoadArea(const FString& Dir, const FString& Area, FTATwinDataset& Out, FString& Error);

	static bool ParseBuildings(const FString& Json, TArray<FTATwinBuilding>& Out, FString& Error);
	static bool ParseRoads(const FString& Json, TArray<FTATwinRoad>& Out, FString& Error);
	static bool ParseFacilities(const FString& Json, TArray<FTATwinFacility>& Out, FString& Error);
	static bool ParseManifest(const FString& Json, FTATwinManifest& Out);

	/** Name <-> enum for the file strings ("fire_station", "motorway" ...). False for an unknown word. */
	static bool FacilityKindFromString(const FString& S, ETATwinFacilityKind& Out);
	static bool RoadClassFromString(const FString& S, ETATwinRoadClass& Out);
	static const TCHAR* FacilityKindLabel(ETATwinFacilityKind Kind);
	static const TCHAR* RoadClassLabel(ETATwinRoadClass Class);

	/** Area of a ring in square metres (local equirectangular; fine for buildings). */
	static double RingAreaM2(const TArray<FTAGeoPoint>& Ring);
	/** Length of a polyline in metres. */
	static double PolylineLengthM(const TArray<FTAGeoPoint>& Points);
	/** Even-odd point-in-polygon in lon/lat. */
	static bool RingContains(const TArray<FTAGeoPoint>& Ring, const FTAGeoPoint& Point);
	/** Metres between two points (small distances). */
	static double DistanceM(const FTAGeoPoint& A, const FTAGeoPoint& B);
};
