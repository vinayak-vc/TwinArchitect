#pragma once

#include "CoreMinimal.h"
#include "Geo/TAGeoJsonLoader.h"

/** What a roads GeoJSON file contained (BT-47). Lines are one FTAGeoJsonFeature ("LineString") each. */
struct TWINARCHITECT_API FTARoadsImportResult
{
	TArray<FTAGeoJsonFeature> Lines;
	/** Valid points kept across all lines (never above FTARoadsImport::MaxVertices). */
	int32 VertexCount = 0;
	/** Whole shapes that are not roads (Point, Polygon, ...) or have no geometry. */
	int32 SkippedShapes = 0;
	/** Road lines with fewer than two usable points. */
	int32 SkippedLines = 0;
	/** Points ignored because they were not numbers, not finite, or outside lat -90..90 / lon -180..180. */
	int32 DroppedVertices = 0;
	/** The file had more than MaxVertices points; the rest were not read. */
	bool bTruncated = false;
	/** Non-empty = the import was refused. Plain text, safe to show; never contains file content beyond a short sanitised name. */
	FString Error;

	bool IsOk() const { return Error.IsEmpty(); }
	bool HasWarnings() const { return SkippedShapes > 0 || SkippedLines > 0 || DroppedVertices > 0 || bTruncated; }
};

/**
 * BT-47: "Upload roads (GeoJSON)". Reads a FeatureCollection of LineString / MultiLineString in WGS84 (EPSG:4326).
 * The file is untrusted: only geometry is read, every property is ignored (never executed, evaluated or displayed),
 * nesting is capped before the JSON reader runs, and every size is capped.
 */
class TWINARCHITECT_API FTARoadsImport
{
public:
	static constexpr int64 MaxFileBytes = 50LL * 1024LL * 1024LL;
	static constexpr int32 MaxVertices = 200000;
	/** Deeper brackets are refused before parsing (a hostile "[[[[..." file must not blow the stack). Real GeoJSON needs about 6. */
	static constexpr int32 MaxJsonDepth = 64;

	/** Pure: parses GeoJSON text. Returns Out.IsOk(). */
	static bool Parse(const FString& Json, FTARoadsImportResult& Out);

	/** Checks the extension (.geojson / .json), size (1 B .. MaxFileBytes), reads and parses. Blocking: call off the game thread. */
	static bool LoadAndParseFile(const FString& Path, FTARoadsImportResult& Out);

	/** LoadAndParseFile on a background task; OnDone runs on the game thread exactly once. */
	static void ImportAsync(const FString& Path, TFunction<void(FTARoadsImportResult Result)> OnDone);

	/** One line for the toast, e.g. "Uploaded roads: 4,982 lines, 61,204 points · skipped 3 other shapes (not roads)". */
	static FString Summarize(const FTARoadsImportResult& Result);

	// ---- project storage: <ProjectsDir>/<project id>/roads.geojson, stored in the project as a relative path ----
	static FString GetRelativeStoredPath(const FGuid& ProjectId);
	/** False when Relative is empty, absolute, contains "..", a drive colon or backslash tricks, or does not end in .geojson. */
	static bool IsSafeRelativePath(const FString& Relative);
	/** BaseDir / Relative, only when IsSafeRelativePath and the result stays inside BaseDir. */
	static bool ResolveStoredPath(const FString& BaseDir, const FString& Relative, FString& OutFullPath);
	/** Copies Source to BaseDir/<id>/roads.geojson and returns the relative path. A file that already is that copy is left alone. */
	static bool CopyIntoProject(const FString& Source, const FString& BaseDir, const FGuid& ProjectId, FString& OutRelative, FString& OutError);
};
