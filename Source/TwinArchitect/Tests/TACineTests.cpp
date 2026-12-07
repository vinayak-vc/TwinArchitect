#include "Misc/AutomationTest.h"
#include "Camera/TACameraDirector.h"
#include "Camera/TACineScript.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "UI/TACineOverlayWidget.h"

// BT-133: the cinematic camera director - script format and limits, the timeline maths, the tour, the director's state machine, the overlay.

namespace TACineTestsPrivate
{
	static FTACineScript TwoShots()
	{
		FTACineScript S;
		S.Name = TEXT("Two");
		FTACineShot A;
		A.Name = TEXT("A"); A.Lat = 25.30; A.Lon = 51.52; A.DistanceM = 1000.f; A.HeadingDeg = 10.f; A.PitchDeg = -30.f;
		A.TravelSec = 4.f; A.HoldSec = 2.f; A.OrbitDeg = 60.f; A.Caption = TEXT("First");
		FTACineShot B = A;
		B.Name = TEXT("B"); B.Lat = 25.31; B.Lon = 51.53; B.DistanceM = 500.f; B.HeadingDeg = 350.f; B.TravelSec = 3.f; B.HoldSec = 1.f; B.OrbitDeg = 0.f; B.Caption = TEXT("Second");
		S.Shots = { A, B };
		return S;
	}

	static const TCHAR* GoodJson =
		TEXT("{\"name\":\"Demo\",\"loop\":true,\"shots\":["
			 "{\"name\":\"One\",\"lat\":25.3,\"lon\":51.5,\"distanceM\":1200,\"headingDeg\":30,\"pitchDeg\":-35,\"travelSec\":5,\"holdSec\":3,\"orbitDeg\":45,\"caption\":\"Hello\"},"
			 "{\"lat\":25.31,\"lon\":51.52}]}");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTACineScriptParseTest, "TwinArchitect.Cine.ScriptParse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTACineScriptParseTest::RunTest(const FString& Parameters)
{
	using namespace TACineTestsPrivate;
	FTACineScript S;
	FString Error;
	TArray<FString> Warnings;
	if (!TestTrue(TEXT("a good script parses"), FTACineScripts::Parse(GoodJson, S, Error, &Warnings))) { AddError(Error); return false; }
	TestEqual(TEXT("name"), S.Name, FString(TEXT("Demo")));
	TestTrue(TEXT("loop"), S.bLoop);
	TestEqual(TEXT("2 shots"), S.Shots.Num(), 2);
	TestEqual(TEXT("caption"), S.Shots[0].Caption, FString(TEXT("Hello")));
	TestEqual(TEXT("distance"), S.Shots[0].DistanceM, 1200.f);
	TestEqual(TEXT("orbit"), S.Shots[0].OrbitDeg, 45.f);
	TestEqual(TEXT("defaults for a bare shot: travel"), S.Shots[1].TravelSec, 5.f);
	TestEqual(TEXT("defaults for a bare shot: hold"), S.Shots[1].HoldSec, 3.f);
	TestEqual(TEXT("no warnings"), Warnings.Num(), 0);

	// Round trip through ToJson.
	FTACineScript Again;
	TestTrue(TEXT("ToJson output parses"), FTACineScripts::Parse(FTACineScripts::ToJson(S), Again, Error));
	TestEqual(TEXT("round trip keeps the shots"), Again.Shots.Num(), 2);
	TestTrue(TEXT("round trip keeps the position"), FMath::IsNearlyEqual(Again.Shots[0].Lat, 25.3) && FMath::IsNearlyEqual(Again.Shots[0].Lon, 51.5));

	// Refusals.
	auto Refuses = [this](const TCHAR* What, const FString& Json, const TCHAR* Contains)
	{
		FTACineScript X;
		FString Err;
		TestFalse(*FString::Printf(TEXT("%s is refused"), What), FTACineScripts::Parse(Json, X, Err));
		TestTrue(*FString::Printf(TEXT("%s: error mentions '%s' (was '%s')"), What, Contains, *Err), Err.Contains(Contains));
	};
	Refuses(TEXT("garbage"), TEXT("not json"), TEXT("JSON"));
	Refuses(TEXT("no shots"), TEXT("{\"name\":\"x\"}"), TEXT("shots"));
	Refuses(TEXT("empty shots"), TEXT("{\"shots\":[]}"), TEXT("non-empty"));
	Refuses(TEXT("a shot without lat"), TEXT("{\"shots\":[{\"lon\":51}]}"), TEXT("lat"));
	Refuses(TEXT("a shot that is not an object"), TEXT("{\"shots\":[5]}"), TEXT("not an object"));
	Refuses(TEXT("an impossible location"), TEXT("{\"shots\":[{\"lat\":2914371,\"lon\":5734167}]}"), TEXT("valid location"));
	FString Many = TEXT("{\"shots\":[");
	for (int32 i = 0; i < 101; ++i) { Many += FString(i ? TEXT(",") : TEXT("")) + TEXT("{\"lat\":25,\"lon\":51}"); }
	Many += TEXT("]}");
	Refuses(TEXT("101 shots"), Many, TEXT("Too many"));
	Refuses(TEXT("a huge file"), FString::ChrN(FTACineLimits::MaxJsonChars + 1, TEXT(' ')), TEXT("too large"));

	// Clamps, with warnings.
	FTACineScript C;
	TArray<FString> W;
	TestTrue(TEXT("out-of-range values parse"), FTACineScripts::Parse(TEXT("{\"shots\":[{\"lat\":25,\"lon\":51,\"distanceM\":5,\"pitchDeg\":-200,\"travelSec\":0,\"holdSec\":9999,\"orbitDeg\":5000}]}"), C, Error, &W));
	TestEqual(TEXT("distance clamped up"), C.Shots[0].DistanceM, FTACineLimits::MinDistanceM);
	TestEqual(TEXT("pitch clamped"), C.Shots[0].PitchDeg, -89.f);
	TestEqual(TEXT("travel clamped up"), C.Shots[0].TravelSec, FTACineLimits::MinTravelSec);
	TestEqual(TEXT("hold clamped"), C.Shots[0].HoldSec, FTACineLimits::MaxHoldSec);
	TestEqual(TEXT("orbit clamped"), C.Shots[0].OrbitDeg, 720.f);
	TestTrue(TEXT("warnings recorded"), W.Num() >= 5);

	// Captions are cleaned and capped.
	FTACineScript D;
	FTACineScripts::Parse(FString::Printf(TEXT("{\"shots\":[{\"lat\":25,\"lon\":51,\"caption\":\"%s\"}]}"), *FString::ChrN(500, TEXT('x'))), D, Error);
	TestEqual(TEXT("caption capped"), D.Shots[0].Caption.Len(), FTACineLimits::MaxCaptionChars);

	// The shipped sample script is valid.
	FString Text;
	const FString Sample = UTACameraDirector::GetShippedDir() / TEXT("westbay_intro.json");
	if (TestTrue(TEXT("the sample script exists"), FFileHelper::LoadFileToString(Text, *Sample)))
	{
		FTACineScript Shipped;
		TestTrue(TEXT("the sample script parses"), FTACineScripts::Parse(Text, Shipped, Error));
		TestTrue(TEXT("the sample has several shots with captions"), Shipped.Shots.Num() >= 3 && !Shipped.Shots[0].Caption.IsEmpty());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTACineTimelineTest, "TwinArchitect.Cine.Timeline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTACineTimelineTest::RunTest(const FString& Parameters)
{
	using namespace TACineTestsPrivate;
	FTACinePose Start;
	Start.Lat = 25.20; Start.Lon = 51.40; Start.DistanceM = 3000.f; Start.HeadingDeg = 350.f; Start.PitchDeg = -45.f;
	FTACineTimeline T;
	T.Build(TwoShots(), Start);
	TestFalse(TEXT("not empty"), T.IsEmpty());
	TestTrue(TEXT("total = 4+2+3+1"), FMath::IsNearlyEqual(T.GetTotalSec(), 10.f));

	// t = 0: still at the start pose.
	FTACineEval E = T.Evaluate(0.f);
	TestTrue(TEXT("starts at the start pose"), FMath::IsNearlyEqual(E.Pose.Lat, Start.Lat) && FMath::IsNearlyEqual(E.Pose.DistanceM, Start.DistanceM, 0.5f));
	TestFalse(TEXT("travelling, not holding"), E.bHolding);
	TestEqual(TEXT("shot 0"), E.ShotIndex, 0);
	TestTrue(TEXT("no caption until the camera settles"), E.Caption.IsEmpty());

	// Mid-travel: between the two points, heading takes the SHORT way round (350 -> 10 passes through 0, not through 180).
	E = T.Evaluate(2.f);
	TestTrue(TEXT("mid-flight is between start and shot 1"), E.Pose.Lat > 25.20 && E.Pose.Lat < 25.30);
	TestTrue(TEXT("the heading goes the short way (350 -> 370 area)"), E.Pose.HeadingDeg > 350.f && E.Pose.HeadingDeg < 371.f);
	TestEqual(TEXT("caption shows in the second half of the travel"), T.Evaluate(3.f).Caption, FString(TEXT("First")));

	// Arc: a long hop (the first leg is ~12 km) rises mid-flight beyond both end distances.
	TestTrue(TEXT("a long hop arcs up (more than both ends)"), E.Pose.DistanceM > FMath::Max(Start.DistanceM, 1000.f));
	TestEqual(TEXT("short hops do not arc"), FTACineTimeline::ArcLiftM(500.0), 0.f);
	TestTrue(TEXT("long hops arc, capped at 20 km"), FTACineTimeline::ArcLiftM(10000.0) == 4000.f && FTACineTimeline::ArcLiftM(1.0e7) == 20000.f);

	// Arrived: the hold starts with the shot's own heading, then orbits by 60 degrees, eased.
	E = T.Evaluate(4.0f);
	TestTrue(TEXT("holding after the travel"), E.bHolding);
	TestTrue(TEXT("arrived at shot 0's place"), FMath::IsNearlyEqual(E.Pose.Lat, 25.30, 1e-6) && FMath::IsNearlyEqual(E.Pose.DistanceM, 1000.f, 0.01f));
	TestTrue(TEXT("hold starts at the shot heading"), FMath::IsNearlyEqual(E.Pose.HeadingDeg, 10.f, 0.01f));
	TestTrue(TEXT("half way through the hold = half the orbit (eased)"), FMath::IsNearlyEqual(T.Evaluate(5.f).Pose.HeadingDeg, 40.f, 0.01f));
	E = T.Evaluate(5.999f);
	TestTrue(TEXT("hold ends at the full orbit"), FMath::IsNearlyEqual(E.Pose.HeadingDeg, 70.f, 0.5f));

	// The next shot flies from where the orbit ended (no jump).
	E = T.Evaluate(6.0f);
	TestTrue(TEXT("shot 1 starts from the end of shot 0's orbit"), FMath::IsNearlyEqual(E.Pose.HeadingDeg, 70.f, 0.5f) && E.ShotIndex == 1);

	// End.
	E = T.Evaluate(10.f);
	TestTrue(TEXT("finished"), E.bFinished && E.Progress == 1.f);
	TestEqual(TEXT("last shot caption"), E.Caption, FString(TEXT("Second")));
	TestTrue(TEXT("ends at shot 1's place"), FMath::IsNearlyEqual(E.Pose.Lat, 25.31, 1e-6));
	TestTrue(TEXT("past the end stays at the end pose"), FMath::IsNearlyEqual(T.Evaluate(99.f).Pose.Lon, 51.53, 1e-6));
	TestTrue(TEXT("negative time = the start"), FMath::IsNearlyEqual(T.Evaluate(-5.f).Pose.Lat, Start.Lat));

	// Progress is monotonic and the camera never jumps between frames (fixed-step sweep).
	FTACineEval Prev = T.Evaluate(0.f);
	float MaxJumpM = 0.f;
	float LastProgress = 0.f;
	bool bMonotonic = true;
	for (float Time = 0.02f; Time <= 10.f; Time += 0.02f)
	{
		const FTACineEval Cur = T.Evaluate(Time);
		MaxJumpM = FMath::Max(MaxJumpM, static_cast<float>(FTACineTimeline::MetresBetween(Prev.Pose.Lat, Prev.Pose.Lon, Cur.Pose.Lat, Cur.Pose.Lon)));
		bMonotonic &= Cur.Progress >= LastProgress;
		LastProgress = Cur.Progress;
		Prev = Cur;
	}
	TestTrue(TEXT("progress never goes back"), bMonotonic);
	TestTrue(*FString::Printf(TEXT("no teleport between frames (max %.0f m per 20 ms)"), MaxJumpM), MaxJumpM < 600.f);

	// Easing.
	TestEqual(TEXT("ease 0"), FTACineTimeline::Ease(0.f), 0.f);
	TestEqual(TEXT("ease 1"), FTACineTimeline::Ease(1.f), 1.f);
	TestTrue(TEXT("ease is slow at the start and symmetric"), FTACineTimeline::Ease(0.1f) < 0.1f && FMath::IsNearlyEqual(FTACineTimeline::Ease(0.5f), 0.5f));
	TestEqual(TEXT("an empty script is empty"), []() { FTACineTimeline X; X.Build(FTACineScript(), FTACinePose()); return X.IsEmpty() && X.Evaluate(1.f).bFinished; }(), true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTACineTourTest, "TwinArchitect.Cine.Tour",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTACineTourTest::RunTest(const FString& Parameters)
{
	const FTAGeoPoint Overview{ 25.30, 51.52, 0.0 };
	TArray<FTACineTourStop> Stops;
	for (int32 i = 0; i < 20; ++i)
	{
		FTACineTourStop Stop;
		Stop.Name = FString::Printf(TEXT("Thing %d"), i);
		Stop.Point = FTAGeoPoint{ 25.30 + i * 0.001, 51.52, 0.0 };
		Stop.RadiusM = i == 0 ? 400.f : 25.f;
		Stops.Add(Stop);
	}
	Stops.Add(FTACineTourStop{ TEXT("Broken"), FTAGeoPoint{ 5000.0, 5000.0, 0.0 }, 10.f });
	const FTACineScript Tour = FTACineScripts::MakeTour(Overview, Stops, true);
	TestTrue(TEXT("looping"), Tour.bLoop);
	TestEqual(TEXT("overview + 12 stops + overview"), Tour.Shots.Num(), 14);
	TestEqual(TEXT("starts with the overview"), Tour.Shots[0].Name, FString(TEXT("Overview")));
	TestEqual(TEXT("ends with the overview"), Tour.Shots.Last().Name, FString(TEXT("Overview")));
	TestEqual(TEXT("each stop is captioned with its name"), Tour.Shots[2].Caption, FString(TEXT("Thing 1")));
	TestEqual(TEXT("a big thing is filmed from further away (capped at 3 km)"), Tour.Shots[1].DistanceM, 1280.f);
	TestEqual(TEXT("a small thing from close (60 m minimum)"), Tour.Shots[2].DistanceM, 80.f);
	TestTrue(TEXT("the orbit alternates"), Tour.Shots[1].OrbitDeg > 0.f && Tour.Shots[2].OrbitDeg < 0.f);
	TestTrue(TEXT("every shot is valid for the timeline"), [&Tour]() { for (const FTACineShot& S : Tour.Shots) { if (S.TravelSec < FTACineLimits::MinTravelSec || S.DistanceM < FTACineLimits::MinDistanceM) { return false; } } return true; }());
	TestEqual(TEXT("an invalid location is skipped"), FTACineScripts::MakeTour(Overview, { FTACineTourStop{ TEXT("Broken"), FTAGeoPoint{ 5000.0, 5000.0, 0.0 }, 10.f } }, false).Shots.Num(), 2);
	TestEqual(TEXT("no stops = overview and back"), FTACineScripts::MakeTour(Overview, {}, false).Shots.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTACineDirectorTest, "TwinArchitect.Cine.Director",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTACineDirectorTest::RunTest(const FString& Parameters)
{
	using namespace TACineTestsPrivate;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTACameraDirector* Director = World ? World->GetSubsystem<UTACameraDirector>() : nullptr;
	if (!TestNotNull(TEXT("director"), Director)) { return false; }

	TArray<FTACinePose> Poses;
	Director->SetPoseSinkForTest([&Poses](const FTACinePose& P) { Poses.Add(P); });
	FString Error;
	TestFalse(TEXT("an empty script is refused"), Director->PlayScript(FTACineScript(), &Error));
	TestTrue(TEXT("with a reason"), !Error.IsEmpty());
	TestFalse(TEXT("nothing plays"), Director->IsPlaying());
	TestFalse(TEXT("a name with folders is refused"), Director->PlayFile(TEXT("../secret"), &Error));
	TestFalse(TEXT("an unknown name is refused"), Director->PlayFile(TEXT("no_such_script"), &Error));

	if (!TestTrue(TEXT("a script plays"), Director->PlayScript(TwoShots(), &Error))) { AddError(Error); return false; }
	TestTrue(TEXT("playing"), Director->IsPlaying() && !Director->IsPaused());
	TestTrue(TEXT("tickable only while playing"), Director->IsTickable());

	// Step 1 s at a time: poses are sent, the shot index follows.
	Director->Tick(1.f);
	TestEqual(TEXT("a pose per tick"), Poses.Num(), 1);
	TestEqual(TEXT("time advances"), Director->GetTimeSec(), 1.f);
	Director->Tick(4.f); // t = 5: in shot 0's hold
	TestEqual(TEXT("shot 0"), Director->GetShotIndex(), 0);
	Director->Tick(2.f); // t = 7: in shot 1's travel
	TestEqual(TEXT("shot 1"), Director->GetShotIndex(), 1);

	// Pause holds the camera; speed scales time.
	const int32 PosesBefore = Poses.Num();
	Director->Pause();
	Director->Tick(1.f);
	TestEqual(TEXT("paused: no new pose"), Poses.Num(), PosesBefore);
	TestEqual(TEXT("paused: time frozen"), Director->GetTimeSec(), 7.f);
	Director->TogglePause();
	Director->SetSpeed(2.f);
	Director->Tick(0.5f);
	TestEqual(TEXT("double speed: 0.5 s of real time = 1 s of script"), Director->GetTimeSec(), 8.f);
	Director->SetSpeed(100.f);
	TestEqual(TEXT("speed is capped at 4x"), Director->GetSpeed(), 4.f);

	// Finish: the director stops itself (not looping).
	Director->SetSpeed(1.f);
	Director->Tick(5.f);
	TestFalse(TEXT("a finished script stops"), Director->IsPlaying());
	TestFalse(TEXT("and is no longer ticking"), Director->IsTickable());
	TestTrue(TEXT("the last pose is the end pose"), FMath::IsNearlyEqual(Poses.Last().Lat, 25.31, 1e-6));

	// Loop: after the end it starts again from where it was (no stop, no jump).
	FTACineScript Loop = TwoShots();
	Loop.bLoop = true;
	Poses.Reset();
	TestTrue(TEXT("a looping script plays"), Director->PlayScript(Loop, &Error));
	Director->Tick(11.f); // past the end of the 10 s script
	TestTrue(TEXT("still playing after the end"), Director->IsPlaying());
	TestTrue(TEXT("the loop restarted"), Director->GetTimeSec() < 1.f);
	Director->Stop();
	TestFalse(TEXT("Stop ends it"), Director->IsPlaying());

	// Marks need a map: without one nothing is written and nothing crashes.
	TestTrue(TEXT("the shipped folder is under Content/Data/Showcase"), UTACameraDirector::GetShippedDir().EndsWith(TEXT("Data/Showcase")));
	TestTrue(TEXT("the sample script is listed"), UTACameraDirector::ListScripts().Contains(TEXT("westbay_intro")));
	Director->SetPoseSinkForTest(nullptr);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTACineOverlayTest, "TwinArchitect.Cine.Overlay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTACineOverlayTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("moves toward the target"), UTACineOverlayWidget::StepToward(0.f, 1.f, 0.3f, 0.6f), 0.5f);
	TestEqual(TEXT("never overshoots"), UTACineOverlayWidget::StepToward(0.9f, 1.f, 1.f, 0.6f), 1.f);
	TestEqual(TEXT("and back down"), UTACineOverlayWidget::StepToward(1.f, 0.f, 0.3f, 0.6f), 0.5f);
	TestEqual(TEXT("zero duration jumps"), UTACineOverlayWidget::StepToward(0.f, 1.f, 0.01f, 0.f), 1.f);

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTACineOverlayWidget* Overlay = CreateWidget<UTACineOverlayWidget>(World, UTACineOverlayWidget::StaticClass());
	if (!TestNotNull(TEXT("overlay"), Overlay)) { return false; }
	TSharedPtr<SWidget> Slate = Overlay->TakeWidget();
	TestEqual(TEXT("bars start closed"), Overlay->GetBarFraction(), 0.f);
	Overlay->SetActive(true);
	Overlay->SetCaption(TEXT("West Bay"));
	Overlay->Advance(0.3f, 1080.f);
	TestTrue(TEXT("bars are sliding in"), Overlay->GetBarFraction() > 0.4f && Overlay->GetBarFraction() < 0.6f);
	Overlay->Advance(1.f, 1080.f);
	TestEqual(TEXT("bars fully in"), Overlay->GetBarFraction(), 1.f);
	TestEqual(TEXT("caption text"), Overlay->GetCaption(), FString(TEXT("West Bay")));
	TestEqual(TEXT("caption fully visible"), Overlay->GetCaptionAlpha(), 1.f);
	Overlay->SetCaption(FString());
	Overlay->Advance(1.f, 1080.f);
	TestEqual(TEXT("an empty caption fades out"), Overlay->GetCaptionAlpha(), 0.f);
	Overlay->SetActive(false);
	Overlay->Advance(1.f, 1080.f);
	TestEqual(TEXT("bars slide out when not active"), Overlay->GetBarFraction(), 0.f);
	Overlay->ReleaseSlateResources(true);
	Slate.Reset();
	return true;
}
