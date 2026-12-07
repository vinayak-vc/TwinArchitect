#pragma once

#include "CoreMinimal.h"

class UPrimitiveComponent;

/**
 * A building taken from the Esri map's own mesh, with no metadata at all. The map's 3D buildings are triangle meshes (one mesh per tile, many buildings in
 * it); the ray that hits one gives the triangle. Each building's triangles are a connected piece of that mesh, so the piece the hit triangle belongs to IS
 * the building: its bounds, its height and the outline of its footprint come straight from the geometry. The triangles are read from the tile's collision
 * mesh (the map keeps colliders on), welded by position into pieces once per tile and kept.
 */
struct TWINARCHITECT_API FTAMeshBuildingShape
{
	bool bValid = false;
	TArray<FVector> RingWorldCm;   // the outline of the footprint at the base, counter-clockwise seen from above (world, cm)
	float HeightM = 0.f;           // top minus base
	float AreaM2 = 0.f;            // of the outline
	FVector CentreCm = FVector::ZeroVector; // base centre (world, cm)
	FBox BoundsCm = FBox(ForceInit);
	int32 TriangleCount = 0;
	FString Key;                   // the same building gives the same key (its centre to a metre and its height)
};

/** A building ready to be drawn and flown to: from the Esri mesh, or from the OpenStreetMap footprint. */
struct TWINARCHITECT_API FTAResolvedBuilding
{
	bool bValid = false;
	FString Key;                    // the same building has the same key
	TArray<FVector> RingCm;         // footprint outline at the base (world, cm)
	float HeightM = 0.f;
	float AreaM2 = 0.f;
	FVector CentreCm = FVector::ZeroVector;  // base centre
	FVector FocusCm = FVector::ZeroVector;   // where F centres the camera (40% up the building)
	float SizeM = 0.f;
	int32 DatasetIndex = INDEX_NONE;         // the OpenStreetMap building that holds the point (name, use, floors), if any
	bool bFromMesh = false;
};

/** The pieces (buildings) of one triangle mesh. */
struct TWINARCHITECT_API FTAMeshPieces
{
	TArray<int32> TriPiece;                 // piece of every triangle
	TArray<TArray<int32>> PieceTris;        // triangles of every piece
	TArray<FBox> PieceBounds;               // bounds of every piece (the mesh's own space)
	int32 Num() const { return PieceTris.Num(); }
};

struct TWINARCHITECT_API FTAMeshBuilding
{
	/** Welds vertices that are within 2 cm of each other and joins every triangle that shares one: the connected pieces. False for an empty mesh. */
	static bool BuildPieces(const TArray<FVector>& Verts, const TArray<FIntVector>& Tris, FTAMeshPieces& Out);
	/** The piece nearest to a point on the mesh's surface (within MaxDistCm), as a shape in the mesh's space. False if no piece is that near. */
	static bool ShapeAt(const TArray<FVector>& Verts, const TArray<FIntVector>& Tris, const FTAMeshPieces& Pieces, const FVector& Point, FTAMeshBuildingShape& Out, double MaxDistCm = 400.0);
	/** Convex hull of 2D points, counter-clockwise (Andrew's monotone chain). */
	static TArray<FVector2D> ConvexHull(TArray<FVector2D> Points);
	static double PolygonArea(const TArray<FVector2D>& Poly);
	/** A building, not a terrain tile or a sliver: 3 m to 800 m tall, no wider than 600 m, and taller than a fifth of its width or 8 m. */
	static bool LooksLikeBuilding(const FBox& Bounds);
};

/**
 * Works out buildings from the hit of a ray (a complex trace, so the triangle is known). Keeps the pieces of the tiles it has seen (most recent 24).
 * Needs the map's mesh colliders on (they are, except while a showcase plays).
 */
class TWINARCHITECT_API FTAMeshBuildingCache
{
public:
	/** The building under the hit. False when the hit is not a mesh with a readable collision mesh, or the piece does not look like a building. */
	bool Resolve(const FHitResult& Hit, FTAMeshBuildingShape& Out);
	void Reset() { Entries.Reset(); }
	/** How long the last tile took to prepare (ms): a hitch measure for the log. */
	double GetLastPrepareMs() const { return LastPrepareMs; }
	/** Why the last Resolve gave nothing (for the log: "no collision mesh", "no piece near the hit", ...). */
	const FString& GetLastReason() const { return LastReason; }

private:
	struct FEntry
	{
		TWeakObjectPtr<const UPrimitiveComponent> Comp;
		TArray<FVector> Verts;      // the collision mesh, in the component's space
		TArray<FIntVector> Tris;
		FTAMeshPieces Pieces;
		double LastUsed = 0.0;
		bool bFailed = false;
	};
	TArray<TSharedPtr<FEntry>> Entries;
	double LastPrepareMs = 0.0;
	FString LastReason;

	TSharedPtr<FEntry> FindOrCreate(const UPrimitiveComponent* Comp);
	static bool Gather(const UPrimitiveComponent* Comp, TArray<FVector>& OutVerts, TArray<FIntVector>& OutTris);
};
