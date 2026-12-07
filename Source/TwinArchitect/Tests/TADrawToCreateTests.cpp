#include "Misc/AutomationTest.h"
#include "Camera/TAPlayerController.h"
#include "Components/TAComponentService.h"
#include "Components/TADrawTool.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Tests/AutomationEditorCommon.h"

namespace TADrawToCreateTestUtil
{
	// Local projection for the headless test world (no ArcGIS map): 1e-4 deg ~ 11 m.
	static FVector GeoToWorld(const FTAGeoPoint& P)
	{
		constexpr double Lat0 = 25.30;
		constexpr double Lon0 = 51.52;
		return FVector((P.Lon - Lon0) * 111320.0 * FMath::Cos(FMath::DegreesToRadians(Lat0)) * 100.0, -(P.Lat - Lat0) * 110540.0 * 100.0, 0.0);
	}
}

// BT-9: "ta.draw <type>" parsing, the exact self-intersection toast, draw -> component through the player controller,
// and Shift-click keeping a point tool armed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTADrawToCreateTest,
	"TwinArchitect.Components.DrawToCreate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADrawToCreateTest::RunTest(const FString& Parameters)
{
	// --- ta.draw argument parsing ---
	TOptional<ETAComponentType> Type;
	ETADrawMode Mode = ETADrawMode::Point;
	TestTrue(TEXT("building parses"), ATAPlayerController::ParseDrawArgument(TEXT("Building"), Type, Mode));
	TestTrue(TEXT("building -> type"), Type.IsSet() && Type.GetValue() == ETAComponentType::Building);
	TestEqual(TEXT("building -> polygon"), Mode, ETADrawMode::Polygon);
	TestTrue(TEXT("road parses"), ATAPlayerController::ParseDrawArgument(TEXT("road"), Type, Mode));
	TestEqual(TEXT("road -> polyline"), Mode, ETADrawMode::Polyline);
	TestTrue(TEXT("alias tree"), ATAPlayerController::ParseDrawArgument(TEXT("tree"), Type, Mode) && Type.GetValue() == ETAComponentType::Trees);
	TestEqual(TEXT("trees -> point"), Mode, ETADrawMode::Point);
	TestTrue(TEXT("alias park"), ATAPlayerController::ParseDrawArgument(TEXT("PARK"), Type, Mode) && Type.GetValue() == ETAComponentType::GardenPark);
	TestTrue(TEXT("streetlight enum name"), ATAPlayerController::ParseDrawArgument(TEXT("streetlight"), Type, Mode) && Type.GetValue() == ETAComponentType::StreetLight);
	TestTrue(TEXT("plain line"), ATAPlayerController::ParseDrawArgument(TEXT("line"), Type, Mode) && !Type.IsSet());
	TestEqual(TEXT("plain line -> polyline"), Mode, ETADrawMode::Polyline);
	TestFalse(TEXT("unknown rejected"), ATAPlayerController::ParseDrawArgument(TEXT("spaceship"), Type, Mode));
	TestEqual(TEXT("toast text"), FString(ATAPlayerController::SelfIntersectMessage), FString(TEXT("Shape crosses itself — try again")));
	TestNotNull(TEXT("ta.draw registered"), IConsoleManager::Get().FindConsoleObject(TEXT("ta.draw")));

	// --- draw -> component through the controller ---
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	GI->Init();
	World->SetGameInstance(GI);
	UTAProjectSubsystem* Project = GI->GetSubsystem<UTAProjectSubsystem>();
	UTAComponentService* CompSvc = World->GetSubsystem<UTAComponentService>();
	ATAPlayerController* PC = World->SpawnActor<ATAPlayerController>();
	if (!TestNotNull(TEXT("project"), Project) || !TestNotNull(TEXT("component service"), CompSvc) || !TestNotNull(TEXT("controller"), PC))
	{
		World->SetGameInstance(nullptr);
		GI->Shutdown();
		return false;
	}
	Project->NewProject();
	CompSvc->SetGeoToWorldOverrideForTest(&TADrawToCreateTestUtil::GeoToWorld);
	PC->SetShiftHeldForTest(false);

	// Building: 4 clicks + Enter -> one Building component.
	PC->StartDrawingComponent(ETAComponentType::Building);
	UTADrawTool* Tool = PC->GetDrawTool();
	if (TestNotNull(TEXT("draw tool"), Tool))
	{
		TestTrue(TEXT("draw mode on"), PC->IsDrawModeActive());
		TestEqual(TEXT("building draws a polygon"), Tool->GetMode(), ETADrawMode::Polygon);
		Tool->AddVertex({ 25.3000, 51.5200, 0.0 });
		Tool->AddVertex({ 25.3000, 51.5204, 0.0 });
		Tool->AddVertex({ 25.3004, 51.5204, 0.0 });
		// A 4th point whose edge crosses the first edge is refused (the controller then shows SelfIntersectMessage).
		TestFalse(TEXT("crossing vertex rejected"), Tool->AddVertex({ 25.2999, 51.5203, 0.0 }));
		TestEqual(TEXT("still 3 vertices"), Tool->GetVertices().Num(), 3);
		Tool->AddVertex({ 25.3004, 51.5200, 0.0 });
		TestTrue(TEXT("Enter finishes"), Tool->FinishDraw());
		TestFalse(TEXT("draw mode off after the building"), PC->IsDrawModeActive());
		TestEqual(TEXT("1 component created"), Project->GetProject().Components.Num(), 1);
		if (Project->GetProject().Components.Num() == 1)
		{
			TestEqual(TEXT("it is a building"), Project->GetProject().Components[0].Type, ETAComponentType::Building);
		}

		// Trees with Shift held: each click places one and the tool stays armed.
		PC->StartDrawingComponent(ETAComponentType::Trees);
		TestEqual(TEXT("trees draw points"), Tool->GetMode(), ETADrawMode::Point);
		PC->SetShiftHeldForTest(true);
		Tool->AddVertex({ 25.3010, 51.5210, 0.0 });
		TestTrue(TEXT("shift: still drawing after 1st tree"), PC->IsDrawModeActive() && Tool->IsActive());
		ETAComponentType Pending = ETAComponentType::Building;
		TestTrue(TEXT("shift: still placing trees"), PC->GetPendingComponentType(Pending) && Pending == ETAComponentType::Trees);
		Tool->AddVertex({ 25.3012, 51.5212, 0.0 });
		TestEqual(TEXT("shift: 2 trees placed"), Project->GetProject().Components.Num(), 3);
		// Release Shift: the next click places the last tree and ends the tool.
		PC->SetShiftHeldForTest(false);
		Tool->AddVertex({ 25.3014, 51.5214, 0.0 });
		TestEqual(TEXT("3 trees placed"), Project->GetProject().Components.Num(), 4);
		TestFalse(TEXT("tool ends without Shift"), PC->IsDrawModeActive());
		TestFalse(TEXT("no pending type"), PC->GetPendingComponentType(Pending));
	}

	PC->Destroy();
	World->SetGameInstance(nullptr);
	GI->Shutdown();
	return true;
}
