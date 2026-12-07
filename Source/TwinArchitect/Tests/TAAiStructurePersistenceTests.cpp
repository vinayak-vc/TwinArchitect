#include "Misc/AutomationTest.h"
#include "Building/TABuildingActor.h"
#include "Building/TABuildingService.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Tests/AutomationEditorCommon.h"

// BT-13: a build must become the project's AI structure, so Save writes it and Load restores it.
// Owner PIE 2026-12-04 15:38: the Console card said "No AI structure" after building + saving, because no game
// code ever called UTAProjectSubsystem::SetAiStructure.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAAiStructurePersistenceTest,
	"TwinArchitect.Project.AiStructurePersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAAiStructurePersistenceTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTABuildingService* Service = World ? World->GetSubsystem<UTABuildingService>() : nullptr;
	if (!TestNotNull(TEXT("World + building service"), Service))
	{
		return false;
	}

	// The editor test world has no game instance; give it one so the service can reach the project subsystem,
	// exactly like PIE does.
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
	TestFalse(TEXT("A new project has no AI structure"), Project->GetProject().AiStructure.IsSet());

	const FString TempPath = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation"), TEXT("TA_AiStructurePersistence.tajson")));

	// 1. A fresh build (what ta.build and Build with AI end in) is stored in the project.
	FTABuildingInstance Built;
	Built.Id = FGuid::NewGuid();
	Built.Site = { 25.3100, 51.5200, 0.0 };
	Built.Spec.Floors = 12;
	Built.Spec.Form = ETABuildingForm::Twin;
	ATABuildingActor* Actor = Service->SpawnFromInstance(Built, /*bAnimate=*/false);
	TestNotNull(TEXT("Building spawned"), Actor);

	const TOptional<FTABuildingInstance>& Stored = Project->GetProject().AiStructure;
	if (TestTrue(TEXT("Build stores the AI structure in the project"), Stored.IsSet()))
	{
		TestTrue(TEXT("Stored Id"), Stored->Id == Built.Id);
		TestEqual(TEXT("Stored floors"), Stored->Spec.Floors, 12);
		TestTrue(TEXT("Stored form"), Stored->Spec.Form == ETABuildingForm::Twin);
		TestEqual(TEXT("Stored site lat"), Stored->Site.Lat, 25.3100, 1e-6);
		TestEqual(TEXT("Stored site lon"), Stored->Site.Lon, 51.5200, 1e-6);
	}
	TestTrue(TEXT("A build marks the project dirty"), Project->IsDirty());

	// 2. Facade / opacity / explode now persist too: their setters are no-ops without a stored structure.
	Project->SetBuildingOpacity(0.4f);
	Project->SetBuildingExploded(true);
	TestEqual(TEXT("Opacity stored"), Project->GetProject().AiStructure->Opacity, 0.4f, 1e-4f);
	TestTrue(TEXT("Explode stored"), Project->GetProject().AiStructure->bExploded);

	// 3. Save -> load round-trip restores the structure.
	TestTrue(TEXT("SaveAs"), Project->SaveAs(TempPath));
	TestFalse(TEXT("Clean after save"), Project->IsDirty());
	Project->NewProject();
	TestFalse(TEXT("NewProject cleared the structure"), Project->GetProject().AiStructure.IsSet());
	TestTrue(TEXT("Load"), Project->Load(TempPath));
	const TOptional<FTABuildingInstance>& Loaded = Project->GetProject().AiStructure;
	if (TestTrue(TEXT("Load restores the AI structure"), Loaded.IsSet()))
	{
		TestTrue(TEXT("Loaded Id"), Loaded->Id == Built.Id);
		TestEqual(TEXT("Loaded floors"), Loaded->Spec.Floors, 12);
		TestEqual(TEXT("Loaded site lat"), Loaded->Site.Lat, 25.3100, 1e-6);
		TestEqual(TEXT("Loaded opacity"), Loaded->Opacity, 0.4f, 1e-4f);
		TestTrue(TEXT("Loaded explode"), Loaded->bExploded);

		// 4. Respawning the stored structure (what the load path does) must not re-store it or dirty the project.
		const bool bDirtyBefore = Project->IsDirty();
		Service->SpawnFromInstance(Loaded.GetValue(), /*bAnimate=*/false);
		TestTrue(TEXT("Respawning the loaded structure leaves the dirty flag alone"), Project->IsDirty() == bDirtyBefore);
		TestTrue(TEXT("Still the same structure"), Project->GetProject().AiStructure->Id == Built.Id);
	}

	// 5. A second, different build replaces the stored structure.
	FTABuildingInstance Rebuilt = Built;
	Rebuilt.Id = FGuid::NewGuid();
	Rebuilt.Spec.Floors = 30;
	Service->SpawnFromInstance(Rebuilt, /*bAnimate=*/false);
	TestTrue(TEXT("Rebuild replaces the stored Id"), Project->GetProject().AiStructure->Id == Rebuilt.Id);
	TestEqual(TEXT("Rebuild replaces the stored floors"), Project->GetProject().AiStructure->Spec.Floors, 30);

	IFileManager::Get().Delete(*TempPath, false, true, true);
	IFileManager::Get().Delete(*UTAProjectSubsystem::GetAutosavePathFor(TempPath), false, true, true);
	for (int32 i = 1; i <= UTAProjectSubsystem::MaxBackups; ++i)
	{
		IFileManager::Get().Delete(*UTAProjectSubsystem::GetBackupPath(TempPath, i), false, true, true);
	}
	World->SetGameInstance(nullptr);
	GI->Shutdown();
	return true;
}
