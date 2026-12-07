#include "Misc/AutomationTest.h"
#include "Camera/TACineScript.h"
#include "Demo/TADemoLand.h"
#include "Demo/TADemoPreset.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Showcase/TAShowcase.h"
#include "Showcase/TAShowcaseService.h"
#include "UI/TARainOverlayWidget.h"

#define TA_R2_TEST(ClassName, Path) \
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(ClassName, Path, EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

// Round 2 of the showcases (2026-12-07): the tower stands on real free land, the rain shows from any height, the Mapper actions wait for the model,
// the frame-time report is right.

TA_R2_TEST(FTAShowcaseSiteIsLandTest, "TwinArchitect.Showcase.SiteIsFreeLand")
bool FTAShowcaseSiteIsLandTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<const FTADemoLand> Land = FTADemoLand::GetShared();
	if (!TestTrue(TEXT("the district file loads"), Land.IsValid())) { return false; }
	// every coordinate a shipped showcase script flies to or builds on
	constexpr double M = 111320.0;
	const double CosLat = FMath::Cos(FMath::DegreesToRadians(FTADemoPreset::CentreLat));
	auto ToLocal = [&](double Lat, double Lon) { return FVector2D((Lon - FTADemoPreset::CentreLon) * M * CosLat, (Lat - FTADemoPreset::CentreLat) * M); };
	FString Json;
	if (!TestTrue(TEXT("showcase 1 exists"), FFileHelper::LoadFileToString(Json, *(FTAShowcase::GetShippedDir() / TEXT("showcase1_twin_builder.json"))))) { return false; }
	FTACineScript Script;
	FString Error;
	if (!TestTrue(TEXT("and parses"), FTACineScripts::Parse(Json, Script, Error))) { return false; }
	int32 Sites = 0;
	for (const FTACineShot& S : Script.Shots)
	{
		for (const FTACineAction& A : S.Actions)
		{
			if (!A.Do.Equals(TEXT("site"), ESearchCase::IgnoreCase)) { continue; }
			double Lat = 0, Lon = 0;
			if (!TestTrue(TEXT("the site parses"), FTAShowcase::ParseLatLon(A.Arg, Lat, Lon))) { continue; }
			const FVector2D P = ToLocal(Lat, Lon);
			++Sites;
			TestFalse(TEXT("the tower site is not in the sea"), Land->IsSea(P));
			TestTrue(TEXT("and is at least 60 m from the shore"), Land->DistanceToCoast(P) >= 60.0);
			TestTrue(TEXT("and at least 80 m from every real building"), Land->DistanceToBuilding(P, 400.0) >= 80.0);
			TestTrue(TEXT("and off the road"), Land->DistanceToRoadEdge(P, 400.0) >= 15.0);
		}
	}
	TestTrue(TEXT("showcase 1 sets a site"), Sites >= 1);
	return true;
}

TA_R2_TEST(FTAShowcaseRainOverlayTest, "TwinArchitect.Showcase.RainOverlay")
bool FTAShowcaseRainOverlayTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("no rain, no streaks"), UTARainOverlayWidget::StreakCount(0.f), 0);
	TestEqual(TEXT("a drizzle still shows some"), UTARainOverlayWidget::StreakCount(0.01f), 20);
	TestEqual(TEXT("a storm is capped"), UTARainOverlayWidget::StreakCount(1.f), UTARainOverlayWidget::MaxStreaks);
	TestTrue(TEXT("more rain, more streaks"), UTARainOverlayWidget::StreakCount(0.8f) > UTARainOverlayWidget::StreakCount(0.3f));
	return true;
}

TA_R2_TEST(FTAShowcasePerfReportTest, "TwinArchitect.Showcase.PerfReport")
bool FTAShowcasePerfReportTest::RunTest(const FString& Parameters)
{
	TArray<float> Frames;
	TArray<int32> Shots;
	for (int32 i = 0; i < 99; ++i) { Frames.Add(1.f / 60.f); Shots.Add(0); }
	Frames.Add(0.1f); Shots.Add(1); // one 100 ms hitch in the second shot
	const UTAShowcaseService::FPerfReport R = UTAShowcaseService::MakeReport(Frames, Shots, { TEXT("one"), TEXT("two") });
	TestEqual(TEXT("frames"), R.Frames, 100);
	TestEqual(TEXT("the hitch is the worst frame"), R.WorstMs, 100.0, 0.01);
	TestEqual(TEXT("one slow frame"), R.SlowFrames, 1);
	TestTrue(TEXT("the average is a little under 60"), R.AvgFps > 55.0 && R.AvgFps < 60.0);
	TestEqual(TEXT("the 1% low is the hitch"), R.OnePercentLowFps, 10.0, 0.01);
	TestTrue(TEXT("a line per shot"), R.PerShot.Contains(TEXT("one")) && R.PerShot.Contains(TEXT("two")));
	TestEqual(TEXT("no frames, no report"), UTAShowcaseService::MakeReport({}, {}, {}).Frames, 0);
	return true;
}

TA_R2_TEST(FTAShowcaseMapperActionsTest, "TwinArchitect.Showcase.MapperActions")
bool FTAShowcaseMapperActionsTest::RunTest(const FString& Parameters)
{
	auto Check = [&](const TCHAR* Do, const TCHAR* Arg, double Value, bool bOk)
	{
		FTACineAction A; A.Do = Do; A.Arg = Arg; A.Value = Value;
		TestEqual(*FString::Printf(TEXT("%s %s %.0f"), Do, Arg, Value), FTAShowcase::ValidateAction(A).IsEmpty(), bOk);
	};
	Check(TEXT("mapper_isolate"), TEXT(""), 7, true);
	Check(TEXT("mapper_isolate"), TEXT(""), -1, true);
	Check(TEXT("mapper_isolate"), TEXT(""), 12, false);
	Check(TEXT("mapper_orbit"), TEXT("8"), 170, true);
	Check(TEXT("mapper_orbit"), TEXT("8"), 5000, false);
	Check(TEXT("mapper_node"), TEXT(""), 0, true);
	Check(TEXT("mapper_node"), TEXT(""), -1, true);
	// the shipped hospital sample exists and showcase 2 uses it
	TestTrue(TEXT("the hospital IFC is bundled"), FPaths::FileExists(FPaths::ProjectContentDir() / TEXT("Data/Semantic/samples/KKH-Hospital-Twin.ifc")));
	FString Json;
	TestTrue(TEXT("showcase 2 loads"), FFileHelper::LoadFileToString(Json, *(FTAShowcase::GetShippedDir() / TEXT("showcase2_designer_mapper.json"))));
	TestTrue(TEXT("and imports the hospital"), Json.Contains(TEXT("KKH-Hospital-Twin.ifc")));
	return true;
}
