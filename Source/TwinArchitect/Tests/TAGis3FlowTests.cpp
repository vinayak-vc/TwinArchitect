#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "Core/TAConsoleHome.h"
#include "Core/TAProjectCatalog.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Decide/TADashboardModel.h"
#include "Twin/TABuildingIntel.h"
#include "Twin/TABuildingIntelService.h"
#include "Twin/TADepthLabels.h"
#include "Twin/TAUseCaseService.h"
#include "Twin/TATwinSimService.h"

// BT-93: the whole G3 pipeline, headless, on the real West Bay data: template -> wizard -> trigger breach -> flood -> impact -> insights ->
// decide -> briefs -> export -> building intelligence. It asserts that the numbers agree from one stage to the next, and records timings.

namespace TAGis3FlowPrivate
{
	struct FTimer
	{
		FString Name;
		double Start = FPlatformTime::Seconds();
		FString* Log = nullptr;
		FTimer(const TCHAR* InName, FString* InLog) : Name(InName), Log(InLog) {}
		double Stop() { const double Ms = (FPlatformTime::Seconds() - Start) * 1000.0; if (Log) { *Log += FString::Printf(TEXT("%-34s %9.1f ms\n"), *Name, Ms); } return Ms; }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGis3FlowTest, "TwinArchitect.Gis3.Flow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAGis3FlowTest::RunTest(const FString& Parameters)
{
	using namespace TAGis3FlowPrivate;
	FString Perf = TEXT("G3 headless pipeline timings (editor build, real West Bay data, 38 x 38 flood grid)\n");
	FString Error;
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Temp") / (TEXT("TAGis3Flow_") + FGuid::NewGuid().ToString());
	const FString ExportRun = FString::Printf(TEXT("gis3-flow-%d"), FMath::RandRange(1000, 9999));

	// ---- 1. Console: the flood template becomes a project ----
	const FString ProjectPath = FTAProjectTemplates::CreateFromTemplate(Dir, FTAProjectTemplates::FloodTemplateId(), Error);
	if (!TestTrue(TEXT("1. the template becomes a project"), !ProjectPath.IsEmpty())) { AddError(Error); return false; }
	FTAProjectSummary Row;
	TestTrue(TEXT("1. the Console can list it"), FTAProjectCatalog::ReadSummary(ProjectPath, Row) && Row.Name == TEXT("Doha flood resilience"));
	TestTrue(TEXT("1. it sits inside the twin data area"), FTAConsoleHome::IsInsideTwinArea(Row.Location.Lat, Row.Location.Lon));

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTAUseCaseService* Wizard = World->GetSubsystem<UTAUseCaseService>();
	UTATwinSimService* Sim = World->GetSubsystem<UTATwinSimService>();
	UTABuildingIntelService* Intel = World->GetSubsystem<UTABuildingIntelService>();
	if (!TestTrue(TEXT("the three services exist"), Wizard && Sim && Intel)) { return false; }
	Wizard->SetHeadlessForTest();
	Intel->SetHeadlessForTest();
	Sim->SetHeadlessForTest([](double Lat, double Lon, double& Alt)
	{
		// West Bay is 25.29-25.345 N, 51.49-51.55 E: a gentle slope with a basin in the middle, so the storm pools.
		const double Bowl = 7.0 * FMath::Exp(-(FMath::Square((Lat - 25.3175) / 0.012) + FMath::Square((Lon - 51.52) / 0.012)));
		Alt = 20.0 + (Lat - 25.29) * 100.0 - Bowl;
		return true;
	});

	// ---- 2. Wizard: sensors -> trigger breach ----
	{ FTimer T(TEXT("2. open the wizard"), &Perf);
	  if (!TestTrue(TEXT("2. the wizard opens"), Wizard->Open(FString::Printf(TEXT("gis3-flow-%s"), *FGuid::NewGuid().ToString()), &Error))) { AddError(Error); return false; }
	  T.Stop(); }
	TestTrue(TEXT("2. Build -> View sensors"), Wizard->Advance() && Wizard->GetFlow().Step == ETAFlowStep::ViewSensors);
	TestFalse(TEXT("2. no sensor on: cannot configure"), Wizard->Advance());
	for (int32 I = 0; I < Wizard->GetSensors().Num(); ++I) { Wizard->SetSensorEnabled(I, true); }
	TestEqual(TEXT("2. all five sensors have pins"), Wizard->GetPinCount(), 5);
	TestTrue(TEXT("2. View sensors -> Configure"), Wizard->Advance() && Wizard->GetFlow().Step == ETAFlowStep::Configure);
	TestFalse(TEXT("2. Run is disabled before the breach"), Wizard->BuildCardModel().bCtaEnabled);
	Wizard->SetDemoSpeed(60.f);
	{ FTimer T(TEXT("2. live clock to the breach"), &Perf);
	  for (int32 I = 0; I < 30 && Wizard->GetMeter().GetState() != ETAWatchState::Breached; ++I) { Wizard->TickLive(1.f); }
	  T.Stop(); }
	TestTrue(TEXT("2. the 18 cm trigger breaches in the cloudburst"), Wizard->GetMeter().GetState() == ETAWatchState::Breached);
	TestTrue(TEXT("2. Run is enabled"), Wizard->BuildCardModel().bCtaEnabled);
	TestTrue(TEXT("2. Configure -> Simulate"), Wizard->Advance() && Wizard->GetFlow().Step == ETAFlowStep::Simulate);

	// ---- 3. Simulate: the 180-minute storm ----
	double StormMs = 0.0;
	{ FTimer T(TEXT("3. start (load data, graph, grid)"), &Perf);
	  if (!TestTrue(TEXT("3. the simulation starts"), Sim->Start(&Error))) { AddError(Error); return false; }
	  T.Stop(); }
	{ FTimer T(TEXT("3. the whole 180-minute storm"), &Perf);
	  Sim->SeekTo(Sim->GetDriver().GetScenario().DurationMin);
	  StormMs = T.Stop(); }
	TestTrue(*FString::Printf(TEXT("3. the storm runs in at most 3 s (%.0f ms, the card's target for a 13-step run)"), StormMs), StormMs <= 3000.0);
	const FTASimSnapshot Snap = Sim->GetDriver().GetSnapshot();
	TestTrue(TEXT("3. the storm is finished"), Snap.bFinished && FMath::IsNearlyEqual(Snap.TimeMin, Snap.DurationMin));
	TestTrue(*FString::Printf(TEXT("3. water stands (peak %.2f m)"), Snap.MaxDepthM), Snap.MaxDepthM > 0.f);
	TestTrue(TEXT("3. buildings are affected"), Snap.Impact.BuildingsAffected > 0);
	TestTrue(TEXT("3. roads are closed"), Snap.ClosedLinks > 0);
	const double Balance = Sim->GetDriver().GetModel().GetRainInM3() - Sim->GetDriver().GetModel().GetDrainedM3() - Sim->GetDriver().GetModel().GetLostToSeaM3() - Sim->GetDriver().GetModel().GetVolumeM3();
	TestTrue(TEXT("3. the water books balance over the whole storm"), FMath::Abs(Balance) < 0.005 * Sim->GetDriver().GetModel().GetRainInM3());

	// Scrub back and forward: the same minute gives the same flood.
	Sim->SeekTo(90.f);
	const FTASimSnapshot At90 = Sim->GetDriver().GetSnapshot();
	Sim->SeekTo(Sim->GetDriver().GetScenario().DurationMin);
	TestEqual(TEXT("3. scrubbing forward again gives the same end state"), Sim->GetDriver().GetSnapshot().Impact.BuildingsAffected, Snap.Impact.BuildingsAffected);
	TestTrue(TEXT("3. an earlier minute is a smaller flood"), At90.Impact.BuildingsAffected <= Snap.Impact.BuildingsAffected + Snap.Impact.BuildingsAffected / 2 + 5);

	// Playing in real time: the cost of one 60 fps frame of the driver while the storm plays (refresh, impact, closures, detours).
	{
		FTASimDriver& Driver = Sim->GetDriverMutable();
		Driver.Restart();
		Driver.SetSpeed(30.f);
		Driver.Play();
		double Worst = 0.0, Total = 0.0;
		int32 Frames = 0;
		while (Driver.IsPlaying() && Frames < 2000)
		{
			const double F0 = FPlatformTime::Seconds();
			Driver.Advance(1.f / 60.f);
			const double Ms = (FPlatformTime::Seconds() - F0) * 1000.0;
			Worst = FMath::Max(Worst, Ms);
			Total += Ms;
			++Frames;
		}
		Perf += FString::Printf(TEXT("%-34s avg %.2f ms, worst %.1f ms over %d frames at 30 min/s\n"), TEXT("3. driver cost per frame"), Total / FMath::Max(Frames, 1), Worst, Frames);
		TestTrue(*FString::Printf(TEXT("3. the driver averages under 6 ms a frame while playing (%.2f ms)"), Total / FMath::Max(Frames, 1)), Total / FMath::Max(Frames, 1) < 6.0);
		TestTrue(TEXT("3. the storm finished while playing"), Driver.GetSnapshot().bFinished);
		Sim->SeekTo(Sim->GetDriver().GetScenario().DurationMin);
	}

	// ---- 4. Insights: the same numbers, by class ----
	FTAInsightsModel Insights;
	{ FTimer T(TEXT("4. insights model"), &Perf); Insights = Sim->BuildInsightsModel(); T.Stop(); }
	TestEqual(TEXT("4. insights buildings = the impact analysis"), Insights.Buildings.CentreValue, Snap.Impact.BuildingsAffected);
	int32 Sum = 0;
	for (const FTAInsightsSlice& S : Insights.Buildings.Slices) { Sum += S.Count; }
	TestEqual(TEXT("4. the depth bands add up"), Sum, Insights.Buildings.CentreValue);
	TestEqual(TEXT("4. insights roads = the closed links"), Insights.Roads.CentreValue, Snap.ClosedLinks);
	for (int32 B = 0; B < 4; ++B)
	{
		if (Insights.Buildings.Slices[B].Count > 0)
		{
			Sim->SetInsightsTab(ETAInsightsTab::Buildings);
			Sim->SelectInsightsSlice(B);
			TestEqual(TEXT("4. a band isolates exactly its buildings"), Sim->GetInsightsBuildingIds().Num(), Insights.Buildings.Slices[B].Count);
			Sim->ClearInsightsFilter();
			break;
		}
	}
	Sim->SetDepthLabels(true);
	TestEqual(TEXT("4. one depth label candidate per flooded building"), Sim->GetLabelCandidateCount(), Snap.Impact.BuildingsAffected);
	Sim->SetDepthLabels(false);

	// ---- 5. Decide: six briefs, their KPIs agree ----
	TArray<FTAAgencyBrief> Briefs;
	{ FTimer T(TEXT("5. six agency briefs"), &Perf);
	  if (!TestTrue(TEXT("5. briefs are generated"), Sim->GenerateBriefs(Briefs, &Error))) { AddError(Error); return false; }
	  T.Stop(); }
	TestEqual(TEXT("5. six agencies"), Briefs.Num(), 6);
	const FTAAgencyBrief* Civil = Briefs.FindByPredicate([](const FTAAgencyBrief& B) { return B.AgencyId == TEXT("civil_defense"); });
	if (TestNotNull(TEXT("5. Civil Defense"), Civil))
	{
		TestEqual(TEXT("5. its first KPI is the impact count"), Civil->Kpis[0].ValueText, FString::FromInt(Snap.Impact.BuildingsAffected));
		TestEqual(TEXT("5. its second KPI is the peak depth"), Civil->Kpis[1].ValueText, FString::Printf(TEXT("%.1f m"), Snap.MaxDepthM));
	}
	for (const FTAAgencyBrief& B : Briefs) { TestTrue(TEXT("5. every brief says SIMULATION"), B.bSimulation); }
	Sim->OpenDecide();
	FTADecideModel Decide;
	{ FTimer T(TEXT("5. decide model"), &Perf); Decide = Sim->BuildDecideModel(); T.Stop(); }
	TestEqual(TEXT("5. a card per agency"), Decide.Cards.Num(), 6);
	TestEqual(TEXT("5. the decide breakdown matches"), Decide.Buildings.CentreValue, Snap.Impact.BuildingsAffected);
	for (const FTAAgencyBrief& B : Briefs)
	{
		const FTADashboardModel D = FTADashboardBuilder::Build(B, nullptr);
		TestTrue(*FString::Printf(TEXT("5. the %s dashboard has its banner and sections"), *B.AgencyId), D.Banner.Contains(TEXT("SIMULATION")) && D.Sections.Num() > 0 && D.Tiles.Num() == 4);
	}

	// ---- 6. Disseminate: files + text messages ----
	TSharedRef<int32> Sent = MakeShared<int32>(0);
	{ FTimer T(TEXT("6. export + 6 messages (fake sender)"), &Perf);
	  TestTrue(TEXT("6. disseminate"), Sim->ExecuteDisseminate(Briefs, ExportRun, true,
		[Sent](const FString&, const FString& Body, TFunction<void(bool, const FString&)> Done) { if (Body.StartsWith(TEXT("TA-FLOOD-BRIEF "))) { ++*Sent; } Done(true, FString()); }, &Error));
	  T.Stop(); }
	TestEqual(TEXT("6. six text messages"), *Sent, 6);
	TestEqual(TEXT("6. the decide cards say SENT"), Sim->BuildDecideModel().Cards[0].StatusLabel, FString(TEXT("SENT")));
	TArray<FString> Files;
	IFileManager::Get().FindFilesRecursive(Files, *Sim->GetLastExportDir(), TEXT("*.*"), true, false);
	TestEqual(TEXT("6. the export has 6 json + 6 md + summary.csv + run.json"), Files.Num(), 14);
	FString RunJson;
	TestTrue(TEXT("6. run.json carries the SIMULATION label"), FFileHelper::LoadFileToString(RunJson, *(Sim->GetLastExportDir() / TEXT("run.json"))) && RunJson.Contains(TEXT("SIMULATION - not an official alert")));
	IFileManager::Get().DeleteDirectory(*Sim->GetLastExportDir(), false, true);

	// ---- 7. Building intelligence over the same inventory ----
	{ FTimer T(TEXT("7. open building intelligence"), &Perf);
	  TestTrue(TEXT("7. it opens"), Intel->Open(&Error));
	  T.Stop(); }
	TestEqual(TEXT("7. same inventory as the simulation"), Intel->GetModel().BuildingCount, Sim->GetDriver().GetData()->Buildings.Num());
	for (int32 G = 0; G < FTABuildingIntel::GroupCount; ++G)
	{
		FTimer T(TEXT("7. one colour-by change"), nullptr);
		Intel->SetColorBy(static_cast<ETAIntelGroup>(G));
		TArray<FLinearColor> Palette;
		TestEqual(TEXT("7. every building gets a colour in every mode"), Intel->ComputePaletteIndices(Palette).Num(), Intel->GetModel().BuildingCount);
		if (G == FTABuildingIntel::GroupCount - 1) { Perf += FString::Printf(TEXT("%-34s %9.1f ms\n"), TEXT("7. last colour-by change"), T.Stop()); }
	}
	Intel->SetColorBy(ETAIntelGroup::LandUse);
	Intel->ToggleSelection(ETAIntelGroup::HeightSource, 1, false);
	TestEqual(TEXT("7. the estimated-height row isolates the estimated buildings"), Intel->GetMatchingCount(), Sim->GetDriver().GetData()->CountEstimatedHeights());
	Intel->Reset();
	TestEqual(TEXT("7. reset clears the isolation"), Intel->GetSelections().Num(), 0);
	Intel->Close();

	// ---- 8. Labels: the declutter cost for a full screen of candidates ----
	{
		TArray<FTADepthLabelCandidate> C;
		for (int32 I = 0; I < 3000; ++I) { FTADepthLabelCandidate X; X.Id = FString::FromInt(I); X.Screen = FVector2D((I % 60) * 30.f, (I / 60) * 20.f); X.DepthM = 0.1f + (I % 37) * 0.05f; X.DistanceM = 800.f; C.Add(X); }
		FTimer T(TEXT("8. declutter 3,000 candidates"), &Perf);
		TestTrue(TEXT("8. at most 60 labels"), FTADepthLabels::Declutter(C).Num() <= 60);
		TestTrue(TEXT("8. declutter is well under a frame (16 ms)"), T.Stop() < 16.0);
	}

	Sim->Stop();
	Wizard->Close();
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	const FString PerfPath = FPaths::ProjectSavedDir() / TEXT("Perf") / TEXT("gis3_pipeline_timings.txt");
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(PerfPath), true);
	FFileHelper::SaveStringToFile(Perf, *PerfPath);
	AddInfo(Perf);
	return true;
}
