#include "Twin/TATwinStyleService.h"
#include "Twin/TATwinBuildingsActor.h"
#include "Core/TALog.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

void UTATwinStyleService::Deinitialize()
{
	if (ATATwinBuildingsActor* A = Actor.Get()) { A->Destroy(); }
	Actor.Reset();
	Super::Deinitialize();
}

int32 UTATwinStyleService::BuildLayer(TSharedPtr<FTATwinDataset> InData, const FVector& AnchorCm, const FGeoToWorld& GeoToWorld, const FGroundAlt& GroundAlt)
{
	UWorld* World = GetWorld();
	if (!World || !InData.IsValid() || InData->Buildings.Num() == 0 || !GeoToWorld || !GroundAlt)
	{
		return 0;
	}
	Data = InData;
	if (ATATwinBuildingsActor* Old = Actor.Get()) { Old->Destroy(); }
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ATATwinBuildingsActor* A = World->SpawnActor<ATATwinBuildingsActor>(AnchorCm, FRotator::ZeroRotator, Params);
	if (!A) { return 0; }
	Actor = A;
	const int32 Drawn = A->BuildGeometry(*Data, GeoToWorld, GroundAlt);
	++GeometryBuilds;
	BuildingIds.Reset();
	for (const FTATwinBuilding& B : Data->Buildings) { BuildingIds.Add(B.Id); }
	BuildingIds.SetNum(FMath::Min(BuildingIds.Num(), ATATwinBuildingsActor::MaxBuildings));
	State.SetBuildingCount(BuildingIds.Num());
	ChunkMap = A->GetChunkMap();
	A->SetColourProvider([this](int32 Building) { return State.GetColourSRGB(Building); });
	A->SetPickingEnabled(bTwinMode);
	PushColours();
	return Drawn;
}

void UTATwinStyleService::SetLayerForTest(const TArray<FString>& Ids, const TArray<int32>& TriCounts)
{
	BuildingIds = Ids;
	State.SetBuildingCount(Ids.Num());
	ChunkMap.Build(TriCounts);
	++GeometryBuilds;
}

void UTATwinStyleService::PushColours()
{
	++ColourRefreshes;
	if (ATATwinBuildingsActor* A = Actor.Get()) { A->RefreshColours(); }
}

bool UTATwinStyleService::SetColourBy(const TArray<FLinearColor>& Colours)
{
	if (!State.SetBaseColours(Colours)) { return false; }
	PushColours();
	return true;
}

void UTATwinStyleService::Isolate(const TSet<int32>& Keep) { State.Isolate(Keep); PushColours(); }
void UTATwinStyleService::ClearIsolation() { State.ClearIsolation(); PushColours(); }
void UTATwinStyleService::Highlight(int32 Building) { State.SetHighlight(Building); PushColours(); }
void UTATwinStyleService::Tint(int32 Building, const FLinearColor& TintColour) { State.SetTint(Building, TintColour); PushColours(); }
void UTATwinStyleService::ResetStyle() { State.Reset(); PushColours(); }

void UTATwinStyleService::SetTwinModeActive(bool bActive)
{
	bTwinMode = bActive;
	if (ATATwinBuildingsActor* A = Actor.Get()) { A->SetPickingEnabled(bActive); }
}

int32 UTATwinStyleService::ResolvePick(int32 Chunk, int32 Triangle)
{
	if (!bTwinMode) { return INDEX_NONE; }
	const int32 Building = ChunkMap.BuildingOfTriangle(Chunk, Triangle);
	if (Building != INDEX_NONE && BuildingIds.IsValidIndex(Building))
	{
		OnTwinBuildingClicked.Broadcast(Building, BuildingIds[Building]);
		return Building;
	}
	return INDEX_NONE;
}

int32 UTATwinStyleService::PickRay(const FVector& Start, const FVector& End)
{
	UWorld* World = GetWorld();
	ATATwinBuildingsActor* A = Actor.Get();
	if (!bTwinMode || !World || !A) { return INDEX_NONE; }
	FHitResult Hit;
	if (!World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility)) { return INDEX_NONE; }
	const int32 Building = A->ResolveHit(Hit.GetComponent(), Hit.FaceIndex);
	if (Building != INDEX_NONE && BuildingIds.IsValidIndex(Building))
	{
		OnTwinBuildingClicked.Broadcast(Building, BuildingIds[Building]);
		return Building;
	}
	return INDEX_NONE;
}

FString UTATwinStyleService::DescribeStatus() const
{
	return FString::Printf(TEXT("twin layer: %d buildings, %d chunks, %d geometry builds, %d colour refreshes, isolating=%s, picking=%s"),
		State.GetBuildingCount(), ChunkMap.GetChunkCount(), GeometryBuilds, ColourRefreshes, State.IsIsolating() ? TEXT("yes") : TEXT("no"), bTwinMode ? TEXT("on") : TEXT("off"));
}

static FAutoConsoleCommandWithWorldAndArgs GTATwinCmd(
	TEXT("ta.twin"),
	TEXT("Per-building twin layer. ta.twin isolate <n> | highlight <i> | reset | pick on|off | info"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		UTATwinStyleService* S = World ? World->GetSubsystem<UTATwinStyleService>() : nullptr;
		if (!S) { UE_LOG(LogTwinArchitect, Warning, TEXT("ta.twin: no twin layer in this world")); return; }
		const FString Cmd = Args.Num() > 0 ? Args[0].ToLower() : FString(TEXT("info"));
		if (Cmd == TEXT("isolate") && Args.Num() >= 2)
		{
			TSet<int32> Keep;
			const int32 N = FMath::Clamp(FCString::Atoi(*Args[1]), 0, S->GetState().GetBuildingCount());
			for (int32 i = 0; i < N; ++i) { Keep.Add(i); }
			S->Isolate(Keep);
		}
		else if (Cmd == TEXT("highlight") && Args.Num() >= 2) { S->Highlight(FCString::Atoi(*Args[1])); }
		else if (Cmd == TEXT("reset")) { S->ResetStyle(); }
		else if (Cmd == TEXT("pick")) { S->SetTwinModeActive(Args.Num() >= 2 && Args[1].ToLower() == TEXT("on")); }
		UE_LOG(LogTwinArchitect, Log, TEXT("ta.twin: %s"), *S->DescribeStatus());
	}));
