#include "Twin/TATwinStyle.h"

void FTATwinChunkMap::Build(const TArray<int32>& TriCounts, int32 InMaxPerChunk)
{
	MaxPer = FMath::Max(1, InMaxPerChunk);
	Slots.Reset();
	ChunkTriTotals.Reset();
	Slots.SetNum(TriCounts.Num());
	int32 Running = 0;
	for (int32 i = 0; i < TriCounts.Num(); ++i)
	{
		const int32 Chunk = i / MaxPer;
		if (Chunk >= ChunkTriTotals.Num()) { ChunkTriTotals.Add(0); Running = 0; }
		const int32 N = FMath::Max(0, TriCounts[i]);
		FSlot& S = Slots[i];
		S.Chunk = N > 0 ? Chunk : INDEX_NONE;
		S.FirstTri = Running;
		S.TriCount = N;
		Running += N;
		ChunkTriTotals[Chunk] = Running;
	}
}

FTATwinChunkMap::FSlot FTATwinChunkMap::GetSlot(int32 BuildingIndex) const
{
	return Slots.IsValidIndex(BuildingIndex) ? Slots[BuildingIndex] : FSlot();
}

int32 FTATwinChunkMap::BuildingOfTriangle(int32 Chunk, int32 Triangle) const
{
	if (!ChunkTriTotals.IsValidIndex(Chunk) || Triangle < 0 || Triangle >= ChunkTriTotals[Chunk])
	{
		return INDEX_NONE;
	}
	// Buildings of a chunk are in order with growing FirstTri: binary search over the chunk's building range.
	int32 Lo = Chunk * MaxPer;
	int32 Hi = FMath::Min(Slots.Num(), (Chunk + 1) * MaxPer) - 1;
	while (Lo <= Hi)
	{
		const int32 Mid = (Lo + Hi) / 2;
		const FSlot& S = Slots[Mid];
		if (Triangle < S.FirstTri) { Hi = Mid - 1; }
		else if (Triangle >= S.FirstTri + S.TriCount) { Lo = Mid + 1; }
		else { return S.TriCount > 0 ? Mid : INDEX_NONE; }
	}
	return INDEX_NONE;
}

TArray<int32> FTATwinChunkMap::BuildingsInChunk(int32 Chunk) const
{
	TArray<int32> Out;
	if (!ChunkTriTotals.IsValidIndex(Chunk)) { return Out; }
	for (int32 i = Chunk * MaxPer; i < FMath::Min(Slots.Num(), (Chunk + 1) * MaxPer); ++i) { Out.Add(i); }
	return Out;
}

// -------------------------------------------------------------------------------------------------

void FTATwinStyleState::SetBuildingCount(int32 Count)
{
	Base.Init(FLinearColor(0.55f, 0.58f, 0.64f, 1.f), FMath::Max(0, Count));
	Tints.Reset();
	Keep.Reset();
	bIsolating = false;
	Highlighted = INDEX_NONE;
	++ColourRevision;
	++GeometryRevision;
}

bool FTATwinStyleState::SetBaseColours(const TArray<FLinearColor>& Colours)
{
	if (Colours.Num() != Base.Num()) { return false; }
	Base = Colours;
	++ColourRevision;
	return true;
}

void FTATwinStyleState::SetTint(int32 Building, const FLinearColor& Tint)
{
	if (!Base.IsValidIndex(Building)) { return; }
	if (Tint.Equals(FLinearColor::White)) { Tints.Remove(Building); } else { Tints.Add(Building, Tint); }
	++ColourRevision;
}

void FTATwinStyleState::Isolate(const TSet<int32>& InKeep)
{
	if (InKeep.Num() == 0) { ClearIsolation(); return; }
	Keep = InKeep;
	bIsolating = true;
	++ColourRevision;
}

void FTATwinStyleState::ClearIsolation()
{
	if (!bIsolating) { return; }
	Keep.Reset();
	bIsolating = false;
	++ColourRevision;
}

void FTATwinStyleState::SetHighlight(int32 Building)
{
	const int32 New = Base.IsValidIndex(Building) ? Building : INDEX_NONE;
	if (New == Highlighted) { return; }
	Highlighted = New;
	++ColourRevision;
}

void FTATwinStyleState::Reset()
{
	Tints.Reset();
	Keep.Reset();
	bIsolating = false;
	Highlighted = INDEX_NONE;
	++ColourRevision;
}

FLinearColor FTATwinStyleState::GetColour(int32 Building) const
{
	if (!Base.IsValidIndex(Building)) { return DimColour(); }
	if (Building == Highlighted) { return HighlightColour(); }
	if (bIsolating && !Keep.Contains(Building)) { return DimColour(); }
	FLinearColor C = Base[Building];
	if (const FLinearColor* T = Tints.Find(Building)) { C = FLinearColor(C.R * T->R, C.G * T->G, C.B * T->B, C.A); }
	return C;
}
