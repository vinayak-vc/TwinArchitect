#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "UI/TAModelGallery.h"

// BT-138: the model gallery.

namespace TAGalleryTestsPrivate
{
	static FTAModelEntry Entry(const TCHAR* Id, const TCHAR* Name, const FVector& Size = FVector(12.0, 8.0, 6.0))
	{
		FTAModelEntry E;
		E.Id = Id; E.Name = Name; E.SizeM = Size;
		return E;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelGalleryRulesTest, "TwinArchitect.Gallery.Rules", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAModelGalleryRulesTest::RunTest(const FString& Parameters)
{
	using namespace TAGalleryTestsPrivate;
	// Tiles: sorted by name, unsafe ids dropped, caption from the size.
	const TArray<FTAModelEntry> Models = { Entry(TEXT("b2"), TEXT("villa")), Entry(TEXT("a1"), TEXT("Apartment")), Entry(TEXT("../evil"), TEXT("bad")), Entry(TEXT("c3"), TEXT(""), FVector::ZeroVector), Entry(TEXT("d4"), TEXT("Villa")) };
	const TArray<FTAModelGallery::FTile> Tiles = FTAModelGallery::Tiles(Models);
	TestEqual(TEXT("the unsafe id is dropped"), Tiles.Num(), 4);
	TestEqual(TEXT("sorted by name, case-insensitive: Apartment first"), Tiles[0].Name, FString(TEXT("Apartment")));
	TestEqual(TEXT("a model without a name shows its id"), Tiles[1].Name, FString(TEXT("c3")));
	TestEqual(TEXT("a size caption in metres"), Tiles[0].Caption, FString(TEXT("12 x 8 x 6 m")));
	TestTrue(TEXT("no size, no caption"), Tiles[1].Caption.IsEmpty());
	TestTrue(TEXT("equal names fall back to the id (stable order)"), Tiles[2].Id == TEXT("b2") && Tiles[3].Id == TEXT("d4"));
	TestEqual(TEXT("an empty library gives no tiles"), FTAModelGallery::Tiles({}).Num(), 0);

	// Point validity.
	TestTrue(TEXT("Doha is valid"), FTAModelGallery::IsPointValid({ 25.306, 51.5216, 0.0 }));
	TestFalse(TEXT("null island is no place"), FTAModelGallery::IsPointValid({ 0.0, 0.0, 0.0 }));
	TestFalse(TEXT("latitude out of range"), FTAModelGallery::IsPointValid({ 91.0, 10.0, 0.0 }));
	TestFalse(TEXT("longitude out of range"), FTAModelGallery::IsPointValid({ 10.0, -181.0, 0.0 }));
	TestFalse(TEXT("NaN"), FTAModelGallery::IsPointValid({ std::numeric_limits<double>::quiet_NaN(), 10.0, 0.0 }));
	TestFalse(TEXT("infinity"), FTAModelGallery::IsPointValid({ 10.0, std::numeric_limits<double>::infinity(), 0.0 }));

	// Spiral: copy 0 on the site, the rest at least 5 m from every other copy, all close to the site, all valid.
	const FTAGeoPoint Site{ 25.306, 51.5216, 0.0 };
	TestTrue(TEXT("copy 0 is the site itself"), FTAModelGallery::SpiralOffsetM(0).IsNearlyZero() && FMath::IsNearlyEqual(FTAModelGallery::SpiralPoint(Site, 0).Lat, Site.Lat));
	TArray<FVector2D> Offsets;
	for (int32 N = 0; N < 30; ++N) { Offsets.Add(FTAModelGallery::SpiralOffsetM(N)); }
	double MinGap = 1e9;
	for (int32 A = 0; A < Offsets.Num(); ++A) { for (int32 B = A + 1; B < Offsets.Num(); ++B) { MinGap = FMath::Min(MinGap, (Offsets[A] - Offsets[B]).Size()); } }
	TestTrue(*FString::Printf(TEXT("no two of the first 30 copies are closer than 5 m (%.1f m)"), MinGap), MinGap > 5.0);
	for (int32 N = 0; N < 30; ++N)
	{
		const FTAGeoPoint P = FTAModelGallery::SpiralPoint(Site, N);
		TestTrue(TEXT("every spiral point is valid"), FTAModelGallery::IsPointValid(P));
		TestTrue(TEXT("and within 50 m of the site"), FTAModelGallery::CountNear({ P }, Site, 50.0) == 1);
	}
	TestTrue(TEXT("a negative index is the site"), FTAModelGallery::SpiralOffsetM(-5).IsNearlyZero());
	// Near the pole the longitude step must not explode.
	const FTAGeoPoint Pole = FTAModelGallery::SpiralPoint({ 89.9999, 10.0, 0.0 }, 5);
	TestTrue(TEXT("near the pole the longitude stays finite"), FMath::IsFinite(Pole.Lon) && FMath::Abs(Pole.Lon - 10.0) < 5.0);

	// CountNear.
	TArray<FTAGeoPoint> Existing = { Site, FTAModelGallery::SpiralPoint(Site, 1), { 25.4, 51.6, 0.0 } };
	TestEqual(TEXT("two copies within 40 m, the far one not counted"), FTAModelGallery::CountNear(Existing, Site, 40.0), 2);
	TestEqual(TEXT("nothing to count"), FTAModelGallery::CountNear({}, Site, 40.0), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelGalleryWidgetTest, "TwinArchitect.Gallery.Widget", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAModelGalleryWidgetTest::RunTest(const FString& Parameters)
{
	using namespace TAGalleryTestsPrivate;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTAModelGallery* G = CreateWidget<UTAModelGallery>(World, UTAModelGallery::StaticClass());
	if (!TestNotNull(TEXT("gallery"), G)) { return false; }
	G->SetContextWorld(World);
	TArray<FTAModelEntry> Library = { Entry(TEXT("v1"), TEXT("Villa")), Entry(TEXT("t1"), TEXT("Tower")) };
	FString PlacedAtSite, Dropped;
	int32 Closed = 0, More = 0;
	G->ModelProvider = [&Library]() { return Library; };
	G->OnPlaceAtSite = [&PlacedAtSite](const FString& Id) { PlacedAtSite = Id; };
	G->OnDropped = [&Dropped](const FString& Id) { Dropped = Id; };
	G->OnClosed = [&Closed]() { ++Closed; };
	G->OnMore = [&More]() { ++More; };
	G->TakeWidget();

	TestFalse(TEXT("closed at first"), G->IsOpen());
	TestFalse(TEXT("nothing can be placed while closed (no tiles yet)"), G->PlaceAtSite(TEXT("v1")));
	G->Open();
	TestTrue(TEXT("open"), G->IsOpen());
	TestEqual(TEXT("one tile per model"), G->GetTileCount(), 2);
	TestEqual(TEXT("sorted: Tower before Villa"), G->GetTiles()[0].Name, FString(TEXT("Tower")));
	TestTrue(TEXT("a click places at the site"), G->PlaceAtSite(TEXT("v1")) && PlacedAtSite == TEXT("v1"));
	TestTrue(TEXT("a drop places at the cursor"), G->DropOnMap(TEXT("t1")) && Dropped == TEXT("t1"));
	PlacedAtSite.Empty();
	TestFalse(TEXT("an unknown id is refused"), G->PlaceAtSite(TEXT("zz")));
	TestFalse(TEXT("and does not reach the owner"), !PlacedAtSite.IsEmpty());
	TestFalse(TEXT("a path-like id is refused"), G->DropOnMap(TEXT("../v1")));
	Library.Add(Entry(TEXT("g1"), TEXT("Garage")));
	G->Refresh();
	TestEqual(TEXT("Refresh picks up a new model"), G->GetTileCount(), 3);
	Library.Reset();
	G->Refresh();
	TestEqual(TEXT("an empty library shows no tiles (and an explanation)"), G->GetTileCount(), 0);
	G->Toggle();
	TestFalse(TEXT("Toggle closes"), G->IsOpen());
	TestEqual(TEXT("the owner is told once"), Closed, 1);
	G->Toggle();
	TestTrue(TEXT("Toggle opens"), G->IsOpen());
	G->Close();
	G->Close();
	TestEqual(TEXT("closing twice tells the owner once more only"), Closed, 2);
	return true;
}
