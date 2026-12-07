#include "Misc/AutomationTest.h"
#include "Core/TAProjectSubsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAProjectRoundTripTest,
	"TwinArchitect.Project.RoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAProjectRoundTripTest::RunTest(const FString& Parameters)
{
	FTAProjectData Src;
	Src.Name = TEXT("Doha Tower");
	Src.Location = { 25.3060, 51.5216, 0.0 };
	Src.Environment.TimeOfDayHours = 22.0f;

	FString Json;
	TestTrue(TEXT("SerializeProjectToJson"), UTAProjectSubsystem::SerializeProjectToJson(Src, Json));

	FTAProjectData Dst;
	TestTrue(TEXT("DeserializeProjectFromJson"), UTAProjectSubsystem::DeserializeProjectFromJson(Json, Dst));
	TestEqual(TEXT("Name preserved"), Dst.Name, Src.Name);
	TestTrue(TEXT("Lat preserved"), FMath::IsNearlyEqual(Dst.Location.Lat, Src.Location.Lat, 1e-4));
	TestTrue(TEXT("TimeOfDay preserved"), FMath::IsNearlyEqual(Dst.Environment.TimeOfDayHours, 22.0f, 0.01f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAProjectMigrationTest,
	"TwinArchitect.Project.Migration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAProjectMigrationTest::RunTest(const FString& Parameters)
{
	const FString OldJson = TEXT("{\"schemaVersion\":1,\"name\":\"Legacy\"}");
	FTAProjectData Out;
	TestTrue(TEXT("Deserialize old schema"), UTAProjectSubsystem::DeserializeProjectFromJson(OldJson, Out));
	TestEqual(TEXT("Legacy name"), Out.Name, FString(TEXT("Legacy")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAProjectNoSecretsTest,
	"TwinArchitect.Project.NoSecrets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAProjectNoSecretsTest::RunTest(const FString& Parameters)
{
	FTAProjectData Src;
	Src.Name = TEXT("SecretCheck");
	FString Json;
	TestTrue(TEXT("Serialize"), UTAProjectSubsystem::SerializeProjectToJson(Src, Json));
	TestFalse(TEXT("No ClaudeApiKey"), Json.Contains(TEXT("ClaudeApiKey")));
	TestFalse(TEXT("No MailSocketToken"), Json.Contains(TEXT("MailSocketToken")));
	TestFalse(TEXT("No ArcGisApiKey"), Json.Contains(TEXT("ArcGisApiKey")));
	return true;
}

// ---------------------------------------------------------------------------
// BT-13: backups, autosave/recovery, ordered load
// ---------------------------------------------------------------------------
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "Engine/GameInstance.h"

namespace TAProjectTestUtil
{
	static FString MakeTempDir()
	{
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("Temp") / (TEXT("TAProjectTests_") + FGuid::NewGuid().ToString());
		IFileManager::Get().MakeDirectory(*Dir, true);
		return Dir;
	}

	static FString ReadName(const FString& Path)
	{
		FString Json;
		FTAProjectData Data;
		if (FFileHelper::LoadFileToString(Json, *Path) && UTAProjectSubsystem::DeserializeProjectFromJson(Json, Data))
		{
			return Data.Name;
		}
		return FString();
	}

	static UTAProjectSubsystem* MakeSubsystem()
	{
		// Initialize() is not called, so no autosave ticker runs during the test.
		// UGameInstanceSubsystem is ClassWithin=UGameInstance, so the outer must be a (bare, un-initialised) game instance.
		UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
		UTAProjectSubsystem* Sub = NewObject<UTAProjectSubsystem>(GI);
		Sub->NewProject();
		return Sub;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAProjectBackupsTest,
	"TwinArchitect.Project.Backups",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAProjectBackupsTest::RunTest(const FString& Parameters)
{
	using namespace TAProjectTestUtil;
	const FString Dir = MakeTempDir();
	const FString Path = Dir / TEXT("backup.tajson");
	UTAProjectSubsystem* Sub = MakeSubsystem();

	for (int32 i = 1; i <= 4; ++i)
	{
		Sub->RenameProject(FString::Printf(TEXT("v%d"), i));
		if (!TestTrue(FString::Printf(TEXT("SaveAs #%d"), i), Sub->SaveAs(Path)))
		{
			IFileManager::Get().DeleteDirectory(*Dir, false, true);
			return false;
		}
	}

	TestEqual(TEXT("main = v4"), ReadName(Path), FString(TEXT("v4")));
	TestEqual(TEXT(".bak1 = v3 (newest backup)"), ReadName(UTAProjectSubsystem::GetBackupPath(Path, 1)), FString(TEXT("v3")));
	TestEqual(TEXT(".bak2 = v2"), ReadName(UTAProjectSubsystem::GetBackupPath(Path, 2)), FString(TEXT("v2")));
	TestEqual(TEXT(".bak3 = v1"), ReadName(UTAProjectSubsystem::GetBackupPath(Path, 3)), FString(TEXT("v1")));
	TestFalse(TEXT("no .bak4"), FPaths::FileExists(UTAProjectSubsystem::GetBackupPath(Path, 4)));
	TestFalse(TEXT("no leftover .tmp"), FPaths::FileExists(Path + TEXT(".tmp")));

	// One more save drops the oldest.
	Sub->RenameProject(TEXT("v5"));
	TestTrue(TEXT("SaveAs #5"), Sub->SaveAs(Path));
	TestEqual(TEXT(".bak3 = v2 after 5th save"), ReadName(UTAProjectSubsystem::GetBackupPath(Path, 3)), FString(TEXT("v2")));
	TestFalse(TEXT("still no .bak4"), FPaths::FileExists(UTAProjectSubsystem::GetBackupPath(Path, 4)));

	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAProjectAutosaveTest,
	"TwinArchitect.Project.Autosave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAProjectAutosaveTest::RunTest(const FString& Parameters)
{
	using namespace TAProjectTestUtil;
	const FString Dir = MakeTempDir();
	const FString Path = Dir / TEXT("auto.tajson");
	const FString AutoPath = UTAProjectSubsystem::GetAutosavePathFor(Path);
	TestEqual(TEXT("autosave path"), AutoPath, Dir / TEXT("auto.autosave.tajson"));
	TestEqual(TEXT("autosave -> main path"), UTAProjectSubsystem::GetSavePathForAutosave(AutoPath), Path);

	UTAProjectSubsystem* Sub = MakeSubsystem();
	Sub->RenameProject(TEXT("Saved name"));
	if (!TestTrue(TEXT("initial save"), Sub->SaveAs(Path)))
	{
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		return false;
	}
	TestTrue(TEXT("nothing to recover right after a save"), UTAProjectSubsystem::FindRecoverableAutosave(Dir).IsEmpty());

	Sub->RenameProject(TEXT("Unsaved name"));
	TestTrue(TEXT("WriteAutosave"), Sub->WriteAutosave());
	TestTrue(TEXT("autosave file exists"), FPaths::FileExists(AutoPath));
	TestTrue(TEXT("autosave keeps the project dirty"), Sub->IsDirty());
	TestEqual(TEXT("main file untouched by autosave"), ReadName(Path), FString(TEXT("Saved name")));

	// Make the main save clearly older than the autosave (file-time resolution can be coarse).
	IFileManager::Get().SetTimeStamp(*Path, FDateTime::UtcNow() - FTimespan::FromMinutes(5));
	TestEqual(TEXT("autosave found as recoverable"), UTAProjectSubsystem::FindRecoverableAutosave(Dir), AutoPath);

	// Recover into a fresh session.
	UTAProjectSubsystem* Fresh = MakeSubsystem();
	TestTrue(TEXT("RecoverFromAutosave"), Fresh->RecoverFromAutosave(AutoPath));
	TestEqual(TEXT("recovered name"), Fresh->GetProject().Name, FString(TEXT("Unsaved name")));
	TestTrue(TEXT("recovered project is dirty"), Fresh->IsDirty());
	TestEqual(TEXT("recovered project saves to the main file"), Fresh->GetCurrentSavePath(), Path);

	// A real save removes the autosave.
	TestTrue(TEXT("Save after recovery"), Fresh->Save());
	TestFalse(TEXT("autosave deleted by Save"), FPaths::FileExists(AutoPath));
	TestTrue(TEXT("nothing to recover after Save"), UTAProjectSubsystem::FindRecoverableAutosave(Dir).IsEmpty());
	TestEqual(TEXT("main file has recovered name"), ReadName(Path), FString(TEXT("Unsaved name")));

	// An autosave whose main file is missing is still recoverable.
	Fresh->RenameProject(TEXT("Orphan"));
	TestTrue(TEXT("WriteAutosave (orphan)"), Fresh->WriteAutosave());
	IFileManager::Get().Delete(*Path);
	TestEqual(TEXT("orphan autosave recoverable"), UTAProjectSubsystem::FindRecoverableAutosave(Dir), AutoPath);
	UTAProjectSubsystem::DiscardAutosave(AutoPath);
	TestFalse(TEXT("DiscardAutosave deletes"), FPaths::FileExists(AutoPath));

	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAProjectLoadOrderTest,
	"TwinArchitect.Project.LoadOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAProjectLoadOrderTest::RunTest(const FString& Parameters)
{
	using namespace TAProjectTestUtil;
	const FString Dir = MakeTempDir();
	const FString Path = Dir / TEXT("order.tajson");

	UTAProjectSubsystem* Writer = MakeSubsystem();
	Writer->RenameProject(TEXT("Order"));
	if (!TestTrue(TEXT("save"), Writer->SaveAs(Path)))
	{
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		return false;
	}

	UTAProjectSubsystem* Reader = MakeSubsystem();
	TArray<ETAChangeKind> Seen;
	Reader->OnProjectChanged.AddLambda([&Seen](ETAChangeKind Kind) { Seen.Add(Kind); });
	TestTrue(TEXT("Load"), Reader->Load(Path));

	// Card 47: location -> layers -> environment -> building -> components -> camera.
	const TArray<ETAChangeKind> Expected = {
		ETAChangeKind::Location,
		ETAChangeKind::Layers,
		ETAChangeKind::Environment,
		ETAChangeKind::AiStructure,
		ETAChangeKind::Components,
		ETAChangeKind::UseCases,
		ETAChangeKind::WorkOrders,
		ETAChangeKind::Semantic,
		ETAChangeKind::Facade,
		ETAChangeKind::Camera,
		ETAChangeKind::ProjectRenamed,
	};
	if (!TestEqual(TEXT("broadcast count"), Seen.Num(), Expected.Num()))
	{
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		return false;
	}
	for (int32 i = 0; i < Expected.Num(); ++i)
	{
		TestEqual(FString::Printf(TEXT("broadcast #%d"), i), static_cast<int32>(Seen[i]), static_cast<int32>(Expected[i]));
	}
	TestFalse(TEXT("Load does not broadcast ProjectLoaded (single building spawn)"), Seen.Contains(ETAChangeKind::ProjectLoaded));
	TestFalse(TEXT("clean after Load"), Reader->IsDirty());
	TestEqual(TEXT("loaded name"), Reader->GetProject().Name, FString(TEXT("Order")));

	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}
