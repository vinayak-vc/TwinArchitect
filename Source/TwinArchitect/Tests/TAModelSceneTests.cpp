#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetTree.h"
#include "Camera/TAPlayerController.h"
#include "Components/TAComponentActor.h" // TASelectedDataIndex
#include "Components/Button.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/VerticalBox.h"
#include "Components/TAComponentEditService.h"
#include "Components/TAComponentService.h"
#include "Components/TADrawTool.h"
#include "Core/TAProjectMetrics.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Models/TAModelActor.h"
#include "Models/TAModelLibrary.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/TAModelTestKit.h"
#include "Tests/TATestIsolation.h"
#include "UI/TAAccordionWidget.h"
#include "UI/TAComponentRowWidget.h"
#include "UI/TAConfirmDialogWidget.h"
#include "UI/TAHudWidget.h"
#include "UI/TAPanelComponents.h"
#include "UI/TAPanelModels.h"

// BT-52 (card 51): 3D models in the scene - placement, the card-39 tools, save / load, the My 3D models panel,
// the HUD badge and the click-to-place flow.

using namespace TAModelTestKit;

namespace TAModelSceneTestsPrivate
{
	/** Equirectangular stand-in for the ArcGIS mapping (no map in headless tests). */
	static FVector TestGeoToWorld(const FTAGeoPoint& P)
	{
		constexpr double Lat0 = 25.30;
		constexpr double Lon0 = 51.52;
		const double X = (P.Lon - Lon0) * 111320.0 * FMath::Cos(FMath::DegreesToRadians(Lat0)) * 100.0;
		const double Y = -(P.Lat - Lat0) * 110540.0 * 100.0;
		return FVector(X, Y, P.Alt * 100.0);
	}

	static FTAGeoPoint EastOf(double EastM)
	{
		return { 25.30, 51.52 + EastM / (111320.0 * FMath::Cos(FMath::DegreesToRadians(25.30))), 0.0 };
	}

	static const FTAPlacedComponent* FindComponent(const UTAProjectSubsystem* Project, const FGuid& Id)
	{
		return Project->GetProject().Components.FindByPredicate([&Id](const FTAPlacedComponent& C) { return C.Id == Id; });
	}

	static int32 CountModels(const UTAProjectSubsystem* Project)
	{
		int32 N = 0;
		for (const FTAPlacedComponent& C : Project->GetProject().Components)
		{
			N += C.Type == ETAComponentType::Model ? 1 : 0;
		}
		return N;
	}

	/** Presses a button of the confirm dialog (0 = first). The click handlers are private UFUNCTIONs, so go through reflection like Slate would. */
	static void PressDialogButton(UTAConfirmDialogWidget* Dialog, int32 Index)
	{
		if (UFunction* Fn = Dialog ? Dialog->FindFunction(*FString::Printf(TEXT("OnButton%dClicked"), Index)) : nullptr)
		{
			Dialog->ProcessEvent(Fn, nullptr);
		}
	}

	static FGlbSpec BoxSpec(const FVector3f& Half = FVector3f(2.f, 1.5f, 1.f))
	{
		FGlbSpec S;
		S.Meshes.Add(MakeBox(Half));
		return S;
	}

	/** A world with the component services, a game instance, a library in a temp folder and (optionally) the panels. */
	struct FSceneFixture
	{
		UWorld* World = nullptr;
		UTAComponentService* Service = nullptr;
		UTAComponentEditService* Edit = nullptr;
		UGameInstance* GI = nullptr;
		UTAProjectSubsystem* Project = nullptr;
		UTAModelLibrary* Lib = nullptr;
		UTAPanelModels* Panel = nullptr;
		UTAPanelComponents* ComponentsPanel = nullptr;
		UTAComponentRowWidget* Row = nullptr;
		UTAConfirmDialogWidget* Dialog = nullptr;
		TArray<TSharedRef<SWidget>> Slates;
		FString Dir;
		FString Sources;
		bool bOk = false;

		FSceneFixture(const TCHAR* Label, bool bWidgets)
		{
			World = FAutomationEditorCommonUtils::CreateNewMap();
			Service = World ? World->GetSubsystem<UTAComponentService>() : nullptr;
			Edit = World ? World->GetSubsystem<UTAComponentEditService>() : nullptr;
			if (!Service || !Edit)
			{
				return;
			}
			// Widgets first: their outer is then the world (a bare test GameInstance has no world context).
			if (bWidgets)
			{
				Panel = CreateWidget<UTAPanelModels>(World, UTAPanelModels::StaticClass());
				ComponentsPanel = CreateWidget<UTAPanelComponents>(World, UTAPanelComponents::StaticClass());
				Row = CreateWidget<UTAComponentRowWidget>(World, UTAComponentRowWidget::StaticClass());
				Dialog = CreateWidget<UTAConfirmDialogWidget>(World, UTAConfirmDialogWidget::StaticClass());
			}
			GI = NewObject<UGameInstance>(GetTransientPackage());
			GI->Init();
			World->SetGameInstance(GI);
			Project = GI->GetSubsystem<UTAProjectSubsystem>();
			Lib = GI->GetSubsystem<UTAModelLibrary>();
			if (!Project || !Lib || (bWidgets && (!Panel || !ComponentsPanel || !Row || !Dialog)))
			{
				return;
			}
			Dir = MakeTempDir(Label);
			Sources = Dir / TEXT("Sources");
			IFileManager::Get().MakeDirectory(*Sources, true);
			Lib->SetRootDirOverride(Dir / TEXT("Models")); // never the real Saved/Models
			Project->NewProject();
			Service->SetGeoToWorldOverrideForTest(&TestGeoToWorld);
			Edit->ClearHistory();
			if (bWidgets)
			{
				// Keep the Slate widgets alive: dropping them runs NativeDestruct, which unbinds the panels.
				Slates.Add(Panel->TakeWidget());
				Slates.Add(ComponentsPanel->TakeWidget());
				Slates.Add(Row->TakeWidget());
				Slates.Add(Dialog->TakeWidget());
				Panel->SetConfirmDialogForTest(Dialog);
			}
			bOk = true;
		}

		~FSceneFixture()
		{
			Slates.Reset();
			if (Service) { Service->SetGeoToWorldOverrideForTest(nullptr); }
			if (Project) { Project->NewProject(); }
			if (World) { World->SetGameInstance(nullptr); }
			if (GI) { GI->Shutdown(); }
			if (!Dir.IsEmpty()) { IFileManager::Get().DeleteDirectory(*Dir, false, true); }
		}

		FTAModelImportResult Import(const TCHAR* FileName, const FGlbSpec& Spec) const
		{
			return Lib->ImportFile(WriteTempFile(Sources, FileName, BuildGlb(Spec)));
		}
	};
}

// ---------------------------------------------------------------------------------------------
// Placement: three sample models, the card-39 tools, save / load, metrics
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelPlacementTest, "TwinArchitect.Models.Scene.Placement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAModelPlacementTest::RunTest(const FString& Parameters)
{
	using namespace TAModelSceneTestsPrivate;

	FSceneFixture F(TEXT("ModelPlace"), false);
	if (!TestTrue(TEXT("scene set up"), F.bOk)) { return false; }

	// Three sample models: a box (2 x 4 x 3 m), a small pyramid (2 m: below the 3 m floor -> auto-scaled) and a two-part model (12 m wide).
	FGlbSpec PyramidSpec;
	PyramidSpec.Meshes.Add(MakePyramid(2.f, 2.f, 2.f));
	FGlbSpec TwinSpec;
	TwinSpec.Meshes.Add(MakeBox(FVector3f(1.f, 1.f, 1.f)));
	TwinSpec.NodesJson = TEXT("{\"mesh\":0},{\"mesh\":0,\"translation\":[10,0,0]}");
	TwinSpec.SceneNodes = TEXT("0,1");
	const FTAModelImportResult Box = F.Import(TEXT("Box.glb"), BoxSpec());
	const FTAModelImportResult Pyramid = F.Import(TEXT("Pyramid.glb"), PyramidSpec);
	const FTAModelImportResult Twin = F.Import(TEXT("Twin.glb"), TwinSpec);
	if (!TestTrue(TEXT("3 sample models import"), Box.bOk && Pyramid.bOk && Twin.bOk)) { return false; }
	TestEqual(TEXT("library holds 3"), F.Lib->GetCount(), 3);

	const FGuid BoxId = F.Service->CreateModelFromDraw(Box.Entry.Id, EastOf(0.0), false);
	const FGuid PyramidId = F.Service->CreateModelFromDraw(Pyramid.Entry.Id, EastOf(50.0), false);
	const FGuid TwinId = F.Service->CreateModelFromDraw(Twin.Entry.Id, EastOf(100.0), false);
	if (!TestTrue(TEXT("3 placements"), BoxId.IsValid() && PyramidId.IsValid() && TwinId.IsValid())) { return false; }
	TestEqual(TEXT("3 components in the project"), CountModels(F.Project), 3);
	TestEqual(TEXT("3 model actors"), F.Service->GetModelActorCount(), 3);

	const FTAPlacedComponent* B = FindComponent(F.Project, BoxId);
	const FTAPlacedComponent* P = FindComponent(F.Project, PyramidId);
	const FTAPlacedComponent* T = FindComponent(F.Project, TwinId);
	if (!TestTrue(TEXT("stored"), B && P && T)) { return false; }
	TestTrue(TEXT("type is Model"), B->Type == ETAComponentType::Model);
	TestEqual(TEXT("stores the library id"), B->ModelId, Box.Entry.Id);
	TestEqual(TEXT("named after the model"), B->Name, FString(TEXT("Box 1")));
	TestEqual(TEXT("one point"), B->Points.Num(), 1);
	TestEqual(TEXT("box keeps its real size"), B->Scale, 1.f, 1e-4f);
	TestEqual(TEXT("a 2 m pyramid is scaled up to the 3 m floor"), P->Scale, 1.5f, 1e-4f);
	TestEqual(TEXT("a 12 m model is left alone"), T->Scale, 1.f, 1e-4f);

	ATAModelActor* BoxActor = F.Service->FindModelActor(BoxId);
	ATAModelActor* PyramidActor = F.Service->FindModelActor(PyramidId);
	ATAModelActor* TwinActor = F.Service->FindModelActor(TwinId);
	if (!TestTrue(TEXT("actors exist"), BoxActor && PyramidActor && TwinActor)) { return false; }
	TestFalse(TEXT("box shows its mesh"), BoxActor->IsPlaceholder());
	TestEqual(TEXT("box triangles"), BoxActor->GetTriangleCount(), 12);
	TestEqual(TEXT("pyramid triangles"), PyramidActor->GetTriangleCount(), 6);
	TestEqual(TEXT("twin triangles"), TwinActor->GetTriangleCount(), 24);
	TestTrue(TEXT("box sits at its point (X)"), FMath::IsNearlyEqual(BoxActor->GetActorLocation().X, TestGeoToWorld(EastOf(0.0)).X, 1.0));
	TestTrue(TEXT("pyramid sits at its point (X)"), FMath::IsNearlyEqual(PyramidActor->GetActorLocation().X, TestGeoToWorld(EastOf(50.0)).X, 1.0));
	TestEqual(TEXT("the pyramid actor carries the auto scale"), PyramidActor->GetActorScale3D().X, 1.5, 1e-3);
	UDynamicMeshComponent* BoxMesh = BoxActor->GetMeshComponent();
	if (TestNotNull(TEXT("mesh component"), BoxMesh))
	{
		TestTrue(TEXT("collision only for queries (never blocks the camera)"), BoxMesh->GetCollisionEnabled() == ECollisionEnabled::QueryOnly);
	}

	// Bounds follow the model's real size (2 x 4 x 3 m, in cm) and its scale.
	FBox Bounds(ForceInit);
	if (TestTrue(TEXT("bounds"), F.Service->GetComponentBounds(BoxId, Bounds)))
	{
		const FVector Size = Bounds.GetSize();
		TestTrue(TEXT("bounds = 200 x 400 x 300 cm"), FMath::IsNearlyEqual(Size.X, 200.0, 10.0) && FMath::IsNearlyEqual(Size.Y, 400.0, 10.0) && FMath::IsNearlyEqual(Size.Z, 300.0, 10.0));
	}

	// ---- Names count up per model ----
	const FGuid Box2 = F.Service->CreateModelFromDraw(Box.Entry.Id, EastOf(10.0), false);
	TestEqual(TEXT("second box"), FindComponent(F.Project, Box2)->Name, FString(TEXT("Box 2")));
	TestTrue(TEXT("remove box 1"), F.Service->RemoveComponent(BoxId));
	const FGuid Box3 = F.Service->CreateModelFromDraw(Box.Entry.Id, EastOf(20.0), false);
	TestEqual(TEXT("numbering continues after the highest"), FindComponent(F.Project, Box3)->Name, FString(TEXT("Box 3")));
	TestNull(TEXT("the removed placement's actor is gone"), F.Service->FindModelActor(BoxId));
	TestEqual(TEXT("4 actors"), F.Service->GetModelActorCount(), 4);
	F.Service->RemoveComponent(Box2);
	F.Service->RemoveComponent(Box3);

	// ---- Refusals ----
	TestFalse(TEXT("unknown library id"), F.Service->CreateModelFromDraw(TEXT("deadbeef"), EastOf(0.0), false).IsValid());
	TestFalse(TEXT("hostile library id"), F.Service->CreateModelFromDraw(TEXT("../../x"), EastOf(0.0), false).IsValid());
	TestFalse(TEXT("empty library id"), F.Service->CreateModelFromDraw(FString(), EastOf(0.0), false).IsValid());
	TestFalse(TEXT("latitude 999"), F.Service->CreateModelFromDraw(Pyramid.Entry.Id, { 999.0, 51.52, 0.0 }, false).IsValid());
	TestFalse(TEXT("NaN longitude"), F.Service->CreateModelFromDraw(Pyramid.Entry.Id, { 25.3, std::numeric_limits<double>::quiet_NaN(), 0.0 }, false).IsValid());
	TestFalse(TEXT("CreateFromDraw cannot make a model"), F.Service->CreateFromDraw(ETAComponentType::Model, { EastOf(0.0) }, false).IsValid());
	TestEqual(TEXT("still 2 models"), CountModels(F.Project), 2);

	// ---- Yaw / scale / opacity / visibility / selection ----
	TestTrue(TEXT("rotate"), F.Service->SetComponentYaw(PyramidId, 90.f));
	TestEqual(TEXT("yaw stored"), FindComponent(F.Project, PyramidId)->YawDeg, 90.f, 1e-3f);
	TestEqual(TEXT("actor turned"), PyramidActor->GetActorRotation().Yaw, 90.0, 0.01);
	TestTrue(TEXT("rotate negative"), F.Service->SetComponentYaw(PyramidId, -90.f));
	TestEqual(TEXT("yaw wrapped to 270"), FindComponent(F.Project, PyramidId)->YawDeg, 270.f, 1e-3f);

	TestTrue(TEXT("scale"), F.Service->SetComponentScale(PyramidId, 2.5f));
	TestEqual(TEXT("scale stored"), FindComponent(F.Project, PyramidId)->Scale, 2.5f, 1e-4f);
	TestEqual(TEXT("actor scaled"), PyramidActor->GetActorScale3D().X, 2.5, 1e-3);
	TestTrue(TEXT("scale 1e9 accepted but clamped"), F.Service->SetComponentScale(PyramidId, 1.0e9f));
	TestEqual(TEXT("clamped to the maximum"), FindComponent(F.Project, PyramidId)->Scale, UTAComponentService::MaxModelScale, 1e-3f);
	TestTrue(TEXT("scale 0 accepted but clamped"), F.Service->SetComponentScale(PyramidId, 0.f));
	TestEqual(TEXT("clamped to the minimum"), FindComponent(F.Project, PyramidId)->Scale, UTAComponentService::MinModelScale, 1e-6f);
	TestTrue(TEXT("negative scale clamped"), F.Service->SetComponentScale(PyramidId, -4.f) && FindComponent(F.Project, PyramidId)->Scale == UTAComponentService::MinModelScale);
	F.Service->SetComponentScale(PyramidId, 2.5f);
	F.Service->SetComponentScale(PyramidId, std::numeric_limits<float>::quiet_NaN());
	TestEqual(TEXT("NaN leaves the scale alone"), FindComponent(F.Project, PyramidId)->Scale, 2.5f, 1e-4f);
	F.Service->SetComponentScale(PyramidId, std::numeric_limits<float>::infinity());
	TestEqual(TEXT("infinity leaves the scale alone"), FindComponent(F.Project, PyramidId)->Scale, 2.5f, 1e-4f);
	TestFalse(TEXT("unknown id"), F.Service->SetComponentScale(FGuid::NewGuid(), 2.f));
	const FGuid TreeId = F.Service->CreateFromDraw(ETAComponentType::Trees, { EastOf(200.0) }, false);
	TestFalse(TEXT("scale only applies to models"), F.Service->SetComponentScale(TreeId, 2.f));
	TestEqual(TEXT("the tree's scale is untouched"), FindComponent(F.Project, TreeId)->Scale, 1.f, 1e-6f);

	TestTrue(TEXT("opacity"), F.Service->SetComponentOpacity(PyramidId, 0.5f));
	if (UMaterialInstanceDynamic* Mat = PyramidActor->GetMaterial(0))
	{
		TestEqual(TEXT("material opacity follows the placement"), Mat->K2_GetScalarParameterValue(TEXT("Opacity")), 0.5f, 1e-3f);
	}
	else
	{
		AddError(TEXT("the model has no material (is /Game/Materials/M_TA_Facade available?)"));
	}
	TestTrue(TEXT("hide"), F.Service->SetComponentVisible(PyramidId, false));
	TestTrue(TEXT("hidden in game"), PyramidActor->IsHidden());
	TestFalse(TEXT("no collision while hidden"), PyramidActor->GetActorEnableCollision());
	TestTrue(TEXT("show"), F.Service->SetComponentVisible(PyramidId, true));
	TestFalse(TEXT("visible again"), PyramidActor->IsHidden());
	TestTrue(TEXT("collision back"), PyramidActor->GetActorEnableCollision());

	F.Service->SetHighlightedId(PyramidId);
	TestTrue(TEXT("highlighted"), PyramidActor->IsSelected());
	TestFalse(TEXT("others are not"), TwinActor->IsSelected());
	// The accent is read from custom primitive data slot 0 (owner PIE: a selected model showed no visible change).
	{
		const TArray<float>& SelectedData = PyramidActor->GetMeshComponent()->GetCustomPrimitiveData().Data;
		TestTrue(TEXT("selected: custom primitive data slot 0 = 1"), SelectedData.IsValidIndex(TASelectedDataIndex) && SelectedData[TASelectedDataIndex] == 1.f);
		const TArray<float>& OtherData = TwinActor->GetMeshComponent()->GetCustomPrimitiveData().Data;
		TestTrue(TEXT("not selected: slot 0 = 0"), !OtherData.IsValidIndex(TASelectedDataIndex) || OtherData[TASelectedDataIndex] == 0.f);
	}
	F.Service->SetHighlightedId(FGuid());
	TestFalse(TEXT("highlight cleared"), PyramidActor->IsSelected());
	{
		const TArray<float>& ClearedData = PyramidActor->GetMeshComponent()->GetCustomPrimitiveData().Data;
		TestTrue(TEXT("cleared: slot 0 back to 0"), ClearedData.IsValidIndex(TASelectedDataIndex) && ClearedData[TASelectedDataIndex] == 0.f);
	}

	// ---- Metrics / label ----
	const FTAProjectMetrics Metrics = FTAProjectMetrics::Compute(F.Project->GetProject());
	TestEqual(TEXT("dashboard counts the models"), Metrics.Components.GetCount(ETAComponentType::Model), 2);
	TestEqual(TEXT("and the tree"), Metrics.Components.GetCount(ETAComponentType::Trees), 1);
	TestEqual(TEXT("total"), Metrics.Components.TotalCount, 3);
	TestEqual(TEXT("11 component kinds are tracked"), FTAComponentMetrics::TypeCount, 11);
	TestEqual(TEXT("label"), FTAProjectMetrics::GetComponentTypeLabel(ETAComponentType::Model), FString(TEXT("3D models")));

	// ---- Save -> new -> load keeps ids, scale, yaw and the models ----
	const FString Path = F.Dir / TEXT("models.tajson");
	F.Service->SetComponentYaw(TwinId, 33.f);
	F.Service->SetComponentScale(TwinId, 0.5f);
	TestTrue(TEXT("SaveAs"), F.Project->SaveAs(Path));
	F.Project->NewProject();
	TestEqual(TEXT("scene cleared"), F.Service->GetModelActorCount(), 0);
	TestTrue(TEXT("Load"), F.Project->Load(Path));
	TestEqual(TEXT("both models back"), CountModels(F.Project), 2);
	TestEqual(TEXT("both actors back"), F.Service->GetModelActorCount(), 2);
	const FTAPlacedComponent* T2 = FindComponent(F.Project, TwinId);
	if (TestNotNull(TEXT("twin reloaded"), T2))
	{
		TestEqual(TEXT("library id survives"), T2->ModelId, Twin.Entry.Id);
		TestEqual(TEXT("scale survives"), T2->Scale, 0.5f, 1e-4f);
		TestEqual(TEXT("yaw survives"), T2->YawDeg, 33.f, 1e-3f);
	}
	if (ATAModelActor* Reloaded = F.Service->FindModelActor(TwinId))
	{
		TestFalse(TEXT("reloaded model is the real mesh"), Reloaded->IsPlaceholder());
		TestEqual(TEXT("reloaded triangles"), Reloaded->GetTriangleCount(), 24);
		TestEqual(TEXT("reloaded scale"), Reloaded->GetActorScale3D().X, 0.5, 1e-3);
	}
	else
	{
		AddError(TEXT("the twin model actor did not come back"));
	}

	// ---- A model that left the library is drawn as a red placeholder, still selectable and deletable ----
	TestTrue(TEXT("remove the pyramid from the library"), F.Lib->RemoveModel(Pyramid.Entry.Id));
	F.Service->Reconcile(true);
	if (ATAModelActor* Missing = F.Service->FindModelActor(PyramidId))
	{
		TestTrue(TEXT("placeholder for a missing model"), Missing->IsPlaceholder());
		TestEqual(TEXT("placeholder is a box"), Missing->GetTriangleCount(), 12);
		TestTrue(TEXT("the placement is still in the project"), FindComponent(F.Project, PyramidId) != nullptr);
		TestTrue(TEXT("and can be deleted"), F.Service->RemoveComponent(PyramidId));
	}
	else
	{
		AddError(TEXT("no actor for the placement of a missing model"));
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Card-39 tools: select, rotate, move, delete, undo / redo, pick by ray
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelEditToolsTest, "TwinArchitect.Models.Scene.EditTools",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAModelEditToolsTest::RunTest(const FString& Parameters)
{
	using namespace TAModelSceneTestsPrivate;

	FSceneFixture F(TEXT("ModelEdit"), false);
	if (!TestTrue(TEXT("scene set up"), F.bOk)) { return false; }
	const FTAModelImportResult Box = F.Import(TEXT("Box.glb"), BoxSpec());
	if (!TestTrue(TEXT("import"), Box.bOk)) { return false; }
	const FGuid Id = F.Service->CreateModelFromDraw(Box.Entry.Id, EastOf(0.0), false);
	if (!TestTrue(TEXT("placed"), Id.IsValid())) { return false; }
	ATAModelActor* Actor = F.Service->FindModelActor(Id);
	if (!TestNotNull(TEXT("actor"), Actor)) { return false; }

	// Select -> highlight on the actor.
	TestTrue(TEXT("select"), F.Edit->Select(Id));
	TestEqual(TEXT("selected id"), F.Edit->GetSelectedId(), Id);
	TestTrue(TEXT("the actor is highlighted"), Actor->IsSelected());
	F.Edit->ClearSelection();
	TestFalse(TEXT("highlight cleared"), Actor->IsSelected());

	// Pick by ray: down through the box's top, and a miss beside it. (Sync-cooked collision on a small model.)
	const FVector Centre = Actor->GetActorLocation();
	const FGuid Hit = F.Edit->PickAlongRay(Centre + FVector(0, 0, 50000.0), FVector(0, 0, -1));
	TestEqual(TEXT("a ray from above picks the model"), Hit, Id);
	const FGuid Miss = F.Edit->PickAlongRay(Centre + FVector(100000.0, 100000.0, 50000.0), FVector(0, 0, -1));
	TestFalse(TEXT("a ray beside it picks nothing"), Miss.IsValid());

	// Rotate: preview, confirm, one undo step.
	F.Edit->ClearHistory();
	TestTrue(TEXT("begin rotate"), F.Edit->BeginRotate(Id));
	F.Edit->UpdateRotate(45.f);
	TestEqual(TEXT("preview turns the actor"), Actor->GetActorRotation().Yaw, 45.0, 0.01);
	TestTrue(TEXT("confirm"), F.Edit->ConfirmMode());
	TestEqual(TEXT("yaw stored"), FindComponent(F.Project, Id)->YawDeg, 45.f, 1e-3f);
	TestEqual(TEXT("one undo step for the rotation"), F.Edit->GetUndoCount(), 1);
	TestTrue(TEXT("undo rotation"), F.Edit->Undo());
	TestEqual(TEXT("yaw back"), FindComponent(F.Project, Id)->YawDeg, 0.f, 1e-3f);
	TestEqual(TEXT("actor back"), F.Service->FindModelActor(Id)->GetActorRotation().Yaw, 0.0, 0.01);

	// Cancel a rotation: nothing is left behind.
	F.Edit->ClearHistory();
	F.Edit->BeginRotate(Id);
	F.Edit->UpdateRotate(90.f);
	F.Edit->CancelMode();
	TestEqual(TEXT("cancel restores the yaw"), FindComponent(F.Project, Id)->YawDeg, 0.f, 1e-3f);
	TestEqual(TEXT("cancel leaves no undo step"), F.Edit->GetUndoCount(), 0);

	// Move: 20 m east.
	const FTAGeoPoint Before = FindComponent(F.Project, Id)->Points[0];
	TestTrue(TEXT("begin move"), F.Edit->BeginMove(Id));
	F.Edit->UpdateMove(20.0, 0.0);
	TestTrue(TEXT("confirm move"), F.Edit->ConfirmMode());
	const FTAGeoPoint After = FindComponent(F.Project, Id)->Points[0];
	const FVector2D Offset = UTAComponentEditService::GeoOffsetM(Before, After);
	TestTrue(TEXT("moved 20 m east"), FMath::IsNearlyEqual(Offset.X, 20.0, 0.05) && FMath::IsNearlyEqual(Offset.Y, 0.0, 0.05));
	TestEqual(TEXT("the actor followed (+2000 cm)"), F.Service->FindModelActor(Id)->GetActorLocation().X - Centre.X, 2000.0, 2.0);
	TestTrue(TEXT("undo move"), F.Edit->Undo());
	TestEqual(TEXT("point back"), FindComponent(F.Project, Id)->Points[0].Lon, Before.Lon, 1e-9);

	// Delete -> undo -> redo, with the same id and the model's own settings.
	F.Service->SetComponentScale(Id, 3.f);
	F.Service->SetComponentYaw(Id, 120.f);
	F.Edit->ClearHistory();
	TestTrue(TEXT("delete"), F.Edit->DeleteComponent(Id));
	TestEqual(TEXT("project empty"), CountModels(F.Project), 0);
	TestEqual(TEXT("actor removed"), F.Service->GetModelActorCount(), 0);
	TestTrue(TEXT("undo delete"), F.Edit->Undo());
	TestEqual(TEXT("model back"), CountModels(F.Project), 1);
	const FTAPlacedComponent* Restored = FindComponent(F.Project, Id);
	if (TestNotNull(TEXT("same id back"), Restored))
	{
		TestEqual(TEXT("library id restored"), Restored->ModelId, Box.Entry.Id);
		TestEqual(TEXT("scale restored"), Restored->Scale, 3.f, 1e-4f);
		TestEqual(TEXT("yaw restored"), Restored->YawDeg, 120.f, 1e-3f);
	}
	TestEqual(TEXT("actor back"), F.Service->GetModelActorCount(), 1);
	TestTrue(TEXT("redo delete"), F.Edit->Redo());
	TestEqual(TEXT("deleted again"), CountModels(F.Project), 0);
	TestTrue(TEXT("undo again"), F.Edit->Undo());
	TestEqual(TEXT("and back"), F.Service->GetModelActorCount(), 1);

	// Selected + Delete key path.
	F.Edit->Select(Id);
	TestTrue(TEXT("DeleteSelected"), F.Edit->DeleteSelected());
	TestEqual(TEXT("selection deleted"), CountModels(F.Project), 0);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Hostile project data: a hand-edited project file must not crash or blow up the scene
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelHostileProjectTest, "TwinArchitect.Models.Scene.HostileProject",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAModelHostileProjectTest::RunTest(const FString& Parameters)
{
	using namespace TAModelSceneTestsPrivate;

	FSceneFixture F(TEXT("ModelHostile"), false);
	if (!TestTrue(TEXT("scene set up"), F.bOk)) { return false; }
	const FTAModelImportResult Box = F.Import(TEXT("Box.glb"), BoxSpec());
	if (!TestTrue(TEXT("import"), Box.bOk)) { return false; }

	auto Add = [&](const FString& ModelId, float Scale, float Yaw, float Opacity, const TArray<FTAGeoPoint>& Points)
	{
		FTAPlacedComponent C;
		C.Id = FGuid::NewGuid();
		C.Type = ETAComponentType::Model;
		C.Name = TEXT("Hostile");
		C.ModelId = ModelId;
		C.Scale = Scale;
		C.YawDeg = Yaw;
		C.Opacity = Opacity;
		C.Points = Points;
		F.Project->AddComponent(C);
		return C.Id;
	};
	const float NaN = std::numeric_limits<float>::quiet_NaN();
	const float Inf = std::numeric_limits<float>::infinity();

	const FGuid NanScale = Add(Box.Entry.Id, NaN, 0.f, 1.f, { EastOf(0.0) });
	const FGuid InfScale = Add(Box.Entry.Id, Inf, 0.f, 1.f, { EastOf(30.0) });
	const FGuid HugeScale = Add(Box.Entry.Id, 1.0e30f, 0.f, 1.f, { EastOf(60.0) });
	const FGuid NegScale = Add(Box.Entry.Id, -5.f, 0.f, 1.f, { EastOf(90.0) });
	const FGuid NanYaw = Add(Box.Entry.Id, 1.f, NaN, 1.f, { EastOf(120.0) });
	const FGuid NanOpacity = Add(Box.Entry.Id, 1.f, 0.f, NaN, { EastOf(150.0) });
	const FGuid Traversal = Add(TEXT("../../../Windows"), 1.f, 0.f, 1.f, { EastOf(180.0) });
	const FGuid Unknown = Add(TEXT("deadbeefdeadbeef"), 1.f, 0.f, 1.f, { EastOf(210.0) });
	const FGuid NoPoints = Add(Box.Entry.Id, 1.f, 0.f, 1.f, {});
	const FGuid BadLatLon = Add(Box.Entry.Id, 1.f, 0.f, 1.f, { { 9999.0, 51.52, 0.0 } });
	F.Service->Reconcile(true);

	auto Scale = [&](const FGuid& Id)
	{
		const ATAModelActor* A = F.Service->FindModelActor(Id);
		return A ? A->GetActorScale3D().X : -1.0;
	};
	TestEqual(TEXT("NaN scale falls back to 1"), Scale(NanScale), 1.0, 1e-3);
	TestEqual(TEXT("infinite scale falls back to 1"), Scale(InfScale), 1.0, 1e-3);
	TestEqual(TEXT("huge scale is clamped to 10000"), Scale(HugeScale), 10000.0, 1.0);
	TestEqual(TEXT("negative scale is clamped to the minimum"), Scale(NegScale), 0.001, 1e-6);
	if (const ATAModelActor* A = F.Service->FindModelActor(NanYaw))
	{
		TestTrue(TEXT("NaN yaw falls back to 0"), FMath::IsFinite(A->GetActorRotation().Yaw) && FMath::IsNearlyZero(A->GetActorRotation().Yaw, 1e-3));
	}
	else
	{
		AddError(TEXT("no actor for the NaN yaw placement"));
	}
	if (const ATAModelActor* A = F.Service->FindModelActor(NanOpacity))
	{
		TestFalse(TEXT("NaN opacity does not crash"), A->IsPlaceholder());
	}
	if (const ATAModelActor* A = F.Service->FindModelActor(Traversal))
	{
		TestTrue(TEXT("a traversal id shows the placeholder"), A->IsPlaceholder());
	}
	else
	{
		AddError(TEXT("no placeholder for the traversal id"));
	}
	if (const ATAModelActor* A = F.Service->FindModelActor(Unknown))
	{
		TestTrue(TEXT("an unknown id shows the placeholder"), A->IsPlaceholder());
	}
	TestNull(TEXT("no point: no actor"), F.Service->FindModelActor(NoPoints));
	TestNull(TEXT("an out-of-range point: no actor"), F.Service->FindModelActor(BadLatLon));
	TestTrue(TEXT("every placement stays in the project (nothing silently dropped)"), CountModels(F.Project) == 10);

	// Scale slider helpers never produce NaN even for hostile values.
	for (const float V : { NaN, Inf, -Inf, 1.0e30f, -1.0e30f, 0.f })
	{
		TestTrue(TEXT("ScaleToSlider is finite and in range"), FMath::IsFinite(UTAComponentRowWidget::ScaleToSlider(V))
			&& UTAComponentRowWidget::ScaleToSlider(V) >= 0.f && UTAComponentRowWidget::ScaleToSlider(V) <= 1.f);
		TestTrue(TEXT("SliderToScale is finite and in range"), FMath::IsFinite(UTAComponentRowWidget::SliderToScale(V))
			&& UTAComponentRowWidget::SliderToScale(V) >= UTAComponentService::MinModelScale && UTAComponentRowWidget::SliderToScale(V) <= UTAComponentService::MaxModelScale);
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Pure: placement scale, row scale slider
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelScaleHelpersTest, "TwinArchitect.Models.Scene.ScaleHelpers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAModelScaleHelpersTest::RunTest(const FString& Parameters)
{
	// Auto scale on placement: the largest side is brought into 3 - 300 m.
	TestEqual(TEXT("10 m is left alone"), UTAComponentService::SuggestPlacementScale(FVector(10, 10, 10)), 1.f, 1e-6f);
	TestEqual(TEXT("exactly 3 m is left alone"), UTAComponentService::SuggestPlacementScale(FVector(3, 1, 1)), 1.f, 1e-6f);
	TestEqual(TEXT("exactly 300 m is left alone"), UTAComponentService::SuggestPlacementScale(FVector(1, 300, 1)), 1.f, 1e-6f);
	TestEqual(TEXT("1.5 m is doubled to 3 m"), UTAComponentService::SuggestPlacementScale(FVector(1.5, 1, 0.2)), 2.f, 1e-4f);
	TestEqual(TEXT("30 cm is x10"), UTAComponentService::SuggestPlacementScale(FVector(0.3, 0.1, 0.1)), 10.f, 1e-3f);
	TestEqual(TEXT("600 m is halved"), UTAComponentService::SuggestPlacementScale(FVector(600, 10, 10)), 0.5f, 1e-4f);
	TestEqual(TEXT("30 km is x0.01 (the floor)"), UTAComponentService::SuggestPlacementScale(FVector(30000, 1, 1)), 0.01f, 1e-6f);
	TestEqual(TEXT("1 mm is clamped to x1000"), UTAComponentService::SuggestPlacementScale(FVector(0.001, 0.001, 0.001)), 1000.f, 1e-3f);
	TestEqual(TEXT("zero size -> 1"), UTAComponentService::SuggestPlacementScale(FVector::ZeroVector), 1.f, 1e-6f);
	TestEqual(TEXT("NaN size -> 1"), UTAComponentService::SuggestPlacementScale(FVector(std::numeric_limits<double>::quiet_NaN(), 5, 5)), 1.f, 1e-6f);
	TestEqual(TEXT("infinite size -> 1"), UTAComponentService::SuggestPlacementScale(FVector(std::numeric_limits<double>::infinity(), 5, 5)), 1.f, 1e-6f);
	TestEqual(TEXT("negative size -> 1"), UTAComponentService::SuggestPlacementScale(FVector(-4, -4, -4)), 1.f, 1e-6f);

	// The row's scale slider is logarithmic over 0.01x - 1000x.
	TestEqual(TEXT("slider 0 = 0.01x"), UTAComponentRowWidget::SliderToScale(0.f), 0.01f, 1e-6f);
	TestEqual(TEXT("slider 1 = 1000x"), UTAComponentRowWidget::SliderToScale(1.f), 1000.f, 0.01f);
	TestEqual(TEXT("1x sits at 0.4 of the track"), UTAComponentRowWidget::ScaleToSlider(1.f), 0.4f, 1e-4f);
	TestEqual(TEXT("0.01x -> 0"), UTAComponentRowWidget::ScaleToSlider(0.01f), 0.f, 1e-6f);
	TestEqual(TEXT("1000x -> 1"), UTAComponentRowWidget::ScaleToSlider(1000.f), 1.f, 1e-5f);
	TestEqual(TEXT("below the range clamps"), UTAComponentRowWidget::ScaleToSlider(0.f), 0.f, 1e-6f);
	TestEqual(TEXT("above the range clamps"), UTAComponentRowWidget::ScaleToSlider(1.0e9f), 1.f, 1e-6f);
	TestEqual(TEXT("slider below 0 clamps"), UTAComponentRowWidget::SliderToScale(-3.f), 0.01f, 1e-6f);
	TestEqual(TEXT("slider above 1 clamps"), UTAComponentRowWidget::SliderToScale(7.f), 1000.f, 0.01f);
	float Last = -1.f;
	for (const float S : { 0.01f, 0.05f, 0.5f, 1.f, 1.5f, 2.f, 12.5f, 100.f, 250.f, 1000.f })
	{
		const float Slider = UTAComponentRowWidget::ScaleToSlider(S);
		TestTrue(*FString::Printf(TEXT("x%g: the slider position increases with the scale"), S), Slider > Last);
		Last = Slider;
		TestEqual(*FString::Printf(TEXT("x%g round-trips"), S), UTAComponentRowWidget::SliderToScale(Slider) / S, 1.f, 2e-3f);
	}
	TestEqual(TEXT("x1.50"), UTAComponentRowWidget::FormatScale(1.5f), FString(TEXT("x1.50")));
	TestEqual(TEXT("x12.5"), UTAComponentRowWidget::FormatScale(12.5f), FString(TEXT("x12.5")));
	TestEqual(TEXT("x250"), UTAComponentRowWidget::FormatScale(250.f), FString(TEXT("x250")));
	TestEqual(TEXT("x0.05"), UTAComponentRowWidget::FormatScale(0.05f), FString(TEXT("x0.05")));
	TestEqual(TEXT("x1000"), UTAComponentRowWidget::FormatScale(1000.f), FString(TEXT("x1000")));

	TestTrue(TEXT("a model row shows the Scale slider"), UTAComponentRowWidget::GetSizeSliderKind(ETAComponentType::Model) == ETARowSizeSlider::Scale);
	TestTrue(TEXT("buildings still show Height"), UTAComponentRowWidget::GetSizeSliderKind(ETAComponentType::Building) == ETARowSizeSlider::Height);
	TestTrue(TEXT("trees still show none"), UTAComponentRowWidget::GetSizeSliderKind(ETAComponentType::Trees) == ETARowSizeSlider::None);
	float Min = -1.f, Max = -1.f;
	UTAComponentRowWidget::GetSizeRange(ETAComponentType::Model, Min, Max);
	TestTrue(TEXT("scale slider runs 0..1"), Min == 0.f && Max == 1.f);
	TestEqual(TEXT("type label"), UTAPanelComponents::GetTypeLabel(ETAComponentType::Model), FString(TEXT("3D models")));

	// "ta.draw model" is not a draw command: a model needs a library id, so only the panel can start it.
	TOptional<ETAComponentType> Type;
	ETADrawMode Mode = ETADrawMode::Point;
	TestFalse(TEXT("ta.draw model is refused"), ATAPlayerController::ParseDrawArgument(TEXT("model"), Type, Mode));
	TestFalse(TEXT("ta.draw Model is refused"), ATAPlayerController::ParseDrawArgument(TEXT("Model"), Type, Mode));
	TestTrue(TEXT("other types still parse"), ATAPlayerController::ParseDrawArgument(TEXT("tree"), Type, Mode) && Type.IsSet());
	return true;
}

// ---------------------------------------------------------------------------------------------
// The Placed components row for a model
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelRowTest, "TwinArchitect.Models.Scene.ComponentRow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAModelRowTest::RunTest(const FString& Parameters)
{
	using namespace TAModelSceneTestsPrivate;

	FSceneFixture F(TEXT("ModelRow"), true);
	if (!TestTrue(TEXT("scene set up"), F.bOk)) { return false; }
	const FTAModelImportResult Box = F.Import(TEXT("Box.glb"), BoxSpec());
	if (!TestTrue(TEXT("import"), Box.bOk)) { return false; }
	const FGuid Id = F.Service->CreateModelFromDraw(Box.Entry.Id, EastOf(0.0), false);
	if (!TestTrue(TEXT("placed"), Id.IsValid())) { return false; }

	TestEqual(TEXT("the Placed components list shows the model"), F.ComponentsPanel->GetItemCount(), 1);
	UTAComponentListItem* Item = F.ComponentsPanel->GetItem(0);
	if (!TestNotNull(TEXT("list item"), Item)) { return false; }
	F.Row->BindToItem(Item);
	TestEqual(TEXT("row name"), F.Row->GetDisplayedName(), FString(TEXT("Box 1")));
	TestTrue(TEXT("row shows the Scale slider"), F.Row->GetSizeSliderKind() == ETARowSizeSlider::Scale);
	TestEqual(TEXT("slider label"), F.Row->GetSizeLabelText(), FString(TEXT("Scale")));
	TestEqual(TEXT("slider value x1.00"), F.Row->GetSizeValueText(), FString(TEXT("x1.00")));

	// One drag = one undo step; the project gets the scale, the label follows.
	F.Edit->ClearHistory();
	F.Row->OnSliderCaptureBegin();
	F.Row->OnSizeChanged(UTAComponentRowWidget::ScaleToSlider(2.f));
	F.Row->OnSizeChanged(UTAComponentRowWidget::ScaleToSlider(3.f));
	F.Row->OnSizeChanged(UTAComponentRowWidget::ScaleToSlider(4.f));
	F.Row->OnSliderCaptureEnd();
	TestEqual(TEXT("scale applied"), FindComponent(F.Project, Id)->Scale, 4.f, 0.01f);
	TestEqual(TEXT("label x4.00"), F.Row->GetSizeValueText(), FString(TEXT("x4.00")));
	TestEqual(TEXT("one drag = one undo step"), F.Edit->GetUndoCount(), 1);
	TestEqual(TEXT("the actor is 4x"), F.Service->FindModelActor(Id)->GetActorScale3D().X, 4.0, 0.01);
	TestTrue(TEXT("undo"), F.Edit->Undo());
	TestEqual(TEXT("scale back"), FindComponent(F.Project, Id)->Scale, 1.f, 1e-4f);

	// Opacity still works on a model (the material follows).
	F.Row->OnSliderCaptureBegin();
	F.Row->OnOpacityChanged(0.25f);
	F.Row->OnSliderCaptureEnd();
	TestEqual(TEXT("opacity applied"), FindComponent(F.Project, Id)->Opacity, 0.25f, 1e-4f);
	TestEqual(TEXT("25%"), F.Row->GetOpacityValueText(), FString(TEXT("25%")));
	return true;
}

// ---------------------------------------------------------------------------------------------
// The My 3D models panel
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelPanelTest, "TwinArchitect.Models.Panel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAModelPanelTest::RunTest(const FString& Parameters)
{
	using namespace TAModelSceneTestsPrivate;

	FSceneFixture F(TEXT("ModelPanel"), true);
	if (!TestTrue(TEXT("scene set up"), F.bOk)) { return false; }
	UTAPanelModels* P = F.Panel;

	// Empty state.
	TestEqual(TEXT("no rows"), P->GetRowCount(), 0);
	TestTrue(TEXT("empty-state line shown"), P->IsEmptyStateVisible());
	TestEqual(TEXT("empty-state text"), UTAPanelModels::GetEmptyText(), FString(TEXT("No 3D models yet — use Import model to add a .glb or .gltf file.")));
	TestEqual(TEXT("hint"), P->GetHintString(), UTAPanelModels::GetHintText());
	TestNotNull(TEXT("Import model button"), P->GetImportButton());
	TestTrue(TEXT("the library is the game instance's"), P->GetLibrary() == F.Lib);

	TArray<int32> Counts;
	P->OnCountChanged.AddLambda([&Counts](int32 N) { Counts.Add(N); });

	// A refused file: reason on the status line, nothing added.
	const FTAModelImportResult Bad = P->ImportFromPath(F.Sources / TEXT("nope.glb"));
	TestFalse(TEXT("missing file refused"), Bad.bOk);
	TestTrue(TEXT("status says not imported"), P->GetStatusText().StartsWith(TEXT("Not imported:")));
	TestEqual(TEXT("still no rows"), P->GetRowCount(), 0);
	const FString JunkPath = WriteTempFile(F.Sources, TEXT("junk.glb"), Utf8Bytes(TEXT("this is not a glb file at all, just text")));
	TestFalse(TEXT("junk refused"), P->ImportFromPath(JunkPath).bOk);
	TestTrue(TEXT("status gives the reason"), P->GetStatusText().Len() > 20);
	TestTrue(TEXT("the status line is bounded"), P->GetStatusText().Len() <= 200);

	// A good file.
	const FString GoodPath = WriteTempFile(F.Sources, TEXT("Tower Block.glb"), BuildGlb(BoxSpec()));
	const FTAModelImportResult Good = P->ImportFromPath(GoodPath);
	if (!TestTrue(TEXT("import"), Good.bOk)) { AddError(Good.Error); return false; }
	TestEqual(TEXT("one row"), P->GetRowCount(), 1);
	TestEqual(TEXT("row id"), P->GetRowId(0), Good.Entry.Id);
	TestEqual(TEXT("row name = file name"), P->GetRowName(0), FString(TEXT("Tower Block")));
	TestEqual(TEXT("row stats text"), P->GetRowStats(0), UTAPanelModels::FormatStats(Good.Entry));
	TestTrue(TEXT("stats mention the triangles"), P->GetRowStats(0).StartsWith(TEXT("12 triangles")));
	TestTrue(TEXT("stats show metres"), P->GetRowStats(0).Contains(TEXT("2.0")) && P->GetRowStats(0).Contains(TEXT("4.0")) && P->GetRowStats(0).EndsWith(TEXT(" m")));
	TestTrue(TEXT("the row has a thumbnail"), P->RowHasThumbnail(0));
	TestFalse(TEXT("empty state hidden"), P->IsEmptyStateVisible());
	TestTrue(TEXT("status says imported"), P->GetStatusText().StartsWith(TEXT("Imported Tower Block")));
	TestNotNull(TEXT("place button"), P->GetRowPlaceButton(0));
	TestNotNull(TEXT("delete button"), P->GetRowDeleteButton(0));
	TestNull(TEXT("no button for a missing row"), P->GetRowPlaceButton(5));
	TestEqual(TEXT("count event fired with the library size"), Counts.Num() > 0 ? Counts.Last() : -1, 1);

	// A second and third model; the list follows the library.
	FGlbSpec PyramidSpec;
	PyramidSpec.Meshes.Add(MakePyramid(5.f, 5.f, 5.f));
	TestTrue(TEXT("import 2"), P->ImportFromPath(WriteTempFile(F.Sources, TEXT("Pyramid.glb"), BuildGlb(PyramidSpec))).bOk);
	TestTrue(TEXT("import 3"), P->ImportFromPath(WriteTempFile(F.Sources, TEXT("Cube.glb"), BuildGlb(BoxSpec(FVector3f(1.f, 1.f, 1.f))))).bOk);
	TestEqual(TEXT("three rows"), P->GetRowCount(), 3);
	TestEqual(TEXT("badge count"), Counts.Last(), 3);
	TestEqual(TEXT("rows are in import order"), P->GetRowName(2), FString(TEXT("Cube")));
	// A change made behind the panel's back (the library itself) refreshes it too.
	TestTrue(TEXT("import straight into the library"), F.Lib->ImportFile(WriteTempFile(F.Sources, TEXT("Direct.glb"), BuildGlb(PyramidSpec))).bOk);
	TestEqual(TEXT("the panel followed the library"), P->GetRowCount(), 4);
	TestTrue(TEXT("remove straight from the library"), F.Lib->RemoveModel(F.Lib->GetModels()[3].Id));
	TestEqual(TEXT("and back to three"), P->GetRowCount(), 3);

	// Click-to-place state (the controller side is tested separately).
	TestFalse(TEXT("unknown model cannot be armed"), P->BeginPlacing(TEXT("deadbeef")));
	TestFalse(TEXT("not placing"), P->IsPlacing());
	const FString Id0 = P->GetRowId(0);
	TestTrue(TEXT("arm"), P->BeginPlacing(Id0));
	TestTrue(TEXT("placing"), P->IsPlacing() && P->GetPlacingId() == Id0);
	TestTrue(TEXT("hint names the model"), P->GetHintString().Contains(TEXT("Tower Block")));
	P->CancelPlacing();
	TestFalse(TEXT("cancelled"), P->IsPlacing());
	TestEqual(TEXT("hint restored"), P->GetHintString(), UTAPanelModels::GetHintText());
	// Clicking the row arms; clicking the armed row again cancels.
	P->GetRowPlaceButton(0)->OnClicked.Broadcast();
	TestTrue(TEXT("row click arms"), P->IsPlacing() && P->GetPlacingId() == Id0);
	P->GetRowPlaceButton(0)->OnClicked.Broadcast();
	TestFalse(TEXT("second click cancels"), P->IsPlacing());
	P->GetRowPlaceButton(1)->OnClicked.Broadcast();
	TestTrue(TEXT("another row arms that model"), P->IsPlacing() && P->GetPlacingId() == P->GetRowId(1));
	P->HandleDrawEnded(true);
	TestFalse(TEXT("the end of the placement disarms"), P->IsPlacing());

	// ---- Delete: always asks; Cancel keeps; Delete removes the model AND its placed copies (one undo step) ----
	P->SetConfirmDialogForTest(nullptr); // a panel outside a HUD with no dialog of its own
	TestFalse(TEXT("no dialog available: nothing is deleted"), P->RequestDelete(Id0));
	TestEqual(TEXT("library untouched"), F.Lib->GetCount(), 3);
	P->SetConfirmDialogForTest(F.Dialog);

	const FGuid CopyA = F.Service->CreateModelFromDraw(Id0, EastOf(0.0), false);
	const FGuid CopyB = F.Service->CreateModelFromDraw(Id0, EastOf(20.0), false);
	const FGuid OtherModel = F.Service->CreateModelFromDraw(P->GetRowId(1), EastOf(40.0), false);
	const FGuid Tree = F.Service->CreateFromDraw(ETAComponentType::Trees, { EastOf(60.0) }, false);
	TestEqual(TEXT("two copies counted"), P->CountPlacedCopies(Id0), 2);
	TestEqual(TEXT("other model counted separately"), P->CountPlacedCopies(P->GetRowId(1)), 1);
	TestEqual(TEXT("unknown id has none"), P->CountPlacedCopies(TEXT("deadbeef")), 0);
	F.Edit->ClearHistory();

	TestTrue(TEXT("RequestDelete shows the dialog"), P->RequestDelete(Id0));
	TestTrue(TEXT("dialog is up"), F.Dialog->IsShowingDialog());
	TestEqual(TEXT("nothing deleted yet"), F.Lib->GetCount(), 3);
	PressDialogButton(F.Dialog, 1); // Cancel
	TestFalse(TEXT("dialog closed"), F.Dialog->IsShowingDialog());
	TestEqual(TEXT("Cancel keeps the model"), F.Lib->GetCount(), 3);
	TestEqual(TEXT("Cancel keeps the copies"), P->CountPlacedCopies(Id0), 2);

	TestTrue(TEXT("ask again"), P->RequestDelete(Id0));
	PressDialogButton(F.Dialog, 0); // Delete
	TestEqual(TEXT("model deleted"), F.Lib->GetCount(), 2);
	TestNull(TEXT("entry gone"), F.Lib->Find(Id0));
	TestEqual(TEXT("rows follow"), P->GetRowCount(), 2);
	TestEqual(TEXT("placed copies removed"), P->CountPlacedCopies(Id0), 0);
	TestEqual(TEXT("the other model's placement stays"), P->CountPlacedCopies(P->GetRowId(0)), 1);
	TestTrue(TEXT("the tree stays"), FindComponent(F.Project, Tree) != nullptr);
	TestEqual(TEXT("two model actors left (other model + nothing else)"), F.Service->GetModelActorCount(), 1);
	TestEqual(TEXT("whole delete is one undo step"), F.Edit->GetUndoCount(), 1);
	TestTrue(TEXT("status says deleted"), P->GetStatusText().StartsWith(TEXT("Deleted")));
	TestEqual(TEXT("badge follows"), Counts.Last(), 2);
	TestFalse(TEXT("model folder is gone from disk"), IFileManager::Get().DirectoryExists(*(F.Lib->GetRootDir() / Id0)));

	// Undo brings the placements back - as red placeholders, because the model itself is gone.
	TestTrue(TEXT("undo"), F.Edit->Undo());
	TestEqual(TEXT("both copies are back in the project"), CountModels(F.Project), 3);
	const ATAModelActor* RestoredA = F.Service->FindModelActor(CopyA);
	const ATAModelActor* RestoredB = F.Service->FindModelActor(CopyB);
	if (TestTrue(TEXT("their actors are back"), RestoredA && RestoredB))
	{
		TestTrue(TEXT("as placeholders"), RestoredA->IsPlaceholder() && RestoredB->IsPlaceholder());
	}
	TestNotNull(TEXT("the other model is untouched"), F.Service->FindModelActor(OtherModel));
	TestFalse(TEXT("the other model still shows its mesh"), F.Service->FindModelActor(OtherModel)->IsPlaceholder());

	// Deleting while armed disarms.
	TestTrue(TEXT("arm the remaining model"), P->BeginPlacing(P->GetRowId(0)));
	TestTrue(TEXT("delete it directly"), P->DeleteModel(P->GetRowId(0)));
	TestFalse(TEXT("deleting the armed model disarms"), P->IsPlacing());
	TestFalse(TEXT("deleting an unknown id fails"), P->DeleteModel(TEXT("deadbeef")));
	TestFalse(TEXT("deleting a hostile id fails"), P->DeleteModel(TEXT("../..")));
	return true;
}

// ---------------------------------------------------------------------------------------------
// Click a model, click the map: the controller flow
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelPlaceFlowTest, "TwinArchitect.Models.PlaceFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAModelPlaceFlowTest::RunTest(const FString& Parameters)
{
	using namespace TAModelSceneTestsPrivate;

	FSceneFixture F(TEXT("ModelFlow"), true);
	if (!TestTrue(TEXT("scene set up"), F.bOk)) { return false; }
	ATAPlayerController* PC = F.World->SpawnActor<ATAPlayerController>();
	if (!TestNotNull(TEXT("controller"), PC)) { return false; }
	PC->SetShiftHeldForTest(false);

	const FTAModelImportResult Box = F.Import(TEXT("Box.glb"), BoxSpec());
	if (!TestTrue(TEXT("import"), Box.bOk)) { PC->Destroy(); return false; }
	const FString Id = Box.Entry.Id;

	// One click = one placement; the tool ends and the panel disarms.
	F.Panel->BeginPlacing(Id);
	PC->StartPlacingModel(Id, F.Panel);
	UTADrawTool* Tool = PC->GetDrawTool();
	if (!TestNotNull(TEXT("draw tool"), Tool)) { PC->Destroy(); return false; }
	TestTrue(TEXT("draw mode on"), PC->IsDrawModeActive());
	TestTrue(TEXT("a model is placed with the point tool"), Tool->GetMode() == ETADrawMode::Point);
	FString Pending;
	TestTrue(TEXT("pending model id"), PC->GetPendingModelId(Pending) && Pending == Id);
	ETAComponentType PendingType = ETAComponentType::Building;
	TestTrue(TEXT("pending type is Model"), PC->GetPendingComponentType(PendingType) && PendingType == ETAComponentType::Model);
	Tool->AddVertex({ 25.3000, 51.5200, 0.0 });
	TestEqual(TEXT("one model placed"), CountModels(F.Project), 1);
	TestEqual(TEXT("one actor"), F.Service->GetModelActorCount(), 1);
	TestFalse(TEXT("tool ended"), PC->IsDrawModeActive());
	TestFalse(TEXT("no pending model"), PC->GetPendingModelId(Pending));
	TestFalse(TEXT("the panel disarmed"), F.Panel->IsPlacing());
	if (CountModels(F.Project) == 1)
	{
		const FTAPlacedComponent& C = F.Project->GetProject().Components[0];
		TestEqual(TEXT("placed model is the library model"), C.ModelId, Id);
		TestEqual(TEXT("named"), C.Name, FString(TEXT("Box 1")));
		TestTrue(TEXT("at the clicked point"), FMath::IsNearlyEqual(C.Points[0].Lat, 25.3000, 1e-9) && FMath::IsNearlyEqual(C.Points[0].Lon, 51.5200, 1e-9));
	}

	// Shift keeps the model armed: place several, release Shift, the next click is the last.
	PC->StartPlacingModel(Id, F.Panel);
	PC->SetShiftHeldForTest(true);
	Tool->AddVertex({ 25.3010, 51.5210, 0.0 });
	TestTrue(TEXT("shift: still armed"), PC->IsDrawModeActive() && Tool->IsActive());
	TestTrue(TEXT("shift: still the same model"), PC->GetPendingModelId(Pending) && Pending == Id);
	Tool->AddVertex({ 25.3012, 51.5212, 0.0 });
	TestEqual(TEXT("shift: 3 models so far"), CountModels(F.Project), 3);
	PC->SetShiftHeldForTest(false);
	Tool->AddVertex({ 25.3014, 51.5214, 0.0 });
	TestEqual(TEXT("4 models"), CountModels(F.Project), 4);
	TestFalse(TEXT("tool ends without Shift"), PC->IsDrawModeActive());
	TestEqual(TEXT("names count up"), F.Project->GetProject().Components.Last().Name, FString(TEXT("Box 4")));

	// Cancel (Esc) places nothing and tells the panel.
	F.Panel->BeginPlacing(Id);
	PC->StartPlacingModel(Id, F.Panel);
	PC->CancelDrawing();
	TestFalse(TEXT("cancelled: tool off"), PC->IsDrawModeActive());
	TestFalse(TEXT("cancelled: nothing pending"), PC->GetPendingModelId(Pending));
	TestFalse(TEXT("cancelled: panel disarmed"), F.Panel->IsPlacing());
	TestEqual(TEXT("cancelled: still 4 models"), CountModels(F.Project), 4);

	// Picking a component type from the Components grid replaces the model placement.
	F.Panel->BeginPlacing(Id);
	PC->StartPlacingModel(Id, F.Panel);
	PC->StartDrawingComponent(ETAComponentType::Trees);
	TestFalse(TEXT("the model is no longer pending"), PC->GetPendingModelId(Pending));
	TestFalse(TEXT("the panel was told"), F.Panel->IsPlacing());
	TestTrue(TEXT("trees are pending"), PC->GetPendingComponentType(PendingType) && PendingType == ETAComponentType::Trees);
	PC->CancelDrawing();

	// A model that is deleted while armed: the click places nothing and does not crash.
	const FTAModelImportResult Doomed = F.Import(TEXT("Doomed.glb"), BoxSpec());
	if (TestTrue(TEXT("import another"), Doomed.bOk))
	{
		PC->StartPlacingModel(Doomed.Entry.Id, F.Panel);
		F.Lib->RemoveModel(Doomed.Entry.Id);
		Tool->AddVertex({ 25.3020, 51.5220, 0.0 });
		TestEqual(TEXT("a deleted model is not placed"), CountModels(F.Project), 4);
		TestFalse(TEXT("and the tool is off"), PC->IsDrawModeActive());
	}

	PC->Destroy();
	return true;
}

// ---------------------------------------------------------------------------------------------
// HUD: the section, its badge and Delete through the HUD's own dialog
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelHudTest, "TwinArchitect.Models.Hud",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAModelHudTest::RunTest(const FString& Parameters)
{
	using namespace TAModelSceneTestsPrivate;

	// Badge format.
	TestEqual(TEXT("badge 0"), UTAAccordionWidget::FormatModelsTitle(0), FString(TEXT("My 3D models (0)")));
	TestEqual(TEXT("badge 3"), UTAAccordionWidget::FormatModelsTitle(3), FString(TEXT("My 3D models (3)")));
	TestEqual(TEXT("badge 200"), UTAAccordionWidget::FormatModelsTitle(200), FString(TEXT("My 3D models (200)")));
	TestEqual(TEXT("a negative count shows 0"), UTAAccordionWidget::FormatModelsTitle(-4), FString(TEXT("My 3D models (0)")));

	FTATestIsolation Isolation; // the HUD reads settings; keep them away from the real files
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTAHudWidget* Hud = CreateWidget<UTAHudWidget>(World, UTAHudWidget::StaticClass());
	if (!TestNotNull(TEXT("hud"), Hud)) { return false; }
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	GI->Init();
	World->SetGameInstance(GI);
	UTAModelLibrary* Lib = GI->GetSubsystem<UTAModelLibrary>();
	UTAProjectSubsystem* Project = GI->GetSubsystem<UTAProjectSubsystem>();
	const FString Dir = MakeTempDir(TEXT("ModelHud"));
	if (!TestNotNull(TEXT("library"), Lib) || !TestNotNull(TEXT("project"), Project))
	{
		World->SetGameInstance(nullptr);
		GI->Shutdown();
		return false;
	}
	Lib->SetRootDirOverride(Dir / TEXT("Models"));
	Project->NewProject();

	{
		TSharedRef<SWidget> HudSlate = Hud->TakeWidget();
		UTAAccordionWidget* Acc = Hud->GetAccordion();
		UTAPanelModels* Panel = Hud->GetPanelModels();
		UTAConfirmDialogWidget* Dialog = Hud->GetConfirmDialog();
		if (TestNotNull(TEXT("accordion"), Acc) && TestNotNull(TEXT("models panel"), Panel) && TestNotNull(TEXT("confirm dialog"), Dialog))
		{
			if (Dialog->IsShowingDialog()) { Dialog->HideDialog(); } // an autosave-recovery prompt from the developer's own Saved folder
			TestEqual(TEXT("header badge at start"), Acc->GetHeaderTitle(ETAAccordionSection::My3DModels), FString(TEXT("My 3D models (0)")));
			TestTrue(TEXT("the panel is in the section body"), Panel->GetParent() == static_cast<UPanelWidget*>(Acc->GetSectionBody(ETAAccordionSection::My3DModels)));
			TestTrue(TEXT("empty state"), Panel->IsEmptyStateVisible());

			// Three sample models: the badge reads (3).
			FGlbSpec PyramidSpec;
			PyramidSpec.Meshes.Add(MakePyramid(4.f, 4.f, 4.f));
			FGlbSpec TwinSpec = BoxSpec();
			TwinSpec.NodesJson = TEXT("{\"mesh\":0},{\"mesh\":0,\"translation\":[8,0,0]}");
			TwinSpec.SceneNodes = TEXT("0,1");
			TestTrue(TEXT("import box"), Panel->ImportFromPath(WriteTempFile(Dir, TEXT("Box.glb"), BuildGlb(BoxSpec()))).bOk);
			TestTrue(TEXT("import pyramid"), Panel->ImportFromPath(WriteTempFile(Dir, TEXT("Pyramid.glb"), BuildGlb(PyramidSpec))).bOk);
			TestTrue(TEXT("import twin"), Panel->ImportFromPath(WriteTempFile(Dir, TEXT("Twin.glb"), BuildGlb(TwinSpec))).bOk);
			TestEqual(TEXT("header badge (3)"), Acc->GetHeaderTitle(ETAAccordionSection::My3DModels), FString(TEXT("My 3D models (3)")));
			if (TestEqual(TEXT("8 section titles"), Acc->GetSectionTitles().Num(), 8))
			{
				TestEqual(TEXT("the title list carries the badge"), Acc->GetSectionTitles()[6], FString(TEXT("My 3D models (3)")));
			}
			TestEqual(TEXT("other headers are untouched"), Acc->GetHeaderTitle(ETAAccordionSection::Layers), FString(TEXT("Layers")));
			TestEqual(TEXT("three rows"), Panel->GetRowCount(), 3);

			// Delete through the HUD's own dialog.
			TestTrue(TEXT("RequestDelete uses the HUD dialog"), Panel->RequestDelete(Panel->GetRowId(0)));
			TestTrue(TEXT("the HUD dialog is up"), Dialog->IsShowingDialog());
			PressDialogButton(Dialog, 0);
			TestEqual(TEXT("badge (2) after the delete"), Acc->GetHeaderTitle(ETAAccordionSection::My3DModels), FString(TEXT("My 3D models (2)")));
			TestEqual(TEXT("two rows"), Panel->GetRowCount(), 2);

			// SetSectionCount only touches the models header.
			Acc->SetSectionCount(ETAAccordionSection::Layers, 9);
			TestEqual(TEXT("Layers has no badge"), Acc->GetHeaderTitle(ETAAccordionSection::Layers), FString(TEXT("Layers")));
			Acc->SetSectionCount(ETAAccordionSection::My3DModels, 7);
			TestEqual(TEXT("explicit count"), Acc->GetHeaderTitle(ETAAccordionSection::My3DModels), FString(TEXT("My 3D models (7)")));
		}
	}

	World->SetGameInstance(nullptr);
	GI->Shutdown();
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}
