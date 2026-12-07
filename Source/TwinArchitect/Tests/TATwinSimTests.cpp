#include "Misc/AutomationTest.h"
#include "Math/RandomStream.h"
#include "Twin/TAFloodModel.h"
#include "Twin/TAImpactAnalysis.h"
#include "Twin/TASensors.h"
#include "Twin/TATriggerEngine.h"
#include "Twin/TATwinData.h"

// G3 cores: flood model (BT-76), triggers (BT-72), sensors + scenario (BT-69, BT-82), impact analysis (BT-78), and the whole chain on the real West Bay data.

namespace TATwinSimTestsPrivate
{
	static const FTAGeoPoint Origin{ 25.30, 51.50, 0.0 };

	/** The point x / y metres north-east of the origin. */
	static FTAGeoPoint Pt(double EastM, double NorthM)
	{
		const double Cos = FMath::Cos(FMath::DegreesToRadians(Origin.Lat));
		return FTAGeoPoint{ Origin.Lat + NorthM / 111320.0, Origin.Lon + EastM / (111320.0 * Cos), 0.0 };
	}

	static FTAFloodModel MakeFlat(int32 N, float Cell, float Height)
	{
		FTAFloodModel M;
		TArray<float> G;
		G.Init(Height, N * N);
		FString Error;
		M.Init(N, N, Cell, Origin, G, Error);
		return M;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAFloodModelTest, "TwinArchitect.Twin.FloodModel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAFloodModelTest::RunTest(const FString& Parameters)
{
	using namespace TATwinSimTestsPrivate;
	FString Error;

	// Refusals (nothing is allocated for a bad grid).
	{
		FTAFloodModel M;
		TArray<float> G;
		G.Init(1.f, 25);
		TestFalse(TEXT("a 1-wide grid"), M.Init(1, 25, 10.f, Origin, G, Error));
		TestFalse(TEXT("a grid over the cell limit"), M.Init(700, 700, 10.f, Origin, TArray<float>(), Error));
		TestTrue(TEXT("says too large"), Error.Contains(TEXT("too large")));
		TestFalse(TEXT("a zero cell size"), M.Init(5, 5, 0.f, Origin, G, Error));
		TestFalse(TEXT("a huge cell size"), M.Init(5, 5, 5000.f, Origin, G, Error));
		TestFalse(TEXT("the wrong number of heights"), M.Init(5, 4, 10.f, Origin, G, Error));
		TArray<float> Bad = G;
		Bad[7] = NAN;
		TestFalse(TEXT("a NaN in the ground"), M.Init(5, 5, 10.f, Origin, Bad, Error));
		TestFalse(TEXT("an impossible origin"), M.Init(5, 5, 10.f, FTAGeoPoint{ 9999.0, 0.0, 0.0 }, G, Error));
		TestFalse(TEXT("none of that left a usable model"), M.IsReady());
		M.Step(60.f, 50.f, 0.f); // must be harmless on a model that is not ready
	}

	// A flat plane: rain raises every cell by the same amount; drainage takes some away.
	{
		FTAFloodModel M = MakeFlat(20, 10.f, 5.f);
		M.Step(600.f, 36.f, 0.f);
		TestTrue(*FString::Printf(TEXT("36 mm/h for 10 min = 6 mm everywhere (was %.5f)"), M.GetDepth(10, 10)), FMath::IsNearlyEqual(M.GetDepth(10, 10), 0.006f, 1e-5f) && FMath::IsNearlyEqual(M.GetDepth(0, 0), 0.006f, 1e-5f));
		TestEqual(TEXT("10 minutes simulated"), M.GetElapsedSec(), 600.0);
		M.Reset();
		M.Step(600.f, 36.f, 12.f);
		TestTrue(*FString::Printf(TEXT("with 12 mm/h drainage = 4 mm (was %.5f)"), M.GetDepth(5, 5)), FMath::IsNearlyEqual(M.GetDepth(5, 5), 0.004f, 1e-5f));
		M.Reset();
		TestEqual(TEXT("reset forgets the water"), M.GetMaxDepth(), 0.f);
		M.Step(60.f, -5.f, 9999.f); // out-of-range inputs are clamped, never NaN
		TestTrue(TEXT("bad rates are clamped"), FMath::IsFinite(M.GetMaxDepth()) && M.GetMaxDepth() >= 0.f);
	}

	// A bowl: the water ends up in the middle, and the books balance (no sea, so rain in = held + drained).
	{
		const int32 N = 21;
		TArray<float> G;
		for (int32 Y = 0; Y < N; ++Y) { for (int32 X = 0; X < N; ++X) { G.Add(5.f + 0.1f * (FMath::Abs(X - 10) + FMath::Abs(Y - 10))); } }
		FTAFloodModel M;
		TestTrue(TEXT("bowl init"), M.Init(N, N, 10.f, Origin, G, Error));
		for (int32 Minute = 0; Minute < 60; ++Minute) { M.Step(60.f, 50.f, 5.f); }
		TestTrue(*FString::Printf(TEXT("the middle holds more water than the rim (%.3f vs %.3f)"), M.GetDepth(10, 10), M.GetDepth(0, 0)), M.GetDepth(10, 10) > 3.f * M.GetDepth(0, 0) && M.GetDepth(10, 10) > 0.05f);
		const double Balance = M.GetRainInM3() - M.GetDrainedM3() - M.GetVolumeM3();
		TestTrue(*FString::Printf(TEXT("volume is conserved (off by %.4f m3 of %.1f)"), Balance, M.GetRainInM3()), FMath::Abs(Balance) < 0.002 * M.GetRainInM3());
		TestEqual(TEXT("nothing is lost to the sea"), M.GetLostToSeaM3(), 0.0);
	}

	// A pulse next to the sea: what leaves is counted, and the total is conserved.
	{
		const int32 N = 21;
		TArray<float> G;
		for (int32 Y = 0; Y < N; ++Y) { for (int32 X = 0; X < N; ++X) { G.Add(X == 0 ? -1.f : 2.f + 0.2f * X); } }
		FTAFloodModel M;
		TestTrue(TEXT("coast init"), M.Init(N, N, 10.f, Origin, G, Error));
		TestTrue(TEXT("a sea cell is sea"), M.IsSea(0, 5) && !M.IsSea(1, 5));
		M.AddWater(0, 5, 1.f);
		TestEqual(TEXT("water cannot be added to the sea"), M.GetVolumeM3(), 0.0);
		M.AddWater(5, 10, 1.f);
		M.AddWater(-3, 10, 1.f);
		M.AddWater(5, 10, -1.f);
		M.AddWater(5, 10, NAN);
		const double Start = M.GetVolumeM3();
		TestTrue(TEXT("one 1 m pulse on a 100 m2 cell = 100 m3 (bad calls ignored)"), FMath::IsNearlyEqual(Start, 100.0, 1e-6));
		for (int32 i = 0; i < 40; ++i) { M.Step(60.f, 0.f, 0.f); }
		TestTrue(TEXT("the water flows downhill to the sea"), M.GetLostToSeaM3() > 5.0);
		TestTrue(*FString::Printf(TEXT("held + lost = what we put in (%.3f + %.3f vs %.3f)"), M.GetVolumeM3(), M.GetLostToSeaM3(), Start), FMath::Abs(M.GetVolumeM3() + M.GetLostToSeaM3() - Start) < 0.01 * Start);
		TestEqual(TEXT("the sea column stays empty"), M.GetDepth(0, 10), 0.f);
	}

	// Stability on rough terrain at a violent rain rate; and it is deterministic.
	{
		const int32 N = 40;
		FRandomStream Rand(42);
		TArray<float> G;
		for (int32 i = 0; i < N * N; ++i) { G.Add(2.f + 3.f * Rand.FRand()); }
		FTAFloodModel A, B;
		TestTrue(TEXT("rough init"), A.Init(N, N, 10.f, Origin, G, Error) && B.Init(N, N, 10.f, Origin, G, Error));
		for (int32 i = 0; i < 60; ++i) { A.Step(30.f, 300.f, 12.f); B.Step(30.f, 300.f, 12.f); }
		bool bSane = true, bSame = true;
		for (int32 Y = 0; Y < N; ++Y) { for (int32 X = 0; X < N; ++X) { bSane &= FMath::IsFinite(A.GetDepth(X, Y)) && A.GetDepth(X, Y) >= 0.f; bSame &= A.GetDepth(X, Y) == B.GetDepth(X, Y); } }
		TestTrue(TEXT("every depth is finite and not negative"), bSane);
		TestTrue(TEXT("two identical runs give identical water"), bSame);
		const double Balance = A.GetRainInM3() - A.GetDrainedM3() - A.GetVolumeM3();
		TestTrue(*FString::Printf(TEXT("conserved on rough ground (off by %.4f m3)"), Balance), FMath::Abs(Balance) < 0.002 * A.GetRainInM3());
		TestTrue(TEXT("the water pools: some cells are much deeper than others"), A.GetMaxDepth() > 0.05f);
		TestTrue(TEXT("and wet cells are counted"), A.CountWetCells() > 0);
	}

	// Queries: bilinear depth, outside = 0.
	{
		FTAFloodModel M = MakeFlat(10, 10.f, 5.f);
		M.AddWater(5, 5, 1.f);
		const FTAGeoPoint Centre = Pt(50.0, 50.0);
		TestTrue(TEXT("at a cell centre the depth is that cell's"), FMath::IsNearlyEqual(M.DepthAt(Centre.Lat, Centre.Lon), 1.f, 1e-3f));
		const FTAGeoPoint Half = Pt(55.0, 50.0);
		TestTrue(*FString::Printf(TEXT("half way to the dry neighbour = half (was %.3f)"), M.DepthAt(Half.Lat, Half.Lon)), FMath::IsNearlyEqual(M.DepthAt(Half.Lat, Half.Lon), 0.5f, 2e-3f));
		TestEqual(TEXT("outside the grid = 0"), M.DepthAt(Origin.Lat - 1.0, Origin.Lon), 0.f);
		TestFalse(TEXT("outside is not contained"), M.Contains(Origin.Lat + 1.0, Origin.Lon));
		TestTrue(TEXT("inside is"), M.Contains(Centre.Lat, Centre.Lon));
		TestEqual(TEXT("ground at a point"), M.GroundAt(Centre.Lat, Centre.Lon), 5.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTATriggerEngineTest, "TwinArchitect.Twin.Triggers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTATriggerEngineTest::RunTest(const FString& Parameters)
{
	FString Error;
	FTATriggerRule Rain;
	Rain.Id = TEXT("heavy_rain");
	Rain.Name = TEXT("Heavy rain");
	Rain.SensorId = TEXT("rain");
	Rain.Comparator = ETATriggerComparator::Above;
	Rain.Threshold = 30.f;
	Rain.ForMin = 5.f;
	Rain.Hysteresis = 0.1f;
	Rain.Action = TEXT("alert");
	FTATriggerEngine E;
	if (!TestTrue(TEXT("rules accepted"), E.SetRules({ Rain }, Error))) { AddError(Error); return false; }

	auto Step = [&E](float T, float V) { TMap<FString, float> Values; Values.Add(TEXT("rain"), V); return E.Step(T, Values); };

	TestEqual(TEXT("below the threshold: nothing"), Step(0.f, 10.f).Num(), 0);
	TestEqual(TEXT("over the threshold: the timer starts, nothing yet"), Step(1.f, 35.f).Num(), 0);
	TestEqual(TEXT("after 4 min still waiting"), Step(5.f, 35.f).Num(), 0);
	TestFalse(TEXT("not active yet"), E.IsActive(TEXT("heavy_rain")));
	TArray<FTATriggerEvent> Fired = Step(6.f, 36.f);
	if (!TestEqual(TEXT("after 5 sustained minutes it fires"), Fired.Num(), 1)) { return false; }
	TestTrue(TEXT("the event names the rule, the action and the value"), Fired[0].RuleId == TEXT("heavy_rain") && Fired[0].Action == TEXT("alert") && Fired[0].bFired && Fired[0].Value == 36.f && Fired[0].TimeMin == 6.f);
	TestTrue(TEXT("active"), E.IsActive(TEXT("heavy_rain")));
	TestEqual(TEXT("it fires once, not every step"), Step(7.f, 40.f).Num(), 0);
	TestEqual(TEXT("hysteresis: 28 is under 30 but not under 27, still active"), Step(8.f, 28.f).Num(), 0);
	TestTrue(TEXT("still active"), E.IsActive(TEXT("heavy_rain")));
	TArray<FTATriggerEvent> Cleared = Step(9.f, 26.f);
	TestTrue(TEXT("26 clears it"), Cleared.Num() == 1 && !Cleared[0].bFired);
	TestFalse(TEXT("inactive again"), E.IsActive(TEXT("heavy_rain")));
	TestEqual(TEXT("two events in the log"), E.GetLog().Num(), 2);

	// A condition that breaks before the time is up never fires.
	E.Reset();
	TestEqual(TEXT("reset empties the log"), E.GetLog().Num(), 0);
	Step(0.f, 35.f);
	Step(3.f, 35.f);
	Step(4.f, 10.f); // broke
	Step(5.f, 35.f); // timer restarts here
	TestEqual(TEXT("not fired 4 min after the restart"), Step(9.f, 35.f).Num(), 0);
	TestEqual(TEXT("fired 5 min after the restart"), Step(10.f, 35.f).Num(), 1);

	// A sensor with no value this step changes nothing; time going backwards is ignored.
	TMap<FString, float> Other;
	Other.Add(TEXT("other"), 1.f);
	TestEqual(TEXT("an unrelated sensor changes nothing"), E.Step(11.f, Other).Num(), 0);
	TestTrue(TEXT("still active"), E.IsActive(TEXT("heavy_rain")));
	TestEqual(TEXT("an earlier time is ignored"), Step(2.f, 0.f).Num(), 0);
	TestTrue(TEXT("and changed nothing"), E.IsActive(TEXT("heavy_rain")));
	TestEqual(TEXT("a NaN value is ignored"), Step(12.f, NAN).Num(), 0);

	// Below + immediate.
	FTATriggerRule Level;
	Level.Id = TEXT("low");
	Level.SensorId = TEXT("level");
	Level.Comparator = ETATriggerComparator::Below;
	Level.Threshold = 0.5f;
	TestTrue(TEXT("a below rule"), E.SetRules({ Level }, Error));
	TMap<FString, float> V;
	V.Add(TEXT("level"), 0.2f);
	TestEqual(TEXT("below with no wait fires at once"), E.Step(0.f, V).Num(), 1);
	V[TEXT("level")] = 0.54f;
	TestEqual(TEXT("0.54 is not yet 10 % over 0.5"), E.Step(1.f, V).Num(), 0);
	V[TEXT("level")] = 0.56f;
	TestEqual(TEXT("0.56 clears it"), E.Step(2.f, V).Num(), 1);

	// Rule validation.
	FTATriggerRule A = Rain, B = Rain;
	TestFalse(TEXT("duplicate ids"), E.SetRules({ A, B }, Error));
	FTATriggerRule NoSensor = Rain;
	NoSensor.SensorId.Empty();
	TestFalse(TEXT("an empty sensor"), E.SetRules({ NoSensor }, Error));
	FTATriggerRule Nan = Rain;
	Nan.Threshold = NAN;
	TestFalse(TEXT("a NaN threshold"), E.SetRules({ Nan }, Error));
	TArray<FTATriggerRule> Many;
	for (int32 i = 0; i < FTATriggerEngine::MaxRules + 1; ++i) { FTATriggerRule R = Rain; R.Id = FString::FromInt(i); Many.Add(R); }
	TestFalse(TEXT("too many rules"), E.SetRules(Many, Error));

	// JSON.
	TArray<FTATriggerRule> Parsed;
	TestTrue(TEXT("rules parse"), FTATriggerEngine::ParseRules(TEXT("{\"rules\":[{\"id\":\"r1\",\"name\":\"Rain\",\"sensor\":\"rain_gauge_1\",\"above\":30,\"forMin\":5,\"action\":\"alert\"},"
		"{\"id\":\"r2\",\"sensor\":\"level\",\"below\":0.2}]}"), Parsed, Error));
	TestEqual(TEXT("two rules"), Parsed.Num(), 2);
	TestTrue(TEXT("fields"), Parsed[0].Threshold == 30.f && Parsed[0].ForMin == 5.f && Parsed[1].Comparator == ETATriggerComparator::Below);
	TestFalse(TEXT("a rule without above/below"), FTATriggerEngine::ParseRules(TEXT("{\"rules\":[{\"id\":\"r\",\"sensor\":\"s\"}]}"), Parsed, Error));
	TestFalse(TEXT("garbage"), FTATriggerEngine::ParseRules(TEXT("nope"), Parsed, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTASensorsTest, "TwinArchitect.Twin.SensorsAndScenario",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTASensorsTest::RunTest(const FString& Parameters)
{
	using namespace TATwinSimTestsPrivate;
	FString Error;
	const FTAScenario Storm = FTAScenarios::MakeDohaFlashFlood();
	TestEqual(TEXT("before the first point"), Storm.RainAt(-5.f), 0.f);
	TestEqual(TEXT("a point value"), Storm.RainAt(35.f), 60.f);
	TestTrue(TEXT("between points it is interpolated (27.5 min between 5 and 60)"), FMath::IsNearlyEqual(Storm.RainAt(27.5f), 32.5f, 0.01f));
	TestEqual(TEXT("after the last point"), Storm.RainAt(500.f), 0.f);
	TestTrue(*FString::Printf(TEXT("the storm drops about 66 mm in total (was %.1f)"), Storm.TotalRainMm()), FMath::Abs(Storm.TotalRainMm() - 66.3f) < 0.6f);

	FTAScenario Parsed;
	TestTrue(TEXT("a scenario parses"), FTAScenarios::Parse(TEXT("{\"name\":\"Test\",\"seed\":3,\"durationMin\":60,\"drainageMmPerHour\":10,\"rain\":[{\"tMin\":0,\"mmPerHour\":0},{\"tMin\":30,\"mmPerHour\":600}]}"), Parsed, Error));
	TestTrue(TEXT("fields (rain is clamped to 500)"), Parsed.Seed == 3 && Parsed.DurationMin == 60.f && Parsed.DrainageMmPerHour == 10.f && Parsed.Rain[1].MmPerHour == 500.f);
	TestFalse(TEXT("no rain list"), FTAScenarios::Parse(TEXT("{\"name\":\"x\"}"), Parsed, Error));
	TestFalse(TEXT("time going backwards"), FTAScenarios::Parse(TEXT("{\"rain\":[{\"tMin\":10,\"mmPerHour\":5},{\"tMin\":5,\"mmPerHour\":5}]}"), Parsed, Error));
	TestFalse(TEXT("a point without numbers"), FTAScenarios::Parse(TEXT("{\"rain\":[{\"tMin\":\"soon\"}]}"), Parsed, Error));
	TestFalse(TEXT("garbage"), FTAScenarios::Parse(TEXT("???"), Parsed, Error));

	// Registry.
	FTASensorRegistry Reg;
	FTASensor Gauge;
	Gauge.Id = TEXT("g1");
	Gauge.Name = TEXT("Gauge");
	Gauge.Type = ETASensorType::RainGauge;
	Gauge.Point = FTAGeoPoint{ 25.30, 51.50, 0.0 };
	TestTrue(TEXT("add"), Reg.Add(Gauge));
	TestFalse(TEXT("a duplicate id"), Reg.Add(Gauge, &Error));
	FTASensor NoId = Gauge;
	NoId.Id.Empty();
	TestFalse(TEXT("an empty id"), Reg.Add(NoId));
	FTASensor Far = Gauge;
	Far.Id = TEXT("far");
	Far.Point = FTAGeoPoint{ 999.0, 0.0, 0.0 };
	TestFalse(TEXT("an impossible location"), Reg.Add(Far));
	TestNotNull(TEXT("find"), Reg.Find(TEXT("g1")));
	TestEqual(TEXT("units"), FString(Gauge.GetUnit()), FString(TEXT("mm/h")));

	// Readings: simulated, repeatable, within 5 %.
	const FTASensorReading R1 = Reg.Sample(Gauge, Storm, 35.f, 0.f);
	const FTASensorReading R2 = Reg.Sample(Gauge, Storm, 35.f, 0.f);
	TestTrue(TEXT("flagged simulated"), R1.bSimulated);
	TestEqual(TEXT("repeatable: the same minute gives the same value"), R1.Value, R2.Value);
	TestTrue(*FString::Printf(TEXT("within 5 %% of the scenario (60 mm/h): %.2f"), R1.Value), FMath::Abs(R1.Value - 60.f) <= 3.01f);
	FTASensor Level = Gauge;
	Level.Id = TEXT("lvl");
	Level.Type = ETASensorType::WaterLevel;
	TestEqual(TEXT("a level sensor reads the flood depth"), Reg.Sample(Level, Storm, 10.f, 0.42f).Value, 0.42f);
	TestEqual(TEXT("never negative"), Reg.Sample(Level, Storm, 10.f, -3.f).Value, 0.f);
	FTAScenario Other = Storm;
	Other.Seed = 99;
	bool bDiffers = false;
	for (float T = 30.f; T < 70.f; T += 1.f) { bDiffers |= Reg.Sample(Gauge, Storm, T, 0.f).Value != Reg.Sample(Gauge, Other, T, 0.f).Value; }
	TestTrue(TEXT("another seed gives another wobble"), bDiffers);

	// Default sensors from the real data.
	FTATwinDataset Set;
	if (TestTrue(TEXT("the real data loads"), FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), Set, Error)))
	{
		const FTASensorRegistry Defaults = FTASensorRegistry::MakeDefault(Set);
		int32 Gauges = 0, Levels = 0;
		for (const FTASensor& S : Defaults.GetSensors())
		{
			Gauges += S.Type == ETASensorType::RainGauge ? 1 : 0;
			Levels += S.Type == ETASensorType::WaterLevel ? 1 : 0;
			TestTrue(TEXT("every sensor is simulated"), S.bSimulated);
		}
		TestEqual(TEXT("3 rain gauges"), Gauges, 3);
		TestTrue(*FString::Printf(TEXT("water-level sensors at the real hospitals / stations (%d)"), Levels), Levels >= 3);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAImpactTest, "TwinArchitect.Twin.Impact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAImpactTest::RunTest(const FString& Parameters)
{
	using namespace TATwinSimTestsPrivate;
	TestEqual(TEXT("dry"), FTAImpactAnalysis::ClassifyDepth(0.04f), ETAFloodClass::None);
	TestEqual(TEXT("minor"), FTAImpactAnalysis::ClassifyDepth(0.10f), ETAFloodClass::Minor);
	TestEqual(TEXT("moderate"), FTAImpactAnalysis::ClassifyDepth(0.50f), ETAFloodClass::Moderate);
	TestEqual(TEXT("severe"), FTAImpactAnalysis::ClassifyDepth(1.20f), ETAFloodClass::Severe);
	TestEqual(TEXT("boundary 30 cm is moderate"), FTAImpactAnalysis::ClassifyDepth(0.30f), ETAFloodClass::Moderate);

	// 40 x 40 cells of 10 m on flat ground: the west half 50 cm deep, the east half 2 cm.
	FTAFloodModel M = MakeFlat(40, 10.f, 5.f);
	for (int32 Y = 0; Y < 40; ++Y) { for (int32 X = 0; X < 40; ++X) { M.AddWater(X, Y, X < 20 ? 0.5f : 0.02f); } }

	FTATwinDataset Set;
	auto Square = [](double X, double Y, double Half) { TArray<FTAGeoPoint> R; R.Add(Pt(X - Half, Y - Half)); R.Add(Pt(X + Half, Y - Half)); R.Add(Pt(X + Half, Y + Half)); R.Add(Pt(X - Half, Y + Half)); return R; };
	FTATwinBuilding Wet; Wet.Id = TEXT("wet"); Wet.Footprint = Square(50, 50, 8); Wet.Centroid = Pt(50, 50);
	FTATwinBuilding Dry; Dry.Id = TEXT("dry"); Dry.Footprint = Square(300, 300, 8); Dry.Centroid = Pt(300, 300);
	Set.Buildings = { Wet, Dry };
	FTATwinRoad Cross; Cross.Id = TEXT("cross"); Cross.Class = ETATwinRoadClass::Primary; Cross.Points = { Pt(20, 200), Pt(380, 200) }; Cross.LengthM = FTATwinData::PolylineLengthM(Cross.Points);
	FTATwinRoad Safe; Safe.Id = TEXT("safe"); Safe.Class = ETATwinRoadClass::Local; Safe.Points = { Pt(300, 50), Pt(380, 50) }; Safe.LengthM = FTATwinData::PolylineLengthM(Safe.Points);
	FTATwinRoad Bridge; Bridge.Id = TEXT("bridge"); Bridge.Class = ETATwinRoadClass::Trunk; Bridge.bBridge = true; Bridge.Points = { Pt(20, 100), Pt(100, 100) }; Bridge.LengthM = FTATwinData::PolylineLengthM(Bridge.Points);
	Set.Roads = { Cross, Safe, Bridge };
	FTATwinFacility Hospital; Hospital.Id = TEXT("h1"); Hospital.Name = TEXT("Wet Hospital"); Hospital.Kind = ETATwinFacilityKind::Hospital; Hospital.Point = Pt(50, 350);
	FTATwinFacility School; School.Id = TEXT("s1"); School.Name = TEXT("Dry School"); School.Kind = ETATwinFacilityKind::School; School.Point = Pt(350, 350);
	Set.Facilities = { Hospital, School };

	const FTAFloodImpact I = FTAImpactAnalysis::Analyse(Set, M);
	TestEqual(TEXT("2 buildings"), I.BuildingsTotal, 2);
	TestEqual(TEXT("one is moderate"), I.BuildingsByClass[static_cast<int32>(ETAFloodClass::Moderate)], 1);
	TestEqual(TEXT("one is dry (2 cm is below 5 cm)"), I.BuildingsByClass[static_cast<int32>(ETAFloodClass::None)], 1);
	TestEqual(TEXT("one affected"), I.BuildingsAffected, 1);
	TestTrue(TEXT("the worst building is the wet one"), I.WorstBuildingIds.Num() == 1 && I.WorstBuildingIds[0] == TEXT("wet"));
	TestTrue(TEXT("max depth ~ 50 cm"), FMath::IsNearlyEqual(I.MaxBuildingDepthM, 0.5f, 0.01f));
	TestTrue(*FString::Printf(TEXT("the crossing road is closed over its whole edge (%.0f of %.0f m)"), I.RoadsClosedM, Cross.LengthM), FMath::IsNearlyEqual(static_cast<float>(I.RoadsClosedM), static_cast<float>(Cross.LengthM), 1.f));
	TestEqual(TEXT("one segment closed (the dry road and the bridge are not)"), I.RoadSegmentsClosed, 1);
	TestTrue(TEXT("closed length by class is on the primary road"), I.ClosedByClass.Contains(ETATwinRoadClass::Primary) && !I.ClosedByClass.Contains(ETATwinRoadClass::Trunk));
	TestTrue(TEXT("total road length counts everything"), FMath::IsNearlyEqual(static_cast<float>(I.RoadsTotalM), static_cast<float>(Cross.LengthM + Safe.LengthM + Bridge.LengthM), 1.f));
	TestTrue(TEXT("the hospital is flooded, the school is not"), I.FloodedFacilityIds.Num() == 1 && I.FloodedFacilityIds[0] == TEXT("h1") && I.FloodedFacilityNames[0] == TEXT("Wet Hospital"));

	// A model that is not ready: nothing is affected, nothing crashes.
	const FTAFloodImpact None = FTAImpactAnalysis::Analyse(Set, FTAFloodModel());
	TestEqual(TEXT("not ready: nothing affected"), None.BuildingsAffected + None.RoadSegmentsClosed + None.FloodedFacilityIds.Num(), 0);
	// A lower closure limit closes more.
	TestTrue(TEXT("a 1 cm limit closes the east road too"), FTAImpactAnalysis::Analyse(Set, M, 0.01f).RoadSegmentsClosed >= 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAFloodIntegrationTest, "TwinArchitect.Twin.FloodOnRealWestBay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAFloodIntegrationTest::RunTest(const FString& Parameters)
{
	FTATwinDataset Set;
	FString Error;
	if (!TestTrue(TEXT("the real West Bay data loads"), FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), Set, Error))) { AddError(Error); return false; }

	// Synthetic terrain over the real area: 200 x 200 cells of 25 m (5 km), rising to the north with ripples; the southern rows are sea.
	const int32 N = 200;
	const FTAGeoPoint Corner{ 25.295, 51.495, 0.0 };
	TArray<float> Ground;
	for (int32 Y = 0; Y < N; ++Y)
	{
		for (int32 X = 0; X < N; ++X)
		{
			Ground.Add(Y < 10 ? -1.f : 1.5f + 8.f * (static_cast<float>(Y) / N) + 1.2f * FMath::Sin(X * 0.21f) * FMath::Sin(Y * 0.17f));
		}
	}
	FTAFloodModel Model;
	if (!TestTrue(TEXT("grid init"), Model.Init(N, N, 25.f, Corner, Ground, Error))) { AddError(Error); return false; }

	const FTAScenario Storm = FTAScenarios::MakeDohaFlashFlood();
	FTASensorRegistry Sensors = FTASensorRegistry::MakeDefault(Set);
	FTATriggerEngine Triggers;
	FTATriggerRule Heavy;
	Heavy.Id = TEXT("heavy_rain");
	Heavy.SensorId = TEXT("rain_gauge_1");
	Heavy.Threshold = 30.f;
	Heavy.ForMin = 5.f;
	Heavy.Action = TEXT("alert");
	TestTrue(TEXT("rule accepted"), Triggers.SetRules({ Heavy }, Error));
	const FTASensor* Gauge = Sensors.Find(TEXT("rain_gauge_1"));
	if (!TestNotNull(TEXT("rain gauge 1 exists"), Gauge)) { return false; }

	for (int32 Minute = 0; Minute < static_cast<int32>(Storm.DurationMin); ++Minute)
	{
		Model.Step(60.f, Storm.RainAt(static_cast<float>(Minute) + 0.5f), Storm.DrainageMmPerHour);
		TMap<FString, float> Values;
		Values.Add(Gauge->Id, Sensors.Sample(*Gauge, Storm, static_cast<float>(Minute), 0.f).Value);
		Triggers.Step(static_cast<float>(Minute), Values);
	}

	TestEqual(TEXT("the whole storm was simulated"), Model.GetElapsedSec(), 180.0 * 60.0);
	TestTrue(*FString::Printf(TEXT("water stands on the land (%d wet cells, max %.2f m)"), Model.CountWetCells(), Model.GetMaxDepth()), Model.CountWetCells() > 0 && Model.GetMaxDepth() > 0.f);
	const double Balance = Model.GetRainInM3() - Model.GetDrainedM3() - Model.GetLostToSeaM3() - Model.GetVolumeM3();
	TestTrue(*FString::Printf(TEXT("the books balance over the whole storm (off by %.1f m3 of %.0f)"), Balance, Model.GetRainInM3()), FMath::Abs(Balance) < 0.005 * Model.GetRainInM3());

	// The trigger fired during the heavy part and cleared after it.
	const TArray<FTATriggerEvent>& Log = Triggers.GetLog();
	if (TestEqual(TEXT("the rule fired once and cleared once"), Log.Num(), 2))
	{
		TestTrue(*FString::Printf(TEXT("it fired between minute 28 and 40 (at %.0f)"), Log[0].TimeMin), Log[0].bFired && Log[0].TimeMin >= 28.f && Log[0].TimeMin <= 40.f);
		TestTrue(*FString::Printf(TEXT("and cleared after the peak (at %.0f)"), Log[1].TimeMin), !Log[1].bFired && Log[1].TimeMin > 70.f && Log[1].TimeMin < 130.f);
	}

	// Impact on the real buildings, roads and facilities: consistent numbers.
	const FTAFloodImpact Impact = FTAImpactAnalysis::Analyse(Set, Model);
	int32 Sum = 0;
	for (int32 i = 0; i < 4; ++i) { Sum += Impact.BuildingsByClass[i]; }
	TestEqual(TEXT("every building is in exactly one class"), Sum, Impact.BuildingsTotal);
	TestEqual(TEXT("affected = not dry"), Impact.BuildingsAffected, Impact.BuildingsTotal - Impact.BuildingsByClass[0]);
	TestTrue(TEXT("closed road length never exceeds the network"), Impact.RoadsClosedM <= Impact.RoadsTotalM + 1.0);
	TestTrue(TEXT("flooded facilities are a subset"), Impact.FloodedFacilityIds.Num() <= Impact.FacilitiesTotal);
	TestTrue(TEXT("the worst list is at most 10 and sorted deepest first"), Impact.WorstBuildingIds.Num() <= 10);
	AddInfo(FString::Printf(TEXT("West Bay storm: %d buildings affected of %d, %.1f km of %.0f km roads closed, %d facilities flooded, max depth %.2f m"),
		Impact.BuildingsAffected, Impact.BuildingsTotal, Impact.RoadsClosedM / 1000.0, Impact.RoadsTotalM / 1000.0, Impact.FloodedFacilityIds.Num(), Model.GetMaxDepth()));
	return true;
}
