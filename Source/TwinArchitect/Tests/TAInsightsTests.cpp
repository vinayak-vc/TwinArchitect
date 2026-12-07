#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "Twin/TAInsightsModel.h"
#include "Twin/TASimDriver.h"
#include "Twin/TATwinSimService.h"
#include "UI/TAFloodInsightsDrawer.h"

// BT-83: the Flood insights view-model, the drawer's text and states, and the service's filter logic.

namespace TAInsightsTestsPrivate
{
	static bool MakeRun(FTASimDriver& Driver, FString& Error)
	{
		TSharedPtr<FTATwinDataset> Data = MakeShared<FTATwinDataset>();
		if (!FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), *Data, Error)) { return false; }
		const FTATwinManifest M = Data->Manifest;
		FTASimTerrain Terrain;
		if (!Terrain.Build(M, 1500, [&M](double Lat, double Lon, double& Alt)
		{
			const double T = (Lat - M.South) / (M.North - M.South);
			const double U = (Lon - M.West) / (M.East - M.West);
			const double Bowl = 7.0 * FMath::Exp(-((T - 0.5) * (T - 0.5) + (U - 0.5) * (U - 0.5)) * 60.0);
			Alt = 30.0 + (T < 0.04 ? 0.0 : 1.5 + 8.0 * T - Bowl);
			return true;
		}, Error)) { return false; }
		if (!Driver.Setup(Data, Terrain, FTAScenarios::MakeDohaFlashFlood(), Error)) { return false; }
		Driver.SeekTo(Driver.GetScenario().DurationMin);
		return true;
	}

	static FTAAgencyContext ContextOf(const FTASimDriver& Driver)
	{
		FTAAgencyContext Ctx;
		Ctx.Snapshot = Driver.GetSnapshot();
		Ctx.Data = Driver.GetData();
		Ctx.Model = &Driver.GetModel();
		Ctx.Graph = &Driver.GetGraph();
		Ctx.Closed = &Driver.GetClosedLinks();
		Ctx.Sensors = &Driver.GetSensors();
		return Ctx;
	}

	static int32 SumSlices(const FTAInsightsTabModel& T)
	{
		int32 N = 0;
		for (const FTAInsightsSlice& S : T.Slices) { N += S.Count; }
		return N;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAInsightsBandsTest, "TwinArchitect.Insights.Bands",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAInsightsBandsTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("10 cm"), FTAInsightsModelBuilder::BuildingSliceForDepth(0.1f), 0);
	TestEqual(TEXT("30 cm starts the second band"), FTAInsightsModelBuilder::BuildingSliceForDepth(0.30f), 1);
	TestEqual(TEXT("79 cm"), FTAInsightsModelBuilder::BuildingSliceForDepth(0.79f), 1);
	TestEqual(TEXT("80 cm starts the third"), FTAInsightsModelBuilder::BuildingSliceForDepth(0.80f), 2);
	TestEqual(TEXT("1.5 m starts the last"), FTAInsightsModelBuilder::BuildingSliceForDepth(1.5f), 3);
	TestEqual(TEXT("3 m"), FTAInsightsModelBuilder::BuildingSliceForDepth(3.f), 3);
	TestTrue(TEXT("motorway is major"), FTAInsightsModelBuilder::RoadGroupFor(ETATwinRoadClass::Motorway) == ETARoadGroup::Major);
	TestTrue(TEXT("primary is major"), FTAInsightsModelBuilder::RoadGroupFor(ETATwinRoadClass::Primary) == ETARoadGroup::Major);
	TestTrue(TEXT("secondary"), FTAInsightsModelBuilder::RoadGroupFor(ETATwinRoadClass::Secondary) == ETARoadGroup::Secondary);
	TestTrue(TEXT("tertiary joins secondary"), FTAInsightsModelBuilder::RoadGroupFor(ETATwinRoadClass::Tertiary) == ETARoadGroup::Secondary);
	TestTrue(TEXT("local"), FTAInsightsModelBuilder::RoadGroupFor(ETATwinRoadClass::Local) == ETARoadGroup::Local);
	TestTrue(TEXT("service is local"), FTAInsightsModelBuilder::RoadGroupFor(ETATwinRoadClass::Service) == ETARoadGroup::Local);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAInsightsModelTest, "TwinArchitect.Insights.ModelOnRealRun",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAInsightsModelTest::RunTest(const FString& Parameters)
{
	using namespace TAInsightsTestsPrivate;
	FTAAgencyContext Empty;
	TestFalse(TEXT("no run: no model"), FTAInsightsModelBuilder::Build(Empty).bHasRun);

	FString Error;
	FTASimDriver Driver;
	if (!TestTrue(TEXT("a finished storm"), MakeRun(Driver, Error))) { AddError(Error); return false; }
	const FTAAgencyContext Ctx = ContextOf(Driver);
	const double Start = FPlatformTime::Seconds();
	const FTAInsightsModel M = FTAInsightsModelBuilder::Build(Ctx);
	AddInfo(FString::Printf(TEXT("Insights model built in %.1f ms"), (FPlatformTime::Seconds() - Start) * 1000.0));
	TestTrue(TEXT("has a run"), M.bHasRun);

	TestEqual(TEXT("building slices add up to the total"), SumSlices(M.Buildings), M.Buildings.CentreValue);
	TestEqual(TEXT("and the total is the impact count"), M.Buildings.CentreValue, Ctx.Snapshot.Impact.BuildingsAffected);
	TestEqual(TEXT("road slices add up to the closed links"), SumSlices(M.Roads), Ctx.Snapshot.ClosedLinks);
	TestEqual(TEXT("sensor slices add up to the sensor count"), SumSlices(M.Sensors), Driver.GetSensors().GetSensors().Num());
	TestEqual(TEXT("four building bands"), M.Buildings.Slices.Num(), 4);
	TestEqual(TEXT("three road groups"), M.Roads.Slices.Num(), 3);
	TestEqual(TEXT("two sensor states"), M.Sensors.Slices.Num(), 2);
	TestEqual(TEXT("the footer reads the snapshot: peak"), M.PeakDepthM, Ctx.Snapshot.MaxDepthM);
	TestEqual(TEXT("the footer reads the snapshot: roads"), M.RoadsClosed, Ctx.Snapshot.ClosedLinks);

	// Slice -> ids matches the slice counts, and the bands do not overlap.
	TSet<FString> All;
	for (int32 i = 0; i < 4; ++i)
	{
		const TArray<FString> Ids = FTAInsightsModelBuilder::BuildingIdsForSlice(Ctx, i);
		TestEqual(*FString::Printf(TEXT("band %d ids match its count"), i), Ids.Num(), M.Buildings.Slices[i].Count);
		for (const FString& Id : Ids) { bool bAlready = false; All.Add(Id, &bAlready); if (bAlready) { AddError(TEXT("a building is in two bands")); } }
	}
	TestEqual(TEXT("all exposed buildings are in some band"), All.Num(), M.Buildings.CentreValue);
	TestEqual(TEXT("bad slice: nothing"), FTAInsightsModelBuilder::BuildingIdsForSlice(Ctx, 9).Num(), 0);
	TSet<int32> Links;
	for (int32 i = 0; i < 3; ++i)
	{
		const TArray<int32> Ids = FTAInsightsModelBuilder::RoadLinkIdsForSlice(Ctx, i);
		TestEqual(*FString::Printf(TEXT("road group %d ids match its count"), i), Ids.Num(), M.Roads.Slices[i].Count);
		for (const int32 L : Ids) { Links.Add(L); }
	}
	TestEqual(TEXT("all closed links are in some group"), Links.Num(), Ctx.Snapshot.ClosedLinks);

	// Facilities: real names, deepest first, SAFE or a depth.
	TestEqual(TEXT("every real facility is listed"), M.Facilities.Num(), Driver.GetData()->Facilities.Num());
	float Prev = TNumericLimits<float>::Max();
	for (const FTAInsightsRow& R : M.Facilities)
	{
		TestNotNull(*FString::Printf(TEXT("%s is a real facility"), *R.Name), Driver.GetData()->FindFacility(R.Id));
		TestTrue(TEXT("deepest first"), R.DepthM <= Prev + 0.0001f);
		Prev = R.DepthM;
		TestTrue(TEXT("the badge is SAFE or a depth"), R.Badge == TEXT("SAFE") || R.Badge.EndsWith(TEXT(" m")));
		TestEqual(TEXT("alert matches the badge"), R.bAlert, R.Badge != TEXT("SAFE"));
	}
	for (const FTAInsightsRow& R : M.SensorRows) { TestTrue(TEXT("sensor rows are labelled simulated"), R.Sub.Contains(TEXT("simulated"))); }

	// Bounds.
	double S = 0, W = 0, N = 0, E = 0;
	int32 First = INDEX_NONE;
	for (int32 i = 0; i < 4; ++i) { if (M.Buildings.Slices[i].Count > 0) { First = i; break; } }
	if (TestTrue(TEXT("some band has buildings"), First != INDEX_NONE))
	{
		TSet<FString> Ids(FTAInsightsModelBuilder::BuildingIdsForSlice(Ctx, First));
		TestTrue(TEXT("bounds of buildings"), FTAInsightsModelBuilder::BoundsOfBuildings(*Driver.GetData(), Ids, S, W, N, E));
		TestTrue(TEXT("south <= north and west <= east"), S <= N && W <= E);
	}
	TestFalse(TEXT("no buildings, no bounds"), FTAInsightsModelBuilder::BoundsOfBuildings(*Driver.GetData(), TSet<FString>(), S, W, N, E));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAInsightsDrawerTest, "TwinArchitect.Insights.Drawer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAInsightsDrawerTest::RunTest(const FString& Parameters)
{
	using namespace TAInsightsTestsPrivate;
	FTAInsightsModel M;
	M.bHasRun = true;
	M.Buildings.Caption = TEXT("FLOODED BUILDINGS BY DEPTH");
	M.Buildings.CentreValue = 370;
	M.Buildings.CentreCaption = TEXT("BLDGS");
	M.Buildings.Slices = { { TEXT("< 0.3 m"), 0, FLinearColor::White }, { TEXT("0.3-0.8 m"), 112, FLinearColor::White }, { TEXT("0.8-1.5 m"), 82, FLinearColor::White }, { TEXT("> 1.5 m"), 176, FLinearColor::White } };
	M.Roads.CentreValue = 601;
	M.Roads.Slices = { { TEXT("Major"), 209, FLinearColor::White }, { TEXT("Secondary"), 392, FLinearColor::White }, { TEXT("Local"), 0, FLinearColor::White } };
	M.Sensors.CentreValue = 5;
	for (int32 i = 0; i < 14; ++i)
	{
		FTAInsightsRow R;
		R.Id = FString::Printf(TEXT("f%d"), i); R.Name = FString::Printf(TEXT("Facility %d"), i); R.Sub = TEXT("School"); R.Badge = TEXT("SAFE");
		M.Facilities.Add(R);
	}
	M.PeakDepthM = 2.6f; M.FloodedAreaHa = 341.f; M.RoadsClosed = 601; M.Reroutes = 347;

	TestEqual(TEXT("tab chip"), UTAFloodInsightsDrawer::TabChipLabel(ETAInsightsTab::Buildings, M), FString(TEXT("Buildings 370")));
	TestEqual(TEXT("roads chip"), UTAFloodInsightsDrawer::TabChipLabel(ETAInsightsTab::Roads, M), FString(TEXT("Roads 601")));
	TestEqual(TEXT("facilities chip counts rows"), UTAFloodInsightsDrawer::TabChipLabel(ETAInsightsTab::Facilities, M), FString(TEXT("Facilities 14")));
	FTAInsightsFilter None;
	TestEqual(TEXT("hint without a filter"), UTAFloodInsightsDrawer::HintText(M, None), FString(TEXT("Tap a class to highlight it on the map.")));
	FTAInsightsFilter F; F.Tab = ETAInsightsTab::Buildings; F.SliceIndex = 2;
	const FString Hint = UTAFloodInsightsDrawer::HintText(M, F);
	TestTrue(TEXT("hint with a filter names the class and count"), Hint.Contains(TEXT("0.8-1.5 m")) && Hint.Contains(TEXT("82 buildings")) && Hint.Contains(TEXT("Show all on map")));
	FTAInsightsFilter Fr; Fr.Tab = ETAInsightsTab::Roads; Fr.SliceIndex = 1;
	TestTrue(TEXT("road hint says links"), UTAFloodInsightsDrawer::HintText(M, Fr).Contains(TEXT("392 links")));
	const FString Snap = UTAFloodInsightsDrawer::SnapshotText(M);
	TestTrue(TEXT("snapshot"), Snap.Contains(TEXT("2.6 m peak depth")) && Snap.Contains(TEXT("341 ha")) && Snap.Contains(TEXT("601 roads closed")) && Snap.Contains(TEXT("347 reroutes")));
	TestTrue(TEXT("the simulation label is fixed"), FString(UTAFloodInsightsDrawer::SimulationLabel()).Contains(TEXT("SIMULATION")));

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTAFloodInsightsDrawer* Drawer = CreateWidget<UTAFloodInsightsDrawer>(World, UTAFloodInsightsDrawer::StaticClass());
	if (!TestNotNull(TEXT("drawer"), Drawer)) { return false; }
	TSharedPtr<SWidget> Slate = Drawer->TakeWidget();
	TestFalse(TEXT("closed at first"), Drawer->IsDrawerOpen());
	Drawer->SetModel(FTAInsightsModel(), None);
	Drawer->OpenDrawer();
	TestTrue(TEXT("open"), Drawer->IsDrawerOpen());
	TestTrue(TEXT("no run: the empty state shows"), Drawer->IsEmptyShown());
	Drawer->SetModel(M, None);
	TestFalse(TEXT("with a run: no empty state"), Drawer->IsEmptyShown());
	Drawer->SetTab(ETAInsightsTab::Facilities);
	TestEqual(TEXT("facility rows shown"), Drawer->GetRowCountShown(), 14);
	TestTrue(TEXT("tab changed"), Drawer->GetTab() == ETAInsightsTab::Facilities);
	Drawer->SetModel(M, F); // a filter on another tab...
	Drawer->SetTab(ETAInsightsTab::Roads);
	TestFalse(TEXT("changing tab drops the filter"), Drawer->GetFilter().IsActive());

	// Slide: 0.18 s open / close.
	Drawer->Advance(0.09f);
	TestTrue(TEXT("sliding in"), Drawer->GetSlideAlpha() > 0.4f && Drawer->GetSlideAlpha() < 0.6f);
	Drawer->Advance(0.5f);
	TestEqual(TEXT("fully in"), Drawer->GetSlideAlpha(), 1.f);
	bool bClosedCalled = false;
	Drawer->OnClosed = [&bClosedCalled]() { bClosedCalled = true; };
	Drawer->CloseDrawer();
	TestTrue(TEXT("close calls back"), bClosedCalled);
	TestFalse(TEXT("closed"), Drawer->IsDrawerOpen());
	Drawer->Advance(0.5f);
	TestEqual(TEXT("slid out"), Drawer->GetSlideAlpha(), 0.f);
	Drawer->ReleaseSlateResources(true);
	Slate.Reset();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAInsightsServiceTest, "TwinArchitect.Insights.ServiceFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAInsightsServiceTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTATwinSimService* Sim = World ? World->GetSubsystem<UTATwinSimService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Sim)) { return false; }
	TestFalse(TEXT("no run: an empty model"), Sim->BuildInsightsModel().bHasRun);

	Sim->SetHeadlessForTest([](double Lat, double Lon, double& Alt)
	{
		// West Bay is 25.29-25.345 N, 51.49-51.55 E: a gentle slope with a basin in the middle, so the storm pools.
		const double Bowl = 7.0 * FMath::Exp(-(FMath::Square((Lat - 25.3175) / 0.012) + FMath::Square((Lon - 51.52) / 0.012)));
		Alt = 20.0 + (Lat - 25.29) * 100.0 - Bowl;
		return true;
	});
	FString Error;
	if (!TestTrue(TEXT("start"), Sim->Start(&Error))) { AddError(Error); return false; }
	Sim->SeekTo(Sim->GetDriver().GetScenario().DurationMin);
	Sim->OpenInsights();
	TestTrue(TEXT("opens"), Sim->IsInsightsOpen());

	const FTAInsightsModel M = Sim->BuildInsightsModel();
	TestTrue(TEXT("model has a run"), M.bHasRun);
	int32 Slice = INDEX_NONE;
	for (int32 i = 0; i < M.Buildings.Slices.Num(); ++i) { if (M.Buildings.Slices[i].Count > 0) { Slice = i; break; } }
	if (Slice == INDEX_NONE)
	{
		AddInfo(TEXT("This synthetic terrain flooded no building: the filter checks are skipped."));
	}
	else
	{
		Sim->SetInsightsTab(ETAInsightsTab::Buildings);
		Sim->SelectInsightsSlice(Slice);
		TestTrue(TEXT("a filter is active"), Sim->GetInsightsFilter().IsActive());
		TestEqual(TEXT("the isolated set is the band"), Sim->GetInsightsBuildingIds().Num(), M.Buildings.Slices[Slice].Count);
		Sim->SelectInsightsSlice(Slice);
		TestFalse(TEXT("choosing it again clears it"), Sim->GetInsightsFilter().IsActive());
		TestEqual(TEXT("and the set is empty"), Sim->GetInsightsBuildingIds().Num(), 0);

		Sim->SelectInsightsSlice(Slice);
		Sim->SetInsightsTab(ETAInsightsTab::Roads);
		TestFalse(TEXT("another tab drops the filter"), Sim->GetInsightsFilter().IsActive());
		Sim->SetInsightsTab(ETAInsightsTab::Buildings);
		Sim->SelectInsightsSlice(Slice);
		Sim->Restart();
		TestFalse(TEXT("a restart (re-run) clears the filter"), Sim->GetInsightsFilter().IsActive());
	}
	Sim->SelectInsightsSlice(0);
	Sim->SetInsightsTab(ETAInsightsTab::Facilities);
	Sim->SelectInsightsSlice(0);
	TestFalse(TEXT("lists cannot be filtered"), Sim->GetInsightsFilter().IsActive());

	Sim->SeekTo(120.f);
	Sim->SetInsightsTab(ETAInsightsTab::Roads);
	const FTAInsightsModel M2 = Sim->BuildInsightsModel();
	for (int32 i = 0; i < M2.Roads.Slices.Num(); ++i)
	{
		if (M2.Roads.Slices[i].Count > 0)
		{
			Sim->SelectInsightsSlice(i);
			TestEqual(TEXT("the road emphasis is the group"), Sim->GetInsightsLinkIds().Num(), M2.Roads.Slices[i].Count);
			break;
		}
	}
	Sim->CloseInsights();
	TestFalse(TEXT("closes"), Sim->IsInsightsOpen());
	TestFalse(TEXT("closing clears the filter"), Sim->GetInsightsFilter().IsActive());
	Sim->OpenInsights();
	Sim->Stop();
	TestFalse(TEXT("stopping the simulation closes the drawer"), Sim->IsInsightsOpen());
	return true;
}
