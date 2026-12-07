#pragma once

#include "CoreMinimal.h"
#include "Core/TAProjectTypes.h"
#include "Components/TATerrainField.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "IndexTypes.h"

/**
 * Pure, deterministic geometry helpers for placed components (BT-40, card 35).
 * Polygons are 2D in local metres around the component origin; meshes are written in UE centimetres.
 * No UObject or world access, so everything here is unit-tested directly.
 */
struct TWINARCHITECT_API FTAComponentMeshBuilder
{
	/** Building height limits (card 35: default 30 m, slider 3-300 m). */
	static constexpr float DefaultBuildingHeightM = 30.f;
	static constexpr float MinBuildingHeightM = 3.f;
	static constexpr float MaxBuildingHeightM = 300.f;

	/** Slab thicknesses above the terrain. */
	static constexpr float GardenSlabM = 0.2f;
	static constexpr float PlazaSlabM = 0.15f;

	/** Plaza border: width and how far it stands above the paving. */
	static constexpr float PlazaBorderWidthM = 0.6f;
	static constexpr float PlazaBorderRaiseM = 0.03f;

	/**
	 * Terrain following (a component with a TerrainField): draped slabs ride this far above the sampled ground (the rendered
	 * terrain can sit a little above the elevation data) with a skirt below it; a building starts this far below the lowest
	 * ground under it (a hidden foundation, so no gap shows on the low side of a slope).
	 */
	static constexpr float TerrainLiftM = 0.15f;
	/**
	 * BT-129: drawn lines (road, waterway, path) ride this far above their points so the rendered Esri tiles, which can sit above the
	 * elevation data, never bury them. A line is never drawn narrower than MinLineVisibleWidthM, and from far away it widens with the
	 * camera distance (VisibleWidthM) so it stays a few pixels wide.
	 */
	static constexpr float LineLiftM = 0.6f;
	static constexpr float MinLineVisibleWidthM = 1.0f;
	static constexpr float LinePixelsAtDistance = 0.0035f; // metres of width per metre of camera distance (about 3 px at 1080p, 60 degree FOV)
	static float VisibleWidthM(float WidthM, float CameraDistanceM);
	static constexpr float SlabSkirtM = 0.3f;
	static constexpr float FoundationM = 1.0f;
	/** A draped mesh never grows beyond this many triangles. */
	static constexpr int32 MaxDrapedTriangles = 60000;

	/** Garden / Park tree density (~1 tree per 60 m2) and a hard cap per component. */
	static constexpr float GardenTreeAreaPerTreeM2 = 60.f;
	static constexpr int32 MaxTreesPerGarden = 2000;

	/** Material slots on the component mesh: surface, edge (kerb / bank / plaza border), white markings. */
	static constexpr int32 MaterialMain = 0;
	static constexpr int32 MaterialBorder = 1;
	static constexpr int32 MaterialMarking = 2;

	// ---- Line types (BT-41, card 36) ----

	/** Ribbons sit this far above the sampled ground to avoid z-fighting. */
	static constexpr float LineGroundOffsetM = 0.1f;
	/** Ground height is sampled at least every this many metres along a line. */
	static constexpr float LineSampleStepM = 5.f;
	/** Mitre length limit, as a multiple of the offset; sharper corners are shortened (no spikes). */
	static constexpr float MaxMitreScale = 2.f;

	static constexpr float RoadKerbWidthM = 0.3f;
	static constexpr float RoadKerbRaiseM = 0.12f;
	static constexpr float RoadDashLengthM = 3.f;
	static constexpr float RoadDashGapM = 6.f;
	static constexpr float RoadDashWidthM = 0.15f;
	static constexpr float WaterBankWidthM = 1.5f;
	static constexpr float PathDotLengthM = 0.5f;
	static constexpr float PathDotGapM = 1.f;
	static constexpr float PathDotWidthM = 0.2f;
	static constexpr float MarkingRaiseM = 0.02f;

	/** Building, Garden / Park and Plaza are the polygon (area) types handled by card 35. */
	static bool IsAreaType(ETAComponentType Type);

	/** Road, Waterway and Pedestrian are the polyline types handled by card 36. */
	static bool IsLineType(ETAComponentType Type);

	/** Default ribbon width: Road 8 m, Waterway 12 m, Pedestrian 3 m (0 for other types). */
	static float GetDefaultWidth(ETAComponentType Type);

	/** Width slider range: Road 4-30 m, Waterway 4-60 m, Pedestrian 1-8 m. Other types pass through. */
	static float ClampWidth(ETAComponentType Type, float WidthM);

	/** Inserts points so no segment is longer than StepM (XY distance). Original vertices are kept. */
	static TArray<FVector> ResamplePolyline(const TArray<FVector>& PointsM, float StepM);

	/** Drops consecutive points closer than 1 cm in XY. */
	static TArray<FVector> CleanPolyline(const TArray<FVector>& PointsM);

	/** XY length of a polyline in metres. */
	static double PolylineLengthM(const TArray<FVector>& PointsM);

	/** The part of a polyline between two distances along it (XY arc length), with interpolated ends. */
	static TArray<FVector> SubPolyline(const TArray<FVector>& PointsM, double FromM, double ToM);

	/**
	 * Mitred offset directions for a polyline: for each vertex the unit left normal times its mitre scale
	 * (clamped to MaxMitreScale), so Center + Out[i] * d is the point at lateral distance d (left positive).
	 */
	static TArray<FVector2D> ComputeMitreOffsets(const TArray<FVector>& PointsM);

	/**
	 * A flat strip along the polyline between lateral distances FromM < ToM (left positive), at the points' Z plus
	 * RaiseM, facing up. Returns the number of triangles added.
	 */
	static int32 AppendStrip(UE::Geometry::FDynamicMesh3& Mesh, const TArray<FVector>& PointsM,
		float FromM, float ToM, float RaiseM, int32 MaterialID);

	/** Repeating marks (dashes / dots) along the polyline, centred at lateral distance CentreM. Returns marks added. */
	static int32 AppendMarks(UE::Geometry::FDynamicMesh3& Mesh, const TArray<FVector>& PointsM, float CentreM,
		float MarkWidthM, float MarkLengthM, float GapM, float RaiseM, int32 MaterialID);

	/** Mesh for one line component; PointsM are already resampled with ground heights (metres, local). */
	static UE::Geometry::FDynamicMesh3 BuildLineMesh(ETAComponentType Type, const TArray<FVector>& PointsM, float WidthM);

	/** Name prefix for auto-numbering: "Building", "Garden", "Plaza", "Road", ... */
	static FString GetNamePrefix(ETAComponentType Type);

	/** "<Prefix> N" with N one above the highest existing number of that type (so deleting never reuses a visible name). */
	static FString MakeAutoName(ETAComponentType Type, const TArray<FTAPlacedComponent>& Existing);

	/** Default colour per type. Building matches the video (#c9a227). */
	static FLinearColor GetDefaultColour(ETAComponentType Type);

	static float ClampBuildingHeight(float HeightM);

	/** Shoelace area; positive for counter-clockwise polygons. */
	static double SignedAreaM2(const TArray<FVector2D>& PolyM);

	/** Drops consecutive duplicates (and a closing duplicate), then makes the winding counter-clockwise. */
	static void Sanitize(TArray<FVector2D>& PolyM);

	/** At least 3 distinct vertices and at least 1 m2 of area. */
	static bool IsValidArea(const TArray<FVector2D>& PolyM);

	static bool IsPointInPolygon(const FVector2D& P, const TArray<FVector2D>& PolyM);

	/** Ear-clipped cap triangles (counter-clockwise), validated to tile the polygon exactly. False if it cannot. */
	static bool TriangulateCap(const TArray<FVector2D>& PolyM, TArray<UE::Geometry::FIndex3i>& OutTris);

	/**
	 * Extrudes a simple (possibly concave) polygon from Z0 to Z1 (metres) into Mesh, with ear-clipped caps.
	 * Returns false (and adds nothing) for an invalid polygon or a non-positive height.
	 */
	static bool AppendExtrudedPolygon(UE::Geometry::FDynamicMesh3& Mesh, const TArray<FVector2D>& PolyM,
		float Z0M, float Z1M, int32 MaterialID);

	/** A thin raised strip along every edge, inset into the polygon (the plaza kerb). */
	static void AppendBorder(UE::Geometry::FDynamicMesh3& Mesh, const TArray<FVector2D>& PolyM,
		float Z0M, float Z1M, float WidthM, int32 MaterialID);

	/**
	 * Makes a mesh follow the terrain: splits every edge whose horizontal length exceeds MaxEdgeM (midpoint splits, repeated)
	 * and lifts each vertex by the field's height under it plus LiftM. The mesh is in cm, the field in metres.
	 * Stops splitting at MaxTriangles. False (mesh untouched) for an invalid field or an empty mesh.
	 */
	static bool DrapeMesh(UE::Geometry::FDynamicMesh3& Mesh, const FTATerrainField& Field, float MaxEdgeM, float LiftM,
		int32 MaxTriangles = MaxDrapedTriangles);

	/**
	 * Mesh for one area component (Building / Garden / Plaza). Empty mesh for other types or bad input.
	 * With a valid Field the component origin is the lowest ground under it: a building gets a hidden foundation below it,
	 * a garden / plaza follows the terrain. Without one the old flat shapes are built (origin = lowest drawn vertex).
	 */
	static UE::Geometry::FDynamicMesh3 BuildAreaMesh(ETAComponentType Type, const TArray<FVector2D>& PolyM, float HeightM,
		const FTATerrainField* Field = nullptr);

	/** Number of trees a garden of this area gets. */
	static int32 ComputeGardenTreeCount(double AreaM2);

	/** Seeded tree positions strictly inside the polygon (rejection sampling). Same seed, same result. */
	static TArray<FVector2D> ScatterPointsInPolygon(const TArray<FVector2D>& PolyM, int32 Count, int32 Seed);

	/** Stable per-component seed, so a garden keeps its trees after save / load. */
	static int32 SeedFromGuid(const FGuid& Id);
};
