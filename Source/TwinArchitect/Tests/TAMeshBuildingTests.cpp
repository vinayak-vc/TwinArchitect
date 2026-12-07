#include "Misc/AutomationTest.h"
#include "Core/TASettingsSubsystem.h"
#include "Twin/TAMeshBuilding.h"

// Buildings read from the Esri mesh (synthetic meshes of boxes: the real tiles need the map), and the setting that picks the source.

namespace TAMeshBuildingTestsPrivate
{
	/** A box (8 vertices of its own, 12 triangles) from Min to Max, in cm. */
	static void AddBox(TArray<FVector>& V, TArray<FIntVector>& T, const FVector& Min, const FVector& Max)
	{
		const int32 B = V.Num();
		for (int32 i = 0; i < 8; ++i) { V.Add(FVector((i & 1) ? Max.X : Min.X, (i & 2) ? Max.Y : Min.Y, (i & 4) ? Max.Z : Min.Z)); }
		const int32 Q[6][4] = { { 0, 1, 3, 2 }, { 4, 6, 7, 5 }, { 0, 4, 5, 1 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 5, 7, 3 } };
		for (const auto& F : Q) { T.Add(FIntVector(B + F[0], B + F[1], B + F[2])); T.Add(FIntVector(B + F[0], B + F[2], B + F[3])); }
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAMeshBuildingTest, "TwinArchitect.MeshBuilding.Pieces", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAMeshBuildingTest::RunTest(const FString& Parameters)
{
	using namespace TAMeshBuildingTestsPrivate;
	TArray<FVector> V;
	TArray<FIntVector> T;
	AddBox(V, T, FVector(0, 0, 0), FVector(3000, 2000, 6000));            // tower: 30 x 20 x 60 m
	AddBox(V, T, FVector(10000, 0, 0), FVector(12000, 2000, 1500));       // shop: 20 x 20 x 15 m, 70 m away
	AddBox(V, T, FVector(-50000, -50000, 0), FVector(50000, 50000, 100)); // a flat terrain plate 1 km wide, 1 m thick
	FTAMeshPieces P;
	if (!TestTrue(TEXT("pieces are built"), FTAMeshBuilding::BuildPieces(V, T, P))) { return false; }
	TestEqual(TEXT("three separate pieces"), P.Num(), 3);
	TestEqual(TEXT("every triangle belongs to a piece"), P.TriPiece.Num(), T.Num());
	TestFalse(TEXT("the first triangle and the 13th are different pieces"), P.TriPiece[0] == P.TriPiece[12]);

	FTAMeshBuildingShape S;
	TestTrue(TEXT("a point on the tower's wall finds the tower"), FTAMeshBuilding::ShapeAt(V, T, P, FVector(3000, 1000, 3000), S));
	TestEqual(TEXT("its height is 60 m"), S.HeightM, 60.f, 0.01f);
	TestEqual(TEXT("its outline is 30 x 20 m"), S.AreaM2, 600.f, 1.f);
	TestEqual(TEXT("the outline has four corners"), S.RingWorldCm.Num(), 4);
	TestTrue(TEXT("at the base"), S.RingWorldCm.Num() == 4 && FMath::IsNearlyEqual(S.RingWorldCm[0].Z, 0.0, 1.0));
	TestTrue(TEXT("centred on the footprint"), FMath::IsNearlyEqual(S.CentreCm.X, 1500.0, 1.0) && FMath::IsNearlyEqual(S.CentreCm.Y, 1000.0, 1.0));
	TestTrue(TEXT("the same point gives the same key"), [&]() { FTAMeshBuildingShape S2; FTAMeshBuilding::ShapeAt(V, T, P, FVector(3000, 1000, 3000), S2); return S2.Key == S.Key && !S.Key.IsEmpty(); }());
	TestTrue(TEXT("the shop is another building"), FTAMeshBuilding::ShapeAt(V, T, P, FVector(10000, 1000, 800), S) && FMath::Abs(S.HeightM - 15.f) < 0.01f);
	TestFalse(TEXT("a point far from every surface finds nothing"), FTAMeshBuilding::ShapeAt(V, T, P, FVector(6000, 1000, 3000), S));
	TestFalse(TEXT("the terrain plate does not look like a building"), FTAMeshBuilding::ShapeAt(V, T, P, FVector(0, 20000, 100), S));

	// Shapes of buildings.
	TestTrue(TEXT("a 60 m tower is a building"), FTAMeshBuilding::LooksLikeBuilding(FBox(FVector(0, 0, 0), FVector(3000, 2000, 6000))));
	TestFalse(TEXT("a 1 m slab is not"), FTAMeshBuilding::LooksLikeBuilding(FBox(FVector(0, 0, 0), FVector(3000, 2000, 100))));
	TestFalse(TEXT("a 1 km plate is not"), FTAMeshBuilding::LooksLikeBuilding(FBox(FVector(0, 0, 0), FVector(100000, 100000, 3000))));
	TestFalse(TEXT("an empty box is not"), FTAMeshBuilding::LooksLikeBuilding(FBox(ForceInit)));

	// Hull and area.
	const TArray<FVector2D> Hull = FTAMeshBuilding::ConvexHull({ FVector2D(0, 0), FVector2D(10, 0), FVector2D(10, 10), FVector2D(0, 10), FVector2D(5, 5), FVector2D(2, 3), FVector2D(10, 5) });
	TestEqual(TEXT("the hull of a square with inner points"), Hull.Num(), 4);
	TestEqual(TEXT("area 100"), FTAMeshBuilding::PolygonArea(Hull), 100.0, 1e-6);
	TestFalse(TEXT("an empty mesh makes no pieces"), FTAMeshBuilding::BuildPieces({}, {}, P));

	// Two boxes that share a wall (vertices at the same places) are one piece: a block of attached buildings is one highlight.
	TArray<FVector> V2; TArray<FIntVector> T2;
	AddBox(V2, T2, FVector(0, 0, 0), FVector(2000, 2000, 4000));
	AddBox(V2, T2, FVector(2000, 0, 0), FVector(4000, 2000, 4000));
	FTAMeshPieces P2;
	FTAMeshBuilding::BuildPieces(V2, T2, P2);
	TestEqual(TEXT("attached buildings weld into one piece"), P2.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAHighlightSourceSettingTest, "TwinArchitect.MeshBuilding.Setting", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAHighlightSourceSettingTest::RunTest(const FString& Parameters)
{
	FTASettingsData D;
	TestEqual(TEXT("the Esri mesh is the default"), D.BuildingHighlightSource, FString(TEXT("esri")));
	TestTrue(TEXT("and is used"), D.UsesEsriMeshHighlight());
	D.BuildingHighlightSource = TEXT("osm");
	TestFalse(TEXT("the footprints can be chosen"), D.UsesEsriMeshHighlight());
	D.BuildingHighlightSource = TEXT("OSM");
	TestFalse(TEXT("in any case"), D.UsesEsriMeshHighlight());
	D.BuildingHighlightSource = TEXT("nonsense");
	TestTrue(TEXT("anything else is the Esri mesh"), D.UsesEsriMeshHighlight());
	return true;
}
