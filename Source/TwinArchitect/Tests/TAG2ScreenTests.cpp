#include "Misc/AutomationTest.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"
#include "Rules/TARuleSubsystem.h"
#include "Semantic/TAIfcParser.h"
#include "Tests/AutomationEditorCommon.h"
#include "UI/TAScreenControls.h"
#include "UI/TASemanticMapperScreen.h"
#include "UI/TAUseCaseDesignerScreen.h"

// G2 screens: the Use Case Designer and the Semantic Mapper widgets, driven like clicks, on top of the real rule subsystem and project.

namespace TAG2ScreenTestsPrivate
{
	struct FWorldFixture
	{
		UWorld* World = nullptr;
		UGameInstance* GI = nullptr;
		UTAProjectSubsystem* Project = nullptr;
		UTARuleSubsystem* Rules = nullptr;

		FWorldFixture()
		{
			World = FAutomationEditorCommonUtils::CreateNewMap();
			GI = NewObject<UGameInstance>(GetTransientPackage());
			GI->Init();
			if (World) { World->SetGameInstance(GI); }
			Project = GI->GetSubsystem<UTAProjectSubsystem>();
			if (Project) { Project->NewProject(); }
			Rules = World ? World->GetSubsystem<UTARuleSubsystem>() : nullptr;
		}
		~FWorldFixture()
		{
			if (World) { World->SetGameInstance(nullptr); }
			if (GI) { GI->Shutdown(); }
		}
		bool IsOk() const { return World && GI && Project && Rules; }
		void Seconds(int32 N) { for (int32 I = 0; I < N; ++I) { Rules->StepOneSecond(); } }
	};

	static FString Fixture(const TCHAR* Name) { return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Tests/Data/ifc") / Name); }
}

using namespace TAG2ScreenTestsPrivate;

#define TA_G2_TEST(ClassName, Path) \
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(ClassName, Path, EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

TA_G2_TEST(FTAScreenControlsTest, "TwinArchitect.Screens.Controls")
bool FTAScreenControlsTest::RunTest(const FString& Parameters)
{
	FWorldFixture F;
	if (!TestTrue(TEXT("fixture"), F.IsOk())) { return false; }
	// field and choice boxes call back with plain C++ lambdas
	FString Got;
	UTAFieldBox* Box = NewObject<UTAFieldBox>(F.World);
	Box->Setup(TEXT("start"), TEXT("hint"), [&Got](const FString& T) { Got = T; }, GetDefault<UTAUITheme>());
	TestEqual(TEXT("shows its text"), Box->GetText().ToString(), FString(TEXT("start")));
	Box->SimulateCommit(TEXT("changed"));
	TestEqual(TEXT("commit reaches the owner"), Got, FString(TEXT("changed")));
	FString Chosen;
	UTAChoiceBox* Combo = NewObject<UTAChoiceBox>(F.World);
	Combo->Setup({ TEXT("a"), TEXT("b") }, TEXT("a"), [&Chosen](const FString& C) { Chosen = C; });
	TestEqual(TEXT("setting up does not call back"), Chosen, FString());
	TestEqual(TEXT("selected option"), Combo->GetSelectedOption(), FString(TEXT("a")));
	Combo->SimulateChoose(TEXT("b"));
	TestEqual(TEXT("a choice reaches the owner"), Chosen, FString(TEXT("b")));

	// the IFC preview projects and picks consistently
	const FTAIfcResult R = FTAIfcParser::ParseFile(Fixture(TEXT("Building-Architecture.ifc")));
	if (!TestTrue(TEXT("sample parses"), R.bOk)) { return false; }
	TSharedPtr<FTAIfcViewerState> Viewer = MakeShared<FTAIfcViewerState>();
	Viewer->SetModel(MakeShared<FTAIfcModel>(R.Model));
	UTAIfcPreviewView* View = NewObject<UTAIfcPreviewView>(F.World);
	View->SetViewer(Viewer);
	int32 Index = INDEX_NONE;
	for (int32 E = 0; E < R.Model.Elements.Num(); ++E) { if (R.Model.Elements[E].IndexCount > 0) { Index = E; break; } }
	if (TestTrue(TEXT("an element with geometry"), Index != INDEX_NONE))
	{
		const FVector Centre = R.Model.Elements[Index].Bounds.GetCenter();
		FVector2D Pixel; double Depth = 0.0;
		TestTrue(TEXT("its centre projects in front of the camera"), View->Project(Centre, Pixel, Depth) && Depth > 0.0);
		TestTrue(TEXT("onto the view"), Pixel.X >= 0 && Pixel.X <= View->GetChartWidth() && Pixel.Y >= 0 && Pixel.Y <= View->GetChartHeight());
		FVector O, D;
		View->MakeRay(Pixel, O, D);
		const double DistToRay = FVector::CrossProduct(Centre - O, D).Size();
		TestTrue(TEXT("the ray through that pixel passes through the centre"), DistToRay < 0.05);
		TestTrue(TEXT("and picks an element"), Viewer->PickElement(O, D) != INDEX_NONE);
	}
	TestFalse(TEXT("a point behind the camera does not project"), [&]() { FVector2D P; double D; return View->Project(Viewer->GetCameraPosition() + (Viewer->GetCameraPosition() - R.Model.Bounds.GetCenter()) * 2.0, P, D); }());

	// the graph view maps graph space to pixels and finds nodes / edges
	TSharedPtr<FTARelationshipGraph> G = MakeShared<FTARelationshipGraph>();
	FTASemanticStore Store;
	FTASemanticAsset A, B;
	A.Id = FGuid::NewGuid(); A.Name = TEXT("A"); B.Id = FGuid::NewGuid(); B.Name = TEXT("B");
	Store.Assets = { A, B };
	FTARelationship Rel;
	Rel.Id = FGuid::NewGuid(); Rel.FromId = A.Id; Rel.ToId = B.Id; Rel.Type = FName(TEXT("adjacent_to"));
	Store.Relationships = { Rel };
	G->Build(Store);
	G->Layout();
	UTAGraphView* GV = NewObject<UTAGraphView>(F.World);
	GV->SetGraph(G, INDEX_NONE, INDEX_NONE);
	const FVector2D P0 = GV->ToPixel(G->GetNodes()[0].Pos);
	TestEqual(TEXT("clicking a node finds it"), GV->HitNode(P0), 0);
	TestEqual(TEXT("clicking far away finds none"), GV->HitNode(FVector2D(-500, -500)), static_cast<int32>(INDEX_NONE));
	const FVector2D Mid = (GV->ToPixel(G->GetNodes()[0].Pos) + GV->ToPixel(G->GetNodes()[1].Pos)) * 0.5;
	TestEqual(TEXT("clicking the middle of a line finds the edge"), GV->HitEdge(Mid), 0);
	return true;
}

TA_G2_TEST(FTADesignerScreenTest, "TwinArchitect.Screens.UseCaseDesigner")
bool FTADesignerScreenTest::RunTest(const FString& Parameters)
{
	FWorldFixture F;
	if (!TestTrue(TEXT("world, project and rule subsystem"), F.IsOk())) { return false; }
	F.Rules->ReloadFromProject();
	F.Seconds(10); // warm feeds
	UTAUseCaseDesignerScreen* S = CreateWidget<UTAUseCaseDesignerScreen>(F.World, UTAUseCaseDesignerScreen::StaticClass());
	if (!TestNotNull(TEXT("the screen"), S)) { return false; }
	S->SetContextWorld(F.World);
	S->SetRules(F.Rules);
	S->ShowScreen();
	TestTrue(TEXT("showing"), S->IsShowing());
	TestEqual(TEXT("the seven blueprints are listed"), S->GetBlueprintRowsShown(), 7);
	TestEqual(TEXT("4 trigger + 7 action tiles in the palette"), S->GetPaletteTilesShown(), 11);
	TestEqual(TEXT("no use case yet"), S->GetTitleShown(), FString(TEXT("No use case")));

	// Create Flood Early Warning from its blueprint.
	S->ActionNewFromBlueprint(FName(TEXT("flood_early_warning")));
	TestEqual(TEXT("title"), S->GetTitleShown(), FString(TEXT("Flood Early Warning")));
	TestEqual(TEXT("7 blocks (1 + 2 + 4)"), S->GetBlocksShown(), 7);
	TestEqual(TEXT("4 target KPIs"), S->GetKpiTilesShown(), 4);
	TestEqual(TEXT("3 connected sources"), S->GetConnectedShown(), 3);
	TestEqual(TEXT("a Draft"), S->GetStatusChipShown(), FString(TEXT("Draft")));
	TestEqual(TEXT("the button says Deploy"), S->GetDeployButtonShown(), FString(TEXT("Deploy")));
	TestEqual(TEXT("saved into the project as it is edited"), F.Project->GetProject().UseCases.Num(), 1);
	TestEqual(TEXT("no LIVE badge yet"), S->GetLiveBadgesShown(), 0);

	// Editing through the screen's actions.
	S->ActionAddAction(ETARuleActionKind::PublicAdvisory);
	TestEqual(TEXT("an action added: 8 blocks"), S->GetBlocksShown(), 8);
	S->ActionMoveAction(4, -1);
	S->ActionRemoveAction(3);
	TestEqual(TEXT("one removed: 7 blocks"), S->GetBlocksShown(), 7);
	S->ActionAddCondition();
	S->ActionRemoveCondition(2);
	S->ActionToggleLogic();
	S->ActionToggleLogic();
	TestEqual(TEXT("still 7 blocks"), S->GetBlocksShown(), 7);

	// Deploy.
	TestTrue(TEXT("deploys"), (S->ActionDeployToggle(), S->GetStatusChipShown() == TEXT("Deployed")));
	TestEqual(TEXT("the button says Undeploy"), S->GetDeployButtonShown(), FString(TEXT("Undeploy")));
	TestEqual(TEXT("LIVE badge"), S->GetLiveBadgesShown(), 1);
	TestTrue(TEXT("the toast text"), S->GetLastMessage().Contains(TEXT("deployed to West Bay District - Doha - now monitoring")));
	TestEqual(TEXT("the project holds the deployed use case"), F.Project->GetProject().UseCases[0].Status, ETAUseCaseStatus::Deployed);
	TestEqual(TEXT("at version 1"), F.Project->GetProject().UseCases[0].Version, 1);
	TestFalse(TEXT("no redeploy bar"), S->IsRedeployBarShown());
	// An edit after deploy shows the bar; revert clears it.
	S->GetDesigner()->SetTriggerValue(30.0);
	S->Refresh();
	TestTrue(TEXT("'Changes not deployed - Redeploy'"), S->IsRedeployBarShown());
	S->ActionRevert();
	TestFalse(TEXT("revert clears it"), S->IsRedeployBarShown());

	// Test run: a dry run, results in the log.
	const int32 LinesBefore = S->GetLogLinesShown();
	S->ActionTestRun();
	TestTrue(TEXT("the test run adds log lines"), S->GetLogLinesShown() > LinesBefore);

	// A real surge: the engine fires, the work order reaches the project, the monitor tab shows it.
	F.Seconds(5); // a few calm readings first: a rule never fires on its first sample
	F.Rules->SetDemoSpeed(1.0);
	F.Rules->ForceSurge(5.0);
	F.Seconds(30);
	TestEqual(TEXT("the deployed rule fired once"), F.Rules->GetEngine().GetTriggersFired(F.Project->GetProject().UseCases[0].Id), 1);
	TestEqual(TEXT("a work order was raised into the project"), F.Project->GetProject().WorkOrders.Num(), 1);
	S->SelectTab(1);
	TestEqual(TEXT("one deployed card"), S->GetMonitorCardsShown(), 1);
	TestEqual(TEXT("one work order listed"), S->GetWorkOrdersShown(), 1);
	if (!TestTrue(TEXT("there is a work order to advance"), F.Project->GetProject().WorkOrders.Num() > 0)) { return false; }
	S->ActionAdvanceWorkOrder(F.Project->GetProject().WorkOrders[0].Id);
	TestEqual(TEXT("Start moves it to In progress"), F.Project->GetProject().WorkOrders[0].Status, ETAWorkOrderStatus::InProgress);
	S->ActionPauseResume(F.Project->GetProject().UseCases[0].Id);
	TestEqual(TEXT("paused"), F.Rules->GetEngine().Find(F.Project->GetProject().UseCases[0].Id)->Status, ETAUseCaseStatus::Paused);
	S->ActionPauseResume(F.Project->GetProject().UseCases[0].Id);

	// Undeploy; and an invalid rule cannot deploy.
	S->SelectTab(0);
	S->ActionDeployToggle();
	TestEqual(TEXT("undeployed: Draft again"), S->GetStatusChipShown(), FString(TEXT("Draft")));
	S->ActionNewBlank();
	S->ActionDeployToggle();
	TestTrue(TEXT("a blank rule is refused with the reasons"), S->GetLastMessage().Contains(TEXT("Choose a trigger source")) && S->GetLastMessage().Contains(TEXT("Add at least one action")));
	TestEqual(TEXT("and stays a draft"), S->GetStatusChipShown(), FString(TEXT("Draft")));
	bool bClosed = false;
	S->OnClose = [&bClosed]() { bClosed = true; };
	S->HideScreen();
	TestTrue(TEXT("closing calls back"), bClosed && !S->IsShowing());
	return true;
}

TA_G2_TEST(FTAMapperScreenTest, "TwinArchitect.Screens.SemanticMapper")
bool FTAMapperScreenTest::RunTest(const FString& Parameters)
{
	FWorldFixture F;
	if (!TestTrue(TEXT("world and project"), F.IsOk())) { return false; }
	UTASemanticMapperScreen* S = CreateWidget<UTASemanticMapperScreen>(F.World, UTASemanticMapperScreen::StaticClass());
	if (!TestNotNull(TEXT("the screen"), S)) { return false; }
	S->SetContextWorld(F.World);
	S->ShowScreen();
	TestEqual(TEXT("empty: no IFC loaded"), S->GetSubtitleShown(), FString(TEXT("No IFC loaded")));
	TestTrue(TEXT("the ontology tree is listed"), S->GetTreeRowsShown() > 15);

	// Import a real sample through the screen's job.
	S->ActionImport(Fixture(TEXT("Building-Architecture.ifc")));
	const double Start = FPlatformTime::Seconds();
	while (S->PollImport() && FPlatformTime::Seconds() - Start < 30.0) { FPlatformProcess::Sleep(0.01f); }
	const int32 Assets = S->GetStore().Assets.Num();
	TestTrue(TEXT("a building and its categories were imported"), Assets >= 2);
	TestEqual(TEXT("asset rows"), S->GetAssetRowsShown(), Assets);
	TestTrue(TEXT("the counters"), S->GetCountersShown().Contains(FString::Printf(TEXT("ASSETS %d"), Assets)) && S->GetCountersShown().Contains(TEXT("TAGGED 0")));
	TestTrue(TEXT("the subtitle says schema, elements and categories"), S->GetSubtitleShown().Contains(TEXT("IFC4")) && S->GetSubtitleShown().Contains(TEXT("categories")));
	TestEqual(TEXT("the project holds them"), F.Project->GetProject().Semantic.Assets.Num(), Assets);
	TestTrue(TEXT("the toast text"), S->GetLastMessage().StartsWith(TEXT("IFC linked - ")));
	TestEqual(TEXT("one IFC reference"), F.Project->GetProject().Semantic.IfcModels.Num(), 1);

	// Auto-tagging.
	S->ActionRunAutoTag();
	TestTrue(TEXT("everything is tagged"), S->GetCountersShown().Contains(FString::Printf(TEXT("TAGGED %d"), Assets)));
	TestTrue(TEXT("the toast"), S->GetLastMessage().StartsWith(TEXT("Auto-tagging complete")));

	// Edit metadata of a category and save.
	const FTASemanticAsset* Cat = S->GetStore().Assets.FindByPredicate([](const FTASemanticAsset& A) { return A.Kind == ETASemanticKind::ElementCategory; });
	if (!TestNotNull(TEXT("a category"), Cat)) { return false; }
	const FGuid CatId = Cat->Id;
	S->ActionSelectAsset(CatId);
	TestTrue(TEXT("the editor opened on it"), S->GetEditor().Get().Id == CatId);
	S->GetEditor().AddTag(TEXT("Needs review"));
	S->GetEditor().SetUserMetadata(TEXT("Inspector"), TEXT("Facilities team"));
	S->ActionSaveMetadata();
	const FTASemanticAsset* Saved = F.Project->GetProject().Semantic.Assets.FindByPredicate([&CatId](const FTASemanticAsset& A) { return A.Id == CatId; });
	TestTrue(TEXT("saved into the project, marked manual"), Saved && Saved->Tags.Contains(TEXT("#needs-review")) && Saved->UserMetadata.Contains(TEXT("Inspector")) && Saved->TagMethod == ETATagMethod::Manual);

	// 3D tab.
	S->SelectTab(1);
	TestTrue(TEXT("the legend lists the non-empty categories"), S->GetLegendRowsShown() >= 1);
	S->ActionIsolate(S->GetViewer()->GetLegend()[0].Category);
	TestEqual(TEXT("isolated"), S->GetViewer()->GetIsolated(), S->GetViewer()->GetLegend()[0].Category);
	S->ActionShowAll();
	TestEqual(TEXT("show all"), S->GetViewer()->GetIsolated(), static_cast<int32>(INDEX_NONE));
	S->ActionFit();
	const int32 RelsBefore = F.Project->GetProject().Semantic.Relationships.Num();
	S->ActionPlaceInTwin();
	TestTrue(TEXT("placed and linked (a clicked / project site is used when the IFC has no location)"), F.Project->GetProject().Semantic.IfcModels.Num() == 1 && F.Project->GetProject().Semantic.IfcModels[0].bPlacedInTwin);
	AddInfo(FString::Printf(TEXT("Place in twin said: %s"), *S->GetLastMessage()));
	TestTrue(TEXT("a located_in relationship was added"), F.Project->GetProject().Semantic.Relationships.Num() > RelsBefore);

	// Relationships tab.
	S->SelectTab(2);
	S->ActionSelectNode(0);
	S->ActionSelectNode(0);
	S->ActionSelectEdge(0);
	S->ActionDeleteSelectedEdge();
	TestTrue(TEXT("an imported relationship cannot be deleted from the inspector"), S->GetLastMessage().Contains(TEXT("re-import")));

	// Ask AI.
	S->SelectTab(0);
	S->ActionAsk(TEXT("How many element categories are there?"));
	TestTrue(TEXT("a factual question is answered locally"), S->GetAnswer().Contains(TEXT("element categories")));
	S->ActionAsk(TEXT("Write me a poem about the building"));
	TestTrue(TEXT("a question that needs the AI says it is not connected"), S->GetAnswer().Contains(TEXT("not connected")));

	// A bad file reports the sentence and changes nothing.
	const int32 Before = S->GetStore().Assets.Num();
	S->ActionImport(TEXT("D:/nope/missing.ifc"));
	const double Start2 = FPlatformTime::Seconds();
	while (S->PollImport() && FPlatformTime::Seconds() - Start2 < 30.0) { FPlatformProcess::Sleep(0.01f); }
	TestTrue(TEXT("the error is shown"), S->GetLastMessage().Contains(TEXT("Could not read this IFC")));
	TestEqual(TEXT("and nothing changed"), S->GetStore().Assets.Num(), Before);

	IFileManager::Get().DeleteDirectory(*FPaths::ConvertRelativePathToFull(UTAProjectSubsystem::GetProjectsDir() / F.Project->GetProject().ProjectId.ToString(EGuidFormats::DigitsWithHyphens)), false, true);
	return true;
}
