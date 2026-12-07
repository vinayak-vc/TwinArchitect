#pragma once

#include "CoreMinimal.h"

/**
 * BT-68: the pure core of the per-building twin layer. No engine objects, so it is tested headless.
 *  - FTATwinChunkMap: buildings are grouped into chunks of at most MaxPerChunk, each chunk is one mesh; every building owns a
 *    contiguous run of triangles in its chunk, so a picked triangle resolves to a building and back.
 *  - FTATwinStyleState: the colour every building shows (colour-by palette, tint, isolate/dim, highlight). Style changes bump
 *    ColourRevision only; GeometryRevision changes only when the building set changes, so recolouring never rebuilds geometry.
 */
struct TWINARCHITECT_API FTATwinChunkMap
{
	static constexpr int32 MaxPerChunk = 256;

	struct FSlot
	{
		int32 Chunk = INDEX_NONE;
		int32 FirstTri = 0;
		int32 TriCount = 0;
	};

	/** TriCounts[i] = triangles of building i (0 = not drawn). Buildings keep their order; chunk k holds buildings [k*Max, (k+1)*Max). */
	void Build(const TArray<int32>& TriCounts, int32 InMaxPerChunk = MaxPerChunk);
	int32 GetChunkCount() const { return ChunkTriTotals.Num(); }
	int32 GetBuildingCount() const { return Slots.Num(); }
	/** Triangles in a chunk (0 for a bad index). */
	int32 GetChunkTriangles(int32 Chunk) const { return ChunkTriTotals.IsValidIndex(Chunk) ? ChunkTriTotals[Chunk] : 0; }
	/** Where a building's triangles are; Chunk is INDEX_NONE for a bad index or a building without triangles. */
	FSlot GetSlot(int32 BuildingIndex) const;
	/** The building a triangle of a chunk belongs to (INDEX_NONE when out of range). */
	int32 BuildingOfTriangle(int32 Chunk, int32 Triangle) const;
	/** The buildings of a chunk (empty for a bad index). */
	TArray<int32> BuildingsInChunk(int32 Chunk) const;

private:
	int32 MaxPer = MaxPerChunk;
	TArray<FSlot> Slots;
	TArray<int32> ChunkTriTotals;
};

struct TWINARCHITECT_API FTATwinStyleState
{
	/** The colour of a building that is dimmed out by an isolation. */
	static FLinearColor DimColour() { return FLinearColor(0.118f, 0.165f, 0.267f, 1.f); }
	static FLinearColor HighlightColour() { return FLinearColor(1.f, 0.78f, 0.12f, 1.f); }

	/** A new building set: clears every style and bumps both revisions. */
	void SetBuildingCount(int32 Count);
	int32 GetBuildingCount() const { return Base.Num(); }

	/** The colour-by colours, one per building (a wrong-sized array is refused). Clears nothing else. */
	bool SetBaseColours(const TArray<FLinearColor>& Colours);
	/** Multiplies a building's colour (tint 1,1,1 = none); bad index ignored. */
	void SetTint(int32 Building, const FLinearColor& Tint);
	/** Only these buildings keep their colour, the others turn dim. An empty set clears the isolation. */
	void Isolate(const TSet<int32>& Keep);
	void ClearIsolation();
	bool IsIsolating() const { return bIsolating; }
	/** One highlighted building (INDEX_NONE clears it). */
	void SetHighlight(int32 Building);
	int32 GetHighlight() const { return Highlighted; }
	/** Base colours stay (they are the colour-by result); isolation, tint and highlight go. */
	void Reset();

	/** What the building shows right now. */
	FLinearColor GetColour(int32 Building) const;
	FColor GetColourSRGB(int32 Building) const { return GetColour(Building).ToFColor(true); }

	uint32 GetColourRevision() const { return ColourRevision; }
	uint32 GetGeometryRevision() const { return GeometryRevision; }

private:
	TArray<FLinearColor> Base;
	TMap<int32, FLinearColor> Tints;
	TSet<int32> Keep;
	bool bIsolating = false;
	int32 Highlighted = INDEX_NONE;
	uint32 ColourRevision = 0;
	uint32 GeometryRevision = 0;
};
