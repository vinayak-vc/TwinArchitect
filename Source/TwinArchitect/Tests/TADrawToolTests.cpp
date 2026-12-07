#include "Misc/AutomationTest.h"
#include "Components/TADrawTool.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTADrawToolTest,
	"TwinArchitect.Components.DrawTool",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTADrawToolTest::RunTest(const FString& Parameters)
{
	UTADrawTool* Tool = NewObject<UTADrawTool>();
	int32 FinishedCount = 0;
	Tool->OnDrawFinished.AddLambda([&](ETADrawMode Mode, const TArray<FTAGeoPoint>& Verts)
	{
		++FinishedCount;
	});

	// Point mode finishes on 1st vertex
	Tool->BeginDraw(ETADrawMode::Point);
	TestTrue(TEXT("Point finishes on 1st click"), Tool->AddVertex(FTAGeoPoint{ 19.0, 72.8, 0.0 }));
	TestFalse(TEXT("Inactive after point finish"), Tool->IsActive());
	TestEqual(TEXT("FinishedCount == 1"), FinishedCount, 1);

	// Polygon requires >= 3 vertices, supports undo, and rejects self-intersection
	Tool->BeginDraw(ETADrawMode::Polygon);
	Tool->AddVertex(FTAGeoPoint{ 0.0, 0.0, 0.0 });
	Tool->AddVertex(FTAGeoPoint{ 0.0, 1.0, 0.0 });
	TestFalse(TEXT("Polygon rejects < 3 vertices"), Tool->FinishDraw());
	Tool->AddVertex(FTAGeoPoint{ 1.0, 1.0, 0.0 });
	// Undo removes last vertex
	TestTrue(TEXT("UndoLastVertex succeeds"), Tool->UndoLastVertex());
	TestEqual(TEXT("2 vertices after undo"), Tool->GetVertices().Num(), 2);
	Tool->AddVertex(FTAGeoPoint{ 1.0, 1.0, 0.0 });
	Tool->AddVertex(FTAGeoPoint{ 1.0, 0.0, 0.0 });
	TestTrue(TEXT("Polygon finishes with 4 non-intersecting vertices"), Tool->FinishDraw());
	TestEqual(TEXT("FinishedCount == 2"), FinishedCount, 2);

	// Self-intersection check
	TArray<FTAGeoPoint> Bowtie = {
		{ 0.0, 0.0, 0.0 },
		{ 1.0, 1.0, 0.0 },
		{ 0.0, 1.0, 0.0 }
	};
	TestTrue(TEXT("Detects self-intersection"), UTADrawTool::WouldSelfIntersect(Bowtie, FTAGeoPoint{ 1.0, 0.0, 0.0 }));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADrawModeForAllTypesTest, "TwinArchitect.DrawTool.ModeForAllTypes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADrawModeForAllTypesTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Building -> Polygon"), UTADrawTool::GetDrawModeForType(ETAComponentType::Building), ETADrawMode::Polygon);
	TestEqual(TEXT("GardenPark -> Polygon"), UTADrawTool::GetDrawModeForType(ETAComponentType::GardenPark), ETADrawMode::Polygon);
	TestEqual(TEXT("Plaza -> Polygon"), UTADrawTool::GetDrawModeForType(ETAComponentType::Plaza), ETADrawMode::Polygon);

	TestEqual(TEXT("Road -> Polyline"), UTADrawTool::GetDrawModeForType(ETAComponentType::Road), ETADrawMode::Polyline);
	TestEqual(TEXT("Waterway -> Polyline"), UTADrawTool::GetDrawModeForType(ETAComponentType::Waterway), ETADrawMode::Polyline);
	TestEqual(TEXT("Pedestrian -> Polyline"), UTADrawTool::GetDrawModeForType(ETAComponentType::Pedestrian), ETADrawMode::Polyline);

	TestEqual(TEXT("Trees -> Point"), UTADrawTool::GetDrawModeForType(ETAComponentType::Trees), ETADrawMode::Point);
	TestEqual(TEXT("Vehicles -> Point"), UTADrawTool::GetDrawModeForType(ETAComponentType::Vehicles), ETADrawMode::Point);
	TestEqual(TEXT("PoiSigns -> Point"), UTADrawTool::GetDrawModeForType(ETAComponentType::PoiSigns), ETADrawMode::Point);
	TestEqual(TEXT("StreetLight -> Point"), UTADrawTool::GetDrawModeForType(ETAComponentType::StreetLight), ETADrawMode::Point);
	return true;
}
