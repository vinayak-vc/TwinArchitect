#include "Misc/AutomationTest.h"
#include "Camera/TACameraPaths.h"
#include "Core/TAProjectSubsystem.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "UI/TACameraPathPanel.h"
#include "Serialization/JsonSerializer.h"

// BT-140: recorded camera paths: the pure core and the project round trip.

namespace TACameraPathTestsPrivate
{
	static FTACinePose Pose(double Lat, double Lon, float Dist = 800.f, float Heading = 30.f, float Pitch = -40.f)
	{
		FTACinePose P;
		P.Lat = Lat; P.Lon = Lon; P.DistanceM = Dist; P.HeadingDeg = Heading; P.PitchDeg = Pitch;
		return P;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTACameraPathCoreTest, "TwinArchitect.CameraPath.Core", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTACameraPathCoreTest::RunTest(const FString& Parameters)
{
	using namespace TACameraPathTestsPrivate;
	// Travel time suggestions.
	TestEqual(TEXT("no hop: 2 s"), FTACameraPaths::SuggestTravelSec(0.0), 2.f);
	TestTrue(TEXT("600 m: 3 s"), FMath::IsNearlyEqual(FTACameraPaths::SuggestTravelSec(600.0), 3.f, 0.001f));
	TestEqual(TEXT("a very long hop is capped at 12 s"), FTACameraPaths::SuggestTravelSec(1.0e7), 12.f);
	TestEqual(TEXT("a negative hop counts as none"), FTACameraPaths::SuggestTravelSec(-50.0), 2.f);
	TestEqual(TEXT("NaN counts as none"), FTACameraPaths::SuggestTravelSec(std::numeric_limits<double>::quiet_NaN()), 2.f);
	float Prev = 0.f;
	for (double Hop = 0.0; Hop <= 10000.0; Hop += 250.0) { const float T = FTACameraPaths::SuggestTravelSec(Hop); TestTrue(TEXT("longer hops never fly faster"), T >= Prev); Prev = T; }

	// Keys.
	const FTACameraPathKey First = FTACameraPaths::KeyFromPose(Pose(25.30, 51.52), nullptr);
	TestEqual(TEXT("the first key settles in 2 s"), First.TravelSec, 2.f);
	TestTrue(TEXT("and carries the pose"), First.Lat == 25.30 && First.Lon == 51.52 && First.DistanceM == 800.f && First.HeadingDeg == 30.f && First.PitchDeg == -40.f);
	const FTACinePose A = Pose(25.30, 51.52);
	const FTACameraPathKey Far = FTACameraPaths::KeyFromPose(Pose(25.36, 51.52), &A);
	TestTrue(TEXT("a hop of about 6.7 km takes longer than the first key"), Far.TravelSec > First.TravelSec && Far.TravelSec <= 12.f);

	// Sanitize.
	FTACameraPath Dirty;
	Dirty.Id = FGuid::NewGuid();
	Dirty.Name = TEXT("  Fly\tover   the\ncity  ") + FString::ChrN(80, TEXT('x'));
	FTACameraPathKey Good = First; Good.DistanceM = 9.f; Good.PitchDeg = -200.f; Good.HeadingDeg = 725.f; Good.TravelSec = 0.f; Good.HoldSec = 9999.f;
	FTACameraPathKey BadLat = First; BadLat.Lat = 95.0;
	FTACameraPathKey BadNan = First; BadNan.Lon = std::numeric_limits<double>::quiet_NaN();
	FTACameraPathKey BadFloat = First; BadFloat.DistanceM = std::numeric_limits<float>::quiet_NaN(); BadFloat.TravelSec = std::numeric_limits<float>::infinity();
	Dirty.Keys = { BadLat, Good, BadNan, BadFloat };
	FTACameraPath Clean;
	TestTrue(TEXT("a path with usable keys survives"), FTACameraPaths::Sanitize(Dirty, Clean));
	TestEqual(TEXT("the id is kept"), Clean.Id, Dirty.Id);
	TestEqual(TEXT("out-of-range and NaN positions are dropped, a NaN distance is repaired"), Clean.Keys.Num(), 2);
	TestTrue(TEXT("the name is cleaned and at most 40 characters"), Clean.Name.Len() <= FTACameraPaths::MaxNameChars && Clean.Name.StartsWith(TEXT("Fly over the city")) && !Clean.Name.Contains(TEXT("\t")) && !Clean.Name.Contains(TEXT("  ")));
	TestEqual(TEXT("distance is clamped up"), Clean.Keys[0].DistanceM, FTACineLimits::MinDistanceM);
	TestEqual(TEXT("pitch is clamped"), Clean.Keys[0].PitchDeg, -89.f);
	TestTrue(TEXT("heading wraps into one turn"), FMath::Abs(Clean.Keys[0].HeadingDeg) < 360.f);
	TestEqual(TEXT("travel is clamped up"), Clean.Keys[0].TravelSec, FTACineLimits::MinTravelSec);
	TestEqual(TEXT("hold is clamped down"), Clean.Keys[0].HoldSec, FTACineLimits::MaxHoldSec);
	TestTrue(TEXT("a NaN distance falls back to the default and an infinite travel to 4 s"), Clean.Keys[1].DistanceM == 1500.f && Clean.Keys[1].TravelSec == 4.f);
	FTACameraPath Empty; Empty.Name = TEXT("x");
	TestFalse(TEXT("no keys: no path"), FTACameraPaths::Sanitize(Empty, Clean));
	FTACameraPath AllBad; AllBad.Keys = { BadLat, BadNan };
	TestFalse(TEXT("only bad keys: no path"), FTACameraPaths::Sanitize(AllBad, Clean));
	FTACameraPath NoName; NoName.Keys = { First };
	TestTrue(TEXT("an empty name becomes Path"), FTACameraPaths::Sanitize(NoName, Clean) && Clean.Name == TEXT("Path"));
	FTACameraPath Huge; for (int32 I = 0; I < FTACameraPaths::MaxKeys + 40; ++I) { Huge.Keys.Add(First); }
	TestTrue(TEXT("too many keys are cut at the limit"), FTACameraPaths::Sanitize(Huge, Clean) && Clean.Keys.Num() == FTACameraPaths::MaxKeys);

	// Script and duration.
	FTACameraPath P; P.Name = TEXT("Tour");
	FTACameraPathKey K1 = First; K1.TravelSec = 2.f; K1.HoldSec = 1.f;
	FTACameraPathKey K2 = Far; K2.TravelSec = 5.f; K2.HoldSec = 2.f;
	P.Keys = { K1, K2 };
	TestTrue(TEXT("total = sum of travel and hold"), FMath::IsNearlyEqual(FTACameraPaths::TotalSec(P), 10.f, 0.001f));
	const FTACineScript Script = FTACameraPaths::ToScript(P);
	TestEqual(TEXT("one shot per key"), Script.Shots.Num(), 2);
	TestTrue(TEXT("named after the path and numbered"), Script.Shots[0].Name == TEXT("Tour 1") && Script.Shots[1].Name == TEXT("Tour 2"));
	TestTrue(TEXT("durations and pose carried"), Script.Shots[1].TravelSec == 5.f && Script.Shots[1].HoldSec == 2.f && Script.Shots[1].Lat == K2.Lat && Script.Shots[0].OrbitDeg == 0.f);
	TestFalse(TEXT("a path does not loop"), Script.bLoop);
	FTACineTimeline Timeline;
	Timeline.Build(Script, Pose(25.0, 51.0));
	TestTrue(TEXT("the director's timeline accepts it and lasts as long as the path"), !Timeline.IsEmpty() && FMath::IsNearlyEqual(Timeline.GetTotalSec(), FTACameraPaths::TotalSec(P), 0.01f));
	const FTACineEval End = Timeline.Evaluate(Timeline.GetTotalSec() + 1.f);
	TestTrue(TEXT("and ends on the last keyframe"), End.bFinished && FMath::IsNearlyEqual(End.Pose.Lat, K2.Lat, 1e-6));
	// The script survives the director's own file format.
	FTACineScript Parsed; FString Error;
	TestTrue(TEXT("round trip through the scene script JSON"), FTACineScripts::Parse(FTACineScripts::ToJson(Script), Parsed, Error) && Parsed.Shots.Num() == 2);
	TestEqual(TEXT("an empty path gives an empty script"), FTACameraPaths::ToScript(Empty).Shots.Num(), 0);
	TestEqual(TEXT("and no duration"), FTACameraPaths::TotalSec(Empty), 0.f);

	// Names.
	TArray<FTACameraPath> Existing;
	TestEqual(TEXT("first name"), FTACameraPaths::NextName(Existing), FString(TEXT("Path 1")));
	FTACameraPath N1; N1.Name = TEXT("Path 1"); FTACameraPath N3; N3.Name = TEXT("path 3");
	Existing = { N1, N3 };
	TestEqual(TEXT("the first free name (case-insensitive)"), FTACameraPaths::NextName(Existing), FString(TEXT("Path 2")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTACameraPathProjectTest, "TwinArchitect.CameraPath.Project", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTACameraPathProjectTest::RunTest(const FString& Parameters)
{
	using namespace TACameraPathTestsPrivate;
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	GI->Init();
	UTAProjectSubsystem* Proj = GI->GetSubsystem<UTAProjectSubsystem>();
	if (!TestNotNull(TEXT("project subsystem"), Proj)) { return false; }
	Proj->NewProject();
	TestEqual(TEXT("a new project has no paths"), Proj->GetProject().CameraPaths.Num(), 0);

	FTACameraPath P; P.Name = TEXT("Entrance");
	P.Keys = { FTACameraPaths::KeyFromPose(Pose(25.30, 51.52), nullptr), FTACameraPaths::KeyFromPose(Pose(25.31, 51.53, 600.f, 90.f, -25.f), nullptr) };
	TestTrue(TEXT("add"), Proj->UpsertCameraPath(P));
	TestEqual(TEXT("one path (an id was made)"), Proj->GetProject().CameraPaths.Num(), 1);
	const FGuid Id = Proj->GetProject().CameraPaths[0].Id;
	TestTrue(TEXT("with a valid id"), Id.IsValid());
	TestTrue(TEXT("the project is dirty"), Proj->IsDirty());

	// Replace by id keeps one path.
	FTACameraPath Renamed = Proj->GetProject().CameraPaths[0];
	Renamed.Name = TEXT("Entrance v2");
	TestTrue(TEXT("replace"), Proj->UpsertCameraPath(Renamed));
	TestTrue(TEXT("still one path, renamed"), Proj->GetProject().CameraPaths.Num() == 1 && Proj->GetProject().CameraPaths[0].Name == TEXT("Entrance v2"));
	// A bad path is refused and changes nothing.
	FTACameraPath Bad; Bad.Name = TEXT("bad");
	TestFalse(TEXT("a path without usable keys is refused"), Proj->UpsertCameraPath(Bad));
	TestEqual(TEXT("nothing changed"), Proj->GetProject().CameraPaths.Num(), 1);
	// The limit.
	for (int32 I = 1; I < FTACameraPaths::MaxPaths; ++I) { FTACameraPath X = P; X.Id.Invalidate(); X.Name = FString::Printf(TEXT("P%d"), I); TestTrue(TEXT("fill up to the limit"), Proj->UpsertCameraPath(X)); }
	FTACameraPath Over = P; Over.Id.Invalidate();
	TestFalse(TEXT("the limit holds"), Proj->UpsertCameraPath(Over));
	TestEqual(TEXT("exactly the limit of paths"), Proj->GetProject().CameraPaths.Num(), FTACameraPaths::MaxPaths);

	// Save and load as JSON: the paths come back; an older project without them loads with none.
	FString Json;
	TestTrue(TEXT("serialises"), UTAProjectSubsystem::SerializeProjectToJson(Proj->GetProject(), Json));
	FTAProjectData Back;
	TestTrue(TEXT("deserialises"), UTAProjectSubsystem::DeserializeProjectFromJson(Json, Back));
	TestEqual(TEXT("all paths came back"), Back.CameraPaths.Num(), FTACameraPaths::MaxPaths);
	const FTACameraPath* First = Back.CameraPaths.FindByPredicate([&Id](const FTACameraPath& C) { return C.Id == Id; });
	if (TestNotNull(TEXT("the path is found by id"), First))
	{
		TestTrue(TEXT("name and keys round trip"), First->Name == TEXT("Entrance v2") && First->Keys.Num() == 2);
		TestTrue(TEXT("the pose survives"), FMath::IsNearlyEqual(First->Keys[1].Lat, 25.31, 1e-9) && First->Keys[1].DistanceM == 600.f && First->Keys[1].HeadingDeg == 90.f && First->Keys[1].PitchDeg == -25.f);
	}
	// An older file (no CameraPaths field at all) still loads, with no paths.
	FTAProjectData Fresh;
	FString FreshJson;
	TestTrue(TEXT("a fresh project serialises"), UTAProjectSubsystem::SerializeProjectToJson(Fresh, FreshJson));
	TSharedPtr<FJsonObject> Obj;
	TestTrue(TEXT("and its JSON parses"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FreshJson), Obj) && Obj.IsValid());
	if (Obj.IsValid())
	{
		TestTrue(TEXT("the new field is written"), Obj->HasField(TEXT("CameraPaths")) || Obj->HasField(TEXT("cameraPaths")));
		Obj->RemoveField(TEXT("CameraPaths"));
		Obj->RemoveField(TEXT("cameraPaths"));
		FString OldJson;
		FJsonSerializer::Serialize(Obj.ToSharedRef(), TJsonWriterFactory<>::Create(&OldJson));
		FTAProjectData Old;
		Old.CameraPaths.Add(P);
		TestTrue(TEXT("an older file without the field loads"), UTAProjectSubsystem::DeserializeProjectFromJson(OldJson, Old));
		TestEqual(TEXT("and has no paths"), Old.CameraPaths.Num(), 0);
	}

	// Remove.
	TestTrue(TEXT("remove"), Proj->RemoveCameraPath(Id));
	TestFalse(TEXT("removing it again does nothing"), Proj->RemoveCameraPath(Id));
	TestEqual(TEXT("one fewer"), Proj->GetProject().CameraPaths.Num(), FTACameraPaths::MaxPaths - 1);
	GI->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTACameraPathPanelTest, "TwinArchitect.CameraPath.Panel", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTACameraPathPanelTest::RunTest(const FString& Parameters)
{
	using namespace TACameraPathTestsPrivate;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTACameraPathPanel* Panel = CreateWidget<UTACameraPathPanel>(World, UTACameraPathPanel::StaticClass());
	if (!TestNotNull(TEXT("panel"), Panel)) { return false; }
	Panel->SetContextWorld(World);
	TArray<FTACameraPath> Paths;
	Panel->PathsProvider = [&Paths]() { return Paths; };
	Panel->TakeWidget();
	TestFalse(TEXT("closed at first"), Panel->IsOpen());
	Panel->Open();
	TestTrue(TEXT("open"), Panel->IsOpen());
	TestEqual(TEXT("no paths, no rows (an explanation is shown)"), Panel->GetRowCount(), 0);
	FTACameraPath A; A.Id = FGuid::NewGuid(); A.Name = TEXT("Entrance"); A.Keys = { FTACameraPaths::KeyFromPose(Pose(25.3, 51.5), nullptr) };
	FTACameraPath B = A; B.Id = FGuid::NewGuid(); B.Name = TEXT("Rooftop");
	Paths = { A, B };
	Panel->SetRecordingId(B.Id);
	TestEqual(TEXT("one row per path"), Panel->GetRowCount(), 2);
	TestEqual(TEXT("the recording path is remembered"), Panel->GetRecordingId(), B.Id);
	Panel->Toggle();
	TestFalse(TEXT("Toggle closes"), Panel->IsOpen());
	Panel->Toggle();
	TestTrue(TEXT("and opens"), Panel->IsOpen());
	Panel->Close();
	return true;
}
