#include "Misc/AutomationTest.h"
#include "Async/TaskGraphInterfaces.h"
#include "Building/TAFloorPlanOverlay.h"
#include "Components/DynamicMeshComponent.h"
#include "Core/TAProjectCatalog.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Geo/TACityLayersActor.h"
#include "Geo/TAGeoSubsystem.h"
#include "Geo/TARoadsImport.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/TATestIsolation.h"
#include "UI/TAFilePicker.h"

namespace TARoadsTestUtil
{
	constexpr double Lat0 = 25.3060;
	constexpr double Lon0 = 51.5216;

	/** FeatureCollection of LineCount lines with PointsPerLine points each, near the default location. */
	FString MakeRoadsJson(int32 LineCount, int32 PointsPerLine)
	{
		FString Json;
		Json.Reserve(LineCount * PointsPerLine * 28 + 64);
		Json += TEXT("{\"type\":\"FeatureCollection\",\"features\":[");
		for (int32 L = 0; L < LineCount; ++L)
		{
			if (L > 0) { Json += TEXT(","); }
			Json += TEXT("{\"type\":\"Feature\",\"properties\":{\"name\":\"road\"},\"geometry\":{\"type\":\"LineString\",\"coordinates\":[");
			for (int32 P = 0; P < PointsPerLine; ++P)
			{
				if (P > 0) { Json += TEXT(","); }
				const double Lon = Lon0 - 0.02 + (L % 100) * 0.0004 + P * 0.00005;
				const double Lat = Lat0 - 0.02 + (L / 100) * 0.0008 + P * 0.00005;
				Json += FString::Printf(TEXT("[%.6f,%.6f]"), Lon, Lat);
			}
			Json += TEXT("]}}");
		}
		Json += TEXT("]}");
		return Json;
	}

	FVector FakeGeoToWorld(const FTAGeoPoint& P)
	{
		return FVector((P.Lon - Lon0) * 111320.0 * FMath::Cos(FMath::DegreesToRadians(Lat0)) * 100.0, -(P.Lat - Lat0) * 110540.0 * 100.0, 0.0);
	}

	/** Runs the game-thread task queue until Done() or the timeout. The async import answers through AsyncTask(GameThread). */
	bool WaitFor(TFunctionRef<bool()> Done, double TimeoutSec = 15.0)
	{
		const double End = FPlatformTime::Seconds() + TimeoutSec;
		while (!Done())
		{
			if (FPlatformTime::Seconds() > End) { return false; }
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			FPlatformProcess::Sleep(0.005f);
		}
		return true;
	}

	FString MakeTempDir(const TCHAR* Tag)
	{
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("Tests") / FString::Printf(TEXT("%s_%s"), Tag, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		IFileManager::Get().MakeDirectory(*Dir, true);
		return Dir;
	}

	bool ParseOk(const FString& Json, FTARoadsImportResult& Out) { return FTARoadsImport::Parse(Json, Out); }
}

// BT-47: LineString / MultiLineString / Feature / GeometryCollection are read; everything else is skipped and counted;
// properties are never read; altitude is ignored; GeoJSON order is [lon, lat].
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTARoadsParseShapesTest,
	"TwinArchitect.Roads.ParseShapes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTARoadsParseShapesTest::RunTest(const FString& Parameters)
{
	using namespace TARoadsTestUtil;
	const FString Json = TEXT(R"JSON({
	  "type": "FeatureCollection",
	  "features": [
	    {"type":"Feature","properties":{"name":"<script>alert(1)</script>","cmd":"$(calc.exe)","__proto__":{"x":1}},
	     "geometry":{"type":"LineString","coordinates":[[51.5,25.3,100],[51.51,25.31],[51.52,25.32]]}},
	    {"type":"Feature","properties":{},"geometry":{"type":"MultiLineString","coordinates":[[[51.5,25.3],[51.6,25.4]],[[51.7,25.5]]]}},
	    {"type":"Feature","properties":{},"geometry":{"type":"Point","coordinates":[51.5,25.3]}},
	    {"type":"Feature","properties":{},"geometry":{"type":"Polygon","coordinates":[[[0,0],[1,0],[1,1],[0,0]]]}},
	    {"type":"Feature","properties":{},"geometry":null},
	    {"type":"Feature","properties":{},"geometry":{"type":"GeometryCollection","geometries":[
	        {"type":"LineString","coordinates":[[51.1,25.1],[51.2,25.2]]},{"type":"Point","coordinates":[1,2]}]}},
	    42, "not a feature"
	  ]})JSON");

	FTARoadsImportResult R;
	TestTrue(TEXT("parses"), ParseOk(Json, R));
	TestEqual(TEXT("3 road lines (LineString, 1 valid MultiLineString member, 1 inside the collection)"), R.Lines.Num(), 3);
	TestEqual(TEXT("7 points kept"), R.VertexCount, 7);
	TestEqual(TEXT("skipped shapes: Point, Polygon, null geometry, Point in collection, 2 non-objects"), R.SkippedShapes, 6);
	TestEqual(TEXT("a MultiLineString member with one point is a skipped line"), R.SkippedLines, 1);
	TestFalse(TEXT("not truncated"), R.bTruncated);
	TestTrue(TEXT("warnings reported"), R.HasWarnings());
	if (R.Lines.Num() > 0 && R.Lines[0].Points.Num() == 3)
	{
		TestTrue(TEXT("[lon, lat] order: lat is the second number"), FMath::IsNearlyEqual(R.Lines[0].Points[0].Lat, 25.3) && FMath::IsNearlyEqual(R.Lines[0].Points[0].Lon, 51.5));
		TestEqual(TEXT("altitude in the file is ignored"), R.Lines[0].Points[0].Alt, 0.0);
		TestEqual(TEXT("lines are LineStrings"), R.Lines[0].GeometryType, FString(TEXT("LineString")));
	}
	const FString Summary = FTARoadsImport::Summarize(R);
	TestTrue(TEXT("summary counts lines and points"), Summary.StartsWith(TEXT("Uploaded roads: 3 lines, 7 points")));
	TestTrue(TEXT("summary says how many shapes were skipped"), Summary.Contains(TEXT("skipped 6 other shapes (not roads)")));
	TestFalse(TEXT("no property text ever reaches the message"), Summary.Contains(TEXT("script")) || Summary.Contains(TEXT("calc")));

	// A single Feature and a bare geometry are accepted too.
	FTARoadsImportResult One;
	TestTrue(TEXT("single Feature"), ParseOk(TEXT(R"({"type":"Feature","geometry":{"type":"LineString","coordinates":[[1,2],[3,4]]}})"), One));
	TestEqual(TEXT("single Feature: 1 line"), One.Lines.Num(), 1);
	FTARoadsImportResult Bare;
	TestTrue(TEXT("bare LineString"), ParseOk(TEXT(R"({"type":"LineString","coordinates":[[1,2],[3,4],[5,6]]})"), Bare));
	TestEqual(TEXT("bare LineString: 3 points"), Bare.VertexCount, 3);
	FTARoadsImportResult Multi;
	TestTrue(TEXT("bare MultiLineString"), ParseOk(TEXT(R"({"type":"MultiLineString","coordinates":[[[1,2],[3,4]],[[5,6],[7,8]]]})"), Multi));
	TestEqual(TEXT("bare MultiLineString: 2 lines"), Multi.Lines.Num(), 2);

	// Summary of a clean file has no warnings.
	FTARoadsImportResult Clean;
	TestTrue(TEXT("clean file"), ParseOk(MakeRoadsJson(3, 4), Clean));
	TestFalse(TEXT("clean file: no warnings"), Clean.HasWarnings());
	TestEqual(TEXT("clean file summary"), FTARoadsImport::Summarize(Clean), FString(TEXT("Uploaded roads: 3 lines, 12 points")));
	return true;
}

// BT-47: only WGS84 lon/lat is accepted; any other coordinate system is refused with a clear message.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTARoadsCrsTest,
	"TwinArchitect.Roads.Crs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTARoadsCrsTest::RunTest(const FString& Parameters)
{
	auto WithCrs = [](const FString& CrsJson)
	{
		return FString::Printf(TEXT("{\"type\":\"FeatureCollection\",%s\"features\":[{\"type\":\"Feature\",\"geometry\":{\"type\":\"LineString\",\"coordinates\":[[1,2],[3,4]]}}]}"), *CrsJson);
	};
	auto Named = [&](const FString& Name) { return WithCrs(FString::Printf(TEXT("\"crs\":{\"type\":\"name\",\"properties\":{\"name\":\"%s\"}},"), *Name)); };

	for (const TCHAR* Good : { TEXT("EPSG:4326"), TEXT("urn:ogc:def:crs:EPSG::4326"), TEXT("urn:ogc:def:crs:OGC:1.3:CRS84"), TEXT("urn:ogc:def:crs:OGC::CRS84"), TEXT("epsg:4326") })
	{
		FTARoadsImportResult R;
		TestTrue(*FString::Printf(TEXT("%s accepted"), Good), FTARoadsImport::Parse(Named(Good), R));
	}
	FTARoadsImportResult NoCrs;
	TestTrue(TEXT("no crs member: WGS84 by GeoJSON rule"), FTARoadsImport::Parse(WithCrs(FString()), NoCrs));
	FTARoadsImportResult NullCrs;
	TestTrue(TEXT("crs: null is the same as none"), FTARoadsImport::Parse(WithCrs(TEXT("\"crs\":null,")), NullCrs));

	for (const TCHAR* Bad : { TEXT("EPSG:3857"), TEXT("urn:ogc:def:crs:EPSG::32639"), TEXT("EPSG:2154") })
	{
		FTARoadsImportResult R;
		TestFalse(*FString::Printf(TEXT("%s refused"), Bad), FTARoadsImport::Parse(Named(Bad), R));
		TestTrue(TEXT("message names WGS84 and EPSG:4326"), R.Error.Contains(TEXT("WGS84")) && R.Error.Contains(TEXT("EPSG:4326")));
		TestTrue(TEXT("message shows the file's system"), R.Error.Contains(Bad));
		TestEqual(TEXT("nothing is imported"), R.Lines.Num(), 0);
	}
	FTARoadsImportResult NoName;
	TestFalse(TEXT("a crs without a readable name is refused, not guessed"), FTARoadsImport::Parse(WithCrs(TEXT("\"crs\":{\"type\":\"name\",\"properties\":{}},")), NoName));

	// A hostile CRS name is shown as plain, short, printable text.
	const FString Nasty = TEXT("EPSG:3857") + FString::ChrN(200, TEXT('x')) + TEXT("\\u0007\\u001b[31m<b>");
	FTARoadsImportResult Hostile;
	TestFalse(TEXT("hostile crs refused"), FTARoadsImport::Parse(Named(Nasty), Hostile));
	bool bPrintable = true;
	for (const TCHAR C : Hostile.Error) { bPrintable &= (C >= 0x20 && C < 0x7F); }
	TestTrue(TEXT("the message is printable ASCII"), bPrintable);
	TestTrue(TEXT("the file's text is cut to a short snippet"), Hostile.Error.Len() < 200);
	return true;
}

// BT-47: coordinates are validated one by one: finite, lat -90..90, lon -180..180, numbers only.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTARoadsValidationTest,
	"TwinArchitect.Roads.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTARoadsValidationTest::RunTest(const FString& Parameters)
{
	auto Line = [](const FString& Coordinates)
	{
		return FString::Printf(TEXT("{\"type\":\"FeatureCollection\",\"features\":[{\"type\":\"Feature\",\"geometry\":{\"type\":\"LineString\",\"coordinates\":%s}}]}"), *Coordinates);
	};

	// Bad vertices are dropped, the rest of the line survives.
	FTARoadsImportResult R;
	TestTrue(TEXT("mixed line parses"), FTARoadsImport::Parse(Line(TEXT("[[10,20],[10,91],[181,20],[-180.5,0],[11,21],[12,90],[13,-90],[\"a\",\"b\"],[null,1],[true,false],[5],[30,40]]")), R));
	TestEqual(TEXT("kept: (10,20) (11,21) (12,90) (13,-90) (30,40) - 90 degrees exactly is valid"), R.VertexCount, 5);
	TestEqual(TEXT("dropped: lat 91, lon 181, lon -180.5, strings, nulls, booleans, short array"), R.DroppedVertices, 7);

	// 1e999 is a valid JSON number that overflows to infinity: not finite, so dropped.
	FTARoadsImportResult Inf;
	TestTrue(TEXT("overflowing number line parses"), FTARoadsImport::Parse(Line(TEXT("[[1,2],[1e999,3],[4,5]]")), Inf));
	TestEqual(TEXT("infinity is dropped"), Inf.DroppedVertices, 1);
	TestEqual(TEXT("the other two stay"), Inf.VertexCount, 2);

	// A line left with fewer than two valid points is skipped, and its points do not count.
	FTARoadsImportResult Short;
	TestFalse(TEXT("only one valid point: no road lines"), FTARoadsImport::Parse(Line(TEXT("[[1,2],[500,2]]")), Short));
	TestEqual(TEXT("skipped line counted"), Short.SkippedLines, 1);
	TestEqual(TEXT("its point is not counted"), Short.VertexCount, 0);
	TestTrue(TEXT("clear message"), Short.Error.StartsWith(TEXT("No road lines found")));

	// Coordinates that are not an array of arrays.
	FTARoadsImportResult Weird;
	TestFalse(TEXT("coordinates of the wrong shape: nothing to import, no crash"), FTARoadsImport::Parse(Line(TEXT("[1,2,3,4]")), Weird));
	FTARoadsImportResult Obj;
	TestFalse(TEXT("coordinates as an object: no crash"), FTARoadsImport::Parse(Line(TEXT("{\"a\":1}")), Obj));
	return true;
}

// BT-47: 200,000 points maximum: the extra points are not read and the import says so.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTARoadsVertexCapTest,
	"TwinArchitect.Roads.VertexCap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTARoadsVertexCapTest::RunTest(const FString& Parameters)
{
	using namespace TARoadsTestUtil;
	TestEqual(TEXT("cap is 200k"), FTARoadsImport::MaxVertices, 200000);
	TestEqual(TEXT("file cap is 50 MB"), FTARoadsImport::MaxFileBytes, 50LL * 1024 * 1024);

	FTARoadsImportResult Over;
	TestTrue(TEXT("250k points parse (truncated)"), ParseOk(MakeRoadsJson(250, 1000), Over));
	TestEqual(TEXT("exactly 200,000 points kept"), Over.VertexCount, FTARoadsImport::MaxVertices);
	TestEqual(TEXT("200 whole lines"), Over.Lines.Num(), 200);
	TestTrue(TEXT("truncated flag"), Over.bTruncated);
	TestTrue(TEXT("the message says it was truncated"), FTARoadsImport::Summarize(Over).Contains(TEXT("truncated at")));

	// A line cut part-way keeps its first points.
	FTARoadsImportResult Cut;
	TestTrue(TEXT("one long line parses"), ParseOk(MakeRoadsJson(1, 200010), Cut));
	TestEqual(TEXT("one line"), Cut.Lines.Num(), 1);
	TestEqual(TEXT("cut at the cap"), Cut.VertexCount, FTARoadsImport::MaxVertices);
	TestTrue(TEXT("truncated"), Cut.bTruncated);

	// Exactly at the cap is not "truncated".
	FTARoadsImportResult Exact;
	TestTrue(TEXT("exactly 200k parses"), ParseOk(MakeRoadsJson(200, 1000), Exact));
	TestEqual(TEXT("all points kept"), Exact.VertexCount, 200000);
	TestFalse(TEXT("not truncated at exactly the cap"), Exact.bTruncated);
	return true;
}

// BT-47: a malformed file gives an error and imports nothing, and never crashes.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTARoadsMalformedTest,
	"TwinArchitect.Roads.Malformed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTARoadsMalformedTest::RunTest(const FString& Parameters)
{
	using namespace TARoadsTestUtil;
	const FString Good = MakeRoadsJson(4, 5);
	const FString Cases[] = {
		TEXT(""), TEXT("   \n\t "), TEXT("{not json"), TEXT("[]"), TEXT("null"), TEXT("42"), TEXT("\"text\""),
		TEXT("{\"type\":\"FeatureCollection\"}"),
		TEXT("{\"type\":\"FeatureCollection\",\"features\":5}"),
		TEXT("{\"type\":\"FeatureCollection\",\"features\":[]}"),
		TEXT("{\"type\":\"Topology\",\"objects\":{}}"),
		TEXT("{\"features\":[]}"),
		TEXT("{\"type\":\"FeatureCollection\",\"features\":[{\"type\":\"Feature\",\"geometry\":{\"type\":\"Polygon\",\"coordinates\":[]}}]}"),
		Good.Left(Good.Len() / 2),                         // cut off half way
		Good.Left(Good.Len() - 1),                         // missing the last brace
		Good + TEXT("garbage"),                             // trailing junk after the document
		FString::ChrN(100000, TEXT('[')),                   // hostile nesting
		FString::ChrN(100000, TEXT('{')),
		TEXT("{\"a\":") + FString::ChrN(5000, TEXT('[')) + FString::ChrN(5000, TEXT(']')) + TEXT("}"),
		FString(TEXT("\xFEFF")) + TEXT("{broken"),          // BOM then garbage
	};
	int32 Index = 0;
	for (const FString& Case : Cases)
	{
		FTARoadsImportResult R;
		const bool bOk = FTARoadsImport::Parse(Case, R);
		TestFalse(*FString::Printf(TEXT("case %d is refused"), Index), bOk);
		TestFalse(*FString::Printf(TEXT("case %d has a message"), Index), R.Error.IsEmpty());
		TestEqual(*FString::Printf(TEXT("case %d imports nothing"), Index), R.Lines.Num(), 0);
		++Index;
	}

	FTARoadsImportResult Deep;
	FTARoadsImport::Parse(FString::ChrN(100000, TEXT('[')), Deep);
	TestTrue(TEXT("deep nesting is named as such"), Deep.Error.Contains(TEXT("nested")));

	// Brackets inside strings do not count as nesting.
	FTARoadsImportResult Strings;
	const FString InString = TEXT("{\"type\":\"Feature\",\"properties\":{\"note\":\"") + FString::ChrN(500, TEXT('[')) + TEXT("\"},\"geometry\":{\"type\":\"LineString\",\"coordinates\":[[1,2],[3,4]]}}");
	TestTrue(TEXT("brackets inside a string are just text"), ParseOk(InString, Strings));
	return true;
}

// BT-47: the file itself: extension, size, content; the async import answers once on the game thread.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTARoadsFileTest,
	"TwinArchitect.Roads.Files",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTARoadsFileTest::RunTest(const FString& Parameters)
{
	using namespace TARoadsTestUtil;
	const FString Dir = MakeTempDir(TEXT("RoadsFiles"));

	FTARoadsImportResult R;
	TestFalse(TEXT("missing file"), FTARoadsImport::LoadAndParseFile(Dir / TEXT("nope.geojson"), R));
	TestTrue(TEXT("missing file message"), R.Error.Contains(TEXT("could not be found")));

	FFileHelper::SaveStringToFile(MakeRoadsJson(2, 3), *(Dir / TEXT("roads.txt")));
	TestFalse(TEXT("wrong extension"), FTARoadsImport::LoadAndParseFile(Dir / TEXT("roads.txt"), R));
	TestTrue(TEXT("extension message"), R.Error.Contains(TEXT(".geojson")));

	IFileManager::Get().CreateFileWriter(*(Dir / TEXT("empty.geojson")))->Close(); // exactly 0 bytes
	TestFalse(TEXT("empty file"), FTARoadsImport::LoadAndParseFile(Dir / TEXT("empty.geojson"), R));
	TestTrue(TEXT("empty message"), R.Error.Contains(TEXT("empty")));

	FFileHelper::SaveStringToFile(MakeRoadsJson(10, 4), *(Dir / TEXT("ok.geojson")));
	TestTrue(TEXT(".geojson loads"), FTARoadsImport::LoadAndParseFile(Dir / TEXT("ok.geojson"), R));
	TestEqual(TEXT("10 lines"), R.Lines.Num(), 10);
	FFileHelper::SaveStringToFile(MakeRoadsJson(2, 3), *(Dir / TEXT("UPPER.JSON")));
	TestTrue(TEXT(".JSON (any case) loads"), FTARoadsImport::LoadAndParseFile(Dir / TEXT("UPPER.JSON"), R));

	// 51 MB of zero bytes: refused on size alone, before anything is read into memory.
	{
		const FString Big = Dir / TEXT("big.geojson");
		TUniquePtr<FArchive> Ar(IFileManager::Get().CreateFileWriter(*Big));
		TArray<uint8> Chunk;
		Chunk.SetNumZeroed(1024 * 1024);
		for (int32 i = 0; i < 51; ++i) { Ar->Serialize(Chunk.GetData(), Chunk.Num()); }
		Ar.Reset();
		TestFalse(TEXT("over 50 MB refused"), FTARoadsImport::LoadAndParseFile(Big, R));
		TestTrue(TEXT("size message names the limit"), R.Error.Contains(TEXT("too large")) && R.Error.Contains(TEXT("50")));
	}

	// Async: callback on the game thread, once, with the same result.
	int32 Calls = 0;
	FTARoadsImportResult Async;
	FTARoadsImport::ImportAsync(Dir / TEXT("ok.geojson"), [&](FTARoadsImportResult Result) { ++Calls; Async = MoveTemp(Result); });
	TestTrue(TEXT("async import answers"), WaitFor([&]() { return Calls > 0; }));
	TestEqual(TEXT("answers exactly once"), Calls, 1);
	TestTrue(TEXT("async result ok"), Async.IsOk());
	TestEqual(TEXT("async result has the 10 lines"), Async.Lines.Num(), 10);

	int32 BadCalls = 0;
	FString BadError;
	FTARoadsImport::ImportAsync(Dir / TEXT("roads.txt"), [&](FTARoadsImportResult Result) { ++BadCalls; BadError = Result.Error; });
	TestTrue(TEXT("async refusal answers"), WaitFor([&]() { return BadCalls > 0; }));
	TestFalse(TEXT("async refusal has a message"), BadError.IsEmpty());

	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

// BT-47 "Done when": ~5k segments import in < 3 s (parse + mesh), and the mesh is what the layer draws.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTARoadsPerformanceTest,
	"TwinArchitect.Roads.Performance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTARoadsPerformanceTest::RunTest(const FString& Parameters)
{
	using namespace TARoadsTestUtil;
	constexpr int32 Lines = 5000;
	constexpr int32 PointsPerLine = 6; // 25,000 segments: five times the card's "~5k segments"
	const FString Dir = MakeTempDir(TEXT("RoadsPerf"));
	const FString File = Dir / TEXT("big_roads.geojson");
	FFileHelper::SaveStringToFile(MakeRoadsJson(Lines, PointsPerLine), *File);

	const double T0 = FPlatformTime::Seconds();
	FTARoadsImportResult R;
	TestTrue(TEXT("5k-line file imports"), FTARoadsImport::LoadAndParseFile(File, R));
	const double ParseSec = FPlatformTime::Seconds() - T0;
	TestEqual(TEXT("5000 lines"), R.Lines.Num(), Lines);
	TestEqual(TEXT("30000 points"), R.VertexCount, Lines * PointsPerLine);

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	ATACityLayersActor* Actor = World ? World->SpawnActor<ATACityLayersActor>() : nullptr;
	if (!TestNotNull(TEXT("layers actor"), Actor))
	{
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		return false;
	}
	const double T1 = FPlatformTime::Seconds();
	const int32 Tris = Actor->BuildLayer(ETALayer::UploadedRoads, R.Lines, &FakeGeoToWorld);
	const double MeshSec = FPlatformTime::Seconds() - T1;
	TestEqual(TEXT("2 triangles per segment"), Tris, Lines * (PointsPerLine - 1) * 2);
	TestEqual(TEXT("the mesh holds them"), Actor->GetTriangleCount(ETALayer::UploadedRoads), Tris);

	AddInfo(FString::Printf(TEXT("5,000 lines / 30,000 points: parse %.3f s, mesh %.3f s (fake geo conversion; the real ArcGIS conversion runs per point in PIE)"), ParseSec, MeshSec));
	TestTrue(TEXT("parse + mesh under 3 seconds"), ParseSec + MeshSec < 3.0);

	// The layer is drawn like the road network, in the current road colour, and can be emptied.
	UDynamicMeshComponent* Mesh = Actor->GetLayerMesh(ETALayer::UploadedRoads);
	if (TestNotNull(TEXT("uploaded roads mesh"), Mesh))
	{
		TestEqual(TEXT("shares the road material"), Mesh->GetMaterial(0), ATAFloorPlanOverlay::GetRoomTileMaterial());
		const FLinearColor Coral = UTAGeoSubsystem::GetRoadColorSwatches()[3];
		Actor->SetRoadColor(Coral);
		const TArray<float>& D = Mesh->GetCustomPrimitiveData().Data;
		TestTrue(TEXT("SetRoadColor recolours the uploaded roads too"), D.Num() >= 3 && FMath::IsNearlyEqual(D[0], Coral.R) && FMath::IsNearlyEqual(D[1], Coral.G) && FMath::IsNearlyEqual(D[2], Coral.B));
		Actor->SetLayerShown(ETALayer::UploadedRoads, false);
		TestFalse(TEXT("toggle hides the uploaded roads"), Mesh->IsVisible());
		Actor->ClearLayer(ETALayer::UploadedRoads);
		TestEqual(TEXT("ClearLayer empties the mesh"), Actor->GetTriangleCount(ETALayer::UploadedRoads), 0);
	}
	Actor->Destroy();
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

// BT-47: the file is copied to <projects>/<id>/roads.geojson and only a safe relative path is stored.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTARoadsStoredPathTest,
	"TwinArchitect.Roads.StoredPath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTARoadsStoredPathTest::RunTest(const FString& Parameters)
{
	using namespace TARoadsTestUtil;
	const FGuid Id = FGuid::NewGuid();
	const FString Rel = FTARoadsImport::GetRelativeStoredPath(Id);
	TestEqual(TEXT("<id>/roads.geojson"), Rel, Id.ToString(EGuidFormats::DigitsWithHyphens) + TEXT("/roads.geojson"));
	TestTrue(TEXT("the stored path is safe"), FTARoadsImport::IsSafeRelativePath(Rel));

	for (const TCHAR* Bad : { TEXT(""), TEXT("../x/roads.geojson"), TEXT("a/../../b.geojson"), TEXT("C:/Windows/roads.geojson"), TEXT("/etc/roads.geojson"),
		TEXT("\\\\server\\share\\roads.geojson"), TEXT("a\\b\\roads.geojson"), TEXT("id/roads.exe"), TEXT("id/roads.json"), TEXT("id/ro\x01") TEXT("ads.geojson") })
	{
		TestFalse(*FString::Printf(TEXT("unsafe path refused: %s"), Bad), FTARoadsImport::IsSafeRelativePath(Bad));
	}
	TestFalse(TEXT("over-long path refused"), FTARoadsImport::IsSafeRelativePath(FString::ChrN(300, TEXT('a')) + TEXT(".geojson")));

	const FString Base = MakeTempDir(TEXT("RoadsStore"));
	FString Full;
	TestTrue(TEXT("resolves under the base"), FTARoadsImport::ResolveStoredPath(Base, Rel, Full));
	TestTrue(TEXT("inside the base folder"), Full.StartsWith(FPaths::ConvertRelativePathToFull(Base)));
	TestFalse(TEXT("traversal does not resolve"), FTARoadsImport::ResolveStoredPath(Base, TEXT("../escape.geojson"), Full));
	TestTrue(TEXT("a refused path leaves nothing behind"), Full.IsEmpty());

	// Copy.
	const FString Source = Base / TEXT("picked_by_user.geojson");
	const FString Content = MakeRoadsJson(5, 4);
	FFileHelper::SaveStringToFile(Content, *Source);
	FString OutRel, Error;
	TestTrue(TEXT("copy into the project"), FTARoadsImport::CopyIntoProject(Source, Base, Id, OutRel, Error));
	TestEqual(TEXT("returns the relative path"), OutRel, Rel);
	FString Copied;
	TestTrue(TEXT("the copy exists"), FFileHelper::LoadFileToString(Copied, *(Base / Rel)));
	TestEqual(TEXT("byte-for-byte the same content"), Copied, Content);
	TestTrue(TEXT("the original is untouched"), FPaths::FileExists(Source));

	// Re-importing the stored file itself is a no-op, not a self-copy.
	FString Again;
	TestTrue(TEXT("importing the stored copy again works"), FTARoadsImport::CopyIntoProject(Base / Rel, Base, Id, Again, Error));
	TestTrue(TEXT("and the file is still intact"), FFileHelper::LoadFileToString(Copied, *(Base / Rel)) && Copied == Content);

	TestFalse(TEXT("a project without an id cannot store roads"), FTARoadsImport::CopyIntoProject(Source, Base, FGuid(), OutRel, Error));
	TestFalse(TEXT("missing source fails cleanly"), FTARoadsImport::CopyIntoProject(Base / TEXT("nope.geojson"), Base, FGuid::NewGuid(), OutRel, Error));
	TestFalse(TEXT("with a reason"), Error.IsEmpty());

	IFileManager::Get().DeleteDirectory(*Base, false, true);
	return true;
}

// BT-47: saved with the project (relative path, own toggle), old projects still load, duplicates get their own copy.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTARoadsProjectTest,
	"TwinArchitect.Roads.Project",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTARoadsProjectTest::RunTest(const FString& Parameters)
{
	using namespace TARoadsTestUtil;

	// Layer state mapping.
	FTALayerState State;
	TestTrue(TEXT("uploaded roads are on by default"), UTAGeoSubsystem::GetLayerFromState(State, ETALayer::UploadedRoads));
	UTAGeoSubsystem::SetLayerInState(State, ETALayer::UploadedRoads, false);
	TestFalse(TEXT("state follows the toggle"), State.bUploadedRoads);
	TestFalse(TEXT("and does not touch the built-in road network"), State.bRoadNetwork);

	// JSON round trip: only the relative path is stored.
	FTAProjectData Data;
	Data.ProjectId = FGuid::NewGuid();
	Data.UploadedRoadsPath = FTARoadsImport::GetRelativeStoredPath(Data.ProjectId);
	Data.Layers.bUploadedRoads = false;
	FString Json;
	TestTrue(TEXT("serialize"), UTAProjectSubsystem::SerializeProjectToJson(Data, Json));
	TestTrue(TEXT("the relative path is in the file"), Json.Contains(Data.UploadedRoadsPath));
	TestTrue(TEXT("saved under the expected names"), Json.Contains(TEXT("\"uploadedRoadsPath\"")) && Json.Contains(TEXT("\"bUploadedRoads\"")));
	TestFalse(TEXT("no drive letter or absolute path in the project file"), Json.Contains(TEXT("D:\\")) || Json.Contains(TEXT("D:/")) || Json.Contains(FPaths::ProjectSavedDir()));
	FTAProjectData Back;
	TestTrue(TEXT("deserialize"), UTAProjectSubsystem::DeserializeProjectFromJson(Json, Back));
	TestEqual(TEXT("path restored"), Back.UploadedRoadsPath, Data.UploadedRoadsPath);
	TestFalse(TEXT("toggle restored"), Back.Layers.bUploadedRoads);

	// A project saved before BT-47 has neither field: empty path, toggle on.
	FTAProjectData Legacy;
	Legacy.ProjectId = FGuid::NewGuid();
	FString LegacyJson;
	UTAProjectSubsystem::SerializeProjectToJson(Legacy, LegacyJson);
	LegacyJson = LegacyJson.Replace(TEXT("\"uploadedRoadsPath\""), TEXT("\"removedField\"")).Replace(TEXT("\"bUploadedRoads\""), TEXT("\"removedToggle\""));
	FTAProjectData Old;
	TestTrue(TEXT("legacy project loads"), UTAProjectSubsystem::DeserializeProjectFromJson(LegacyJson, Old));
	TestTrue(TEXT("legacy: no roads file"), Old.UploadedRoadsPath.IsEmpty());
	TestTrue(TEXT("legacy: toggle on"), Old.Layers.bUploadedRoads);

	// The mutator marks dirty, broadcasts Layers once, and ignores a repeat.
	FTATestIsolation Isolation;
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	GI->Init();
	if (UTAProjectSubsystem* PS = GI->GetSubsystem<UTAProjectSubsystem>())
	{
		PS->NewProject();
		int32 LayerEvents = 0;
		const FDelegateHandle H = PS->OnProjectChanged.AddLambda([&](ETAChangeKind Kind) { if (Kind == ETAChangeKind::Layers) { ++LayerEvents; } });
		TestFalse(TEXT("new project is clean"), PS->IsDirty());
		PS->SetUploadedRoadsPath(TEXT("abc/roads.geojson"));
		TestEqual(TEXT("path stored"), PS->GetProject().UploadedRoadsPath, FString(TEXT("abc/roads.geojson")));
		TestTrue(TEXT("project is dirty"), PS->IsDirty());
		TestEqual(TEXT("one Layers event"), LayerEvents, 1);
		PS->SetUploadedRoadsPath(TEXT("abc/roads.geojson"));
		TestEqual(TEXT("same path again: no event"), LayerEvents, 1);
		PS->SetUploadedRoadsPath(FString());
		TestEqual(TEXT("clearing broadcasts"), LayerEvents, 2);
		PS->NewProject();
		TestTrue(TEXT("New project starts without roads"), PS->GetProject().UploadedRoadsPath.IsEmpty());
		PS->OnProjectChanged.Remove(H);
	}
	else
	{
		AddError(TEXT("project subsystem missing"));
	}
	GI->Shutdown();

	// Duplicating a project gives the copy its own roads file.
	const FString Dir = MakeTempDir(TEXT("RoadsDup"));
	FTAProjectData Original;
	Original.ProjectId = FGuid::NewGuid();
	Original.Name = TEXT("Roads project");
	Original.UploadedRoadsPath = FTARoadsImport::GetRelativeStoredPath(Original.ProjectId);
	const FString OriginalRoads = MakeRoadsJson(3, 3);
	IFileManager::Get().MakeDirectory(*(Dir / Original.ProjectId.ToString(EGuidFormats::DigitsWithHyphens)), true);
	FFileHelper::SaveStringToFile(OriginalRoads, *(Dir / Original.UploadedRoadsPath));
	FString OriginalJson;
	UTAProjectSubsystem::SerializeProjectToJson(Original, OriginalJson);
	const FString OriginalPath = Dir / (Original.ProjectId.ToString(EGuidFormats::DigitsWithHyphens) + TEXT(".tajson"));
	FFileHelper::SaveStringToFile(OriginalJson, *OriginalPath);

	const FString CopyPath = FTAProjectCatalog::DuplicateProject(Dir, OriginalPath);
	if (TestFalse(TEXT("duplicate created"), CopyPath.IsEmpty()))
	{
		FString CopyJson;
		FTAProjectData Copy;
		TestTrue(TEXT("copy readable"), FFileHelper::LoadFileToString(CopyJson, *CopyPath) && UTAProjectSubsystem::DeserializeProjectFromJson(CopyJson, Copy));
		TestTrue(TEXT("the copy has a new id"), Copy.ProjectId != Original.ProjectId);
		TestEqual(TEXT("the copy points at its own roads file"), Copy.UploadedRoadsPath, FTARoadsImport::GetRelativeStoredPath(Copy.ProjectId));
		FString CopiedRoads;
		TestTrue(TEXT("the copy's roads file exists with the same content"), FFileHelper::LoadFileToString(CopiedRoads, *(Dir / Copy.UploadedRoadsPath)) && CopiedRoads == OriginalRoads);
		TestTrue(TEXT("the original's roads file is untouched"), FPaths::FileExists(Dir / Original.UploadedRoadsPath));
	}
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

// BT-47 end to end through the geo subsystem: import -> project holds the relative path and a copy -> a bad file changes
// nothing -> New clears -> Load restores. (The world is a test world: the project is followed by calling SyncUploadedRoads.)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTARoadsGeoFlowTest,
	"TwinArchitect.Roads.GeoFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTARoadsGeoFlowTest::RunTest(const FString& Parameters)
{
	using namespace TARoadsTestUtil;
	FTATestIsolation Isolation;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	GI->Init();
	World->SetGameInstance(GI);
	UTAProjectSubsystem* PS = GI->GetSubsystem<UTAProjectSubsystem>();
	UTAGeoSubsystem* Geo = World->GetSubsystem<UTAGeoSubsystem>();
	const FString TempDir = MakeTempDir(TEXT("RoadsFlow"));
	FString StoredDir;
	auto Finish = [&]()
	{
		if (!StoredDir.IsEmpty()) { IFileManager::Get().DeleteDirectory(*StoredDir, false, true); }
		IFileManager::Get().DeleteDirectory(*TempDir, false, true);
		World->SetGameInstance(nullptr);
		GI->Shutdown();
	};
	if (!TestNotNull(TEXT("project"), PS) || !TestNotNull(TEXT("geo"), Geo)) { Finish(); return false; }

	PS->NewProject();
	const FGuid Id = PS->GetProject().ProjectId;
	StoredDir = UTAProjectSubsystem::GetProjectsDir() / Id.ToString(EGuidFormats::DigitsWithHyphens);
	const FString Rel = FTARoadsImport::GetRelativeStoredPath(Id);
	TestFalse(TEXT("nothing uploaded yet"), Geo->HasUploadedRoadsLoaded());

	// Import a good file.
	const FString Good = TempDir / TEXT("my_roads.geojson");
	FFileHelper::SaveStringToFile(MakeRoadsJson(40, 5), *Good);
	Geo->ImportUploadedRoads(Good);
	TestTrue(TEXT("the import finishes"), WaitFor([&]() { return PS->GetProject().UploadedRoadsPath == Rel; }));
	TestEqual(TEXT("40 lines are loaded for drawing"), Geo->GetLayerFeatureCount(ETALayer::UploadedRoads), 40);
	TestTrue(TEXT("the project is dirty (needs saving)"), PS->IsDirty());
	TestTrue(TEXT("the file was copied into the project folder"), FPaths::FileExists(UTAProjectSubsystem::GetProjectsDir() / Rel));
	TestTrue(TEXT("the layer is on"), Geo->IsLayerVisible(ETALayer::UploadedRoads) && PS->GetProject().Layers.bUploadedRoads);
	TestTrue(TEXT("the stored path is relative"), FPaths::IsRelative(PS->GetProject().UploadedRoadsPath));

	// A bad file: error, nothing changes.
	const FString Bad = TempDir / TEXT("bad.geojson");
	FFileHelper::SaveStringToFile(TEXT("{ this is not json"), *Bad);
	const FString PathBefore = PS->GetProject().UploadedRoadsPath;
	Geo->ImportUploadedRoads(Bad);
	WaitFor([]() { return false; }, 0.5); // let the (failing) import answer
	TestEqual(TEXT("a malformed file leaves the project path alone"), PS->GetProject().UploadedRoadsPath, PathBefore);
	TestEqual(TEXT("and the loaded roads alone"), Geo->GetLayerFeatureCount(ETALayer::UploadedRoads), 40);
	const FString Wrong = TempDir / TEXT("wrong_crs.geojson");
	FFileHelper::SaveStringToFile(TEXT("{\"type\":\"FeatureCollection\",\"crs\":{\"type\":\"name\",\"properties\":{\"name\":\"EPSG:3857\"}},\"features\":[{\"type\":\"Feature\",\"geometry\":{\"type\":\"LineString\",\"coordinates\":[[1,2],[3,4]]}}]}"), *Wrong);
	Geo->ImportUploadedRoads(Wrong);
	WaitFor([]() { return false; }, 0.5);
	TestEqual(TEXT("a non-WGS84 file leaves the roads alone"), Geo->GetLayerFeatureCount(ETALayer::UploadedRoads), 40);

	// Save the project JSON as the app would, then New clears and Load restores.
	FString Json;
	TestTrue(TEXT("serialize project"), UTAProjectSubsystem::SerializeProjectToJson(PS->GetProject(), Json));
	const FString ProjectFile = TempDir / TEXT("flow.tajson");
	FFileHelper::SaveStringToFile(Json, *ProjectFile);

	PS->NewProject();
	Geo->SyncUploadedRoads();
	TestEqual(TEXT("New project: the uploaded roads are gone"), Geo->GetLayerFeatureCount(ETALayer::UploadedRoads), 0);

	TestTrue(TEXT("load the saved project"), PS->Load(ProjectFile));
	TestEqual(TEXT("Load: the path comes back"), PS->GetProject().UploadedRoadsPath, Rel);
	Geo->SyncUploadedRoads();
	TestTrue(TEXT("Load: the roads are restored from the project copy"), WaitFor([&]() { return Geo->GetLayerFeatureCount(ETALayer::UploadedRoads) == 40; }));

	// A project whose roads file went missing: warning, no crash, nothing drawn.
	IFileManager::Get().Delete(*(UTAProjectSubsystem::GetProjectsDir() / Rel));
	PS->NewProject();
	Geo->SyncUploadedRoads();
	TestTrue(TEXT("load again without the file"), PS->Load(ProjectFile));
	Geo->SyncUploadedRoads();
	TestEqual(TEXT("missing file: nothing drawn, no crash"), Geo->GetLayerFeatureCount(ETALayer::UploadedRoads), 0);

	// A tampered project file cannot reach outside the projects folder.
	FTAProjectData Tampered = PS->GetProject();
	Tampered.UploadedRoadsPath = TEXT("../../../Config/DefaultEngine.geojson");
	FString TamperedJson;
	UTAProjectSubsystem::SerializeProjectToJson(Tampered, TamperedJson);
	const FString TamperedFile = TempDir / TEXT("tampered.tajson");
	FFileHelper::SaveStringToFile(TamperedJson, *TamperedFile);
	TestTrue(TEXT("load tampered project"), PS->Load(TamperedFile));
	Geo->SyncUploadedRoads();
	TestEqual(TEXT("tampered path is refused, nothing drawn"), Geo->GetLayerFeatureCount(ETALayer::UploadedRoads), 0);

	Finish();
	return true;
}

// BT-47: the file picker's Windows filter list, and the picker never hands back a path on Cancel.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAFilePickerFilterTest,
	"TwinArchitect.UI.FilePickerFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAFilePickerFilterTest::RunTest(const FString& Parameters)
{
	const TArray<TCHAR> Filter = TAFilePicker::BuildWin32Filter(TEXT("GeoJSON (*.geojson;*.json)|*.geojson;*.json"));
	const FString Desc = TEXT("GeoJSON (*.geojson;*.json)");
	const FString Pattern = TEXT("*.geojson;*.json");
	TestEqual(TEXT("length: both parts, a NUL after each, and the final NUL"), Filter.Num(), Desc.Len() + 1 + Pattern.Len() + 1 + 1);
	TestEqual(TEXT("description"), FString(Filter.GetData()), Desc);
	TestEqual(TEXT("pattern follows after the first NUL"), FString(Filter.GetData() + Desc.Len() + 1), Pattern);
	TestTrue(TEXT("ends with two NULs"), Filter.Num() >= 2 && Filter.Last() == 0 && Filter.Last(1) == 0);

	const TArray<TCHAR> Empty = TAFilePicker::BuildWin32Filter(FString());
	TestEqual(TEXT("an empty list is still double-NUL terminated"), Empty.Num(), 2);
	TestTrue(TEXT("both NUL"), Empty[0] == 0 && Empty[1] == 0);

	const TArray<TCHAR> Two = TAFilePicker::BuildWin32Filter(TEXT("A|*.a|B|*.b"));
	int32 Nuls = 0;
	for (const TCHAR C : Two) { Nuls += C == 0 ? 1 : 0; }
	TestEqual(TEXT("two pairs: four NULs plus the terminator"), Nuls, 5);
	return true;
}
