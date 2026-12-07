#pragma once

#include "CoreMinimal.h"
#include "Core/TAProjectTypes.h"

/** One row of the room-type breakdown (m2 summed over every floor plate of the structure). */
struct FTARoomTypeArea
{
	ETARoomType Type = ETARoomType::Office;
	double AreaM2 = 0.0;
};

/** AI structure figures (BT-50). All zero / empty when the project has no structure. */
struct FTAStructureMetrics
{
	bool bHasStructure = false;
	ETABuildingForm Form = ETABuildingForm::Auto;
	/** 2 for Twin, 1 otherwise (UTABuildingGenerator::GetTowerCount). */
	int32 TowerCount = 0;
	/** Storeys of the tallest tower (Spec.Floors). */
	int32 Floors = 0;
	/** Sum of the storeys of every tower = number of floor plates in the GFA (34 for the static twin). */
	int32 FloorPlates = 0;
	/** Floors x FloorHeight, the figure the generator reports as TotalHeightM. */
	double HeightM = 0.0;
	double FootprintWidthM = 0.0;
	double FootprintDepthM = 0.0;
	/** One tower's plate (the 2D plan's gross area; pi/4 x W x D for Round / Oval). */
	double FootprintAreaM2 = 0.0;
	/** Sum of the gross areas of every floor plate of every tower. */
	double GfaM2 = 0.0;
	/** Lift + Stair area over every plate. */
	double CoreAreaM2 = 0.0;
	/** CoreAreaM2 / GfaM2 x 100. */
	double CorePercent = 0.0;
	/** Sum of all room areas; equals GfaM2 for rectangular plates (the rooms tile the plate). */
	double RoomAreaTotalM2 = 0.0;
	/** Room types with area > 0, largest first. */
	TArray<FTARoomTypeArea> RoomAreas;

	double GetRoomAreaM2(ETARoomType Type) const;
};

/** Placed-component figures (BT-50). */
struct FTAComponentMetrics
{
	/** Number of ETAComponentType values (the 10 draw-tool types plus BT-52's Model). */
	static constexpr int32 TypeCount = 11;

	int32 CountByType[TypeCount] = {};
	int32 TotalCount = 0;
	/** Ground length of every Road component. */
	double RoadLengthKm = 0.0;
	/** Ground area of every Garden / Park and Plaza component. */
	double ParkPlazaAreaM2 = 0.0;
	/** Building components only: footprint x storeys, with storeys = max(1, floor(Height / 4 m)). */
	double ComponentGfaM2 = 0.0;

	int32 GetCount(ETAComponentType Type) const;
};

struct FTAEnvironmentMetrics
{
	float TimeOfDayHours = 0.f;
	/** "HH:MM", 24 h. */
	FString TimeText;
	ETAWeather Weather = ETAWeather::Sunny;
	FString WeatherName;
};

/**
 * Everything the Dashboard shows and exports (BT-50). Pure: computed from FTAProjectData alone (no world, no map),
 * so the numbers are unit-testable and identical in the editor, PIE and a packaged build.
 *
 * Definitions:
 *  - GFA: sum over towers and floors 1..N of UTAFloorPlanGenerator's GrossAreaM2, so it agrees with the 2D plan popup.
 *    N per tower comes from UTABuildingGenerator::GetTowerFloorCount (Twin tower B is two storeys shorter).
 *    The shared Twin podium slab is NOT modelled separately: each tower's plate is counted on every floor.
 *  - Lengths / areas of components use WGS84 local scale factors at the component's own latitude (ground distance,
 *    not Web-Mercator distance). Invalid lat / lon points are ignored.
 */
struct TWINARCHITECT_API FTAProjectMetrics
{
	FString ProjectName;
	FTAStructureMetrics Structure;
	FTAComponentMetrics Components;
	FTAEnvironmentMetrics Environment;

	/** Storey height used for component buildings (the card's "footprint x floors at 4 m"). */
	static constexpr double ComponentFloorHeightM = 4.0;
	/** Upper bound on the storeys looped per tower (the spec validator allows 150); guards hostile project files. */
	static constexpr int32 MaxFloorsPerTower = 150;

	static FTAProjectMetrics Compute(const FTAProjectData& Project);

	// --- Geometry helpers (public for unit tests) ---
	static bool IsValidGeoPoint(const FTAGeoPoint& Point);
	/** Ground length of a lat / lon polyline in metres (invalid points skipped). */
	static double PolylineLengthM(const TArray<FTAGeoPoint>& Points);
	/** Ground area of a lat / lon polygon in m2 (absolute shoelace in a local tangent plane; 0 under 3 valid points). */
	static double PolygonAreaM2(const TArray<FTAGeoPoint>& Points);
	/** Storeys of a component building: max(1, floor(clamped Height / 4 m)). */
	static int32 ComponentFloors(float HeightM);

	// --- Display text (culture-independent; used by the panel and the tests) ---
	/** 17952 -> "17,952". */
	static FString FormatGrouped(int64 Value);
	/** "17,952 m²" (rounded to a whole m2). */
	static FString FormatAreaM2(double AreaM2);
	/** "1.25 km". */
	static FString FormatLengthKm(double Km);
	/** "82.8 m". */
	static FString FormatHeightM(double HeightM);
	/** "12.3%". */
	static FString FormatPercent(double Percent);
	/** 15.5 -> "15:30"; wraps at 24 h, non-finite -> "00:00". */
	static FString FormatTimeOfDay(float Hours);
	/** Up to 2 decimals, trailing zeros trimmed, '.' separator, no grouping: 2199.12 -> "2199.12", 528.0 -> "528". */
	static FString FormatNumber(double Value);
	static FString GetComponentTypeLabel(ETAComponentType Type);

	// --- Export ---
	/** Saved/Exports (or DirOverride). */
	static FString GetExportDir();
	/** ASCII letters, digits, '-' and '_' only (everything else becomes '_'), at most 64 characters, never empty. */
	static FString SanitizeFileStem(const FString& ProjectName);
	/** <Dir>/Summary_<stem>.<Extension> with Extension "json" or "csv". */
	static FString GetExportPath(const FString& ProjectName, const TCHAR* Extension, const FString& DirOverride = FString());

	/** Pretty-printed JSON. GeneratedUtc is a parameter so tests are deterministic. */
	FString ToJson(const FDateTime& GeneratedUtc) const;
	/** RFC 4180 CSV (CRLF). Text cells that start with = + - @ are prefixed with ' so a spreadsheet cannot run them. */
	FString ToCsv(const FDateTime& GeneratedUtc) const;
	/** One cell: quoted when needed, formula-guarded. */
	static FString CsvCell(const FString& Text);

	/**
	 * Writes Summary_<project>.json and .csv (each via a .tmp file and a rename, so a failed write never leaves half a file).
	 * Returns false and fills OutError when either file could not be written.
	 */
	bool Export(const FDateTime& GeneratedUtc, FString& OutJsonPath, FString& OutCsvPath, FString& OutError,
		const FString& DirOverride = FString()) const;
};
