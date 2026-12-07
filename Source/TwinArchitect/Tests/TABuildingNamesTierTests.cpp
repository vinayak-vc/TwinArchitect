#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "Twin/TABuildingNames.h"
#include "UI/TABuildingNameWidget.h"

// Names, round 2: tiers by camera height, roof pins, scale and fade with distance, the focus (hovered / selected) label, hysteresis and the fades.

namespace TANamesTierTestsPrivate
{
	static FTABuildingNames::FCandidate Cand(const TCHAR* Name, double X, double Y, float Dist, float Height, int32 Focus = 0, bool bWas = false)
	{
		FTABuildingNames::FCandidate C;
		C.Name = Name; C.Screen = FVector2D(X, Y); C.DistanceM = Dist; C.HeightM = Height; C.bOnScreen = true;
		C.WorldCm = FVector(X * 100.0, Y * 100.0, 0.0); C.FocusKind = Focus; C.bWasShown = bWas;
		return C;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTANamesTierTest, "TwinArchitect.BuildingNames.Tiers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTANamesTierTest::RunTest(const FString& Parameters)
{
	using namespace TANamesTierTestsPrivate;
	// Higher camera: fewer names, only tall buildings, a longer reach.
	const FTABuildingNames::FTier High = FTABuildingNames::TierFor(4000.0), Mid = FTABuildingNames::TierFor(1500.0), Low = FTABuildingNames::TierFor(700.0), Street = FTABuildingNames::TierFor(120.0);
	TestTrue(TEXT("the count grows as the camera comes down"), High.MaxCount < Mid.MaxCount && Mid.MaxCount < Low.MaxCount && Low.MaxCount < Street.MaxCount);
	TestTrue(TEXT("the height limit falls"), High.MinHeightM > Mid.MinHeightM && Mid.MinHeightM > Low.MinHeightM && Low.MinHeightM > Street.MinHeightM && Street.MinHeightM == 0.f);
	TestTrue(TEXT("from high up only a few landmarks"), High.MaxCount <= 12 && High.MinHeightM >= 80.f);
	TestEqual(TEXT("at street level up to the pool"), Street.MaxCount, FTABuildingNames::MaxLabels);

	// Scale and fade with distance.
	TestEqual(TEXT("near names are full size"), FTABuildingNames::ScaleFor(100.f), 1.f, 1e-4f);
	TestTrue(TEXT("far names are smaller, but readable"), FTABuildingNames::ScaleFor(4500.f) < 0.7f && FTABuildingNames::ScaleFor(4500.f) > 0.5f);
	TestEqual(TEXT("fully visible in the first three quarters of the range"), FTABuildingNames::DistanceAlphaFor(1000.f, 4000.f), 1.f, 1e-4f);
	TestEqual(TEXT("gone at the end of the range"), FTABuildingNames::DistanceAlphaFor(4000.f, 4000.f), 0.f, 1e-4f);
	const float Mid1 = FTABuildingNames::DistanceAlphaFor(3500.f, 4000.f);
	TestTrue(TEXT("fading in between"), Mid1 > 0.f && Mid1 < 1.f);

	// The tiered pick: a tower beats a shop, the height limit drops the shop high up, the count caps.
	TArray<FTABuildingNames::FCandidate> C = { Cand(TEXT("Tower A"), 800, 300, 2000.f, 200.f), Cand(TEXT("Shop"), 1200, 300, 2000.f, 8.f), Cand(TEXT("Tower B"), 1600, 300, 2000.f, 150.f), Cand(TEXT("Tower C"), 2000, 300, 2000.f, 120.f) };
	TArray<FTABuildingNames::FPlaced> P = FTABuildingNames::PickTiered(C, High, false, {}, FTABuildingNames::PinPx);
	TestTrue(TEXT("high up: the towers only"), P.Num() == 3 && !P.ContainsByPredicate([](const FTABuildingNames::FPlaced& X) { return X.Text == TEXT("Shop"); }));
	// (street level reaches 1.4 km, so these are closer)
	TArray<FTABuildingNames::FCandidate> Near = { Cand(TEXT("Tower A"), 800, 300, 600.f, 200.f), Cand(TEXT("Shop"), 1200, 300, 600.f, 8.f), Cand(TEXT("Tower B"), 1600, 300, 600.f, 150.f), Cand(TEXT("Tower C"), 2000, 300, 600.f, 120.f) };
	P = FTABuildingNames::PickTiered(Near, Street, false, {}, FTABuildingNames::PinPx);
	TestEqual(TEXT("at street level the shop gets one too"), P.Num(), 4);
	FTABuildingNames::FTier Two = Street; Two.MaxCount = 2;
	TestEqual(TEXT("the tier's count caps the labels"), FTABuildingNames::PickTiered(Near, Two, false, {}, FTABuildingNames::PinPx).Num(), 2);

	// Roof pin: the pill stands above the roof point, and the label follows its world point.
	TArray<FTABuildingNames::FPlaced> One = FTABuildingNames::PickTiered({ Cand(TEXT("Pinned"), 900, 600, 100.f, 90.f) }, Street, false, {}, FTABuildingNames::PinPx);
	if (TestEqual(TEXT("one label"), One.Num(), 1))
	{
		TestTrue(TEXT("the pill is above the roof point"), One[0].Screen.Y < One[0].Anchor.Y - FTABuildingNames::PinPx * 0.9f);
		TestTrue(TEXT("with a world point to follow"), One[0].bHasWorld && One[0].WorldCm.X == 90000.0);
		TestEqual(TEXT("and the same key every pass"), One[0].Key, FTABuildingNames::PickTiered({ Cand(TEXT("Pinned"), 905, 603, 100.f, 90.f) }, Street, false, {}, FTABuildingNames::PinPx)[0].Key);
	}

	// Focus: the hovered / selected label is always shown, even over the height limit and in hover-only mode, with the full name, first.
	const FString LongName = TEXT("The Bentley Luxury Hotel and Suites by the sea in West Bay Doha");
	TArray<FTABuildingNames::FCandidate> F = { Cand(TEXT("Tower A"), 800, 300, 2000.f, 200.f), Cand(*LongName, 800, 305, 2000.f, 6.f, 1) };
	P = FTABuildingNames::PickTiered(F, High, false, {}, FTABuildingNames::PinPx);
	TestTrue(TEXT("a hovered 6 m building is labelled from high up"), P.ContainsByPredicate([&LongName](const FTABuildingNames::FPlaced& X) { return X.FocusKind == 1 && X.Text == LongName; }));
	TestEqual(TEXT("and comes first"), P[0].FocusKind, 1);
	P = FTABuildingNames::PickTiered(F, High, true, {}, FTABuildingNames::PinPx);
	TestTrue(TEXT("hover-only mode shows just the focus label"), P.Num() == 1 && P[0].FocusKind == 1);
	TestEqual(TEXT("hover-only with nothing hovered shows nothing"), FTABuildingNames::PickTiered({ Cand(TEXT("Tower A"), 800, 300, 2000.f, 200.f) }, High, true, {}, FTABuildingNames::PinPx).Num(), 0);
	TestTrue(TEXT("a normal label's name is cut, the focus name is whole"), FTABuildingNames::PillText(LongName).EndsWith(TEXT("...")) && FTABuildingNames::FullText(LongName) == LongName);

	// Hysteresis: a label that was shown stays a little past the limits.
	const FTABuildingNames::FCandidate Edge = Cand(TEXT("Edge tower"), 800, 300, High.MaxDistanceM * 1.08f, High.MinHeightM * 0.9f, 0, true);
	TestEqual(TEXT("a shown label survives just outside the limits"), FTABuildingNames::PickTiered({ Edge }, High, false, {}, FTABuildingNames::PinPx).Num(), 1);
	FTABuildingNames::FCandidate Fresh = Edge; Fresh.bWasShown = false;
	TestEqual(TEXT("a new one does not appear there"), FTABuildingNames::PickTiered({ Fresh }, High, false, {}, FTABuildingNames::PinPx).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTANamesFadeTest, "TwinArchitect.BuildingNames.Fades", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTANamesFadeTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTABuildingNameWidget* W = CreateWidget<UTABuildingNameWidget>(World, UTABuildingNameWidget::StaticClass());
	if (!TestNotNull(TEXT("widget"), W)) { return false; }
	W->TakeWidget();
	auto Label = [](const TCHAR* Name, float X)
	{
		FTABuildingNames::FPlaced P;
		P.Text = Name; P.Key = Name; P.bHasWorld = true; P.WorldCm = FVector(X, 0, 0); P.Anchor = FVector2D(X, 400); P.Screen = FVector2D(X, 360); P.Scale = 1.f; P.DistanceAlpha = 1.f;
		return P;
	};
	W->Present({ Label(TEXT("A"), 300), Label(TEXT("B"), 600) });
	TestEqual(TEXT("two wanted"), W->GetVisibleCount(), 2);
	TestEqual(TEXT("they start invisible"), W->GetAlphaOf(TEXT("A")), 0.f, 1e-4f);
	W->AdvanceFades(0.1f);
	const float A1 = W->GetAlphaOf(TEXT("A"));
	TestTrue(TEXT("and fade in over a fraction of a second"), A1 > 0.2f && A1 < 1.f);
	W->AdvanceFades(0.5f);
	TestEqual(TEXT("fully in"), W->GetAlphaOf(TEXT("A")), 1.f, 1e-4f);
	W->Present({ Label(TEXT("A"), 310) });
	TestEqual(TEXT("one label dropped from the set"), W->GetVisibleCount(), 1);
	TestEqual(TEXT("it is still there, fading out (not cut)"), W->GetAlphaOf(TEXT("B")), 1.f, 1e-4f);
	W->AdvanceFades(0.05f);
	TestTrue(TEXT("fading"), W->GetAlphaOf(TEXT("B")) < 1.f && W->GetAlphaOf(TEXT("B")) > 0.f);
	W->AdvanceFades(0.5f);
	TestEqual(TEXT("and gone"), W->GetAlphaOf(TEXT("B")), 0.f, 1e-4f);
	TestEqual(TEXT("the kept label did not restart its fade"), W->GetAlphaOf(TEXT("A")), 1.f, 1e-4f);
	return true;
}
