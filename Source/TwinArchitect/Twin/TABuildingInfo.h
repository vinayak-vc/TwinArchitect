#pragma once

#include "CoreMinimal.h"
#include "Core/TAProjectTypes.h"
#include "Twin/TATwinData.h"

/**
 * What a click on a building can say. The facts come from the real OpenStreetMap data of the West Bay twin dataset: name, use, levels, height
 * (flagged "estimated" when OSM had none), footprint area. Outside that dataset only the name from the streamed labels and the coordinates
 * are known, and the card says so. Nothing is invented. Pure and tested.
 */
struct TWINARCHITECT_API FTABuildingInfo
{
	struct FInfo
	{
		bool bFromDataset = false;   // true: the attribute rows below are real data
		FString Name;
		FString Use;
		int32 Levels = 0;
		float HeightM = 0.f;
		bool bHeightEstimated = false;
		double FootprintAreaM2 = 0.0;
		FTAGeoPoint Where;
		double DistanceM = 0.0;      // from the click to the building (0 = inside the footprint)
		bool bMeasured = false;      // the height and outline were measured on the map mesh
		float MeasuredHeightM = 0.f;
		double MeasuredAreaM2 = 0.0;
	};

	/** The building whose footprint holds the point, else the nearest centroid within MaxM. False if none. */
	static bool Find(const FTATwinDataset& Data, const FTAGeoPoint& Point, double MaxM, FInfo& Out);
	/** Ground distance between two points in metres (equirectangular: exact enough at city scale). */
	static double DistanceM(const FTAGeoPoint& A, const FTAGeoPoint& B);
	/** Index of the dataset building whose footprint holds the point (bounding-box test first, so it is cheap enough to run while the mouse moves); INDEX_NONE if none. */
	static int32 FindIndexContaining(const FTATwinDataset& Data, const FTAGeoPoint& Point);
	static bool PointInRing(const TArray<FTAGeoPoint>& Ring, const FTAGeoPoint& P);
	/** The card's rows as label / value pairs. A dataset building lists its attributes; anything else lists the coordinates and says why there is no more. */
	static TArray<TPair<FString, FString>> BuildRows(const FInfo& Info, bool bHaveName);
	/** Title: the name, or "Building" / "Map location". */
	static FString Title(const FInfo& Info, const FString& LabelName, bool bFromDataset);
};
