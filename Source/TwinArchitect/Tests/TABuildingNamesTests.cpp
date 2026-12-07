#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "Twin/TABuildingNames.h"
#include "Twin/TATwinData.h"
#include "UI/TABuildingNameWidget.h"
#include "UI/TAGuideBar.h"

// Building names over the 3D buildings (the reference look).

namespace TABuildingNamesTestsPrivate
{
	static FTABuildingNames::FCandidate Cand(const TCHAR* Name, double X, double Y, float Dist, float Height, bool bOn = true)
	{
		FTABuildingNames::FCandidate C;
		C.Name = Name; C.Screen = FVector2D(X, Y); C.DistanceM = Dist; C.HeightM = Height; C.bOnScreen = bOn;
		return C;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTABuildingNamesCoreTest, "TwinArchitect.BuildingNames.Core", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTABuildingNamesCoreTest::RunTest(const FString& Parameters)
{
	using namespace TABuildingNamesTestsPrivate;
	// Pill text.
	TestEqual(TEXT("a short name is kept"), FTABuildingNames::PillText(TEXT("Ezdan Towers - Tower 4")), FString(TEXT("Ezdan Towers - Tower 4")));
	const FString Long = TEXT("The Bentley Luxury Hotel and Suites by the sea in West Bay Doha");
	const FString Cut = FTABuildingNames::PillText(Long);
	TestTrue(TEXT("a long name is cut to 30 characters with ..."), Cut.Len() <= FTABuildingNames::MaxChars && Cut.EndsWith(TEXT("...")));
	TestEqual(TEXT("control characters and runs of spaces are cleaned"), FTABuildingNames::PillText(TEXT("  Al\tQassar \n  Tower  ")), FString(TEXT("Al Qassar Tower")));
	TestTrue(TEXT("a wider text gets a wider pill"), FTABuildingNames::PillWidthPx(TEXT("Olympic Tower")) > FTABuildingNames::PillWidthPx(TEXT("Qatar")));

	// Which labels fit: landmarks first, no overlap, nothing off screen or too far, stable order.
	TArray<FTABuildingNames::FCandidate> C = {
		Cand(TEXT("Small shop"), 500, 300, 400.f, 8.f),
		Cand(TEXT("Olympic Tower"), 500, 300, 900.f, 200.f),       // same place as the shop, much taller: wins
		Cand(TEXT("Al Qassar Tower"), 900, 400, 700.f, 120.f),
		Cand(TEXT("Far tower"), 300, 200, FTABuildingNames::MaxDistanceM + 100.f, 300.f),
		Cand(TEXT("Behind you"), 100, 100, 200.f, 150.f, false),
		Cand(TEXT("Nearby villa"), 1500, 700, 150.f, 6.f),
	};
	TArray<FTABuildingNames::FPlaced> P = FTABuildingNames::Pick(C);
	TestEqual(TEXT("overlapping, far and off-screen labels dropped"), P.Num(), 3);
	TestEqual(TEXT("the tallest comes first"), P[0].Text, FString(TEXT("Olympic Tower")));
	TestTrue(TEXT("the small shop under the tower is dropped"), !P.ContainsByPredicate([](const FTABuildingNames::FPlaced& X) { return X.Text == TEXT("Small shop"); }));
	TestTrue(TEXT("nothing far or behind the camera"), !P.ContainsByPredicate([](const FTABuildingNames::FPlaced& X) { return X.Text == TEXT("Far tower") || X.Text == TEXT("Behind you"); }));
	TestEqual(TEXT("the same input gives the same result (stable between frames)"), FTABuildingNames::Pick(C)[1].Text, P[1].Text);
	TArray<FTABuildingNames::FCandidate> Reversed = C; Algo::Reverse(Reversed);
	const TArray<FTABuildingNames::FPlaced> PR = FTABuildingNames::Pick(Reversed);
	bool bSame = PR.Num() == P.Num();
	for (int32 I = 0; bSame && I < P.Num(); ++I) { bSame = PR[I].Text == P[I].Text; }
	TestTrue(TEXT("and does not depend on the input order"), bSame);
	TestEqual(TEXT("a cap on the count"), FTABuildingNames::Pick(C, 1).Num(), 1);
	TestEqual(TEXT("no candidates, no labels"), FTABuildingNames::Pick({}).Num(), 0);
	TArray<FTABuildingNames::FCandidate> Bad = { Cand(TEXT(""), 10, 10, 100.f, 5.f), Cand(TEXT("NaN"), std::numeric_limits<double>::quiet_NaN(), 10, 100.f, 5.f), Cand(TEXT("Negative distance"), 10, 10, -5.f, 5.f) };
	TestEqual(TEXT("empty names, NaN positions and bad distances are ignored"), FTABuildingNames::Pick(Bad).Num(), 0);
	// Many candidates: never more than the cap and never overlapping.
	TArray<FTABuildingNames::FCandidate> Many;
	for (int32 I = 0; I < 400; ++I) { Many.Add(Cand(*FString::Printf(TEXT("Building %03d"), I), 50 + (I % 20) * 60, 40 + (I / 20) * 30, 500.f + I, 10.f + I % 7)); }
	const TArray<FTABuildingNames::FPlaced> PM = FTABuildingNames::Pick(Many);
	TestTrue(TEXT("at most the cap"), PM.Num() <= FTABuildingNames::MaxLabels && PM.Num() > 5);
	bool bOverlap = false;
	for (int32 A = 0; A < PM.Num(); ++A)
	{
		for (int32 B = A + 1; B < PM.Num(); ++B)
		{
			const FBox2D BA(PM[A].Screen - FVector2D(FTABuildingNames::PillWidthPx(PM[A].Text) * 0.5, 11.0), PM[A].Screen + FVector2D(FTABuildingNames::PillWidthPx(PM[A].Text) * 0.5, 11.0));
			const FBox2D BB(PM[B].Screen - FVector2D(FTABuildingNames::PillWidthPx(PM[B].Text) * 0.5, 11.0), PM[B].Screen + FVector2D(FTABuildingNames::PillWidthPx(PM[B].Text) * 0.5, 11.0));
			if (BA.Intersect(BB)) { bOverlap = true; }
		}
	}
	TestFalse(TEXT("no two pills overlap"), bOverlap);
	// Names stay off the UI and skip scripts the font cannot draw.
	const TArray<FBox2D> Ui = FTABuildingNames::UiBlockedRects(FVector2D(1920.0, 1080.0));
	TArray<FTABuildingNames::FCandidate> OnUi = { Cand(TEXT("Under the left panel"), 150, 400, 300.f, 100.f), Cand(TEXT("Under the top bar"), 900, 30, 300.f, 100.f), Cand(TEXT("Free tower"), 1000, 500, 300.f, 100.f) };
	const TArray<FTABuildingNames::FPlaced> PU = FTABuildingNames::Pick(OnUi, FTABuildingNames::MaxLabels, Ui);
	TestEqual(TEXT("labels under the panel and top bar are dropped"), PU.Num(), 1);
	TestTrue(TEXT("Latin names are drawable"), FTABuildingNames::IsDrawable(TEXT("Café Tower - 4")));
	TestFalse(TEXT("Arabic names are not drawable with this font"), FTABuildingNames::IsDrawable(TEXT("برج")));
	TestEqual(TEXT("an Arabic label is never placed"), FTABuildingNames::Pick({ Cand(TEXT("برج"), 900, 500, 300.f, 100.f) }).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTABuildingNamesDataTest, "TwinArchitect.BuildingNames.Data", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTABuildingNamesDataTest::RunTest(const FString& Parameters)
{
	// Synthetic: only real names, duplicates merged, junk dropped.
	FTATwinDataset D;
	auto Add = [&D](const TCHAR* Name, double Lat, double Lon, float H)
	{
		FTATwinBuilding B; B.Name = Name; B.Centroid = { Lat, Lon, 0.0 }; B.HeightM = H;
		D.Buildings.Add(B);
	};
	Add(TEXT("Olympic Tower"), 25.3200, 51.5300, 150.f);
	Add(TEXT("Olympic Tower"), 25.32001, 51.53001, 150.f); // the same building mapped twice, ~1 m apart
	Add(TEXT("Olympic Tower"), 25.3300, 51.5400, 20.f);     // another building with the same name elsewhere: kept
	Add(TEXT(""), 25.3, 51.5, 10.f);                        // no name: no label
	Add(TEXT("   "), 25.3, 51.5, 10.f);
	Add(TEXT("Bad place"), 95.0, 51.5, 10.f);               // impossible latitude
	Add(TEXT("NaN place"), std::numeric_limits<double>::quiet_NaN(), 51.5, 10.f);
	Add(TEXT("  Spaced \t name  "), 25.31, 51.51, -5.f);    // negative height repaired to 0
	const TArray<FTABuildingNames::FNamed> N = FTABuildingNames::NamedFrom(D);
	TestEqual(TEXT("three real names: the tower once there, once elsewhere, and the spaced one"), N.Num(), 3);
	TestTrue(TEXT("the spaced name is cleaned and the height repaired"), N.ContainsByPredicate([](const FTABuildingNames::FNamed& X) { return X.Name == TEXT("Spaced name") && X.HeightM == 0.f; }));
	TestEqual(TEXT("an empty dataset gives no names"), FTABuildingNames::NamedFrom(FTATwinDataset()).Num(), 0);

	// The real West Bay dataset: a good number of real names, none empty, all in the area.
	FTATwinDataset Real; FString Error;
	if (FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), Real, Error))
	{
		const TArray<FTABuildingNames::FNamed> RN = FTABuildingNames::NamedFrom(Real);
		AddInfo(FString::Printf(TEXT("West Bay: %d named buildings of %d"), RN.Num(), Real.Buildings.Num()));
		TestTrue(TEXT("at least 100 named buildings in the real data"), RN.Num() >= 100);
		bool bAllOk = true;
		for (const FTABuildingNames::FNamed& X : RN) { bAllOk &= !X.Name.IsEmpty() && X.Name.Len() <= 80 && X.Point.Lat > 25.0 && X.Point.Lat < 26.0 && X.Point.Lon > 51.0 && X.Point.Lon < 52.0; }
		TestTrue(TEXT("every name is real text inside the Doha area"), bAllOk);
	}
	else { AddInfo(TEXT("West Bay data not available: real-data part skipped.")); }
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTABuildingNamesWidgetTest, "TwinArchitect.BuildingNames.Widget", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTABuildingNamesWidgetTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTABuildingNameWidget* W = CreateWidget<UTABuildingNameWidget>(World, UTABuildingNameWidget::StaticClass());
	if (!TestNotNull(TEXT("widget"), W)) { return false; }
	W->SetContextWorld(World);
	W->TakeWidget();
	TestEqual(TEXT("a fixed pool is built once"), W->GetPoolSize(), UTABuildingNameWidget::PoolSize);
	TestEqual(TEXT("nothing visible at first"), W->GetVisibleCount(), 0);
	TArray<FTABuildingNames::FPlaced> Placed;
	for (int32 I = 0; I < 5; ++I) { FTABuildingNames::FPlaced P; P.Text = FString::Printf(TEXT("Tower %d"), I); P.Screen = FVector2D(100.0 + I * 150.0, 200.0); Placed.Add(P); }
	W->Present(Placed);
	TestEqual(TEXT("five shown"), W->GetVisibleCount(), 5);
	TestEqual(TEXT("with their text"), W->GetPillText(3), FString(TEXT("Tower 3")));
	Placed.SetNum(2);
	W->Present(Placed);
	TestEqual(TEXT("fewer labels hide the extra pills"), W->GetVisibleCount(), 2);
	TArray<FTABuildingNames::FPlaced> TooMany;
	for (int32 I = 0; I < UTABuildingNameWidget::PoolSize + 20; ++I) { FTABuildingNames::FPlaced P; P.Text = TEXT("x"); TooMany.Add(P); }
	W->Present(TooMany);
	TestEqual(TEXT("more than the pool shows the pool size, never crashes"), W->GetVisibleCount(), UTABuildingNameWidget::PoolSize);
	W->HideAll();
	TestEqual(TEXT("HideAll"), W->GetVisibleCount(), 0);

	// The guide bar's Names switch.
	UTAGuideBar* Bar = CreateWidget<UTAGuideBar>(World, UTAGuideBar::StaticClass());
	if (!TestNotNull(TEXT("guide bar"), Bar)) { return false; }
	Bar->SetContextWorld(World);
	Bar->TakeWidget();
	Bar->SetNamesOn(true);
	TestTrue(TEXT("names on"), Bar->AreNamesOn());
	Bar->SetNamesOn(false);
	TestFalse(TEXT("names off"), Bar->AreNamesOn());
	return true;
}
