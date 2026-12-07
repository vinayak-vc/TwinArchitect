#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "Decide/TAAgencyInsight.h"
#include "Decide/TADashboardModel.h"
#include "Twin/TASimDriver.h"
#include "Twin/TATwinSimService.h"
#include "UI/TAAgencyDashboard.h"

// BT-86 / BT-87: the six agency dashboards - content from one brief, badge rules, click actions, the modal and the service.

namespace TADashboardTestsPrivate
{
	static bool MakeBriefs(TArray<FTAAgencyBrief>& OutBriefs, FTASimDriver& Driver, FString& Error)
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
		TArray<FTAAgencyDef> Defs;
		if (!FTAAgencyInsights::LoadDefsFile(FTAAgencyInsights::GetDefaultDefsPath(), Defs, Error)) { return false; }
		FTAAgencyContext Ctx;
		Ctx.Snapshot = Driver.GetSnapshot();
		Ctx.Data = Driver.GetData();
		Ctx.Model = &Driver.GetModel();
		Ctx.Graph = &Driver.GetGraph();
		Ctx.Closed = &Driver.GetClosedLinks();
		Ctx.Sensors = &Driver.GetSensors();
		Ctx.AgenciesNotified = 6;
		OutBriefs = FTAAgencyInsights::Generate(Defs, Ctx, TEXT("dash"), TEXT("Doha - t+180"));
		return OutBriefs.Num() == 6;
	}

	static const FTADashSection* FindSection(const FTADashboardModel& M, const TCHAR* TitleStart)
	{
		return M.Sections.FindByPredicate([TitleStart](const FTADashSection& S) { return S.Title.StartsWith(TitleStart); });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADashBadgeTest, "TwinArchitect.Dashboard.BadgeRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADashBadgeTest::RunTest(const FString& Parameters)
{
	const FLinearColor Safe = FTADashboardBuilder::DepthBadgeColour(0.0, true);
	const FLinearColor Shallow = FTADashboardBuilder::DepthBadgeColour(1.0, false);
	const FLinearColor Deep = FTADashboardBuilder::DepthBadgeColour(1.6, false);
	TestTrue(TEXT("safe is green"), Safe.G > Safe.R && Safe.G > Safe.B);
	TestTrue(TEXT("up to 1.5 m is amber"), Shallow.R > 0.8f && Shallow.B < 0.4f);
	TestTrue(TEXT("over 1.5 m is red"), Deep.R > 0.7f && Deep.G < 0.2f);
	TestEqual(TEXT("exactly 1.5 m is still amber"), FTADashboardBuilder::DepthBadgeColour(1.5, false), Shallow);
	TestEqual(TEXT("a major road badge is red"), FTADashboardBuilder::RoadBadgeColour(true), Deep);
	TestEqual(TEXT("a local road badge is amber"), FTADashboardBuilder::RoadBadgeColour(false), Shallow);
	TestEqual(TEXT("breached is red"), FTADashboardBuilder::SensorBadgeColour(true), Deep);
	TestEqual(TEXT("online is green"), FTADashboardBuilder::SensorBadgeColour(false), Safe);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADashModelsTest, "TwinArchitect.Dashboard.SixAgenciesOnRealRun",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADashModelsTest::RunTest(const FString& Parameters)
{
	using namespace TADashboardTestsPrivate;
	FString Error;
	FTASimDriver Driver;
	TArray<FTAAgencyBrief> Briefs;
	if (!TestTrue(TEXT("six briefs on a finished storm"), MakeBriefs(Briefs, Driver, Error))) { AddError(Error); return false; }

	TMap<FString, FTADashboardModel> Models;
	for (const FTAAgencyBrief& B : Briefs)
	{
		const FTADashboardModel M = FTADashboardBuilder::Build(B, nullptr);
		Models.Add(B.AgencyId, M);
		TestEqual(*FString::Printf(TEXT("%s: title"), *B.AgencyId), M.Title, B.AgencyName);
		TestEqual(*FString::Printf(TEXT("%s: four KPI tiles"), *B.AgencyId), M.Tiles.Num(), 4);
		TestEqual(*FString::Printf(TEXT("%s: the simulation banner"), *B.AgencyId), M.Banner, FString(TEXT("SIMULATION - not an official alert")));
		TestTrue(*FString::Printf(TEXT("%s: the disclaimer footer"), *B.AgencyId), M.Footer.Contains(TEXT("not an official alert")));
		TestTrue(*FString::Printf(TEXT("%s: the subtitle has the action and the run"), *B.AgencyId), M.Subtitle.Contains(B.Action) && M.Subtitle.Contains(TEXT("Doha - t+180")));
		TestEqual(*FString::Printf(TEXT("%s: draft flag"), *B.AgencyId), M.bDraft, B.AgencyId == TEXT("mme") || B.AgencyId == TEXT("mcit"));
		TestEqual(*FString::Printf(TEXT("%s: draft agencies say so in the footer"), *B.AgencyId), M.Footer.Contains(TEXT("DRAFT")), M.bDraft);
		TestTrue(*FString::Printf(TEXT("%s: at least one section"), *B.AgencyId), M.Sections.Num() > 0);
	}

	// Civil Defense.
	{
		const FTADashboardModel& M = Models[TEXT("civil_defense")];
		const FTADashSection* Tall = FindSection(M, TEXT("MOST EXPOSED HIGH-RISE"));
		if (TestNotNull(TEXT("tallest section"), Tall))
		{
			TestTrue(TEXT("at most 8, at least 1"), Tall->Rows.Num() > 0 && Tall->Rows.Num() <= 8);
			for (const FTADashRow& R : Tall->Rows)
			{
				TestTrue(TEXT("a building row focuses the building"), R.Action == ETADashAction::FocusBuilding && Driver.GetData()->FindBuilding(R.TargetId) != nullptr);
				TestTrue(TEXT("with a depth badge"), R.Badge.EndsWith(TEXT(" m")));
			}
		}
		if (const FTADashSection* Fac = FindSection(M, TEXT("SCHOOLS & CIVIL-DEFENSE")))
		{
			for (const FTADashRow& R : Fac->Rows)
			{
				TestTrue(TEXT("a facility row focuses the facility"), R.Action == ETADashAction::FocusFacility && Driver.GetData()->FindFacility(R.TargetId) != nullptr);
				TestTrue(TEXT("SAFE or a depth"), R.Badge == TEXT("SAFE") || R.Badge.EndsWith(TEXT(" m")));
				TestEqual(TEXT("SAFE is green"), R.Badge == TEXT("SAFE"), R.BadgeColour == FTADashboardBuilder::DepthBadgeColour(0.0, true));
			}
		}
	}
	// Traffic Police.
	{
		const FTADashboardModel& M = Models[TEXT("traffic_police")];
		const FTADashSection* Roads = FindSection(M, TEXT("CLOSED ROAD LINKS BY CLASS"));
		if (TestNotNull(TEXT("roads section"), Roads))
		{
			int32 Sum = 0;
			for (const FTADashRow& R : Roads->Rows)
			{
				TestTrue(TEXT("a road row highlights its group"), R.Action == ETADashAction::HighlightRoadClass && R.Group >= 0 && R.Group <= 2);
				TestTrue(TEXT("count badge"), R.Badge.EndsWith(TEXT(" CLOSED")));
				Sum += FCString::Atoi(*R.Badge);
				TestEqual(TEXT("major red, others amber"), R.BadgeColour, FTADashboardBuilder::RoadBadgeColour(R.Group == 0));
			}
			TestEqual(TEXT("the classes add up to the closed links"), Sum, Driver.GetSnapshot().ClosedLinks);
		}
		const FTADashSection* Police = FindSection(M, TEXT("POLICE ASSET"));
		if (TestNotNull(TEXT("police section"), Police))
		{
			// There is no police station in the West Bay OSM data: it says so instead of inventing one.
			bool bAnyPolice = false;
			for (const FTATwinFacility& F : Driver.GetData()->Facilities) { bAnyPolice |= F.Kind == ETATwinFacilityKind::Police; }
			TestEqual(TEXT("police rows exist only if the data has a police station"), Police->Rows.Num() > 0, bAnyPolice);
			TestTrue(TEXT("and the empty text is honest"), bAnyPolice || Police->EmptyText.Contains(TEXT("No police station")));
		}
	}
	// Drainage.
	{
		const FTADashboardModel& M = Models[TEXT("ashghal_drainage")];
		const FTADashSection* Pond = FindSection(M, TEXT("LOWEST PONDING"));
		if (TestNotNull(TEXT("ponding section"), Pond))
		{
			float Prev = TNumericLimits<float>::Max();
			for (const FTADashRow& R : Pond->Rows)
			{
				TestTrue(TEXT("a ponding row flies to its point"), R.Action == ETADashAction::FocusPoint && R.bHasPoint);
				TestTrue(TEXT("with an area"), R.Sub.Contains(TEXT("m2")));
				const float Depth = FCString::Atof(*R.Badge);
				TestTrue(TEXT("deepest first"), Depth <= Prev + 0.05f);
				Prev = Depth;
			}
		}
		TestNotNull(TEXT("pumping stations section"), FindSection(M, TEXT("PUMPING STATIONS")));
	}
	// ICCC: agency status follows the delivery.
	{
		const FTADashboardModel& M = Models[TEXT("iccc")];
		TestNotNull(TEXT("breached gauges"), FindSection(M, TEXT("BREACHED GAUGES")));
		const FTADashSection* Status = FindSection(M, TEXT("AGENCY STATUS"));
		if (TestNotNull(TEXT("agency status"), Status)) { TestEqual(TEXT("nothing sent: no rows"), Status->Rows.Num(), 0); }
		TSharedRef<FTADisseminator> D = MakeShared<FTADisseminator>();
		TArray<FTADisseminateItem> Items;
		for (const FTAAgencyBrief& B : Briefs) { FTADisseminateItem It; It.AgencyId = B.AgencyId; It.AgencyName = B.AgencyName; It.Body = TEXT("t"); Items.Add(It); }
		D->Begin(Items, true, [](const FString&, const FString&, TFunction<void(bool, const FString&)> Done) { Done(true, FString()); });
		const FTAAgencyBrief* Iccc = Briefs.FindByPredicate([](const FTAAgencyBrief& B) { return B.AgencyId == TEXT("iccc"); });
		const FTADashboardModel After = FTADashboardBuilder::Build(*Iccc, &D.Get());
		const FTADashSection* After2 = FindSection(After, TEXT("AGENCY STATUS"));
		if (TestNotNull(TEXT("agency status after sending"), After2))
		{
			TestEqual(TEXT("a row per agency"), After2->Rows.Num(), 6);
			for (const FTADashRow& R : After2->Rows) { TestEqual(TEXT("SENT"), R.Badge, FString(TEXT("SENT"))); }
		}
	}
	// MME.
	{
		const FTADashboardModel& M = Models[TEXT("mme")];
		TestNotNull(TEXT("affected facilities"), FindSection(M, TEXT("AFFECTED PUBLIC FACILITIES")));
		if (const FTADashSection* Insp = FindSection(M, TEXT("BUILDINGS NEEDING INSPECTION")))
		{
			float Prev = TNumericLimits<float>::Max();
			for (const FTADashRow& R : Insp->Rows)
			{
				const float Depth = FCString::Atof(*R.Badge);
				TestTrue(TEXT("only buildings over 0.8 m"), Depth > 0.75f);
				TestTrue(TEXT("deepest first"), Depth <= Prev + 0.05f);
				Prev = Depth;
			}
		}
	}
	// MCIT: every sensor, and the honest alert channel.
	{
		const FTADashboardModel& M = Models[TEXT("mcit")];
		const FTADashSection* Net = FindSection(M, TEXT("SENSOR NETWORK STATUS"));
		if (TestNotNull(TEXT("sensor network"), Net))
		{
			TestEqual(TEXT("every sensor is listed"), Net->Rows.Num(), Driver.GetSensors().GetSensors().Num());
			for (const FTADashRow& R : Net->Rows)
			{
				TestTrue(TEXT("a sensor row flies to the sensor"), R.Action == ETADashAction::FocusSensor && Driver.GetSensors().Find(R.TargetId) != nullptr);
				TestTrue(TEXT("breached or online"), R.Badge == TEXT("BREACHED") || R.Badge == TEXT("ONLINE"));
			}
		}
		const FTADashSection* Alert = FindSection(M, TEXT("PUBLIC ALERT CHANNEL"));
		if (TestNotNull(TEXT("alert channel"), Alert))
		{
			TestTrue(TEXT("never auto-published"), Alert->Rows.Num() == 1 && Alert->Rows[0].Sub.Contains(TEXT("nothing is ever published automatically")));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADashWidgetTest, "TwinArchitect.Dashboard.Modal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADashWidgetTest::RunTest(const FString& Parameters)
{
	FTADashboardModel M;
	M.AgencyId = TEXT("x"); M.Title = TEXT("Civil Defense"); M.Subtitle = TEXT("Act · run"); M.Banner = TEXT("SIMULATION - not an official alert"); M.Footer = TEXT("f");
	M.Tiles = { { TEXT("A"), TEXT("1"), 1 }, { TEXT("B"), TEXT("2"), 2 }, { TEXT("C"), TEXT("3"), 3 }, { TEXT("D"), TEXT("4"), 4 } };
	FTADashSection S1; S1.Title = TEXT("ONE");
	FTADashRow R; R.Label = TEXT("Row"); R.Badge = TEXT("1.0 m"); R.Action = ETADashAction::FocusBuilding; R.TargetId = TEXT("b1");
	S1.Rows = { R, R };
	FTADashSection S2; S2.Title = TEXT("TWO"); S2.EmptyText = TEXT("Nothing.");
	M.Sections = { S1, S2 };

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTAAgencyDashboard* W = CreateWidget<UTAAgencyDashboard>(World, UTAAgencyDashboard::StaticClass());
	if (!TestNotNull(TEXT("widget"), W)) { return false; }
	TSharedPtr<SWidget> Slate = W->TakeWidget();
	TestFalse(TEXT("hidden at first"), W->IsShowing());
	W->ShowDashboard(M);
	TestTrue(TEXT("showing"), W->IsShowing());
	TestEqual(TEXT("title"), W->GetTitleShown(), FString(TEXT("Civil Defense")));
	TestEqual(TEXT("four tiles"), W->GetTileCountShown(), 4);
	TestEqual(TEXT("two sections (one empty)"), W->GetSectionCountShown(), 2);
	TestEqual(TEXT("two rows"), W->GetRowCountShown(), 2);
	TestTrue(TEXT("the banner is shown"), W->IsBannerShown());
	bool bClosed = false;
	W->OnClosed = [&bClosed]() { bClosed = true; };
	W->HideDashboard();
	TestTrue(TEXT("hide calls back"), bClosed && !W->IsShowing());
	W->HideDashboard(); // harmless twice
	W->ReleaseSlateResources(true);
	Slate.Reset();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADashServiceTest, "TwinArchitect.Dashboard.ServiceActions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTADashServiceTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTATwinSimService* Sim = World ? World->GetSubsystem<UTATwinSimService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Sim)) { return false; }
	FString Error;
	TestFalse(TEXT("no dashboard without a run"), Sim->OpenDashboard(TEXT("civil_defense"), &Error));
	TestFalse(TEXT("with a reason"), Error.IsEmpty());

	Sim->SetHeadlessForTest([](double Lat, double Lon, double& Alt)
	{
		const double Bowl = 7.0 * FMath::Exp(-(FMath::Square((Lat - 25.3175) / 0.012) + FMath::Square((Lon - 51.52) / 0.012)));
		Alt = 20.0 + (Lat - 25.29) * 100.0 - Bowl;
		return true;
	});
	if (!TestTrue(TEXT("start"), Sim->Start(&Error))) { AddError(Error); return false; }
	Sim->SeekTo(Sim->GetDriver().GetScenario().DurationMin);
	TestFalse(TEXT("an unknown agency fails"), Sim->OpenDashboard(TEXT("nobody"), &Error));
	TestTrue(TEXT("with a hint"), Error.Contains(TEXT("civil_defense")));
	TestFalse(TEXT("and nothing opened"), Sim->IsDashboardOpen());

	for (const TCHAR* Id : { TEXT("civil_defense"), TEXT("traffic_police"), TEXT("ashghal_drainage"), TEXT("iccc"), TEXT("mme"), TEXT("mcit") })
	{
		TestTrue(*FString::Printf(TEXT("%s opens"), Id), Sim->OpenDashboard(Id, &Error));
		TestTrue(TEXT("open"), Sim->IsDashboardOpen());
		TestEqual(TEXT("for that agency"), Sim->GetDashboardAgency(), FString(Id));
		TestEqual(TEXT("with its title"), Sim->BuildDashboardModel(Id).AgencyId, FString(Id));
	}

	// A facility row closes the dashboard and focuses the facility.
	const FTATwinFacility& Fac = Sim->GetDriver().GetData()->Facilities[0];
	FTADashRow Row;
	Row.Label = Fac.Name; Row.Action = ETADashAction::FocusFacility; Row.TargetId = Fac.Id;
	Sim->ExecuteDashRow(Row);
	TestFalse(TEXT("the row click closes the dashboard"), Sim->IsDashboardOpen());
	TestTrue(TEXT("and focuses the facility"), Sim->HasFocus() && Sim->GetFocusId() == Fac.Id);

	// A ponding row flies to its point.
	Sim->OpenDashboard(TEXT("ashghal_drainage"));
	FTADashRow Pond;
	Pond.Label = TEXT("spot"); Pond.Action = ETADashAction::FocusPoint; Pond.bHasPoint = true; Pond.Lat = 25.31; Pond.Lon = 51.52;
	Sim->ExecuteDashRow(Pond);
	TestTrue(TEXT("a point is focused"), Sim->HasFocus() && Sim->GetFocusLabel() == TEXT("spot"));

	// A road-class row highlights that group (when any link of it is closed).
	const FTAInsightsModel M = Sim->BuildInsightsModel();
	for (int32 G = 0; G < M.Roads.Slices.Num(); ++G)
	{
		if (M.Roads.Slices[G].Count > 0)
		{
			FTADashRow RoadRow;
			RoadRow.Action = ETADashAction::HighlightRoadClass; RoadRow.Group = G;
			Sim->ExecuteDashRow(RoadRow);
			TestTrue(TEXT("the group is highlighted"), Sim->GetInsightsFilter().IsActive() && Sim->GetInsightsFilter().Tab == ETAInsightsTab::Roads && Sim->GetInsightsFilter().SliceIndex == G);
			TestEqual(TEXT("with its links"), Sim->GetInsightsLinkIds().Num(), M.Roads.Slices[G].Count);
			break;
		}
	}
	FTADashRow None;
	Sim->OpenDashboard(TEXT("mcit"));
	Sim->ExecuteDashRow(None);
	TestTrue(TEXT("a row with no action does nothing (the dashboard stays)"), Sim->IsDashboardOpen());
	Sim->Stop();
	TestFalse(TEXT("stopping the simulation closes the dashboard"), Sim->IsDashboardOpen());
	return true;
}
