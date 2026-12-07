#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "Twin/TABuildingIntel.h"
#include "Twin/TABuildingIntelService.h"
#include "UI/TABuildingIntelScreen.h"

// BT-90: building intelligence - buckets and palettes, aggregates on the real inventory, isolation rules, the screen and the service.

namespace TAIntelTestsPrivate
{
	static FTATwinBuilding Bld(const TCHAR* Use, float HeightM, int32 Levels, bool bEstimated, double AreaM2 = 200.0)
	{
		FTATwinBuilding B;
		B.Id = TEXT("b"); B.Use = Use; B.HeightM = HeightM; B.Levels = Levels; B.bHeightEstimated = bEstimated; B.FootprintAreaM2 = AreaM2;
		return B;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAIntelBucketsTest, "TwinArchitect.Intel.BucketsAndPalettes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAIntelBucketsTest::RunTest(const FString& Parameters)
{
	using namespace TAIntelTestsPrivate;
	TestEqual(TEXT("residential"), FTABuildingIntel::BucketOf(ETAIntelGroup::LandUse, Bld(TEXT("residential"), 8, 2, false)), 0);
	TestEqual(TEXT("case-insensitive"), FTABuildingIntel::BucketOf(ETAIntelGroup::LandUse, Bld(TEXT("Commercial"), 8, 2, false)), 1);
	TestEqual(TEXT("religious"), FTABuildingIntel::BucketOf(ETAIntelGroup::LandUse, Bld(TEXT("religious"), 8, 2, false)), 6);
	TestEqual(TEXT("unknown use goes to other"), FTABuildingIntel::BucketOf(ETAIntelGroup::LandUse, Bld(TEXT("zzz"), 8, 2, false)), 7);
	TestEqual(TEXT("empty use goes to other"), FTABuildingIntel::BucketOf(ETAIntelGroup::LandUse, Bld(TEXT(""), 8, 2, false)), 7);
	TestEqual(TEXT("label for other"), FTABuildingIntel::LandUseLabel(TEXT("other")), FString(TEXT("Other / untagged")));

	const float H[] = { 0.f, 5.9f, 6.f, 11.9f, 12.f, 29.9f, 30.f, 59.9f, 60.f, 300.f };
	const int32 HExpect[] = { 0, 0, 1, 1, 2, 2, 3, 3, 4, 4 };
	for (int32 i = 0; i < 10; ++i) { TestEqual(*FString::Printf(TEXT("height %.1f"), H[i]), FTABuildingIntel::BucketOf(ETAIntelGroup::HeightBand, Bld(TEXT("x"), H[i], 1, false)), HExpect[i]); }
	const int32 L[] = { 0, 1, 2, 3, 5, 6, 14, 15, 80 };
	const int32 LExpect[] = { 0, 0, 1, 2, 2, 3, 3, 4, 4 };
	for (int32 i = 0; i < 9; ++i) { TestEqual(*FString::Printf(TEXT("floors %d"), L[i]), FTABuildingIntel::BucketOf(ETAIntelGroup::FloorBand, Bld(TEXT("x"), 5, L[i], false)), LExpect[i]); }
	TestEqual(TEXT("small footprint"), FTABuildingIntel::BucketOf(ETAIntelGroup::FootprintBand, Bld(TEXT("x"), 5, 1, false, 99.0)), 0);
	TestEqual(TEXT("big footprint"), FTABuildingIntel::BucketOf(ETAIntelGroup::FootprintBand, Bld(TEXT("x"), 5, 1, false, 3500.0)), 4);
	TestEqual(TEXT("measured height"), FTABuildingIntel::BucketOf(ETAIntelGroup::HeightSource, Bld(TEXT("x"), 5, 1, false)), 0);
	TestEqual(TEXT("estimated height"), FTABuildingIntel::BucketOf(ETAIntelGroup::HeightSource, Bld(TEXT("x"), 5, 1, true)), 1);

	// Legends: sizes and distinct colours per mode.
	const int32 Sizes[] = { 8, 5, 5, 5, 2, 4, 4, 2 };
	for (int32 g = 0; g < FTABuildingIntel::GroupCount; ++g)
	{
		const TArray<FTAIntelBucket> Leg = FTABuildingIntel::Legend(static_cast<ETAIntelGroup>(g));
		TestEqual(*FString::Printf(TEXT("legend size of group %d"), g), Leg.Num(), Sizes[g]);
		for (int32 i = 0; i < Leg.Num(); ++i)
		{
			TestFalse(TEXT("a legend row has a label"), Leg[i].Label.IsEmpty());
			for (int32 j = i + 1; j < Leg.Num(); ++j) { TestTrue(TEXT("colours in a legend are distinct"), Leg[i].Colour != Leg[j].Colour); }
			TestTrue(TEXT("no legend colour equals the dim colour"), Leg[i].Colour != FTABuildingIntel::DimColour());
		}
	}
	TestEqual(TEXT("the colour of a building is its bucket's colour"), FTABuildingIntel::ColourOf(ETAIntelGroup::LandUse, Bld(TEXT("commercial"), 5, 1, false)), FTABuildingIntel::Legend(ETAIntelGroup::LandUse)[1].Colour);
	TestTrue(TEXT("group titles"), FString(FTABuildingIntel::GroupTitle(ETAIntelGroup::FloorBand)) == TEXT("Floors"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAIntelAggregatesTest, "TwinArchitect.Intel.AggregatesOnRealData",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAIntelAggregatesTest::RunTest(const FString& Parameters)
{
	FTATwinDataset Data;
	FString Error;
	if (!TestTrue(TEXT("the real data loads"), FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), Data, Error))) { AddError(Error); return false; }
	const double Start = FPlatformTime::Seconds();
	const FTAIntelModel M = FTABuildingIntel::Build(Data);
	AddInfo(FString::Printf(TEXT("Intel model built in %.1f ms"), (FPlatformTime::Seconds() - Start) * 1000.0));
	TestEqual(TEXT("building count"), M.BuildingCount, Data.Buildings.Num());
	TestEqual(TEXT("facility count"), M.FacilityCount, Data.Facilities.Num());
	TestEqual(TEXT("eight groups"), M.Groups.Num(), FTABuildingIntel::GroupCount);
	for (const FTAIntelGroupModel& G : M.Groups)
	{
		int32 Sum = 0;
		for (const FTAIntelBucket& B : G.Buckets) { Sum += B.Count; }
		TestEqual(*FString::Printf(TEXT("%s: every building is in exactly one bucket"), *G.Title), Sum, M.BuildingCount);
	}
	const FTAIntelGroupModel* Src = M.Find(ETAIntelGroup::HeightSource);
	if (TestNotNull(TEXT("source group"), Src))
	{
		TestEqual(TEXT("estimated heights match the data"), Src->Buckets[1].Count, Data.CountEstimatedHeights());
		TestEqual(TEXT("and the estimate tag count"), Src->EstimatedCount, Data.CountEstimatedHeights());
		TestEqual(TEXT("measured share"), M.MeasuredHeightShare, 1.f - static_cast<float>(Data.CountEstimatedHeights()) / M.BuildingCount, 0.0001f);
	}
	TestTrue(TEXT("an average height exists"), M.AverageHeightM > 0.f);
	TestEqual(TEXT("facility rows are all real facilities"), M.Facilities.Num(), Data.Facilities.Num());
	for (const FTAIntelFacilityRow& R : M.Facilities) { TestNotNull(*FString::Printf(TEXT("%s is real"), *R.Name), Data.FindFacility(R.Id)); }
	int32 Named = 0;
	for (const FTATwinBuilding& B : Data.Buildings) { Named += B.Name.IsEmpty() ? 0 : 1; }
	TestEqual(TEXT("named count"), M.NamedCount, Named);

	// Selections.
	TestEqual(TEXT("no selection: no match"), FTABuildingIntel::MatchingIndices(Data, {}).Num(), 0);
	const FTAIntelGroupModel* Use = M.Find(ETAIntelGroup::LandUse);
	const int32 Res = FTABuildingIntel::MatchingIndices(Data, { { ETAIntelGroup::LandUse, 0 } }).Num();
	const int32 Com = FTABuildingIntel::MatchingIndices(Data, { { ETAIntelGroup::LandUse, 1 } }).Num();
	TestEqual(TEXT("a row's matches equal its count"), Res, Use->Buckets[0].Count);
	TestEqual(TEXT("two rows of one group add up"), FTABuildingIntel::MatchingIndices(Data, { { ETAIntelGroup::LandUse, 0 }, { ETAIntelGroup::LandUse, 1 } }).Num(), Res + Com);
	const int32 Tall = FTABuildingIntel::MatchingIndices(Data, { { ETAIntelGroup::HeightBand, 4 } }).Num();
	const int32 Mixed = FTABuildingIntel::MatchingIndices(Data, { { ETAIntelGroup::LandUse, 0 }, { ETAIntelGroup::HeightBand, 4 } }).Num();
	TestTrue(TEXT("rows of different groups are a union (no double counting)"), Mixed <= Res + Tall && Mixed >= FMath::Max(Res, Tall));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAIntelInfoTest, "TwinArchitect.Intel.InfoCard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAIntelInfoTest::RunTest(const FString& Parameters)
{
	using namespace TAIntelTestsPrivate;
	FTATwinBuilding Est = Bld(TEXT("commercial"), 12.4f, 4, true, 450.0);
	Est.Id = TEXT("w1");
	const TArray<FTAIntelInfoLine> L = FTABuildingIntel::InfoFor(Est);
	auto Find = [&L](const TCHAR* Caption) { return L.FindByPredicate([Caption](const FTAIntelInfoLine& X) { return X.Caption == Caption; }); };
	if (TestNotNull(TEXT("height line"), Find(TEXT("Height"))))
	{
		TestEqual(TEXT("an estimated height is flagged"), Find(TEXT("Height"))->Flag, FString(TEXT("EST")));
		TestTrue(TEXT("and marked approximate"), Find(TEXT("Height"))->Value.Contains(TEXT("≈")));
		TestEqual(TEXT("floors are flagged too"), Find(TEXT("Floors"))->Flag, FString(TEXT("EST")));
	}
	TestEqual(TEXT("no name: said so"), Find(TEXT("Name"))->Value, FString(TEXT("(no name in the data)")));
	TestEqual(TEXT("land use label"), Find(TEXT("Land use"))->Value, FString(TEXT("Commercial")));
	FTATwinBuilding Real = Bld(TEXT("residential"), 20.f, 6, false);
	const TArray<FTAIntelInfoLine> L2 = FTABuildingIntel::InfoFor(Real);
	TestTrue(TEXT("a measured height has no flag"), L2.FindByPredicate([](const FTAIntelInfoLine& X) { return X.Caption == TEXT("Height"); })->Flag.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAIntelScreenTest, "TwinArchitect.Intel.Screen",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAIntelScreenTest::RunTest(const FString& Parameters)
{
	FTATwinDataset Data;
	FString Error;
	if (!TestTrue(TEXT("data"), FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), Data, Error))) { AddError(Error); return false; }
	const FTAIntelModel M = FTABuildingIntel::Build(Data);

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTABuildingIntelScreen* S = CreateWidget<UTABuildingIntelScreen>(World, UTABuildingIntelScreen::StaticClass());
	if (!TestNotNull(TEXT("screen"), S)) { return false; }
	TSharedPtr<SWidget> Slate = S->TakeWidget();
	TestFalse(TEXT("hidden at first"), S->IsShowing());
	S->SetModel(FTAIntelModel(), ETAIntelGroup::LandUse, {}, 0);
	S->ShowScreen();
	TestTrue(TEXT("no data yet: the loading state"), S->IsLoadingShown());
	TestEqual(TEXT("no rows while loading"), S->GetRowCountShown(), 0);

	S->SetModel(M, ETAIntelGroup::LandUse, {}, 0);
	TestFalse(TEXT("loaded"), S->IsLoadingShown());
	int32 ExpectedRows = 0;
	for (int32 g = 0; g < FTABuildingIntel::GroupCount; ++g) { const ETAIntelGroup G = static_cast<ETAIntelGroup>(g); ExpectedRows += M.Find(G)->Buckets.Num(); }
	TestEqual(TEXT("a row per bucket on both panels"), S->GetRowCountShown(), ExpectedRows);
	TestEqual(TEXT("facility rows"), S->GetFacilityRowsShown(), FMath::Min(M.Facilities.Num(), 40));
	TestEqual(TEXT("the legend follows colour-by"), S->GetLegendCountShown(), FTABuildingIntel::Legend(ETAIntelGroup::LandUse).Num());
	S->SetModel(M, ETAIntelGroup::HeightBand, {}, 0);
	TestEqual(TEXT("legend changes with the mode"), S->GetLegendCountShown(), 5);
	TestTrue(TEXT("the SYN chip is shown"), S->IsSynChipShown());
	TestEqual(TEXT("three synthetic groups are tagged SYN"), S->GetSynGroupsShown(), 3);
	TestEqual(TEXT("title"), S->GetTitleShown(), FString(TEXT("West Bay · building intelligence")));
	TestTrue(TEXT("hint without a selection"), S->GetHintShown().Contains(TEXT("Ctrl")));
	S->SetModel(M, ETAIntelGroup::HeightBand, { { ETAIntelGroup::LandUse, 0 } }, 265);
	TestTrue(TEXT("hint with a selection says how many"), S->GetHintShown().Contains(TEXT("265 buildings isolated")));
	TestEqual(TEXT("colour-by label"), UTABuildingIntelScreen::ColorByLabel(ETAIntelGroup::FloorBand), FString(TEXT("Color by: Floors")));
	TestTrue(TEXT("the note says SYN means synthetic"), FString(UTABuildingIntelScreen::SimulationFreeNote()).Contains(TEXT("SYNTHETIC")) && FString(UTABuildingIntelScreen::SimulationFreeNote()).Contains(TEXT("BIM")));

	bool bClosed = false;
	S->OnClose = [&bClosed]() { bClosed = true; };
	S->HideScreen();
	TestTrue(TEXT("closing calls back"), bClosed && !S->IsShowing());
	S->ReleaseSlateResources(true);
	Slate.Reset();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAIntelServiceTest, "TwinArchitect.Intel.ServiceIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAIntelServiceTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTABuildingIntelService* Intel = World ? World->GetSubsystem<UTABuildingIntelService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Intel)) { return false; }
	Intel->SetHeadlessForTest();
	FString Error;
	TestFalse(TEXT("not open at first"), Intel->IsOpen());
	if (!TestTrue(TEXT("opens"), Intel->Open(&Error))) { AddError(Error); return false; }
	TestTrue(TEXT("open"), Intel->IsOpen());
	const FTAIntelModel& M = Intel->GetModel();
	TestTrue(TEXT("the inventory is loaded"), M.BuildingCount > 1000);

	// Colour-by cycles through the five modes and wraps.
	TestTrue(TEXT("starts at land use"), Intel->GetColorBy() == ETAIntelGroup::LandUse);
	for (int32 i = 0; i < FTABuildingIntel::GroupCount; ++i) { Intel->CycleColorBy(); }
	TestTrue(TEXT("a full lap comes back to land use"), Intel->GetColorBy() == ETAIntelGroup::LandUse);
	Intel->SetColorBy(ETAIntelGroup::HeightBand);

	// Without isolation every building has its bucket colour; nothing is dim.
	TArray<FLinearColor> Palette;
	TArray<int32> Idx = Intel->ComputePaletteIndices(Palette);
	TestEqual(TEXT("an index per building"), Idx.Num(), M.BuildingCount);
	const int32 DimIndex = Palette.Num() - 1;
	TestEqual(TEXT("the palette ends with the dim colour"), Palette.Last(), FTABuildingIntel::DimColour());
	int32 DimCount = 0;
	for (const int32 I : Idx) { DimCount += I == DimIndex ? 1 : 0; }
	TestEqual(TEXT("nothing is dim without an isolation"), DimCount, 0);

	// A row isolates its buildings; the rest are dim.
	int32 Bucket = INDEX_NONE;
	const FTAIntelGroupModel* Use = M.Find(ETAIntelGroup::LandUse);
	for (int32 i = 0; i < Use->Buckets.Num(); ++i) { if (Use->Buckets[i].Count > 0 && Use->Buckets[i].Count < M.BuildingCount) { Bucket = i; break; } }
	if (!TestTrue(TEXT("a usable row"), Bucket != INDEX_NONE)) { return false; }
	const int32 Count = Use->Buckets[Bucket].Count;
	Intel->ToggleSelection(ETAIntelGroup::LandUse, Bucket, false);
	TestEqual(TEXT("one row pinned"), Intel->GetSelections().Num(), 1);
	TestEqual(TEXT("its buildings are the match"), Intel->GetMatchingCount(), Count);
	Idx = Intel->ComputePaletteIndices(Palette);
	DimCount = 0;
	for (const int32 I : Idx) { DimCount += I == Palette.Num() - 1 ? 1 : 0; }
	TestEqual(TEXT("everything else is dark navy"), DimCount, M.BuildingCount - Count);

	Intel->ToggleSelection(ETAIntelGroup::LandUse, Bucket, false);
	TestEqual(TEXT("clicking the same row again clears it"), Intel->GetSelections().Num(), 0);
	TestEqual(TEXT("and nothing is isolated"), Intel->GetMatchingCount(), 0);

	// Ctrl adds; a plain click replaces.
	int32 Second = INDEX_NONE;
	for (int32 i = 0; i < Use->Buckets.Num(); ++i) { if (i != Bucket && Use->Buckets[i].Count > 0) { Second = i; break; } }
	Intel->ToggleSelection(ETAIntelGroup::LandUse, Bucket, false);
	Intel->ToggleSelection(ETAIntelGroup::LandUse, Second, true);
	TestEqual(TEXT("Ctrl adds the second row"), Intel->GetSelections().Num(), 2);
	TestEqual(TEXT("both rows match"), Intel->GetMatchingCount(), Count + Use->Buckets[Second].Count);
	Intel->ToggleSelection(ETAIntelGroup::LandUse, Second, true);
	TestEqual(TEXT("Ctrl on a pinned row removes just it"), Intel->GetSelections().Num(), 1);
	Intel->ToggleSelection(ETAIntelGroup::HeightBand, 0, false);
	TestEqual(TEXT("a plain click replaces the selection"), Intel->GetSelections().Num(), 1);
	TestTrue(TEXT("with the new row"), Intel->GetSelections()[0].Group == ETAIntelGroup::HeightBand);

	// An empty class does nothing; a bad bucket does nothing.
	Intel->ClearSelection();
	Intel->ToggleSelection(ETAIntelGroup::LandUse, 99, false);
	TestEqual(TEXT("a bad bucket does nothing"), Intel->GetSelections().Num(), 0);

	// Reset: isolation gone, colour-by back to land use.
	Intel->SetColorBy(ETAIntelGroup::FloorBand);
	Intel->ToggleSelection(ETAIntelGroup::FloorBand, 1, false);
	Intel->Reset();
	TestEqual(TEXT("reset clears the isolation"), Intel->GetSelections().Num(), 0);
	TestTrue(TEXT("and goes back to land use"), Intel->GetColorBy() == ETAIntelGroup::LandUse);

	// Info card by id.
	const FTATwinBuilding& B0 = Intel->GetData()->Buildings[0];
	TestTrue(TEXT("info for a real building"), Intel->GetBuildingInfo(B0.Id).Num() > 0);
	TestEqual(TEXT("info for an unknown id is empty"), Intel->GetBuildingInfo(TEXT("nope")).Num(), 0);
	TestTrue(TEXT("status mentions the count"), Intel->DescribeStatus().Contains(FString::FromInt(M.BuildingCount)));

	Intel->Close();
	TestFalse(TEXT("closes"), Intel->IsOpen());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAIntelSyntheticTest, "TwinArchitect.Intel.SyntheticValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAIntelSyntheticTest::RunTest(const FString& Parameters)
{
	using namespace TAIntelTestsPrivate;
	TestTrue(TEXT("approval is synthetic"), FTABuildingIntel::IsSynthetic(ETAIntelGroup::ApprovalStatus));
	TestTrue(TEXT("zone is synthetic"), FTABuildingIntel::IsSynthetic(ETAIntelGroup::MasterPlanZone));
	TestTrue(TEXT("BIM is synthetic"), FTABuildingIntel::IsSynthetic(ETAIntelGroup::Bim));
	TestFalse(TEXT("land use is real"), FTABuildingIntel::IsSynthetic(ETAIntelGroup::LandUse));
	TestFalse(TEXT("height source is real"), FTABuildingIntel::IsSynthetic(ETAIntelGroup::HeightSource));

	// Stable: the same building always gets the same value, on every call.
	for (const TCHAR* Id : { TEXT("w1"), TEXT("w25937221"), TEXT("r42") })
	{
		for (const ETAIntelGroup G : { ETAIntelGroup::ApprovalStatus, ETAIntelGroup::MasterPlanZone, ETAIntelGroup::Bim })
		{
			TestEqual(TEXT("a building keeps its synthetic value"), FTABuildingIntel::SyntheticBucket(G, Id), FTABuildingIntel::SyntheticBucket(G, Id));
			TestTrue(TEXT("and it is a valid bucket"), FTABuildingIntel::SyntheticBucket(G, Id) < FTABuildingIntel::Legend(G).Num());
		}
	}

	FTATwinDataset Data;
	FString Error;
	if (!TestTrue(TEXT("data"), FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), Data, Error))) { AddError(Error); return false; }
	const FTAIntelModel M = FTABuildingIntel::Build(Data);
	const FTAIntelModel M2 = FTABuildingIntel::Build(Data);
	const float N = static_cast<float>(M.BuildingCount);
	const FTAIntelGroupModel* App = M.Find(ETAIntelGroup::ApprovalStatus);
	const FTAIntelGroupModel* Zone = M.Find(ETAIntelGroup::MasterPlanZone);
	const FTAIntelGroupModel* Bim = M.Find(ETAIntelGroup::Bim);
	if (!TestTrue(TEXT("groups exist and are tagged"), App && Zone && Bim && App->bSynthetic && Zone->bSynthetic && Bim->bSynthetic)) { return false; }
	TestFalse(TEXT("land use is not tagged synthetic"), M.Find(ETAIntelGroup::LandUse)->bSynthetic);
	for (int32 i = 0; i < App->Buckets.Num(); ++i) { TestEqual(TEXT("the same numbers every time"), App->Buckets[i].Count, M2.Find(ETAIntelGroup::ApprovalStatus)->Buckets[i].Count); }
	TestTrue(*FString::Printf(TEXT("about 60 %% approved (%.1f)"), App->Buckets[0].Count / N * 100.f), FMath::Abs(App->Buckets[0].Count / N - 0.60f) < 0.04f);
	TestTrue(TEXT("about 5 % rejected"), FMath::Abs(App->Buckets[3].Count / N - 0.05f) < 0.03f);
	for (const FTAIntelBucket& B : Zone->Buckets) { TestTrue(TEXT("each of four zones holds about a quarter"), FMath::Abs(B.Count / N - 0.25f) < 0.04f); }
	TestTrue(*FString::Printf(TEXT("about 41 %% have BIM (%.1f)"), M.BimShare * 100.f), FMath::Abs(M.BimShare - 0.41f) < 0.04f);
	TestEqual(TEXT("the BIM share is the first bucket"), M.BimShare, Bim->Buckets[0].Count / N, 0.0001f);

	// The info card flags the synthetic lines.
	const TArray<FTAIntelInfoLine> L = FTABuildingIntel::InfoFor(Bld(TEXT("residential"), 10, 3, false));
	int32 SynLines = 0;
	for (const FTAIntelInfoLine& X : L) { SynLines += X.Flag == TEXT("SYN") ? 1 : 0; }
	TestEqual(TEXT("three lines say SYN"), SynLines, 3);
	TestTrue(TEXT("and they are approval, zone, BIM"), L.ContainsByPredicate([](const FTAIntelInfoLine& X) { return X.Caption == TEXT("Approval status") && X.Flag == TEXT("SYN"); }));
	return true;
}
