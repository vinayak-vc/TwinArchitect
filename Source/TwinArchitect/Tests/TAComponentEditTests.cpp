#include "Misc/AutomationTest.h"
#include "Components/TAComponentActor.h"
#include "Components/TAComponentEditService.h"
#include "Components/TAComponentService.h"
#include "Components/TAPointComponentLayer.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Tests/AutomationEditorCommon.h"

// BT-43 (card 39): component tools — select, focus, rotate, move, delete, undo / redo.

namespace TAComponentEditTestsPrivate
{
	static FVector TestGeoToWorld(const FTAGeoPoint& P)
	{
		constexpr double Lat0 = 25.30;
		constexpr double Lon0 = 51.52;
		const double X = (P.Lon - Lon0) * 111320.0 * FMath::Cos(FMath::DegreesToRadians(Lat0)) * 100.0;
		const double Y = -(P.Lat - Lat0) * 110540.0 * 100.0;
		return FVector(X, Y, P.Alt * 100.0);
	}

	/** A point EastM / NorthM metres from the test origin. */
	static FTAGeoPoint At(double EastM, double NorthM)
	{
		return { 25.30 + NorthM / 110540.0, 51.52 + EastM / (111320.0 * FMath::Cos(FMath::DegreesToRadians(25.30))), 0.0 };
	}

	static bool SameComponents(const TArray<FTAPlacedComponent>& A, const TArray<FTAPlacedComponent>& B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (int32 i = 0; i < A.Num(); ++i)
		{
			if (!UTAComponentEditService::AreEqual(A[i], B[i]))
			{
				return false;
			}
		}
		return true;
	}

	static FTAGeoPoint Centroid(const TArray<FTAGeoPoint>& Pts)
	{
		FTAGeoPoint C{ 0.0, 0.0, 0.0 };
		for (const FTAGeoPoint& P : Pts)
		{
			C.Lat += P.Lat / Pts.Num();
			C.Lon += P.Lon / Pts.Num();
		}
		return C;
	}

	static const FTAPlacedComponent* Find(UTAProjectSubsystem* Project, const FGuid& Id)
	{
		return Project->GetProject().Components.FindByPredicate([&Id](const FTAPlacedComponent& C) { return C.Id == Id; });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAComponentEditMathTest, "TwinArchitect.Components.EditMath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAComponentEditMathTest::RunTest(const FString& Parameters)
{
	using namespace TAComponentEditTestsPrivate;
	using Edit = UTAComponentEditService;

	// Rotate 90 deg clockwise around the centroid: north -> east, east -> south.
	{
		const TArray<FTAGeoPoint> Pts = { At(0, 10), At(10, 0), At(0, -10), At(-10, 0) };
		const TArray<FTAGeoPoint> R = Edit::RotateGeoPoints(Pts, 90.0);
		const FTAGeoPoint C = Centroid(Pts);
		const FVector2D N0 = Edit::GeoOffsetM(C, R[0]);
		const FVector2D E0 = Edit::GeoOffsetM(C, R[1]);
		TestEqual(TEXT("North point -> east (E)"), N0.X, 10.0, 0.01);
		TestEqual(TEXT("North point -> east (N)"), N0.Y, 0.0, 0.01);
		TestEqual(TEXT("East point -> south"), E0.Y, -10.0, 0.01);
		const FVector2D Moved = Edit::GeoOffsetM(C, Centroid(R));
		TestTrue(TEXT("Centroid kept"), Moved.Size() < 0.01);
		const TArray<FTAGeoPoint> Full = Edit::RotateGeoPoints(Pts, 360.0);
		TestTrue(TEXT("360 deg = identity"), Edit::GeoOffsetM(Pts[0], Full[0]).Size() < 0.001);
	}

	// Translate keeps the shape and moves it by the asked metres.
	{
		const TArray<FTAGeoPoint> Pts = { At(0, 0), At(30, 0), At(30, 20) };
		const TArray<FTAGeoPoint> T = Edit::TranslateGeoPoints(Pts, 25.0, -12.0);
		const FVector2D D = Edit::GeoOffsetM(Pts[0], T[0]);
		TestEqual(TEXT("Moved east"), D.X, 25.0, 0.01);
		TestEqual(TEXT("Moved north"), D.Y, -12.0, 0.01);
		TestEqual(TEXT("Shape kept"), Edit::GeoOffsetM(T[0], T[1]).X, 30.0, 0.01);
	}

	TestEqual(TEXT("Snap 22 -> 15"), Edit::SnapAngle(22.f, 15.f), 15.f, 1e-4f);
	TestEqual(TEXT("Snap 23 -> 30"), Edit::SnapAngle(23.f, 15.f), 30.f, 1e-4f);
	TestEqual(TEXT("Snap -8 -> -15"), Edit::SnapAngle(-8.f, 15.f), -15.f, 1e-4f);

	// Diff: removed, modified, added, with their list positions.
	{
		FTAPlacedComponent A, B, C, D;
		A.Id = FGuid::NewGuid(); A.Name = TEXT("A");
		B.Id = FGuid::NewGuid(); B.Name = TEXT("B");
		C.Id = FGuid::NewGuid(); C.Name = TEXT("C");
		D.Id = FGuid::NewGuid(); D.Name = TEXT("D");
		FTAPlacedComponent B2 = B;
		B2.Height = 55.f;
		const TArray<FTAComponentChange> Changes = Edit::DiffComponents({ A, B, C }, { A, B2, D });
		if (TestEqual(TEXT("3 changes"), Changes.Num(), 3))
		{
			TestTrue(TEXT("C removed at 2"), Changes[0].Id == C.Id && !Changes[0].After.IsSet() && Changes[0].BeforeIndex == 2);
			TestTrue(TEXT("B modified"), Changes[1].Id == B.Id && Changes[1].Before.IsSet() && Changes[1].After.IsSet());
			TestTrue(TEXT("D added at 2"), Changes[2].Id == D.Id && !Changes[2].Before.IsSet() && Changes[2].AfterIndex == 2);
		}
		TestEqual(TEXT("No change, no diff"), Edit::DiffComponents({ A, B }, { A, B }).Num(), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAComponentEditServiceTest, "TwinArchitect.Components.EditService",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAComponentEditServiceTest::RunTest(const FString& Parameters)
{
	using namespace TAComponentEditTestsPrivate;

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTAComponentService* Service = World ? World->GetSubsystem<UTAComponentService>() : nullptr;
	UTAComponentEditService* Edit = World ? World->GetSubsystem<UTAComponentEditService>() : nullptr;
	if (!TestNotNull(TEXT("Services"), Service) || !TestNotNull(TEXT("Edit service"), Edit))
	{
		return false;
	}
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	GI->Init();
	World->SetGameInstance(GI);
	UTAProjectSubsystem* Project = GI->GetSubsystem<UTAProjectSubsystem>();
	if (!TestNotNull(TEXT("Project subsystem"), Project))
	{
		World->SetGameInstance(nullptr);
		GI->Shutdown();
		return false;
	}
	Project->NewProject();
	Service->SetGeoToWorldOverrideForTest(&TestGeoToWorld);
	Edit->ClearHistory();

	const FString TempPath = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation"), TEXT("TA_ComponentEdit.tajson")));

	// ---- Every kind of edit is one undo step ----
	const FGuid BuildingId = Service->CreateFromDraw(ETAComponentType::Building, { At(0, 0), At(40, 0), At(40, 20), At(0, 20) });
	const FGuid TreeId = Service->CreateFromDraw(ETAComponentType::Trees, { At(80, 0) });
	TestEqual(TEXT("Two adds = 2 steps"), Edit->GetUndoCount(), 2);

	Edit->BeginInteraction(); // a slider drag
	Service->SetComponentHeight(BuildingId, 40.f);
	Service->SetComponentHeight(BuildingId, 50.f);
	Service->SetComponentHeight(BuildingId, 60.f);
	Edit->EndInteraction();
	TestEqual(TEXT("Slider drag coalesced"), Edit->GetUndoCount(), 3);
	Service->RenameComponent(TreeId, TEXT("Palm"));
	TestEqual(TEXT("Rename = 1 step"), Edit->GetUndoCount(), 4);
	const TArray<FTAPlacedComponent> AfterEdits = Project->GetProject().Components;

	// Undo everything, then redo everything: state restored exactly.
	for (int32 i = 0; i < 4; ++i)
	{
		TestTrue(TEXT("Undo"), Edit->Undo());
	}
	TestEqual(TEXT("Back to empty"), Project->GetProject().Components.Num(), 0);
	TestEqual(TEXT("Scene empty"), Service->GetActorCount(), 0);
	TestFalse(TEXT("Nothing more to undo"), Edit->Undo());
	for (int32 i = 0; i < 4; ++i)
	{
		TestTrue(TEXT("Redo"), Edit->Redo());
	}
	TestTrue(TEXT("Redo restores exactly"), SameComponents(Project->GetProject().Components, AfterEdits));
	TestEqual(TEXT("Building actor back"), Service->GetActorCount(), 1);

	// Undo of the slider drag returns to 30 m in one step.
	TestTrue(TEXT("Undo rename"), Edit->Undo());
	TestTrue(TEXT("Undo drag"), Edit->Undo());
	TestEqual(TEXT("Height back to 30"), Find(Project, BuildingId)->Height, 30.f, 1e-4f);
	TestTrue(TEXT("Redo drag"), Edit->Redo());
	TestTrue(TEXT("Redo rename"), Edit->Redo());

	// ---- Selection ----
	TestTrue(TEXT("Select tree"), Edit->Select(TreeId));
	if (ATAPointComponentLayer* Layer = Service->GetPointLayer())
	{
		TestTrue(TEXT("Layer knows the selection"), Layer->GetSelectedId() == TreeId);
		TestEqual(TEXT("Tree drawn highlighted"), Layer->GetSelectedInstanceCount(), 2);
	}
	TestTrue(TEXT("Select building"), Edit->Select(BuildingId));
	if (ATAComponentActor* A = Service->FindActor(BuildingId))
	{
		TestTrue(TEXT("Building highlighted"), A->IsSelected());
	}
	if (ATAPointComponentLayer* Layer = Service->GetPointLayer())
	{
		TestEqual(TEXT("Tree no longer highlighted"), Layer->GetSelectedInstanceCount(), 0);
	}
	TestFalse(TEXT("Unknown id not selectable"), Edit->Select(FGuid::NewGuid()));

	// Picking along a ray: straight down onto the building roof, and onto the tree.
	{
		const FVector Roof = TestGeoToWorld(At(20, 10)) + FVector(0, 0, 100000.0);
		TestTrue(TEXT("Ray picks the building"), Edit->PickAlongRay(Roof, FVector(0, 0, -1)) == BuildingId);
		const FVector OverTree = TestGeoToWorld(At(80, 0)) + FVector(0, 0, 100000.0);
		TestTrue(TEXT("Ray picks the tree instance"), Edit->PickAlongRay(OverTree, FVector(0, 0, -1)) == TreeId);
		const FVector Empty = TestGeoToWorld(At(-200, -200)) + FVector(0, 0, 100000.0);
		TestFalse(TEXT("Empty ground picks nothing"), Edit->PickAlongRay(Empty, FVector(0, 0, -1)).IsValid());
	}
	TestTrue(TEXT("Esc clears the selection"), Edit->HandleEscape());
	TestFalse(TEXT("Nothing selected"), Edit->GetSelectedId().IsValid());
	TestFalse(TEXT("Esc with nothing to do"), Edit->HandleEscape());

	// ---- Rotate: previews merge into one step; area kept; undo exact ----
	const int32 StepsBeforeRotate = Edit->GetUndoCount();
	const TArray<FTAPlacedComponent> BeforeRotate = Project->GetProject().Components;
	TestTrue(TEXT("Begin rotate"), Edit->BeginRotate(BuildingId));
	TestEqual(TEXT("Rotate mode"), (int32)Edit->GetMode(), (int32)ETAComponentEditMode::Rotate);
	Edit->UpdateRotate(30.f);
	Edit->UpdateRotate(60.f);
	Edit->UpdateRotate(90.f);
	TestTrue(TEXT("Confirm rotate"), Edit->ConfirmMode());
	TestEqual(TEXT("Rotate = 1 step"), Edit->GetUndoCount(), StepsBeforeRotate + 1);
	{
		const TArray<FTAGeoPoint>& P = Find(Project, BuildingId)->Points;
		// The 40 m east edge now runs north-south.
		const FVector2D Edge = UTAComponentEditService::GeoOffsetM(P[0], P[1]);
		TestEqual(TEXT("Rotated edge east"), Edge.X, 0.0, 0.05);
		TestEqual(TEXT("Rotated edge length"), Edge.Size(), 40.0, 0.05);
	}
	TestTrue(TEXT("Undo rotate"), Edit->Undo());
	TestTrue(TEXT("Rotate undone exactly"), SameComponents(Project->GetProject().Components, BeforeRotate));
	TestTrue(TEXT("Redo rotate"), Edit->Redo());

	TestTrue(TEXT("Rotate a tree"), Edit->BeginRotate(TreeId));
	Edit->UpdateRotate(-45.f);
	Edit->ConfirmMode();
	TestEqual(TEXT("Tree yaw wrapped"), Find(Project, TreeId)->YawDeg, 315.f, 1e-3f);

	// ---- Move: cancel leaves nothing behind; confirm moves by the offset ----
	const int32 StepsBeforeMove = Edit->GetUndoCount();
	const TArray<FTAPlacedComponent> BeforeMove = Project->GetProject().Components;
	TestTrue(TEXT("Begin move"), Edit->BeginMove(BuildingId));
	Edit->UpdateMove(50.0, 0.0);
	TestFalse(TEXT("Preview applied"), SameComponents(Project->GetProject().Components, BeforeMove));
	Edit->CancelMode();
	TestTrue(TEXT("Cancel restores exactly"), SameComponents(Project->GetProject().Components, BeforeMove));
	TestEqual(TEXT("Cancel adds no step"), Edit->GetUndoCount(), StepsBeforeMove);

	const FTAGeoPoint C0 = Centroid(Find(Project, BuildingId)->Points);
	Edit->BeginMove(BuildingId);
	Edit->UpdateMove(10.0, 5.0);
	Edit->UpdateMove(20.0, 10.0);
	TestTrue(TEXT("Enter confirms"), Edit->ConfirmMode());
	TestEqual(TEXT("Move = 1 step"), Edit->GetUndoCount(), StepsBeforeMove + 1);
	{
		const FVector2D D = UTAComponentEditService::GeoOffsetM(C0, Centroid(Find(Project, BuildingId)->Points));
		TestEqual(TEXT("Moved 20 m east"), D.X, 20.0, 0.01);
		TestEqual(TEXT("Moved 10 m north"), D.Y, 10.0, 0.01);
	}
	if (ATAComponentActor* A = Service->FindActor(BuildingId))
	{
		TestEqual(TEXT("Actor followed (X)"), A->GetComponentsBoundingBox(true).GetCenter().X,
			TestGeoToWorld(At(40, 20)).X, 5.0);
	}
	TestTrue(TEXT("Undo move"), Edit->Undo());
	TestTrue(TEXT("Move undone exactly"), SameComponents(Project->GetProject().Components, BeforeMove));

	// ---- Delete + undo puts it back in the same place of the list ----
	const TArray<FTAPlacedComponent> BeforeDelete = Project->GetProject().Components;
	Edit->Select(BuildingId);
	TestTrue(TEXT("Delete selected"), Edit->DeleteSelected());
	TestEqual(TEXT("Deleted"), Project->GetProject().Components.Num(), 1);
	TestFalse(TEXT("Selection cleared"), Edit->GetSelectedId().IsValid());
	TestTrue(TEXT("Undo delete"), Edit->Undo());
	TestTrue(TEXT("Delete undone exactly (same order)"), SameComponents(Project->GetProject().Components, BeforeDelete));
	TestEqual(TEXT("Actor back"), Service->GetActorCount(), 1);

	// A new edit clears redo.
	TestTrue(TEXT("Redo available"), Edit->CanRedo());
	Service->SetComponentOpacity(TreeId, 0.5f);
	TestFalse(TEXT("New edit clears redo"), Edit->CanRedo());

	// ---- Depth 50 ----
	for (int32 i = 0; i < 60; ++i)
	{
		Service->RenameComponent(TreeId, FString::Printf(TEXT("Tree v%d"), i));
	}
	TestEqual(TEXT("Stack capped at 50"), Edit->GetUndoCount(), UTAComponentEditService::MaxUndoSteps);

	// ---- Save -> load clears the history, and the saved file round-trips ----
	const TArray<FTAPlacedComponent> Saved = Project->GetProject().Components;
	TestTrue(TEXT("SaveAs"), Project->SaveAs(TempPath));
	TestTrue(TEXT("Load"), Project->Load(TempPath));
	TestEqual(TEXT("History cleared on load"), Edit->GetUndoCount(), 0);
	TestFalse(TEXT("Redo cleared on load"), Edit->CanRedo());
	TestTrue(TEXT("Loaded == saved"), SameComponents(Project->GetProject().Components, Saved));

	IFileManager::Get().Delete(*TempPath, false, true, true);
	IFileManager::Get().Delete(*UTAProjectSubsystem::GetAutosavePathFor(TempPath), false, true, true);
	for (int32 i = 1; i <= UTAProjectSubsystem::MaxBackups; ++i)
	{
		IFileManager::Get().Delete(*UTAProjectSubsystem::GetBackupPath(TempPath, i), false, true, true);
	}
	Service->SetGeoToWorldOverrideForTest(nullptr);
	Project->NewProject();
	World->SetGameInstance(nullptr);
	GI->Shutdown();
	return true;
}
