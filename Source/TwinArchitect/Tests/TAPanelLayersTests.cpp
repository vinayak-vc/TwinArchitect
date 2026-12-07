#include "Misc/AutomationTest.h"
#include "UI/TAPanelLayers.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Geo/TAGeoSubsystem.h"
#include "Geo/TARoadsImport.h"
#include "Editor/EditorEngine.h"
#include "Tests/AutomationEditorCommon.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAPanelLayersTest, "TwinArchitect.UI.PanelLayers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAPanelLayersTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("World created"), World))
	{
		return false;
	}

	UTAPanelLayers* Panel = CreateWidget<UTAPanelLayers>(World, UTAPanelLayers::StaticClass());
	if (!TestNotNull(TEXT("PanelLayers created"), Panel))
	{
		return false;
	}
	Panel->TakeWidget();

	TestEqual(TEXT("5 road swatches"), Panel->GetSwatchButtons().Num(), 5);
	TestNotNull(TEXT("Reset road color button"), Panel->GetResetRoadColorButton());
	TestNotNull(TEXT("Upload roads button"), Panel->GetUploadRoadsButton());

	UCheckBox* SatCB = Panel->GetLayerCheckBox(ETALayer::Satellite);
	UCheckBox* BldgCB = Panel->GetLayerCheckBox(ETALayer::Buildings3D);
	if (TestNotNull(TEXT("Satellite checkbox"), SatCB) && TestNotNull(TEXT("3D buildings checkbox"), BldgCB))
	{
		TestTrue(TEXT("Satellite default ON"), SatCB->IsChecked());
		TestTrue(TEXT("3D buildings default ON (matches FTALayerState)"), BldgCB->IsChecked());
		SatCB->OnCheckStateChanged.Broadcast(false);
		if (UTAGeoSubsystem* Geo = World->GetSubsystem<UTAGeoSubsystem>())
		{
			TestFalse(TEXT("Satellite toggled OFF in GeoSubsystem"), Geo->IsLayerVisible(ETALayer::Satellite));
		}
	}
	return true;
}

// BT-48: the Layers panel follows the saved project (SetLayers / New / Load), toggles write every layer back,
// the road colour is saved, and (BT-47) Upload roads is enabled with its own "Uploaded roads" row.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAPanelLayersSyncTest, "TwinArchitect.UI.PanelLayersProjectSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAPanelLayersSyncTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("World"), World)) { return false; }

	// Widgets first, then the game instance (widget tests in this module follow this order).
	UTAPanelLayers* Panel = CreateWidget<UTAPanelLayers>(World, UTAPanelLayers::StaticClass());
	if (!TestNotNull(TEXT("panel"), Panel)) { return false; }
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	GI->Init();
	World->SetGameInstance(GI);
	UTAProjectSubsystem* PS = GI->GetSubsystem<UTAProjectSubsystem>();
	UTAGeoSubsystem* Geo = World->GetSubsystem<UTAGeoSubsystem>();
	if (!TestNotNull(TEXT("project"), PS) || !TestNotNull(TEXT("geo"), Geo))
	{
		World->SetGameInstance(nullptr);
		GI->Shutdown();
		return false;
	}
	PS->NewProject();
	TSharedRef<SWidget> Keep = Panel->TakeWidget(); // NativeConstruct binds OnProjectChanged and syncs

	UCheckBox* Roads = Panel->GetLayerCheckBox(ETALayer::RoadNetwork);
	UCheckBox* Power = Panel->GetLayerCheckBox(ETALayer::PowerGrid);
	UCheckBox* Bldg = Panel->GetLayerCheckBox(ETALayer::Buildings3D);
	if (TestNotNull(TEXT("roads cb"), Roads) && TestNotNull(TEXT("power cb"), Power) && TestNotNull(TEXT("bldg cb"), Bldg))
	{
		TestFalse(TEXT("new project: roads off"), Roads->IsChecked());
		TestTrue(TEXT("new project: 3D buildings on"), Bldg->IsChecked());

		// External project change (e.g. undo / load) -> panel follows.
		FTALayerState L = PS->GetProject().Layers;
		L.bRoadNetwork = true;
		L.bPowerGrid = true;
		L.RoadColour = UTAGeoSubsystem::GetRoadColorSwatches()[1];
		PS->SetLayers(L);
		TestTrue(TEXT("SetLayers -> roads checked"), Roads->IsChecked());
		TestTrue(TEXT("SetLayers -> power checked"), Power->IsChecked());
		TestEqual(TEXT("SetLayers -> blue swatch selected"), Panel->GetSelectedSwatchIndex(), 1);

		// New project resets the toggles.
		PS->NewProject();
		TestFalse(TEXT("New -> roads unchecked"), Roads->IsChecked());
		TestFalse(TEXT("New -> power unchecked"), Power->IsChecked());
		TestEqual(TEXT("New -> default amber swatch selected"), Panel->GetSelectedSwatchIndex(), 0);

		// Load path: ApplyLoadedProject broadcasts Layers in the load order.
		FTAProjectData Loaded = PS->GetProject();
		Loaded.Layers.bStreetLights = true;
		Loaded.Layers.bBuildings3D = false;
		FString Json;
		TestTrue(TEXT("serialize"), UTAProjectSubsystem::SerializeProjectToJson(Loaded, Json));
		const FString Path = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("BT48_layers.tajson");
		TestTrue(TEXT("write temp project"), FFileHelper::SaveStringToFile(Json, *Path));
		TestTrue(TEXT("load project"), PS->Load(Path));
		UCheckBox* Lights = Panel->GetLayerCheckBox(ETALayer::StreetLights);
		if (TestNotNull(TEXT("lights cb"), Lights))
		{
			TestTrue(TEXT("Load -> street lights checked"), Lights->IsChecked());
		}
		TestFalse(TEXT("Load -> 3D buildings unchecked"), Bldg->IsChecked());
		IFileManager::Get().Delete(*Path);

		// UI toggle writes the (previously unsaved) layer into the project.
		Power->OnCheckStateChanged.Broadcast(true);
		TestTrue(TEXT("power toggle saved"), PS->GetProject().Layers.bPowerGrid);
		TestTrue(TEXT("geo knows power on"), Geo->IsLayerVisible(ETALayer::PowerGrid));

		// Road colour is saved.
		const FLinearColor Coral = UTAGeoSubsystem::GetRoadColorSwatches()[3];
		Panel->SetRoadColorFromUI(Coral);
		TestTrue(TEXT("road colour saved"), PS->GetProject().Layers.RoadColour.Equals(Coral, 0.001f));
		TestEqual(TEXT("coral swatch selected"), Panel->GetSelectedSwatchIndex(), 3);
	}

	// BT-47: Upload roads is a real button now, and the "Uploaded roads" row follows the project's roads file.
	if (UButton* Upload = Panel->GetUploadRoadsButton())
	{
		TestTrue(TEXT("upload roads button is enabled"), Upload->GetIsEnabled());
	}
	TestNotNull(TEXT("uploaded roads checkbox"), Panel->GetLayerCheckBox(ETALayer::UploadedRoads));
	TestNotNull(TEXT("uploaded roads row"), Panel->GetUploadedRoadsRow());
	TestFalse(TEXT("no roads file: the uploaded roads row is hidden"), Panel->IsUploadedRoadsRowVisible());
	PS->SetUploadedRoadsPath(FTARoadsImport::GetRelativeStoredPath(PS->GetProject().ProjectId));
	TestTrue(TEXT("roads file in the project: the row shows"), Panel->IsUploadedRoadsRowVisible());
	PS->SetUploadedRoadsPath(FString());
	TestFalse(TEXT("roads file cleared: the row hides again"), Panel->IsUploadedRoadsRowVisible());
	PS->NewProject();
	TestFalse(TEXT("new project: row hidden"), Panel->IsUploadedRoadsRowVisible());

	Panel->RemoveFromParent();
	World->SetGameInstance(nullptr);
	GI->Shutdown();
	return true;
}
