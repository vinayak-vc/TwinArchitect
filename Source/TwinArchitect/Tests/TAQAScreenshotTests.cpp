#include "Misc/AutomationTest.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "RenderingThread.h"
#include "Rules/TARuleSubsystem.h"
#include "Slate/WidgetRenderer.h"
#include "Tests/AutomationEditorCommon.h"
#include "TextureResource.h"
#include "Decide/TADashboardModel.h"
#include "Decide/TADecideModel.h"
#include "Twin/TABuildingIntel.h"
#include "Twin/TATwinData.h"
#include "Twin/TATwinSimService.h"
#include "UI/TAAgencyDashboard.h"
#include "UI/TABuildingIntelScreen.h"
#include "UI/TACharts.h"
#include "UI/TAConsoleWidget.h"
#include "UI/TADecideDrawer.h"
#include "UI/TAFloodInsightsDrawer.h"
#include "UI/TAGuideBar.h"
#include "UI/TAModelGallery.h"
#include "UI/TAPanelLocation.h"
#include "UI/TAToastSubsystem.h"
#include "UI/TAChatPanelWidget.h"
#include "UI/TAFloorPlanPopupWidget.h"
#include "UI/TAConfirmDialogWidget.h"
#include "UI/TAColorPickerWidget.h"
#include "UI/TAShowcaseHud.h"
#include "UI/TAHudWidget.h"
#include "UI/TAAccordionWidget.h"
#include "UI/TASettingsDialogWidget.h"
#include "UI/TABuildingNameWidget.h"
#include "UI/TACameraPathPanel.h"
#include "Camera/TACameraPaths.h"
#include "UI/TAToastWidget.h"
#include "UI/TAContextBar.h"
#include "UI/TAShortcuts.h"
#include "UI/TASemanticMapperScreen.h"
#include "UI/TAUITheme.h"
#include "UI/TAUseCaseDesignerScreen.h"

// QA (developer): renders the G2 screens off-screen to PNG files in Saved/QA so they can be LOOKED AT. Needs a real RHI: with -nullrhi (the
// normal test runs) it does nothing and passes. Run: UnrealEditor-Cmd <uproject> "-ExecCmds=Automation RunTests TwinArchitect.QA;Quit" -unattended

namespace TAQaPrivate
{
	static const FIntPoint ShotSize(1920, 1080);

	static FString OutDir() { return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("QA")); }

	/** Renders a widget to Saved/QA/<Name>.png; false when there is no RHI or the read-back failed. */
	static bool Shot(UUserWidget* W, const FString& Name, FString* OutPath = nullptr)
	{
		if (!W || !FApp::CanEverRender() || !FSlateApplication::IsInitialized()) { return false; }
		FWidgetRenderer* Renderer = new FWidgetRenderer(false, true);
		UTextureRenderTarget2D* RT = Renderer->DrawWidget(W->TakeWidget(), FVector2D(ShotSize.X, ShotSize.Y));
		FlushRenderingCommands();
		TArray<FColor> Pixels;
		bool bOk = false;
		if (RT && RT->GameThread_GetRenderTargetResource())
		{
			bOk = RT->GameThread_GetRenderTargetResource()->ReadPixels(Pixels) && Pixels.Num() == ShotSize.X * ShotSize.Y;
		}
		delete Renderer;
		if (!bOk) { return false; }
		// Overlays (drawers, dialogs) are transparent over the map: composite over a mid-tone "map" colour so they can be seen.
		for (FColor& C : Pixels)
		{
			if (C.A < 255)
			{
				const float Al = C.A / 255.f;
				C.R = (uint8)FMath::Clamp(C.R * Al + 70 * (1.f - Al), 0.f, 255.f);
				C.G = (uint8)FMath::Clamp(C.G * Al + 95 * (1.f - Al), 0.f, 255.f);
				C.B = (uint8)FMath::Clamp(C.B * Al + 110 * (1.f - Al), 0.f, 255.f);
				C.A = 255;
			}
		}
		IImageWrapperModule& IW = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		TSharedPtr<IImageWrapper> PNG = IW.CreateImageWrapper(EImageFormat::PNG);
		if (!PNG.IsValid() || !PNG->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), ShotSize.X, ShotSize.Y, ERGBFormat::BGRA, 8)) { return false; }
		const TArray64<uint8>& Data = PNG->GetCompressed();
		IFileManager::Get().MakeDirectory(*OutDir(), true);
		const FString Path = OutDir() / (Name + TEXT(".png"));
		const bool bSaved = FFileHelper::SaveArrayToFile(Data, *Path);
		if (OutPath) { *OutPath = Path; }
		return bSaved;
	}

	struct FQaWorld
	{
		UWorld* World = nullptr;
		UGameInstance* GI = nullptr;
		UTAProjectSubsystem* Project = nullptr;
		UTARuleSubsystem* Rules = nullptr;
		FQaWorld()
		{
			UTAUITheme::ApplyThemeMode(true); // QA looks at the dark glass look (the game default); the destructor restores light for the other tests
			World = FAutomationEditorCommonUtils::CreateNewMap();
			GI = NewObject<UGameInstance>(GetTransientPackage());
			GI->Init();
			if (World) { World->SetGameInstance(GI); }
			Project = GI->GetSubsystem<UTAProjectSubsystem>();
			if (Project) { Project->NewProject(); }
			Rules = World ? World->GetSubsystem<UTARuleSubsystem>() : nullptr;
			if (Rules) { Rules->ReloadFromProject(); for (int32 I = 0; I < 12; ++I) { Rules->StepOneSecond(); } }
		}
		~FQaWorld() { UTAUITheme::ApplyThemeMode(false); if (World) { World->SetGameInstance(nullptr); } if (GI) { GI->Shutdown(); } }
		bool IsOk() const { return World && GI && Project && Rules; }
		void Seconds(int32 N) { for (int32 I = 0; I < N; ++I) { Rules->StepOneSecond(); } }
	};
}

using namespace TAQaPrivate;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAQaDesignerShots, "TwinArchitect.QA.DesignerScreens", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTAQaDesignerShots::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender()) { AddInfo(TEXT("No RHI (-nullrhi): screenshots skipped.")); return true; }
	FQaWorld F;
	if (!TestTrue(TEXT("world"), F.IsOk())) { return false; }
	UTAUseCaseDesignerScreen* S = CreateWidget<UTAUseCaseDesignerScreen>(F.World, UTAUseCaseDesignerScreen::StaticClass());
	S->SetContextWorld(F.World);
	S->SetRules(F.Rules);
	S->ShowScreen();
	TestTrue(TEXT("01 empty"), Shot(S, TEXT("designer_01_empty")));
	S->ActionNewFromBlueprint(FName(TEXT("flood_early_warning")));
	TestTrue(TEXT("02 flood draft"), Shot(S, TEXT("designer_02_flood_draft")));
	S->ActionDeployToggle();
	TestTrue(TEXT("03 deployed"), Shot(S, TEXT("designer_03_deployed")));
	S->ActionTestRun();
	TestTrue(TEXT("04 test run"), Shot(S, TEXT("designer_04_test_run")));
	S->GetDesigner()->SetTriggerValue(30.0);
	S->Refresh();
	TestTrue(TEXT("05 redeploy bar"), Shot(S, TEXT("designer_05_redeploy_bar")));
	S->ActionRevert();
	S->SelectTab(1);
	TestTrue(TEXT("06 monitor calm"), Shot(S, TEXT("designer_06_monitor_calm")));
	F.Seconds(5);
	F.Rules->ForceSurge(5.0);
	F.Seconds(30);
	S->Refresh();
	TestTrue(TEXT("07 monitor surge"), Shot(S, TEXT("designer_07_monitor_surge")));
	S->SelectTab(0);
	TestTrue(TEXT("08 build after surge"), Shot(S, TEXT("designer_08_build_after_surge")));
	S->ActionNewBlank();
	TestTrue(TEXT("09 blank"), Shot(S, TEXT("designer_09_blank")));
	S->ActionNewFromBlueprint(FName(TEXT("waste_collection_optimisation")));
	TestTrue(TEXT("10 schedule trigger"), Shot(S, TEXT("designer_10_schedule")));
	S->ActionAddTrigger(ETARuleTriggerKind::Manual);
	TestTrue(TEXT("11 manual trigger"), Shot(S, TEXT("designer_11_manual")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAQaMapperShots, "TwinArchitect.QA.MapperScreens", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTAQaMapperShots::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender()) { AddInfo(TEXT("No RHI (-nullrhi): screenshots skipped.")); return true; }
	FQaWorld F;
	if (!TestTrue(TEXT("world"), F.IsOk())) { return false; }
	UTASemanticMapperScreen* S = CreateWidget<UTASemanticMapperScreen>(F.World, UTASemanticMapperScreen::StaticClass());
	S->SetContextWorld(F.World);
	S->ShowScreen();
	TestTrue(TEXT("01 empty"), Shot(S, TEXT("mapper_01_empty")));
	S->ActionImport(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Tests/Data/ifc/Building-Architecture.ifc")));
	const double Start = FPlatformTime::Seconds();
	while (S->PollImport() && FPlatformTime::Seconds() - Start < 30.0) { FPlatformProcess::Sleep(0.01f); }
	TestTrue(TEXT("02 imported"), Shot(S, TEXT("mapper_02_imported")));
	S->ActionRunAutoTag();
	if (S->GetStore().Assets.Num() > 1) { S->ActionSelectAsset(S->GetStore().Assets[1].Id); }
	TestTrue(TEXT("03 tagged + selected"), Shot(S, TEXT("mapper_03_tagged_selected")));
	S->SelectTab(1);
	TestTrue(TEXT("04 3d"), Shot(S, TEXT("mapper_04_3d")));
	if (S->GetViewer() && S->GetViewer()->GetLegend().Num() > 0) { S->ActionIsolate(S->GetViewer()->GetLegend()[0].Category); }
	TestTrue(TEXT("05 3d isolated"), Shot(S, TEXT("mapper_05_3d_isolated")));
	S->ActionShowAll();
	S->ActionPlaceInTwin();
	S->SelectTab(2);
	TestTrue(TEXT("06 relationships"), Shot(S, TEXT("mapper_06_relationships")));
	S->ActionSelectNode(0);
	TestTrue(TEXT("07 focus"), Shot(S, TEXT("mapper_07_focus")));
	S->SelectTab(0);
	S->ActionAsk(TEXT("How many element categories are there?"));
	TestTrue(TEXT("08 ask ai"), Shot(S, TEXT("mapper_08_ask_ai")));
	IFileManager::Get().DeleteDirectory(*FPaths::ConvertRelativePathToFull(UTAProjectSubsystem::GetProjectsDir() / F.Project->GetProject().ProjectId.ToString(EGuidFormats::DigitsWithHyphens)), false, true);
	return true;
}

// G1 / G3 screens that need no project state beyond a new project.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAQaG3Shots, "TwinArchitect.QA.G3Screens", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTAQaG3Shots::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender()) { AddInfo(TEXT("No RHI (-nullrhi): screenshots skipped.")); return true; }
	FQaWorld F;
	if (!TestTrue(TEXT("world"), F.IsOk())) { return false; }

	{ UTAChartGallery* W = CreateWidget<UTAChartGallery>(F.World, UTAChartGallery::StaticClass()); W->SetContextWorld(F.World); W->TakeWidget(); TestTrue(TEXT("charts"), Shot(W, TEXT("g3_01_charts"))); }
	{ UTAShortcutsOverlay* W = CreateWidget<UTAShortcutsOverlay>(F.World, UTAShortcutsOverlay::StaticClass()); W->SetContextWorld(F.World); W->TakeWidget(); W->Toggle(); TestTrue(TEXT("shortcuts"), Shot(W, TEXT("g3_02_shortcuts"))); }
	{ UTAConsoleWidget* W = CreateWidget<UTAConsoleWidget>(F.World, UTAConsoleWidget::StaticClass()); W->SetContextWorld(F.World); W->TakeWidget(); W->OpenConsole(); W->RefreshHome(); W->Refresh(); TestTrue(TEXT("console"), Shot(W, TEXT("g3_03_console"))); }
	{ UTAFloodInsightsDrawer* W = CreateWidget<UTAFloodInsightsDrawer>(F.World, UTAFloodInsightsDrawer::StaticClass()); W->SetContextWorld(F.World); W->TakeWidget(); W->OpenDrawer(); W->Advance(1.f); TestTrue(TEXT("insights"), Shot(W, TEXT("g3_04_insights_empty"))); }

	{ UTAGuideBar* W = CreateWidget<UTAGuideBar>(F.World, UTAGuideBar::StaticClass()); W->SetContextWorld(F.World); W->TakeWidget(); W->RefreshHint(); TestTrue(TEXT("guide bar"), Shot(W, TEXT("g3_09_guide_bar"))); }
	{ UTATourOverlay* W = CreateWidget<UTATourOverlay>(F.World, UTATourOverlay::StaticClass()); W->SetContextWorld(F.World); W->StartTour(); TestTrue(TEXT("tour"), Shot(W, TEXT("g3_10_tour"))); }

	{
		UTAModelGallery* W = CreateWidget<UTAModelGallery>(F.World, UTAModelGallery::StaticClass());
		W->SetContextWorld(F.World);
		W->ModelProvider = []()
		{
			TArray<FTAModelEntry> L;
			const TCHAR* Names[] = { TEXT("Villa"), TEXT("Tower"), TEXT("Garage"), TEXT("Mosque"), TEXT("Palm tree"), TEXT("Bus stop"), TEXT("Shop") };
			for (int32 I = 0; I < 7; ++I) { FTAModelEntry E; E.Id = FString::Printf(TEXT("m%d"), I); E.Name = Names[I]; E.SizeM = FVector(10 + I, 8, 5 + I); L.Add(E); }
			return L;
		};
		W->Open();
		TestTrue(TEXT("gallery"), Shot(W, TEXT("g3_11_model_gallery")));
	}
	{
		UTAContextBar* W = CreateWidget<UTAContextBar>(F.World, UTAContextBar::StaticClass());
		W->SetContextWorld(F.World);
		W->SelectionProvider = []() { FTAContextSelection S; S.bSelected = true; S.Type = ETAComponentType::Model; S.ScreenAnchor = FVector2D(900.0, 500.0); return S; };
		W->TakeWidget();
		W->Refresh();
		TestTrue(TEXT("context bar"), Shot(W, TEXT("g3_12_context_bar")));
	}

	{
		UTAToastWidget* W = CreateWidget<UTAToastWidget>(F.World, UTAToastWidget::StaticClass());
		W->SetContextWorld(F.World);
		W->TakeWidget();
		const FTAFriendlyError Fr = FTAFriendlyError::Translate(TEXT("HTTP 401 from the API"), true);
		FTAToastItem Item; Item.Id = FGuid::NewGuid(); Item.Text = Fr.Text; Item.Kind = ETAToastKind::Error; Item.Fix = Fr.Fix; Item.FixLabel = Fr.FixLabel;
		W->SetToast(Item);
		W->SetRenderOpacity(1.f);
		W->SetRenderTranslation(FVector2D::ZeroVector);
		TestTrue(TEXT("toast"), Shot(W, TEXT("g3_13_toast_fix")));
	}

	{
		UTACameraPathPanel* W = CreateWidget<UTACameraPathPanel>(F.World, UTACameraPathPanel::StaticClass());
		W->SetContextWorld(F.World);
		TArray<FTACameraPath> Paths;
		FTACameraPath P1; P1.Id = FGuid::NewGuid(); P1.Name = TEXT("Entrance");
		FTACinePose Pose; Pose.Lat = 25.3; Pose.Lon = 51.5;
		P1.Keys = { FTACameraPaths::KeyFromPose(Pose, nullptr), FTACameraPaths::KeyFromPose(Pose, &Pose), FTACameraPaths::KeyFromPose(Pose, &Pose) };
		FTACameraPath P2 = P1; P2.Id = FGuid::NewGuid(); P2.Name = TEXT("Rooftop"); P2.Keys.SetNum(1);
		Paths = { P1, P2 };
		W->PathsProvider = [Paths]() { return Paths; };
		W->TakeWidget();
		W->SetRecordingId(P2.Id);
		W->Open();
		TestTrue(TEXT("camera paths"), Shot(W, TEXT("g3_14_camera_paths")));
	}

	{
		UTAHudWidget* W = CreateWidget<UTAHudWidget>(F.World, UTAHudWidget::StaticClass());
		W->SetContextWorld(F.World);
		W->TakeWidget();
		if (UTAAccordionWidget* Acc = W->GetAccordion()) { Acc->OpenSection(ETAAccordionSection::Components); }
		TestTrue(TEXT("hud"), Shot(W, TEXT("g3_15_hud_components")));
		if (UTAAccordionWidget* Acc = W->GetAccordion()) { Acc->OpenSection(ETAAccordionSection::Layers); }
		TestTrue(TEXT("hud layers"), Shot(W, TEXT("g3_16_hud_layers")));
	}
	{
		UTASettingsDialogWidget* W = CreateWidget<UTASettingsDialogWidget>(F.World, UTASettingsDialogWidget::StaticClass());
		W->SetContextWorld(F.World);
		W->TakeWidget();
		W->SetVisibility(ESlateVisibility::Visible);
		W->SetActiveTab(ETASettingsTab::Graphics);
		TestTrue(TEXT("settings"), Shot(W, TEXT("g3_17_settings_graphics")));
	}
	{
		UTABuildingNameWidget* W = CreateWidget<UTABuildingNameWidget>(F.World, UTABuildingNameWidget::StaticClass());
		W->SetContextWorld(F.World);
		TArray<FTABuildingNames::FPlaced> P;
		const TCHAR* Names[] = { TEXT("Ezdan Towers - Tower 4"), TEXT("Olympic Tower"), TEXT("Al Qassar Tower"), TEXT("Golden Bay Tower"), TEXT("The Bentley Luxury Hotel & Suites") };
		for (int32 I = 0; I < 5; ++I) { FTABuildingNames::FPlaced X; X.Text = FTABuildingNames::PillText(Names[I]); X.Screen = FVector2D(400.0 + I * 220.0, 300.0 + (I % 2) * 120.0); P.Add(X); }
		W->Present(P);
		TestTrue(TEXT("names"), Shot(W, TEXT("g3_18_building_names")));
	}

	// Decide drawer with a synthetic run (same shapes as the unit tests).
	{
		auto Brief = [](const TCHAR* Id, const TCHAR* Name, ETABriefSeverity Sev, bool bDraft)
		{
			FTAAgencyBrief B; B.AgencyId = Id; B.AgencyName = Name; B.Severity = Sev; B.bDraftAgency = bDraft; B.Action = TEXT("Do the thing");
			B.RunLabel = TEXT("Doha - t+180 min of 180");
			B.Kpis = { { TEXT("BUILDINGS"), TEXT("370"), 370.0 }, { TEXT("PEAK DEPTH"), TEXT("2.6 m"), 2.6 }, { TEXT("X"), TEXT("1"), 1.0 } };
			return B;
		};
		FTAInsightsModel Ins; Ins.bHasRun = true; Ins.Buildings.CentreValue = 370;
		Ins.Buildings.Slices = { { TEXT("< 0.3 m"), 36, FLinearColor(0.3f, 0.7f, 0.4f) }, { TEXT("0.3-0.8 m"), 76, FLinearColor(0.9f, 0.8f, 0.2f) }, { TEXT("> 1.5 m"), 176, FLinearColor(0.8f, 0.2f, 0.2f) } };
		Ins.Sensors.CentreValue = 5; Ins.Sensors.Slices = { { TEXT("Breached"), 2, FLinearColor::Red }, { TEXT("Online"), 3, FLinearColor::Green } };
		FTASimSnapshot Snap; Snap.TimeMin = 180.f; Snap.DurationMin = 180.f; Snap.MaxDepthM = 2.6f; Snap.WetAreaHa = 341.f; Snap.ClosedLinks = 601; Snap.Reroutes.Rerouted = 347;
		Snap.Impact.RoadsClosedM = 31000.0; Snap.Impact.RoadsTotalM = 635000.0;
		const TArray<FTAAgencyBrief> Briefs = { Brief(TEXT("civil_defense"), TEXT("Civil Defense"), ETABriefSeverity::Critical, false), Brief(TEXT("mme"), TEXT("MME (draft)"), ETABriefSeverity::Medium, true), Brief(TEXT("ashghal"), TEXT("Ashghal"), ETABriefSeverity::High, false) };
		UTADecideDrawer* D = CreateWidget<UTADecideDrawer>(F.World, UTADecideDrawer::StaticClass());
		D->SetContextWorld(F.World); D->TakeWidget(); D->OpenDrawer(); D->SetModel(FTADecideModelBuilder::Build(Briefs, Ins, Snap, nullptr)); D->Advance(1.f);
		TestTrue(TEXT("decide"), Shot(D, TEXT("g3_05_decide")));

		const FTADashboardModel DM = FTADashboardBuilder::Build(Briefs[0], nullptr);
		UTAAgencyDashboard* A = CreateWidget<UTAAgencyDashboard>(F.World, UTAAgencyDashboard::StaticClass());
		A->SetContextWorld(F.World); A->TakeWidget(); A->ShowDashboard(DM);
		TestTrue(TEXT("agency"), Shot(A, TEXT("g3_06_agency_dashboard")));
	}

	// Building intelligence on the real west-bay data.
	{
		FTATwinDataset Data; FString Error;
		if (FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), Data, Error))
		{
			const FTAIntelModel M = FTABuildingIntel::Build(Data);
			UTABuildingIntelScreen* S = CreateWidget<UTABuildingIntelScreen>(F.World, UTABuildingIntelScreen::StaticClass());
			S->SetContextWorld(F.World); S->TakeWidget(); S->ShowScreen();
			S->SetModel(M, ETAIntelGroup::LandUse, {}, 0);
			TestTrue(TEXT("intel"), Shot(S, TEXT("g3_07_intel")));
			S->SetModel(M, ETAIntelGroup::HeightBand, { { ETAIntelGroup::LandUse, 0 } }, 265);
			TestTrue(TEXT("intel selection"), Shot(S, TEXT("g3_08_intel_selection")));
		}
		else { AddInfo(TEXT("West Bay data not available: intel shots skipped.")); }
	}
	IFileManager::Get().DeleteDirectory(*FPaths::ConvertRelativePathToFull(UTAProjectSubsystem::GetProjectsDir() / F.Project->GetProject().ProjectId.ToString(EGuidFormats::DigitsWithHyphens)), false, true);
	return true;
}

// Round 4 sweep: the HUD with every accordion section open.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAQaHudSweep, "TwinArchitect.QA.HudSweep", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTAQaHudSweep::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender()) { AddInfo(TEXT("No RHI (-nullrhi): screenshots skipped.")); return true; }
	FQaWorld F;
	if (!TestTrue(TEXT("world"), F.IsOk())) { return false; }
	UTAHudWidget* W = CreateWidget<UTAHudWidget>(F.World, UTAHudWidget::StaticClass());
	W->SetContextWorld(F.World);
	W->TakeWidget();
	struct FSec { ETAAccordionSection S; const TCHAR* N; };
	const FSec Secs[] = { { ETAAccordionSection::ProjectLocation, TEXT("s01_location") }, { ETAAccordionSection::AiBuilder, TEXT("s02_ai_builder") }, { ETAAccordionSection::Components, TEXT("s03_components") },
		{ ETAAccordionSection::FacadeMaterial, TEXT("s04_facade") }, { ETAAccordionSection::TimeOfDay, TEXT("s05_time") }, { ETAAccordionSection::Weather, TEXT("s06_weather") },
		{ ETAAccordionSection::My3DModels, TEXT("s07_models") }, { ETAAccordionSection::Layers, TEXT("s08_layers") } };
	for (const FSec& Sec : Secs)
	{
		if (UTAAccordionWidget* Acc = W->GetAccordion()) { Acc->OpenSection(Sec.S); }
		Shot(W, Sec.N); // the first paint only builds the new content
		TestTrue(Sec.N, Shot(W, Sec.N));
	}
	{
		UTAPanelLocation* L = CreateWidget<UTAPanelLocation>(F.World, UTAPanelLocation::StaticClass());
		L->TakeWidget();
		Shot(L, TEXT("s09_location_alone"));
		AddInfo(FString::Printf(TEXT("Location panel desired size: %s"), *L->GetDesiredSize().ToString()));
	}
	return true;
}

// Round 4 sweep: dialogs and the other settings tabs.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAQaDialogSweep, "TwinArchitect.QA.DialogSweep", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTAQaDialogSweep::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender()) { AddInfo(TEXT("No RHI (-nullrhi): screenshots skipped.")); return true; }
	FQaWorld F;
	if (!TestTrue(TEXT("world"), F.IsOk())) { return false; }
	auto Two = [](UUserWidget* W, const TCHAR* N) { Shot(W, N); return Shot(W, N); };
	{
		UTAHudWidget* H = CreateWidget<UTAHudWidget>(F.World, UTAHudWidget::StaticClass());
		H->SetContextWorld(F.World); H->TakeWidget();
		if (UTAConfirmDialogWidget* D = H->GetConfirmDialog())
		{
			D->ShowDialog(FText::FromString(TEXT("Delete project?")), FText::FromString(TEXT("This removes the project and its components. This cannot be undone.")), { FText::FromString(TEXT("Delete")), FText::FromString(TEXT("Cancel")) }, [](int32) {});
		}
		TestTrue(TEXT("confirm"), Two(H, TEXT("d01_confirm")));
		if (UTAConfirmDialogWidget* D = H->GetConfirmDialog()) { D->SetVisibility(ESlateVisibility::Collapsed); }
		if (UTAColorPickerWidget* C = H->GetColorPicker()) { C->OpenFor(FLinearColor(0.9f, 0.5f, 0.1f), [](const FLinearColor&) {}); }
		TestTrue(TEXT("colour"), Two(H, TEXT("d02_colour_picker")));
		if (UTAChatPanelWidget* Ch = H->GetChatPanel()) { Ch->OpenPanel(); }
		TestTrue(TEXT("chat"), Two(H, TEXT("d03_chat")));
		// A floor plan for a default tower.
		if (UTAFloorPlanPopupWidget* FP = H->GetFloorPlanPopup())
		{
			if (UTAChatPanelWidget* Ch = H->GetChatPanel()) { Ch->ClosePanel(); }
			FTABuildingSpec Spec; Spec.Floors = 12; Spec.TowerCount = 2;
			FP->ShowBuildingFloor(Spec, FGuid::NewGuid(), 0, 4);
			FP->SetVisibility(ESlateVisibility::Visible);
			TestTrue(TEXT("floor plan"), Two(H, TEXT("d05_floor_plan")));
		}
	}
	for (int32 T = 0; T < 4; ++T)
	{
		UTASettingsDialogWidget* W = CreateWidget<UTASettingsDialogWidget>(F.World, UTASettingsDialogWidget::StaticClass());
		W->SetContextWorld(F.World); W->TakeWidget(); W->SetVisibility(ESlateVisibility::Visible);
		W->SetActiveTab(static_cast<ETASettingsTab>(T));
		TestTrue(TEXT("settings tab"), Two(W, *FString::Printf(TEXT("d04_settings_%d"), T)));
	}
	return true;
}

// Showcase HUD and the console with its Showcase cards.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAQaShowcaseSweep, "TwinArchitect.QA.ShowcaseSweep", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTAQaShowcaseSweep::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender()) { AddInfo(TEXT("No RHI (-nullrhi): screenshots skipped.")); return true; }
	FQaWorld F;
	if (!TestTrue(TEXT("world"), F.IsOk())) { return false; }
	{
		UTAShowcaseHud* H = CreateWidget<UTAShowcaseHud>(F.World, UTAShowcaseHud::StaticClass());
		H->SetContextWorld(F.World); H->TakeWidget();
		H->SetShown(true);
		H->SetPlace(TEXT("Doha, QA"));
		H->SetWeatherCard(TEXT("17:30"), TEXT("07-Dec-2026"), 22, TEXT("Rain storm"));
		H->SetLayers(true, true, true);
		H->SetRiskLegend(true);
		H->SetAffectedAreas({ TEXT("Al Corniche Street"), TEXT("Al Khaleej Street"), TEXT("Majlis Al Taawon Street"), TEXT("Al Dafna Street") });
		H->SetCallouts({ { TEXT("Water levels"), { TEXT("Now: 0.3 - 1.0 m"), TEXT("Peak expected: 1.5 - 2.6 m") } }, { TEXT("Expected time"), { TEXT("To reach the peak: 2 h"), TEXT("Flooding lasts: about 3 h") } },
			{ TEXT("Affected people"), { TEXT("Illustrative estimate:"), TEXT("2,000 - 3,500 in the area") } }, { TEXT("Affected assets"), { TEXT("Hospitals and schools"), TEXT("Power station"), TEXT("Tourist places") } } });
		TestTrue(TEXT("showcase hud"), Shot(H, TEXT("sc01_hud")) && Shot(H, TEXT("sc01_hud")));
	}
	{
		UTAConsoleWidget* W = CreateWidget<UTAConsoleWidget>(F.World, UTAConsoleWidget::StaticClass());
		W->SetContextWorld(F.World); W->TakeWidget();
		TestEqual(TEXT("four showcase cards"), W->GetShowcaseCardCount(), 4);
		TestTrue(TEXT("console with showcases"), Shot(W, TEXT("sc02_console")) && Shot(W, TEXT("sc02_console")));
	}
	return true;
}
