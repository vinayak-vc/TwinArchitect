#pragma once

#include "CoreMinimal.h"
#include "HAL/ThreadSafeBool.h"

/**
 * G2-11 / G2-12 (BT-106, BT-107): an in-house, dependency-free IFC reader for the Semantic Mapper. See docs/IFC_STRATEGY.md for the
 * decision and its limits.
 *
 * It reads an IFC file (STEP, ISO 10303-21; schemas IFC2X3, IFC4, IFC4X3) off the game thread and produces:
 *  - the header facts: schema, project / site / building names, storeys, the IfcSite latitude / longitude / elevation, units;
 *  - every product element with its IFC class, GlobalId, name, storey, ten-category group and Pset / quantity values;
 *  - simplified geometry in METRES, Z up, centred on the model's bounds: IfcTriangulatedFaceSet, IfcExtrudedAreaSolid (rectangle,
 *    circle and polyline profiles), IfcFacetedBrep and one level of IfcMappedItem. Booleans use their first operand only (no openings
 *    are cut), curved / swept / advanced breps are NOT drawn (counted as "no geometry").
 *
 * IFC is UNTRUSTED input: size cap, timeout, cancel flag, bounded recursion, a triangle cap, no execution, no network.
 */

/** One of the ten element categories of the viewer legend and the semantic assets. */
struct TWINARCHITECT_API FTAIfcCategoryDef
{
	FString Name;
	FLinearColor Colour;
};

struct TWINARCHITECT_API FTAIfcCategories
{
	static constexpr int32 Count = 10;
	static const TArray<FTAIfcCategoryDef>& GetAll();
	/** The category (0..9) of an IFC class given in upper case ("IFCWALL"); INDEX_NONE when the class is not a product element. */
	static int32 Classify(const FString& UpperClass);
	/** "IFCWALLSTANDARDCASE" -> "IfcWallStandardCase" for the known classes, else "Ifc" + capitalised rest. */
	static FString PrettyClass(const FString& UpperClass);
};

struct TWINARCHITECT_API FTAIfcElement
{
	int32 StepId = 0;
	FString GlobalId;
	/** "IfcWall" */
	FString IfcClass;
	FString Name;
	int32 Category = 0;
	FString Storey;
	/** Range in FTAIfcModel::Indices (3 per triangle); Count 0 = no geometry. */
	int32 FirstIndex = 0;
	int32 IndexCount = 0;
	FBox Bounds = FBox(ForceInit);
	/** "Pset_WallCommon.FireRating" -> "2HR" (capped per element). */
	TMap<FString, FString> Properties;
};

struct TWINARCHITECT_API FTAIfcCategorySummary
{
	int32 Elements = 0;
	int64 Triangles = 0;
	/** "IfcWall" -> count */
	TMap<FString, int32> Classes;
};

struct TWINARCHITECT_API FTAIfcModel
{
	FString Schema;
	FString ProjectName;
	FString SiteName;
	FString BuildingName;
	FString BuildingGlobalId;
	FString Application;
	TArray<FString> Storeys;
	bool bHasGeolocation = false;
	double Latitude = 0.0;
	double Longitude = 0.0;
	double Elevation = 0.0;
	bool bHasMapConversion = false;
	/** Millimetre files have 0.001. */
	double LengthUnitToMetres = 1.0;

	TArray<FTAIfcElement> Elements;
	TArray<FTAIfcCategorySummary> Categories;
	/** All classes found among the elements, "IfcWall" -> count. */
	TMap<FString, int32> CountByClass;
	/** Metres, Z up, centred at the bounds' centre (the centre is kept in Origin). */
	TArray<FVector3f> Positions;
	TArray<uint32> Indices;
	FBox Bounds = FBox(ForceInit);
	/** The model's own coordinates of the centre that was subtracted, metres. */
	FVector Origin = FVector::ZeroVector;
	int64 TotalTriangles = 0;
	int32 ElementsWithoutGeometry = 0;
	int32 SkippedStatements = 0;
	int32 EntityCount = 0;
	bool bTriangleCapReached = false;

	int32 GetTriangleCount(int32 ElementIndex) const { return Elements.IsValidIndex(ElementIndex) ? Elements[ElementIndex].IndexCount / 3 : 0; }
};

struct TWINARCHITECT_API FTAIfcParseOptions
{
	int64 MaxBytes = 500ll * 1024 * 1024;
	double TimeoutSeconds = 120.0;
	int64 MaxTriangles = 6000000;
	bool bBuildGeometry = true;
	/** Called from the parsing thread: fraction 0..1 and a stage text ("Parsing ..."). Keep it cheap and thread-safe. */
	TFunction<void(float, const FString&)> Progress;
	/** Set true from any thread to stop. */
	TSharedPtr<FThreadSafeBool> Cancel;
};

struct TWINARCHITECT_API FTAIfcResult
{
	bool bOk = false;
	/** One readable sentence. */
	FString Error;
	FTAIfcModel Model;
	double ParseSeconds = 0.0;
	double MeshSeconds = 0.0;
	int64 FileBytes = 0;
};

struct TWINARCHITECT_API FTAIfcParser
{
	/** Validates (exists, .ifc, size, "ISO-10303-21;" header) then parses. Safe to call on a worker thread. */
	static FTAIfcResult ParseFile(const FString& Path, const FTAIfcParseOptions& Options = FTAIfcParseOptions());
	/** The same from bytes (tests, in-memory fixtures). */
	static FTAIfcResult ParseBytes(const TArray<uint8>& Bytes, const FTAIfcParseOptions& Options = FTAIfcParseOptions());
	/** Cheap check of the first bytes. */
	static bool LooksLikeIfc(const TArray<uint8>& Head);

	/** Decodes STEP string escapes: '' -> ', \X2\00E9\X0\ -> é, \X\E9 -> é, \S\ and \P..\ are dropped. */
	static FString DecodeStepString(const FString& Raw);
	/** IfcCompoundPlaneAngleMeasure (deg, min, sec, [millionths of a second]) -> decimal degrees. */
	static double CompoundAngleToDegrees(const TArray<int32>& Parts);
	/** Ear-clipping triangulation of a simple polygon (any winding); indices into Points. Falls back to a fan if clipping stalls. */
	static void TriangulatePolygon(const TArray<FVector2D>& Points, TArray<int32>& OutTriangles);
};
