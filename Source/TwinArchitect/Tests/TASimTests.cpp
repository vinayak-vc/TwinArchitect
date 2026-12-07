#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Engine/ExponentialHeightFog.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Tests/AutomationEditorCommon.h"
#include "Environment/TAEnvironmentService.h"
#include "Environment/TAPrecipitationActor.h"
#include "Environment/TAWeather.h"
#include "Twin/TAFloodVisualActor.h"
#include "Twin/TASimDriver.h"
#include "Twin/TATwinSimService.h"
#include "UI/TASimPanelWidget.h"

// BT-78 / BT-79 / BT-80 / BT-82: the simulation driver, scenario weather, flood visuals helpers, the Simulate panel text.

namespace TASimTestsPrivate
{
	/** Real West Bay data with a synthetic height field: rises to the north, the southern strip is sea. */
	static bool MakeDriver(FTASimDriver& Driver, FString& Error)
	{
		TSharedPtr<FTATwinDataset> Data = MakeShared<FTATwinDataset>();
		if (!FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), *Data, Error))
		{
			return false;
		}
		const FTATwinManifest M = Data->Manifest;
		FTASimTerrain Terrain;
		const bool bBuilt = Terrain.Build(M, 1500, [&M](double Lat, double Lon, double& Alt)
		{
			const double T = (Lat - M.South) / (M.North - M.South);
			const double U = (Lon - M.West) / (M.East - M.West);
			// A bowl in the middle so the storm pools there (a plain slope would drain to the sea).
			const double Bowl = 7.0 * FMath::Exp(-((T - 0.5) * (T - 0.5) + (U - 0.5) * (U - 0.5)) * 60.0);
			Alt = 30.0 + (T < 0.04 ? 0.0 : 1.5 + 8.0 * T - Bowl + 0.5 * FMath::Sin(Lon * 2000.0) * FMath::Sin(Lat * 1700.0));
			return true;
		}, Error);
		if (!bBuilt)
		{
			return false;
		}
		return Driver.Setup(Data, Terrain, FTAScenarios::MakeDohaFlashFlood(), Error);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTASimTerrainTest, "TwinArchitect.Sim.Terrain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTASimTerrainTest::RunTest(const FString& Parameters)
{
	FTATwinManifest Area;
	Area.South = 25.30; Area.North = 25.34; Area.West = 51.50; Area.East = 51.54;
	int32 Nx = 0, Ny = 0;
	float Cell = 0.f;
	FTAGeoPoint Origin;
	TestTrue(TEXT("a plan exists"), FTASimTerrain::Plan(Area, 1500, Nx, Ny, Cell, Origin));
	TestTrue(*FString::Printf(TEXT("at most 1500 cells (%d x %d of %.0f m)"), Nx, Ny, Cell), Nx * Ny <= 1500);
	TestTrue(TEXT("cells are at least 20 m"), Cell >= 20.f);
	TestEqual(TEXT("origin is the south-west corner"), Origin.Lat, Area.South);
	FTATwinManifest Bad;
	TestFalse(TEXT("an empty area has no plan"), FTASimTerrain::Plan(Bad, 1500, Nx, Ny, Cell, Origin));

	// Everything known: real, shifted so the lowest cell is sea level.
	FString Error;
	FTASimTerrain Real;
	TestTrue(TEXT("builds"), Real.Build(Area, 1500, [](double Lat, double, double& Alt) { Alt = 40.0 + (Lat - 25.3) * 100.0; return true; }, Error));
	TestFalse(TEXT("all cells known: not an estimate"), Real.bEstimated);
	float MinGround = 1e9f;
	for (const float G : Real.Ground) { MinGround = FMath::Min(MinGround, G); }
	TestTrue(TEXT("the lowest known cell is sea level"), FMath::Abs(MinGround) < 0.01f);

	FTASimTerrain Guess;
	TestTrue(TEXT("builds with nothing known"), Guess.Build(Area, 1500, [](double, double, double&) { return false; }, Error));
	TestTrue(TEXT("nothing known: estimated"), Guess.bEstimated);
	TestEqual(TEXT("no real cells"), Guess.RealCells, 0);
	TestTrue(TEXT("the estimate has sea at the east edge and land inland"), Guess.Ground[Guess.Nx - 1] < 0.f && Guess.Ground[0] > 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTASimDriverTest, "TwinArchitect.Sim.Driver",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTASimDriverTest::RunTest(const FString& Parameters)
{
	FString Error;
	FTASimDriver A;
	if (!TestTrue(TEXT("the driver sets up on the real data"), TASimTestsPrivate::MakeDriver(A, Error))) { AddError(Error); return false; }
	TestTrue(TEXT("ready"), A.IsReady());
	TestEqual(TEXT("starts at minute 0"), A.GetSnapshot().TimeMin, 0.f);
	TestEqual(TEXT("no water yet"), A.GetSnapshot().MaxDepthM, 0.f);
	TestFalse(TEXT("not playing"), A.IsPlaying());
	TestFalse(TEXT("a paused driver does not advance"), A.Advance(1.f));

	A.SetSpeed(1000.f);
	TestEqual(TEXT("speed is clamped"), A.GetSpeed(), FTASimDriver::MaxSpeed);
	A.SetSpeed(0.f);
	TestEqual(TEXT("and clamped below"), A.GetSpeed(), FTASimDriver::MinSpeed);
	A.SetSpeed(60.f);
	A.Play();
	TestTrue(TEXT("playing"), A.IsPlaying());
	TestTrue(TEXT("it advances"), A.Advance(0.5f));
	TestTrue(*FString::Printf(TEXT("about 30 storm minutes passed (%.0f)"), A.GetSnapshot().TimeMin), A.GetSnapshot().TimeMin > 25.f && A.GetSnapshot().TimeMin <= 31.f);
	for (int32 i = 0; i < 12 && !A.GetSnapshot().bFinished; ++i) { A.Advance(0.5f); }
	const FTASimSnapshot End = A.GetSnapshot();
	TestTrue(TEXT("the storm ends"), End.bFinished);
	TestEqual(TEXT("at the scenario duration"), End.TimeMin, End.DurationMin);
	TestFalse(TEXT("and stops playing"), A.IsPlaying());
	TestTrue(*FString::Printf(TEXT("water stands (max %.2f m)"), End.MaxDepthM), End.MaxDepthM > 0.f);
	TestTrue(TEXT("buildings are affected"), End.Impact.BuildingsAffected > 0);
	TestTrue(TEXT("roads are closed"), End.ClosedLinks > 0);
	TestTrue(TEXT("the terrain here is synthetic but not an estimate"), !End.bTerrainEstimated);
	TestEqual(TEXT("closed link set matches the count"), A.GetClosedLinks().Num(), End.ClosedLinks);

	// Detours avoid every closed link and cost extra time.
	for (const FTADetour& D : A.GetDetours())
	{
		TestTrue(TEXT("a detour has links"), D.DetourLinks.Num() > 0);
		TestTrue(TEXT("a detour takes longer"), D.ExtraSec > 0.0);
		for (const int32 L : D.DetourLinks)
		{
			if (A.GetClosedLinks().Contains(L)) { AddError(TEXT("a detour uses a closed link")); break; }
		}
	}

	// Deterministic: going back in time and forward again gives the same flood as going straight there.
	FTASimDriver B;
	TestTrue(TEXT("second driver"), TASimTestsPrivate::MakeDriver(B, Error));
	B.SeekTo(90.f);
	const FTASimSnapshot Straight = B.GetSnapshot();
	A.SeekTo(90.f);
	const FTASimSnapshot Back = A.GetSnapshot();
	TestEqual(TEXT("same minute"), Back.TimeMin, 90.f);
	TestEqual(TEXT("same depth"), Back.MaxDepthM, Straight.MaxDepthM);
	TestEqual(TEXT("same buildings"), Back.Impact.BuildingsAffected, Straight.Impact.BuildingsAffected);
	TestEqual(TEXT("same closures"), Back.ClosedLinks, Straight.ClosedLinks);

	A.Restart();
	TestEqual(TEXT("restart: minute 0"), A.GetSnapshot().TimeMin, 0.f);
	TestEqual(TEXT("restart: dry"), A.GetSnapshot().MaxDepthM, 0.f);
	TestEqual(TEXT("restart: nothing closed"), A.GetClosedLinks().Num(), 0);
	TestEqual(TEXT("restart: no buildings affected"), A.GetSnapshot().Impact.BuildingsAffected, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTASimWeatherMapTest, "TwinArchitect.Sim.WeatherMap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTASimWeatherMapTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("no rain: drizzle strength"), UTAWeatherLibrary::ScenarioRainScale(0.f), 0.3f);
	TestEqual(TEXT("60 mm/h: cloudburst strength"), UTAWeatherLibrary::ScenarioRainScale(60.f), 2.0f);
	TestEqual(TEXT("beyond 60 mm/h stays at the top"), UTAWeatherLibrary::ScenarioRainScale(500.f), 2.0f);
	TestEqual(TEXT("30 mm/h is in the middle"), UTAWeatherLibrary::ScenarioRainScale(30.f), 1.15f, 0.001f);
	TestEqual(TEXT("a bad value is treated as no rain"), UTAWeatherLibrary::ScenarioRainScale(NAN), 0.3f);
	TestEqual(TEXT("no rain: normal fog"), UTAWeatherLibrary::ScenarioFogScale(0.f), 1.0f);
	TestEqual(TEXT("cloudburst: thicker fog"), UTAWeatherLibrary::ScenarioFogScale(60.f), 2.5f);
	TestTrue(TEXT("monotonic"), UTAWeatherLibrary::ScenarioRainScale(10.f) < UTAWeatherLibrary::ScenarioRainScale(20.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTASimScenarioWeatherTest, "TwinArchitect.Sim.ScenarioWeather",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTASimScenarioWeatherTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTAEnvironmentService* Env = World ? World->GetSubsystem<UTAEnvironmentService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Env)) { return false; }
	Env->EnsureLightingRig();
	ATAPrecipitationActor* Precip = Env->GetPrecipitationActor();
	if (!TestNotNull(TEXT("precipitation"), Precip)) { return false; }

	Env->SetWeather(ETAWeather::Cloudy, true);
	TestFalse(TEXT("not driven"), Env->IsScenarioDriven());

	Env->SetScenarioRain(60.f);
	TestTrue(TEXT("driven"), Env->IsScenarioDriven());
	TestEqual(TEXT("the weather is rainy"), Env->GetWeather(), ETAWeather::Rainy);
	Env->TickWeather(3.f);
	TestEqual(TEXT("rain strength scaled up"), Precip->GetRainDensityScale(), 2.0f);
	const float HeavyFog = Env->GetHeightFog()->GetComponent()->FogDensity;

	Env->SetScenarioRain(0.f);
	TestEqual(TEXT("eased: rain strength scaled down"), Precip->GetRainDensityScale(), 0.3f);
	TestTrue(TEXT("and the fog thins"), Env->GetHeightFog()->GetComponent()->FogDensity < HeavyFog);

	Env->ClearScenarioRain();
	TestFalse(TEXT("released"), Env->IsScenarioDriven());
	TestEqual(TEXT("the user's weather is back"), Env->GetWeather(), ETAWeather::Cloudy);
	TestEqual(TEXT("rain strength normal again"), Precip->GetRainDensityScale(), 1.0f);
	Env->ClearScenarioRain(); // a second call is harmless
	TestEqual(TEXT("still cloudy"), Env->GetWeather(), ETAWeather::Cloudy);

	// Picking a weather while the scenario drives it is the "Override": the scenario lets go.
	Env->SetScenarioRain(40.f);
	Env->SetWeather(ETAWeather::Sunny, true);
	TestFalse(TEXT("override ends the scenario's control"), Env->IsScenarioDriven());
	TestEqual(TEXT("the picked weather is kept"), Env->GetWeather(), ETAWeather::Sunny);
	Env->ClearScenarioRain();
	TestEqual(TEXT("clearing afterwards changes nothing"), Env->GetWeather(), ETAWeather::Sunny);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTASimVisualHelpersTest, "TwinArchitect.Sim.VisualHelpers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTASimVisualHelpersTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("10 cm is shallow"), ATAFloodVisualActor::WaterBandForDepth(0.1f), 0);
	TestEqual(TEXT("50 cm is deep"), ATAFloodVisualActor::WaterBandForDepth(0.5f), 1);
	TestEqual(TEXT("2 m is very deep"), ATAFloodVisualActor::WaterBandForDepth(2.f), 2);

	const TArray<float> Route = { 0.f, 10.f, 30.f };
	float Along = 0.f;
	TestEqual(TEXT("5 m is on the first segment"), ATAFloodVisualActor::LocateOnRoute(Route, 5.f, Along), 0);
	TestEqual(TEXT("... 5 m along it"), Along, 5.f);
	TestEqual(TEXT("15 m is on the second"), ATAFloodVisualActor::LocateOnRoute(Route, 15.f, Along), 1);
	TestEqual(TEXT("... 5 m along it"), Along, 5.f);
	TestEqual(TEXT("it wraps at the end of the route"), ATAFloodVisualActor::LocateOnRoute(Route, 35.f, Along), 0);
	TestEqual(TEXT("... 5 m into the lap"), Along, 5.f);
	TestEqual(TEXT("a route with one point has no position"), ATAFloodVisualActor::LocateOnRoute({ 0.f }, 3.f, Along), (int32)INDEX_NONE);
	TestEqual(TEXT("a zero-length route has no position"), ATAFloodVisualActor::LocateOnRoute({ 0.f, 0.f }, 3.f, Along), (int32)INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTASimPanelTest, "TwinArchitect.Sim.Panel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTASimPanelTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("speed cycles"), UTASimPanelWidget::NextSpeed(3.f), 6.f);
	TestEqual(TEXT("and wraps"), UTASimPanelWidget::NextSpeed(30.f), 3.f);
	TestEqual(TEXT("an unknown speed starts the cycle"), UTASimPanelWidget::NextSpeed(7.f), 3.f);

	FTASimSnapshot S;
	S.TimeMin = 45.f;
	S.DurationMin = 180.f;
	S.RainMmPerHour = 42.f;
	S.MaxDepthM = 0.8f;
	S.WetAreaHa = 120.f;
	S.Impact.BuildingsTotal = 3037;
	S.Impact.BuildingsAffected = 400;
	S.Impact.BuildingsByClass[1] = 300;
	S.Impact.BuildingsByClass[2] = 80;
	S.Impact.BuildingsByClass[3] = 20;
	S.Impact.RoadsClosedM = 12500.0;
	S.Impact.RoadsTotalM = 635000.0;
	S.Reroutes.Unaffected = 50; S.Reroutes.Rerouted = 20; S.Reroutes.Cut = 10; S.Reroutes.AverageExtraSec = 61.0;
	TestEqual(TEXT("clock"), UTASimPanelWidget::FormatClock(S), FString(TEXT("t + 45 min of 180")));
	const FString Kpis = UTASimPanelWidget::FormatKpis(S);
	TestTrue(TEXT("rain"), Kpis.Contains(TEXT("42 mm/h")));
	TestTrue(TEXT("depth"), Kpis.Contains(TEXT("0.80 m")));
	TestTrue(TEXT("buildings"), Kpis.Contains(TEXT("400 of 3037")));
	TestTrue(TEXT("classes"), Kpis.Contains(TEXT("minor 300")) && Kpis.Contains(TEXT("moderate 80")) && Kpis.Contains(TEXT("severe 20")));
	TestTrue(TEXT("roads"), Kpis.Contains(TEXT("12.5 km of 635 km")));
	TestTrue(TEXT("reroutes"), Kpis.Contains(TEXT("20 rerouted (+61 s)")) && Kpis.Contains(TEXT("10 cut")));
	TestEqual(TEXT("no facilities flooded"), UTASimPanelWidget::FormatFacilities(S), FString(TEXT("Facilities flooded: none")));
	S.Impact.FloodedFacilityNames = { TEXT("Hospital A"), TEXT("School B") };
	TestTrue(TEXT("facility names"), UTASimPanelWidget::FormatFacilities(S).Contains(TEXT("Hospital A, School B")));
	TestTrue(TEXT("always labelled a simulation"), FString(UTASimPanelWidget::SimulationLabel()).Contains(TEXT("SIMULATION")));

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTASimPanelWidget* Panel = CreateWidget<UTASimPanelWidget>(World, UTASimPanelWidget::StaticClass());
	if (!TestNotNull(TEXT("panel"), Panel)) { return false; }
	TSharedPtr<SWidget> Slate = Panel->TakeWidget();
	int32 Clicks = 0;
	Panel->OnPlayPause = [&Clicks]() { ++Clicks; };
	Panel->Refresh(S, /*bPlaying=*/true, 6.f);
	TestEqual(TEXT("panel clock"), Panel->GetClockText(), FString(TEXT("t + 45 min of 180")));
	TestEqual(TEXT("playing: the button offers Pause"), Panel->GetPlayLabel(), FString(TEXT("Pause")));
	TestEqual(TEXT("progress"), Panel->GetProgress(), 0.25f);
	TestTrue(TEXT("terrain note shown while estimated"), Panel->IsTerrainNoteVisible());
	S.bTerrainEstimated = false;
	S.TimeMin = 180.f;
	S.bFinished = true;
	Panel->Refresh(S, false, 6.f);
	TestEqual(TEXT("finished: the button offers Replay"), Panel->GetPlayLabel(), FString(TEXT("Replay")));
	TestFalse(TEXT("terrain note hidden for real terrain"), Panel->IsTerrainNoteVisible());
	Panel->ReleaseSlateResources(true);
	Slate.Reset();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTASimServiceHeadlessTest, "TwinArchitect.Sim.ServiceHeadless",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTASimServiceHeadlessTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTATwinSimService* Sim = World ? World->GetSubsystem<UTATwinSimService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Sim)) { return false; }
	TestFalse(TEXT("not running at first"), Sim->IsRunning());
	TestTrue(TEXT("status says not started"), Sim->DescribeStatus().Contains(TEXT("not started")));

	Sim->SetHeadlessForTest([](double Lat, double, double& Alt) { Alt = 20.0 + (Lat - 25.30) * 400.0; return true; });
	FString Error;
	if (!TestTrue(TEXT("starts headless"), Sim->Start(&Error))) { AddError(Error); return false; }
	TestTrue(TEXT("running"), Sim->IsRunning());
	TestTrue(TEXT("play"), Sim->Play(&Error));
	Sim->SetSpeed(60.f);
	Sim->Tick(0.5f);
	TestTrue(TEXT("the clock moved"), Sim->GetDriver().GetSnapshot().TimeMin > 20.f);
	Sim->Pause();
	TestFalse(TEXT("paused"), Sim->IsPlaying());
	Sim->SeekTo(60.f);
	TestEqual(TEXT("seek"), Sim->GetDriver().GetSnapshot().TimeMin, 60.f);
	TestTrue(TEXT("status carries the label"), Sim->DescribeStatus().Contains(TEXT("SIMULATION - not an official alert")));
	Sim->Restart();
	TestEqual(TEXT("restart"), Sim->GetDriver().GetSnapshot().TimeMin, 0.f);
	Sim->Stop();
	TestFalse(TEXT("stopped"), Sim->IsRunning());
	return true;
}
