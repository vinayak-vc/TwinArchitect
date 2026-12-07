#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Tests/AutomationEditorCommon.h"
#include "Twin/TATwinBuildingsActor.h"
#include "Twin/TATwinStyle.h"
#include "Twin/TATwinStyleService.h"

// BT-68: the per-building twin layer core - id <-> triangle mapping, isolate / dim, recolour without rebuilding geometry, picking.

namespace TATwinStyleTestsPrivate
{
	/** 1000 buildings with 12 triangles each, except every 7th which has none (not drawn). */
	static TArray<int32> Counts(int32 N = 1000)
	{
		TArray<int32> C;
		for (int32 i = 0; i < N; ++i) { C.Add(i % 7 == 6 ? 0 : 12); }
		return C;
	}
	static TArray<FString> Ids(int32 N = 1000)
	{
		TArray<FString> Out;
		for (int32 i = 0; i < N; ++i) { Out.Add(FString::Printf(TEXT("b%d"), i)); }
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTATwinChunkMapTest, "TwinArchitect.TwinLayer.ChunkMap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTATwinChunkMapTest::RunTest(const FString& Parameters)
{
	using namespace TATwinStyleTestsPrivate;
	FTATwinChunkMap Map;
	const TArray<int32> C = Counts();
	Map.Build(C);
	TestEqual(TEXT("1000 buildings in chunks of 256 = 4 chunks"), Map.GetChunkCount(), 4);
	TestEqual(TEXT("building count"), Map.GetBuildingCount(), 1000);
	for (int32 k = 0; k < Map.GetChunkCount(); ++k) { TestTrue(TEXT("a chunk holds at most 256 buildings"), Map.BuildingsInChunk(k).Num() <= FTATwinChunkMap::MaxPerChunk); }
	// Every drawn building maps its first and last triangle back to itself; triangle runs do not overlap.
	bool bAllOk = true;
	for (int32 i = 0; i < C.Num(); ++i)
	{
		const FTATwinChunkMap::FSlot S = Map.GetSlot(i);
		if (C[i] == 0) { bAllOk &= S.Chunk == INDEX_NONE; continue; }
		bAllOk &= S.Chunk == i / 256 && S.TriCount == 12;
		bAllOk &= Map.BuildingOfTriangle(S.Chunk, S.FirstTri) == i;
		bAllOk &= Map.BuildingOfTriangle(S.Chunk, S.FirstTri + S.TriCount - 1) == i;
	}
	TestTrue(TEXT("id <-> triangle mapping round-trips for every building"), bAllOk);
	// Building 6 has no triangles: the triangle after the run of building 5 belongs to building 7, never 6.
	const FTATwinChunkMap::FSlot S5 = Map.GetSlot(5);
	TestEqual(TEXT("the first triangle after building 5 is the one of building 7"), Map.BuildingOfTriangle(0, S5.FirstTri + S5.TriCount), 7);
	TestEqual(TEXT("a triangle past the end of a chunk is nothing"), Map.BuildingOfTriangle(0, Map.GetChunkTriangles(0)), (int32)INDEX_NONE);
	TestEqual(TEXT("a negative triangle is nothing"), Map.BuildingOfTriangle(0, -1), (int32)INDEX_NONE);
	TestEqual(TEXT("a bad chunk is nothing"), Map.BuildingOfTriangle(9, 0), (int32)INDEX_NONE);
	TestEqual(TEXT("a bad building has no slot"), Map.GetSlot(5000).Chunk, (int32)INDEX_NONE);
	FTATwinChunkMap Empty;
	Empty.Build({});
	TestEqual(TEXT("no chunks for no buildings"), Empty.GetChunkCount(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTATwinStyleStateTest, "TwinArchitect.TwinLayer.Style",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTATwinStyleStateTest::RunTest(const FString& Parameters)
{
	FTATwinStyleState S;
	S.SetBuildingCount(10);
	const uint32 Geo0 = S.GetGeometryRevision();
	TArray<FLinearColor> Base;
	for (int32 i = 0; i < 10; ++i) { Base.Add(FLinearColor(i / 10.f, 0.2f, 0.4f, 1.f)); }
	TestFalse(TEXT("a wrong-sized colour array is refused"), S.SetBaseColours({ FLinearColor::Red }));
	TestTrue(TEXT("colour-by accepted"), S.SetBaseColours(Base));
	TestTrue(TEXT("each building shows its colour"), S.GetColour(3).Equals(Base[3]));

	// Isolate: matches keep their colour, the rest are the dim navy.
	S.Isolate(TSet<int32>({ 2, 4 }));
	TestTrue(TEXT("isolating"), S.IsIsolating());
	TestTrue(TEXT("kept building keeps colour"), S.GetColour(2).Equals(Base[2]));
	TestTrue(TEXT("others are dim"), S.GetColour(5).Equals(FTATwinStyleState::DimColour()));
	S.ClearIsolation();
	TestTrue(TEXT("clearing restores colours"), S.GetColour(5).Equals(Base[5]));
	S.Isolate(TSet<int32>());
	TestFalse(TEXT("isolating nothing means no isolation"), S.IsIsolating());

	// Highlight beats dim; tint multiplies; reset clears all of it but keeps the colour-by.
	S.Isolate(TSet<int32>({ 1 }));
	S.SetHighlight(7);
	TestTrue(TEXT("a highlighted building is bright even when dimmed out"), S.GetColour(7).Equals(FTATwinStyleState::HighlightColour()));
	S.ClearIsolation();
	S.SetTint(3, FLinearColor(0.5f, 0.5f, 0.5f, 1.f));
	TestEqual(TEXT("tint multiplies"), S.GetColour(3).G, Base[3].G * 0.5f, 0.001f);
	S.SetTint(3, FLinearColor::White);
	TestTrue(TEXT("a white tint removes it"), S.GetColour(3).Equals(Base[3]));
	S.SetTint(3, FLinearColor(0.5f, 0.5f, 0.5f, 1.f));
	S.Isolate(TSet<int32>({ 1 }));
	S.Reset();
	TestTrue(TEXT("reset: not isolating"), !S.IsIsolating() && S.GetHighlight() == INDEX_NONE);
	TestTrue(TEXT("reset: tint gone, colour-by kept"), S.GetColour(3).Equals(Base[3]));
	S.SetHighlight(99);
	TestEqual(TEXT("a bad highlight is ignored"), S.GetHighlight(), (int32)INDEX_NONE);
	TestTrue(TEXT("an unknown building shows the dim colour"), S.GetColour(-4).Equals(FTATwinStyleState::DimColour()));

	// Style changes bump the colour revision only - never the geometry revision.
	TestEqual(TEXT("the geometry revision never moved"), S.GetGeometryRevision(), Geo0);
	const uint32 Col0 = S.GetColourRevision();
	S.Isolate(TSet<int32>({ 1 }));
	TestTrue(TEXT("the colour revision moved"), S.GetColourRevision() > Col0);
	S.SetBuildingCount(20);
	TestTrue(TEXT("a new building set bumps the geometry revision"), S.GetGeometryRevision() > Geo0);

	// Speed: 20,000 buildings, one colour-by + one isolate + a full read of every colour.
	S.SetBuildingCount(20000);
	TArray<FLinearColor> Big;
	Big.Init(FLinearColor::Green, 20000);
	TSet<int32> Keep;
	for (int32 i = 0; i < 20000; i += 3) { Keep.Add(i); }
	const double T0 = FPlatformTime::Seconds();
	S.SetBaseColours(Big);
	S.Isolate(Keep);
	uint32 Sum = 0;
	for (int32 i = 0; i < 20000; ++i) { Sum += S.GetColourSRGB(i).G; }
	const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
	AddInfo(FString::Printf(TEXT("20,000 buildings: colour-by + isolate + full colour read = %.1f ms (checksum %u)"), Ms, Sum));
	TestTrue(TEXT("recolouring 20,000 buildings is well under a frame budget"), Ms < 100.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTATwinStyleServiceTest, "TwinArchitect.TwinLayer.Service",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTATwinStyleServiceTest::RunTest(const FString& Parameters)
{
	using namespace TATwinStyleTestsPrivate;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTATwinStyleService* Svc = World ? World->GetSubsystem<UTATwinStyleService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Svc)) { return false; }
	Svc->SetLayerForTest(Ids(), Counts());
	TestTrue(TEXT("a layer exists"), Svc->HasLayer());
	TestEqual(TEXT("geometry built once"), Svc->GetGeometryBuildCount(), 1);

	// Recolour, isolate, highlight and reset never build geometry again.
	TArray<FLinearColor> Colours;
	Colours.Init(FLinearColor::Blue, 1000);
	TestTrue(TEXT("colour-by"), Svc->SetColourBy(Colours));
	Svc->Isolate(TSet<int32>({ 1, 2, 3 }));
	Svc->Highlight(2);
	Svc->Tint(1, FLinearColor::Red);
	Svc->ResetStyle();
	Svc->ClearIsolation();
	TestEqual(TEXT("still one geometry build after six style changes"), Svc->GetGeometryBuildCount(), 1);
	TestTrue(TEXT("but the colours were refreshed each time"), Svc->GetColourRefreshCount() >= 6);
	TestFalse(TEXT("a wrong-sized colour-by is refused"), Svc->SetColourBy({ FLinearColor::Red }));

	// Picking: only live in twin mode; resolves the triangle to a building id and fires the event.
	int32 ClickedIndex = INDEX_NONE;
	FString ClickedId;
	Svc->OnTwinBuildingClicked.AddLambda([&](int32 I, const FString& Id) { ClickedIndex = I; ClickedId = Id; });
	const FTATwinChunkMap::FSlot S9 = Svc->GetChunkMap().GetSlot(9);
	TestEqual(TEXT("not in twin mode: a pick does nothing"), Svc->ResolvePick(S9.Chunk, S9.FirstTri + 1), (int32)INDEX_NONE);
	TestEqual(TEXT("and no event"), ClickedIndex, (int32)INDEX_NONE);
	Svc->SetTwinModeActive(true);
	TestEqual(TEXT("twin mode: the pick resolves building 9"), Svc->ResolvePick(S9.Chunk, S9.FirstTri + 1), 9);
	TestEqual(TEXT("the event carries the index"), ClickedIndex, 9);
	TestEqual(TEXT("and the id"), ClickedId, FString(TEXT("b9")));
	ClickedIndex = INDEX_NONE;
	TestEqual(TEXT("a miss resolves nothing"), Svc->ResolvePick(0, 999999), (int32)INDEX_NONE);
	TestEqual(TEXT("and fires nothing"), ClickedIndex, (int32)INDEX_NONE);
	Svc->SetTwinModeActive(false);
	TestEqual(TEXT("leaving twin mode switches picking off again"), Svc->ResolvePick(S9.Chunk, S9.FirstTri), (int32)INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTATwinBuildingsActorTest, "TwinArchitect.TwinLayer.Actor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTATwinBuildingsActorTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	// 300 square buildings on a grid (lat/lon used as metres/100000 so a degree-free mapping is enough): two chunks.
	FTATwinDataset Data;
	for (int32 i = 0; i < 300; ++i)
	{
		FTATwinBuilding B;
		B.Id = FString::Printf(TEXT("t%d"), i);
		const double X = (i % 20) * 30.0, Y = (i / 20) * 30.0;
		B.Centroid.Lat = Y + 10.0; B.Centroid.Lon = X + 10.0;
		for (const FVector2D& Corner : { FVector2D(0, 0), FVector2D(20, 0), FVector2D(20, 20), FVector2D(0, 20) })
		{
			FTAGeoPoint P; P.Lat = Y + Corner.Y; P.Lon = X + Corner.X;
			B.Footprint.Add(P);
		}
		B.HeightM = 12.f;
		Data.Buildings.Add(B);
	}
	ATATwinBuildingsActor* Actor = World->SpawnActor<ATATwinBuildingsActor>(FVector::ZeroVector, FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("actor"), Actor)) { return false; }
	const int32 Drawn = Actor->BuildGeometry(Data,
		[](const FTAGeoPoint& P) { return FVector(P.Lon * 100.0, P.Lat * 100.0, 0.0); },
		[](double, double) { return 0.0; });
	TestEqual(TEXT("all buildings drawn"), Drawn, 300);
	TestEqual(TEXT("300 buildings = 2 chunks"), Actor->GetChunkCount(), 2);
	TestTrue(TEXT("triangles exist"), Actor->GetTriangleCount() > 300 * 8);
	const FTATwinChunkMap& Map = Actor->GetChunkMap();
	const FTATwinChunkMap::FSlot S = Map.GetSlot(280);
	TestEqual(TEXT("building 280 is in chunk 1"), S.Chunk, 1);
	TestEqual(TEXT("its first triangle resolves to it"), Map.BuildingOfTriangle(S.Chunk, S.FirstTri), 280);
	// Recolouring through the provider never changes the geometry.
	const int32 Tris = Actor->GetTriangleCount();
	int32 Calls = 0;
	Actor->SetColourProvider([&Calls](int32) { ++Calls; return FColor::Red; });
	Actor->RefreshColours();
	TestEqual(TEXT("same triangles after a colour refresh"), Actor->GetTriangleCount(), Tris);
	Actor->SetPickingEnabled(true);
	Actor->SetPickingEnabled(false);
	TestEqual(TEXT("a hit on a component that is not ours resolves nothing"), Actor->ResolveHit(nullptr, 0), (int32)INDEX_NONE);
	Actor->Destroy();
	return true;
}
