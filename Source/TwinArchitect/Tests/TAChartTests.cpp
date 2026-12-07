#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "Blueprint/UserWidget.h"
#include "UI/TAChartMath.h"
#include "UI/TACharts.h"

// BT-75: chart maths (angles, hit tests, number text) and the widgets' data / callbacks.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAChartMathTest, "TwinArchitect.Charts.Math",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAChartMathTest::RunTest(const FString& Parameters)
{
	// Slices plus gaps add up to 360 degrees.
	{
		const TArray<float> V = { 1220.f, 410.f, 96.f, 4.f };
		const TArray<FTADonutSlice> S = FTAChartMath::SliceAngles(V);
		float Sum = 0.f;
		for (const FTADonutSlice& X : S) { Sum += X.SweepDeg; }
		TestEqual(TEXT("sweeps plus 4 gaps = 360"), Sum + 4.f * FTAChartMath::DefaultGapDeg, 360.f, 0.01f);
		TestTrue(TEXT("the tiny class is still at least the minimum wide"), S[3].SweepDeg >= FTAChartMath::MinVisibleSweepDeg - 0.001f);
		TestTrue(TEXT("slices start in order"), S[1].StartDeg > S[0].StartDeg && S[2].StartDeg > S[1].StartDeg);
	}
	// A single value is a full ring with no gap; zero, negative and NaN get no width.
	{
		const TArray<FTADonutSlice> One = FTAChartMath::SliceAngles({ 0.f, 5.f, -2.f, NAN });
		TestEqual(TEXT("one value fills the ring"), One[1].SweepDeg, 360.f, 0.01f);
		TestEqual(TEXT("zero has no width"), One[0].SweepDeg, 0.f);
		TestEqual(TEXT("negative has no width"), One[2].SweepDeg, 0.f);
		TestEqual(TEXT("NaN has no width"), One[3].SweepDeg, 0.f);
		const TArray<FTADonutSlice> None = FTAChartMath::SliceAngles({ 0.f, 0.f });
		TestEqual(TEXT("all zero draws nothing"), None[0].SweepDeg + None[1].SweepDeg, 0.f);
		TestEqual(TEXT("empty input, empty output"), FTAChartMath::SliceAngles({}).Num(), 0);
	}
	// Angle convention: 0 at the top, clockwise.
	{
		const FVector2D C(100.f, 100.f);
		TestEqual(TEXT("top is 0"), FTAChartMath::AngleOf(C, FVector2D(100.f, 0.f)), 0.f, 0.01f);
		TestEqual(TEXT("right is 90"), FTAChartMath::AngleOf(C, FVector2D(200.f, 100.f)), 90.f, 0.01f);
		TestEqual(TEXT("bottom is 180"), FTAChartMath::AngleOf(C, FVector2D(100.f, 200.f)), 180.f, 0.01f);
		TestEqual(TEXT("left is 270"), FTAChartMath::AngleOf(C, FVector2D(0.f, 100.f)), 270.f, 0.01f);
	}
	// Donut hit test: ring only, the hole and the outside hit nothing.
	{
		const TArray<FTADonutSlice> S = FTAChartMath::SliceAngles({ 1.f, 1.f });
		const FVector2D C(100.f, 100.f);
		TestEqual(TEXT("right side of the ring is the first slice"), FTAChartMath::HitSlice(S, C, 60.f, 100.f, FVector2D(180.f, 100.f)), 0);
		TestEqual(TEXT("left side is the second"), FTAChartMath::HitSlice(S, C, 60.f, 100.f, FVector2D(20.f, 100.f)), 1);
		TestEqual(TEXT("the hole hits nothing"), FTAChartMath::HitSlice(S, C, 60.f, 100.f, C), (int32)INDEX_NONE);
		TestEqual(TEXT("outside hits nothing"), FTAChartMath::HitSlice(S, C, 60.f, 100.f, FVector2D(400.f, 100.f)), (int32)INDEX_NONE);
	}
	// Bars: equal widths, heights follow the values, hit test gives the index.
	{
		const TArray<float> V = { 10.f, 5.f, 0.f };
		const TArray<FTABarRect> R = FTAChartMath::BarLayout(V, 200.f, 100.f, 10.f, 18.f);
		if (!TestEqual(TEXT("three bars"), R.Num(), 3)) { return false; }
		TestTrue(TEXT("the biggest bar is the tallest (smaller BarTop)"), R[0].BarTop < R[1].BarTop && R[1].BarTop < R[2].BarTop + 0.001f);
		TestEqual(TEXT("equal widths"), (float)(R[0].Max.X - R[0].Min.X), (float)(R[1].Max.X - R[1].Min.X), 0.01f);
		TestEqual(TEXT("hit in the second bar"), FTAChartMath::HitBar(R, FVector2D((R[1].Min.X + R[1].Max.X) * 0.5f, 50.f)), 1);
		TestEqual(TEXT("hit in the gap"), FTAChartMath::HitBar(R, FVector2D(R[0].Max.X + 5.f, 50.f)), (int32)INDEX_NONE);
		TestEqual(TEXT("no bars for zero size"), FTAChartMath::BarLayout(V, 0.f, 100.f, 10.f, 18.f).Num(), 0);
	}
	TestEqual(TEXT("fraction"), FTAChartMath::Fraction(5.f, 10.f), 0.5f);
	TestEqual(TEXT("fraction with zero max"), FTAChartMath::Fraction(5.f, 0.f), 0.f);
	TestEqual(TEXT("fraction clamps"), FTAChartMath::Fraction(50.f, 10.f), 1.f);
	// Number text.
	TestEqual(TEXT("1,730"), FTAChartMath::FormatCount(1730), FString(TEXT("1,730")));
	TestEqual(TEXT("999"), FTAChartMath::FormatCount(999), FString(TEXT("999")));
	TestEqual(TEXT("1,000,000"), FTAChartMath::FormatCount(1000000), FString(TEXT("1,000,000")));
	TestEqual(TEXT("negative"), FTAChartMath::FormatCount(-12345), FString(TEXT("-12,345")));
	TestEqual(TEXT("one decimal"), FTAChartMath::FormatNumber(2.64, 1), FString(TEXT("2.6")));
	TestEqual(TEXT("grouped decimals"), FTAChartMath::FormatNumber(1234.56, 1), FString(TEXT("1,234.6")));
	TestEqual(TEXT("NaN shows a dash"), FTAChartMath::FormatNumber(NAN, 1), FString(TEXT("–")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAChartWidgetsTest, "TwinArchitect.Charts.Widgets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAChartWidgetsTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }

	const TArray<FTAChartSegment> Data = {
		{ TEXT("A"), 60.f, FLinearColor::Red }, { TEXT("B"), 30.f, FLinearColor::Green }, { TEXT("C"), 10.f, FLinearColor::Blue } };

	// Donut: the sweep, hit test, hover and click.
	UTADonutChart* Donut = CreateWidget<UTADonutChart>(World, UTADonutChart::StaticClass());
	if (!TestNotNull(TEXT("donut"), Donut)) { return false; }
	Donut->SetChartSize(200.f, 200.f);
	Donut->SetSegments(Data);
	Donut->SetCentre(TEXT("1,730"), TEXT("buildings"));
	TestEqual(TEXT("sweep starts at 0 when the data is new"), Donut->GetSweepAlpha(), 0.f);
	Donut->Advance(0.15f);
	TestEqual(TEXT("halfway after 0.15 s"), Donut->GetSweepAlpha(), 0.5f, 0.01f);
	Donut->Advance(1.f);
	TestEqual(TEXT("sweep finishes at 1"), Donut->GetSweepAlpha(), 1.f);
	Donut->SetSegments(Data);
	TestEqual(TEXT("the same data does not restart the sweep"), Donut->GetSweepAlpha(), 1.f);
	TestEqual(TEXT("centre value kept"), Donut->GetCentreValue(), FString(TEXT("1,730")));
	// The first slice starts at the top and runs clockwise: a point just right of 12 o'clock is slice 0.
	TestEqual(TEXT("ring right of the top hits A"), Donut->HitTestLocal(FVector2D(100.f + 10.f, 100.f - 90.f)), 0);
	TestEqual(TEXT("the hole hits nothing"), Donut->HitTestLocal(FVector2D(100.f, 100.f)), (int32)INDEX_NONE);
	// Segment C is the last one: just left of the top.
	TestEqual(TEXT("ring left of the top hits C"), Donut->HitTestLocal(FVector2D(100.f - 10.f, 100.f - 90.f)), 2);
	Donut->SetSelected(1);
	TestEqual(TEXT("selected"), Donut->GetSelected(), 1);
	Donut->SetSelected(9);
	TestEqual(TEXT("bad index clears the selection"), Donut->GetSelected(), (int32)INDEX_NONE);

	// Bars.
	UTABarDistribution* Bars = CreateWidget<UTABarDistribution>(World, UTABarDistribution::StaticClass());
	if (!TestNotNull(TEXT("bars"), Bars)) { return false; }
	Bars->SetChartSize(300.f, 150.f);
	Bars->SetBars(Data);
	TestEqual(TEXT("three bar rects"), Bars->GetRects().Num(), 3);
	const FTABarRect& R1 = Bars->GetRects()[1];
	TestEqual(TEXT("hit the second bar"), Bars->HitTestLocal(FVector2D((R1.Min.X + R1.Max.X) * 0.5f, 60.f)), 1);
	Bars->SetSelected(2);
	TestEqual(TEXT("bar selection"), Bars->GetSelected(), 2);
	Bars->SetBars({});
	TestEqual(TEXT("no bars, no rects"), Bars->GetRects().Num(), 0);
	TestEqual(TEXT("selection cleared with the data"), Bars->GetSelected(), (int32)INDEX_NONE);

	// KPI bar and stat tile keep their data (the tree is built when the widget is first shown; data set before is applied then).
	UTAKpiBar* Kpi = CreateWidget<UTAKpiBar>(World, UTAKpiBar::StaticClass());
	if (!TestNotNull(TEXT("kpi"), Kpi)) { return false; }
	Kpi->SetData(TEXT("Peak depth"), TEXT("2.6 m"), 3.f, FLinearColor::Blue);
	TestEqual(TEXT("fraction clamps to 1"), Kpi->GetFraction(), 1.f);
	Kpi->SetData(TEXT("Peak depth"), TEXT("2.6 m"), NAN, FLinearColor::Blue);
	TestEqual(TEXT("a bad fraction becomes 0"), Kpi->GetFraction(), 0.f);
	TestEqual(TEXT("kpi value text"), Kpi->GetValueText(), FString(TEXT("2.6 m")));

	UTAStatTile* Tile = CreateWidget<UTAStatTile>(World, UTAStatTile::StaticClass());
	if (!TestNotNull(TEXT("tile"), Tile)) { return false; }
	Tile->SetData(TEXT("Corniche"), TEXT("Closed"), FLinearColor::Red);
	TestEqual(TEXT("caption is in capitals"), Tile->GetCaption(), FString(TEXT("CORNICHE")));
	TestEqual(TEXT("value colour kept"), Tile->GetValueColour(), FLinearColor::Red);

	// Chip: label with a thousands-separated count, click toggles and calls back.
	UTAFilterChip* Chip = CreateWidget<UTAFilterChip>(World, UTAFilterChip::StaticClass());
	if (!TestNotNull(TEXT("chip"), Chip)) { return false; }
	Chip->SetData(TEXT("Deep"), 1730, FLinearColor::Blue, false);
	TestTrue(TEXT("chip text has the grouped count"), Chip->GetText().Contains(TEXT("1,730")));
	int32 ChipClicks = 0;
	Chip->OnClicked = [&ChipClicks]() { ++ChipClicks; };
	Chip->Click();
	TestEqual(TEXT("chip callback fired"), ChipClicks, 1);
	TestTrue(TEXT("chip became selected"), Chip->IsSelected());
	Chip->Click();
	TestFalse(TEXT("second click clears it"), Chip->IsSelected());

	// Row.
	UTAHorizontalStatRow* Row = CreateWidget<UTAHorizontalStatRow>(World, UTAHorizontalStatRow::StaticClass());
	if (!TestNotNull(TEXT("row"), Row)) { return false; }
	Row->SetData(TEXT("Residential"), TEXT("1,220"), 1.f, FLinearColor::Blue, false);
	int32 RowClicks = 0;
	Row->OnClicked = [&RowClicks]() { ++RowClicks; };
	Row->Click();
	TestEqual(TEXT("row callback fired"), RowClicks, 1);
	TestTrue(TEXT("row selected"), Row->IsSelected());
	TestEqual(TEXT("row value text"), Row->GetValueText(), FString(TEXT("1,220")));

	// The gallery builds every chart.
	UTAChartGallery* Gallery = CreateWidget<UTAChartGallery>(World, UTAChartGallery::StaticClass());
	if (!TestNotNull(TEXT("gallery"), Gallery)) { return false; }
	Gallery->TakeWidget();
	TestTrue(TEXT("gallery shows every chart type"), Gallery->GetChartCount() >= 9);
	return true;
}
