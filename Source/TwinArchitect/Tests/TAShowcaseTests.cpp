#include "Misc/AutomationTest.h"
#include "Camera/TACineScript.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Showcase/TAGlowNetworkActor.h"
#include "Showcase/TAShowcase.h"
#include "Showcase/TAShowcaseService.h"
#include "Tests/AutomationEditorCommon.h"
#include "UI/TAShowcaseHud.h"

// The showcase: per-shot actions in the cine script, the action checks, the four shipped scripts, the glow lines, the HUD.

namespace TAShowcaseTestsPrivate
{
	static FTACineAction Act(const TCHAR* Do, const TCHAR* Arg = TEXT(""), float Value = 0.f, bool bArrive = false)
	{
		FTACineAction A;
		A.Do = Do; A.Arg = Arg; A.Value = Value; A.bOnArrive = bArrive;
		return A;
	}

	static FTATwinRoad Road(const TCHAR* Id, ETATwinRoadClass Class, double LengthM, int32 Points = 2)
	{
		FTATwinRoad R;
		R.Id = Id; R.Class = Class; R.LengthM = LengthM;
		for (int32 i = 0; i < Points; ++i) { FTAGeoPoint P; P.Lat = 25.3 + i * 0.001; P.Lon = 51.5; R.Points.Add(P); }
		return R;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAShowcaseActionsTest, "TwinArchitect.Showcase.Actions", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAShowcaseActionsTest::RunTest(const FString& Parameters)
{
	using namespace TAShowcaseTestsPrivate;
	// The script format carries actions and survives a save and load.
	const FString Json = TEXT("{ \"name\": \"T\", \"endActions\": [ { \"do\": \"reset\" } ], \"shots\": [ { \"lat\": 25.3, \"lon\": 51.5, \"caption\": \"Hi\", "
		"\"actions\": [ { \"do\": \"Weather\", \"arg\": \"rainy\" }, { \"do\": \"sim_seek\", \"value\": 0.5, \"when\": \"arrive\" } ] } ] }");
	FTACineScript S;
	FString Error;
	if (!TestTrue(TEXT("a script with actions parses"), FTACineScripts::Parse(Json, S, Error))) { AddError(Error); return false; }
	TestEqual(TEXT("two actions on the shot"), S.Shots[0].Actions.Num(), 2);
	TestEqual(TEXT("action names are lower-cased"), S.Shots[0].Actions[0].Do, FString(TEXT("weather")));
	TestFalse(TEXT("default: when the shot starts"), S.Shots[0].Actions[0].bOnArrive);
	TestTrue(TEXT("when: arrive"), S.Shots[0].Actions[1].bOnArrive);
	TestEqual(TEXT("value"), S.Shots[0].Actions[1].Value, 0.5f);
	TestEqual(TEXT("end actions"), S.EndActions.Num(), 1);
	FTACineScript Back;
	if (!TestTrue(TEXT("round trip"), FTACineScripts::Parse(FTACineScripts::ToJson(S), Back, Error))) { return false; }
	TestEqual(TEXT("actions survive the round trip"), Back.Shots[0].Actions.Num(), 2);
	TestEqual(TEXT("arg survives"), Back.Shots[0].Actions[0].Arg, FString(TEXT("rainy")));
	TestTrue(TEXT("arrive survives"), Back.Shots[0].Actions[1].bOnArrive);
	TestEqual(TEXT("end actions survive"), Back.EndActions.Num(), 1);

	FTACineScript Bad;
	TestFalse(TEXT("an action without a name is refused"), FTACineScripts::Parse(TEXT("{ \"shots\": [ { \"lat\": 25.3, \"lon\": 51.5, \"actions\": [ { \"arg\": \"x\" } ] } ] }"), Bad, Error));
	FString Many = TEXT("{ \"shots\": [ { \"lat\": 25.3, \"lon\": 51.5, \"actions\": [");
	for (int32 i = 0; i < FTACineLimits::MaxActionsPerShot + 1; ++i) { Many += TEXT("{ \"do\": \"reset\" },"); }
	Many += TEXT("{ \"do\": \"reset\" } ] } ] }");
	TestFalse(TEXT("too many actions on one shot are refused"), FTACineScripts::Parse(Many, Bad, Error));

	// The checks.
	TestTrue(TEXT("a good weather action"), FTAShowcase::ValidateAction(Act(TEXT("weather"), TEXT("rainy"))).IsEmpty());
	TestFalse(TEXT("an unknown weather word"), FTAShowcase::ValidateAction(Act(TEXT("weather"), TEXT("hail"))).IsEmpty());
	TestFalse(TEXT("an unknown action"), FTAShowcase::ValidateAction(Act(TEXT("explode_everything"))).IsEmpty());
	TestTrue(TEXT("time by word"), FTAShowcase::ValidateAction(Act(TEXT("time"), TEXT("night"))).IsEmpty());
	TestTrue(TEXT("time by hour"), FTAShowcase::ValidateAction(Act(TEXT("time"), TEXT(""), 16.5f)).IsEmpty());
	TestFalse(TEXT("an hour out of range"), FTAShowcase::ValidateAction(Act(TEXT("time"), TEXT(""), 30.f)).IsEmpty());
	TestTrue(TEXT("a tower with floors"), FTAShowcase::ValidateAction(Act(TEXT("tower"), TEXT("twist"), 60.f)).IsEmpty());
	TestFalse(TEXT("a tower without floors"), FTAShowcase::ValidateAction(Act(TEXT("tower"), TEXT("twist"))).IsEmpty());
	TestFalse(TEXT("a tower of 500 floors"), FTAShowcase::ValidateAction(Act(TEXT("tower"), TEXT("twist"), 500.f)).IsEmpty());
	TestTrue(TEXT("seek in range"), FTAShowcase::ValidateAction(Act(TEXT("sim_seek"), TEXT(""), 0.4f)).IsEmpty());
	TestFalse(TEXT("seek past the end"), FTAShowcase::ValidateAction(Act(TEXT("sim_seek"), TEXT(""), 1.4f)).IsEmpty());
	TestTrue(TEXT("an action with no argument"), FTAShowcase::ValidateAction(Act(TEXT("sim_start"))).IsEmpty());
	TestFalse(TEXT("a dashboard needs an agency"), FTAShowcase::ValidateAction(Act(TEXT("dashboard"))).IsEmpty());
	TestTrue(TEXT("every action has a description"), [&]() { for (const FString& N : FTAShowcase::GetActionNames()) { if (FTAShowcase::DescribeAction(N).IsEmpty()) { return false; } } return true; }());

	// Small parsers.
	double Lat = 0.0, Lon = 0.0;
	TestTrue(TEXT("lat,lon"), FTAShowcase::ParseLatLon(TEXT(" 25.3060 , 51.5216 "), Lat, Lon));
	TestEqual(TEXT("lat"), Lat, 25.306);
	TestFalse(TEXT("one number is not a place"), FTAShowcase::ParseLatLon(TEXT("25.3"), Lat, Lon));
	TestFalse(TEXT("words are not a place"), FTAShowcase::ParseLatLon(TEXT("north,east"), Lat, Lon));
	TestFalse(TEXT("outside the world"), FTAShowcase::ParseLatLon(TEXT("125.3,51.5"), Lat, Lon));
	bool b = false;
	TestTrue(TEXT("on"), FTAShowcase::ParseOnOff(TEXT("ON"), b) && b);
	TestTrue(TEXT("off"), FTAShowcase::ParseOnOff(TEXT("off"), b) && !b);
	TestFalse(TEXT("maybe"), FTAShowcase::ParseOnOff(TEXT("maybe"), b));

	// A script is only as good as its worst action.
	FTACineScript Mixed;
	FTACineShot Shot; Shot.Lat = 25.3; Shot.Lon = 51.5;
	Shot.Actions = { Act(TEXT("weather"), TEXT("rainy")), Act(TEXT("nonsense")) };
	Mixed.Shots.Add(Shot);
	Mixed.EndActions = { Act(TEXT("glow"), TEXT("purple")) };
	TestEqual(TEXT("both problems are found"), FTAShowcase::Validate(Mixed).Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAShowcaseShippedTest, "TwinArchitect.Showcase.Shipped", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAShowcaseShippedTest::RunTest(const FString& Parameters)
{
	const TArray<FTAShowcase::FEntry> Catalog = FTAShowcase::GetCatalog();
	TestEqual(TEXT("four showcases"), Catalog.Num(), 4);
	for (const FTAShowcase::FEntry& E : Catalog)
	{
		const FString Path = FTAShowcase::GetShippedDir() / (E.Id + TEXT(".json"));
		FString Json;
		if (!TestTrue(*FString::Printf(TEXT("%s exists"), *E.Id), FFileHelper::LoadFileToString(Json, *Path))) { continue; }
		FTACineScript S;
		FString Error;
		if (!TestTrue(*FString::Printf(TEXT("%s parses"), *E.Id), FTACineScripts::Parse(Json, S, Error))) { AddError(Error); continue; }
		const TArray<FString> Problems = FTAShowcase::Validate(S);
		for (const FString& P : Problems) { AddError(FString::Printf(TEXT("%s: %s"), *E.Id, *P)); }
		TestTrue(*FString::Printf(TEXT("%s has shots and a sensible length"), *E.Id), S.Shots.Num() >= 6);
		float Total = 0.f;
		for (const FTACineShot& Shot : S.Shots) { Total += Shot.TravelSec + Shot.HoldSec; }
		TestTrue(*FString::Printf(TEXT("%s runs between 50 s and 4 min (%.0f s)"), *E.Id, Total), Total >= 50.f && Total <= 240.f);
		TestTrue(*FString::Printf(TEXT("%s puts everything back at the end"), *E.Id), S.EndActions.Num() > 0);
		TestFalse(TEXT("a title and a blurb for the console"), E.Title.IsEmpty() || E.Blurb.IsEmpty());
	}
	TestTrue(TEXT("the sample IFC of the Mapper showcase ships"), FPaths::FileExists(FPaths::ProjectContentDir() / TEXT("Data/Semantic/samples/Building-Architecture.ifc")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAShowcaseGlowTest, "TwinArchitect.Showcase.Glow", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAShowcaseGlowTest::RunTest(const FString& Parameters)
{
	using namespace TAShowcaseTestsPrivate;
	FTATwinDataset D;
	D.Roads = {
		Road(TEXT("a"), ETATwinRoadClass::Primary, 900.0), Road(TEXT("b"), ETATwinRoadClass::Secondary, 1500.0), Road(TEXT("c"), ETATwinRoadClass::Local, 300.0),
		Road(TEXT("d"), ETATwinRoadClass::Tertiary, 700.0), Road(TEXT("e"), ETATwinRoadClass::Trunk, 2500.0), Road(TEXT("f"), ETATwinRoadClass::Service, 80.0),
		Road(TEXT("g"), ETATwinRoadClass::Primary, 50.0, 1) // one point: not a line
	};
	const TArray<int32> Water = ATAGlowNetworkActor::SelectRoads(D, true);
	TestEqual(TEXT("water: trunk, primary and secondary with two points or more"), Water.Num(), 3);
	TestEqual(TEXT("water: the longest first"), Water[0], 4);
	TestEqual(TEXT("water: then 1500 m"), Water[1], 1);
	const TArray<int32> Drain = ATAGlowNetworkActor::SelectRoads(D, false);
	TestEqual(TEXT("drainage: tertiary and local streets"), Drain.Num(), 2);
	TestEqual(TEXT("drainage: the longer first"), Drain[0], 3);
	TestTrue(TEXT("service roads carry no pipe"), !Water.Contains(5) && !Drain.Contains(5));
	TestTrue(TEXT("the same result every time"), ATAGlowNetworkActor::SelectRoads(D, true) == Water);
	for (float T = 0.f; T < 20.f; T += 0.37f) { const float P = ATAGlowNetworkActor::PulseAt(T); TestTrue(TEXT("the pulse stays in 0.8..1.0"), P >= 0.79f && P <= 1.01f); }
	FTATwinDataset Many;
	for (int32 i = 0; i < ATAGlowNetworkActor::MaxRoadsPerNetwork + 50; ++i) { Many.Roads.Add(Road(*FString::FromInt(i), ETATwinRoadClass::Primary, 100.0 + i)); }
	TestEqual(TEXT("a network is capped"), ATAGlowNetworkActor::SelectRoads(Many, true).Num(), ATAGlowNetworkActor::MaxRoadsPerNetwork);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAShowcaseHudTest, "TwinArchitect.Showcase.Hud", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAShowcaseHudTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("a rain storm is cooler than a clear sky"), UTAShowcaseService::SimulatedTempC(ETAWeather::Rainy) < UTAShowcaseService::SimulatedTempC(ETAWeather::Sunny), true);
	TestFalse(TEXT("every weather has a word"), UTAShowcaseService::WeatherWord(ETAWeather::Foggy).IsEmpty());

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTAShowcaseHud* Hud = CreateWidget<UTAShowcaseHud>(World, UTAShowcaseHud::StaticClass());
	if (!TestNotNull(TEXT("hud"), Hud)) { return false; }
	TSharedPtr<SWidget> Slate = Hud->TakeWidget();
	TestFalse(TEXT("hidden at first"), Hud->IsShown());
	Hud->SetShown(true);
	TestTrue(TEXT("shown"), Hud->IsShown());
	Hud->SetPlace(TEXT("Doha, QA"));
	TestEqual(TEXT("the place is upper case"), Hud->GetPlace(), FString(TEXT("DOHA, QA")));
	Hud->SetWeatherCard(TEXT("17:30"), TEXT("07-Dec-2026"), 22, TEXT("Rain storm"));
	TestTrue(TEXT("the weather line carries time, temperature and condition"), Hud->GetWeatherLine().Contains(TEXT("17:30")) && Hud->GetWeatherLine().Contains(TEXT("22")) && Hud->GetWeatherLine().Contains(TEXT("Rain storm")));
	Hud->SetRiskLegend(true);
	TestTrue(TEXT("legend on"), Hud->IsLegendShown());
	Hud->SetCallouts({ { TEXT("Water levels"), { TEXT("a"), TEXT("b") } }, { TEXT("Expected time"), { TEXT("c") } } });
	TestEqual(TEXT("two callouts"), Hud->GetCalloutCount(), 2);
	Hud->SetCallouts({});
	TestEqual(TEXT("no callouts"), Hud->GetCalloutCount(), 0);
	Hud->SetAffectedAreas({ TEXT("Al Corniche Street") });
	Hud->SetLayers(true, false, true);
	Hud->SetShown(false);
	TestFalse(TEXT("hidden again"), Hud->IsShown());
	return true;
}
