#include "Misc/AutomationTest.h"
#include "Core/TAProjectCatalog.h"
#include "Core/TAProjectSubsystem.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UI/TAConsoleWidget.h"
#include "UI/TAProjectCardWidget.h"

namespace TAConsoleTestUtil
{
	static FString MakeTempDir()
	{
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("Temp") / (TEXT("TAConsoleTests_") + FGuid::NewGuid().ToString());
		IFileManager::Get().MakeDirectory(*Dir, true);
		return Dir;
	}

	static void Cleanup(const FString& Dir)
	{
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
	}

	static FTAGeoPoint Doha()
	{
		return FTAProjectData().Location;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAConsoleCatalogTest,
	"TwinArchitect.Console.Catalog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAConsoleCatalogTest::RunTest(const FString& Parameters)
{
	using namespace TAConsoleTestUtil;
	const FString Dir = MakeTempDir();

	TestEqual(TEXT("empty dir lists nothing"), FTAProjectCatalog::ListProjects(Dir).Num(), 0);

	const FString PathB = FTAProjectCatalog::CreateProject(Dir, TEXT("Bravo tower"), Doha());
	const FString PathA = FTAProjectCatalog::CreateProject(Dir, TEXT("alpha park"), Doha());
	const FString PathC = FTAProjectCatalog::CreateProject(Dir, TEXT("  "), Doha()); // blank → default name
	if (!TestTrue(TEXT("create x3"), !PathA.IsEmpty() && !PathB.IsEmpty() && !PathC.IsEmpty()))
	{
		Cleanup(Dir);
		return false;
	}

	// Noise that must NOT be listed: an autosave, a backup, a thumbnail, and a project in Trash.
	FFileHelper::SaveStringToFile(TEXT("{}"), *UTAProjectSubsystem::GetAutosavePathFor(PathA));
	FFileHelper::SaveStringToFile(TEXT("{}"), *UTAProjectSubsystem::GetBackupPath(PathA, 1));
	IFileManager::Get().MakeDirectory(*(Dir / TEXT("Trash")), true);
	IFileManager::Get().Copy(*(Dir / TEXT("Trash") / TEXT("old.tajson")), *PathB);

	TArray<FTAProjectSummary> Rows = FTAProjectCatalog::ListProjects(Dir);
	TestEqual(TEXT("lists exactly the 3 projects"), Rows.Num(), 3);
	TestTrue(TEXT("blank name becomes 'New project'"), Rows.ContainsByPredicate([](const FTAProjectSummary& R) { return R.Name == TEXT("New project"); }));
	TestEqual(TEXT("location label"), Rows[0].GetLocationLabel(), FString::Printf(TEXT("%.4f, %.4f"), Doha().Lat, Doha().Lon));
	TestEqual(TEXT("no AI structure summary"), Rows[0].BuildingSummary, FString(TEXT("No AI structure")));

	// Sort by name: case-insensitive A-Z.
	FTAProjectCatalog::FilterAndSort(Rows, FString(), ETAProjectSort::Name);
	if (TestEqual(TEXT("3 after sort"), Rows.Num(), 3))
	{
		TestEqual(TEXT("name sort #0"), Rows[0].Name, FString(TEXT("alpha park")));
		TestEqual(TEXT("name sort #1"), Rows[1].Name, FString(TEXT("Bravo tower")));
		TestEqual(TEXT("name sort #2"), Rows[2].Name, FString(TEXT("New project")));
	}

	// Search: case-insensitive substring.
	TArray<FTAProjectSummary> Found = FTAProjectCatalog::ListProjects(Dir);
	FTAProjectCatalog::FilterAndSort(Found, TEXT("TOWER"), ETAProjectSort::LastEdited);
	TestEqual(TEXT("search 'TOWER' finds 1"), Found.Num(), 1);

	// Rename changes the stored name and bumps last-edited, so it sorts first by date.
	// Wait past the stored timestamp precision so the rename can't tie with the creates.
	FPlatformProcess::Sleep(1.1f);
	TestTrue(TEXT("rename"), FTAProjectCatalog::RenameProject(Dir, PathB, TEXT("  Charlie  ")));
	TestFalse(TEXT("rename to blank refused"), FTAProjectCatalog::RenameProject(Dir, PathB, TEXT("   ")));
	FTAProjectSummary RenamedRow;
	TestTrue(TEXT("read renamed"), FTAProjectCatalog::ReadSummary(PathB, RenamedRow));
	TestEqual(TEXT("renamed + trimmed"), RenamedRow.Name, FString(TEXT("Charlie")));
	TArray<FTAProjectSummary> ByDate = FTAProjectCatalog::ListProjects(Dir);
	FTAProjectCatalog::FilterAndSort(ByDate, FString(), ETAProjectSort::LastEdited);
	TestEqual(TEXT("last-edited sort puts the renamed one first"), ByDate[0].Name, FString(TEXT("Charlie")));

	// Duplicate: new id/file, " copy" suffix, thumbnail copied.
	FFileHelper::SaveStringToFile(TEXT("png"), *FTAProjectCatalog::GetThumbnailPath(PathA));
	const FString Dup = FTAProjectCatalog::DuplicateProject(Dir, PathA);
	FTAProjectSummary DupRow, SrcRow;
	TestTrue(TEXT("duplicate written"), !Dup.IsEmpty() && FTAProjectCatalog::ReadSummary(Dup, DupRow));
	TestTrue(TEXT("read source"), FTAProjectCatalog::ReadSummary(PathA, SrcRow));
	TestEqual(TEXT("duplicate name"), DupRow.Name, FString(TEXT("alpha park copy")));
	TestNotEqual(TEXT("duplicate has a new id"), DupRow.ProjectId, SrcRow.ProjectId);
	TestTrue(TEXT("duplicate thumbnail copied"), FPaths::FileExists(FTAProjectCatalog::GetThumbnailPath(Dup)));
	TestEqual(TEXT("4 projects after duplicate"), FTAProjectCatalog::ListProjects(Dir).Num(), 4);

	Cleanup(Dir);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAConsoleTrashTest,
	"TwinArchitect.Console.TrashSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAConsoleTrashTest::RunTest(const FString& Parameters)
{
	using namespace TAConsoleTestUtil;
	const FString Root = MakeTempDir();
	const FString Dir = Root / TEXT("Projects");
	IFileManager::Get().MakeDirectory(*Dir, true);

	const FString Path = FTAProjectCatalog::CreateProject(Dir, TEXT("Doomed"), Doha());
	if (!TestFalse(TEXT("created"), Path.IsEmpty()))
	{
		Cleanup(Root);
		return false;
	}
	const FString Thumb = FTAProjectCatalog::GetThumbnailPath(Path);
	const FString Bak1 = UTAProjectSubsystem::GetBackupPath(Path, 1);
	const FString Auto = UTAProjectSubsystem::GetAutosavePathFor(Path);
	FFileHelper::SaveStringToFile(TEXT("png"), *Thumb);
	FFileHelper::SaveStringToFile(TEXT("{}"), *Bak1);
	FFileHelper::SaveStringToFile(TEXT("{}"), *Auto);

	// Files OUTSIDE the projects dir must never be touched, however the path is spelled.
	const FString Outside = Root / TEXT("outside.tajson");
	IFileManager::Get().Copy(*Outside, *Path);
	TestFalse(TEXT("refuses file outside dir"), FTAProjectCatalog::MoveToTrash(Dir, Outside));
	TestFalse(TEXT("refuses ../ escape"), FTAProjectCatalog::MoveToTrash(Dir, Dir / TEXT("..") / TEXT("outside.tajson")));
	TestTrue(TEXT("outside file still there"), FPaths::FileExists(Outside));

	// Non-project files inside the dir are refused too.
	TestFalse(TEXT("refuses autosave"), FTAProjectCatalog::MoveToTrash(Dir, Auto));
	TestFalse(TEXT("refuses thumbnail"), FTAProjectCatalog::MoveToTrash(Dir, Thumb));
	TestFalse(TEXT("refuses missing file"), FTAProjectCatalog::MoveToTrash(Dir, Dir / TEXT("nope.tajson")));
	TestFalse(TEXT("refuses the dir itself"), FTAProjectCatalog::MoveToTrash(Dir, Dir));

	// The real delete moves the project and every companion into Trash/<stamp>/.
	TestTrue(TEXT("trash project"), FTAProjectCatalog::MoveToTrash(Dir, Path));
	TestFalse(TEXT("project gone from dir"), FPaths::FileExists(Path));
	TestFalse(TEXT("thumbnail moved"), FPaths::FileExists(Thumb));
	TestFalse(TEXT("backup moved"), FPaths::FileExists(Bak1));
	TestFalse(TEXT("autosave moved"), FPaths::FileExists(Auto));
	TestEqual(TEXT("not listed any more"), FTAProjectCatalog::ListProjects(Dir).Num(), 0);

	TArray<FString> InTrash;
	IFileManager::Get().FindFilesRecursive(InTrash, *(Dir / TEXT("Trash")), TEXT("*"), true, false);
	TestEqual(TEXT("4 files in Trash (project, png, bak1, autosave)"), InTrash.Num(), 4);
	TestTrue(TEXT("project file is in Trash"), InTrash.ContainsByPredicate([&Path](const FString& F)
	{
		return FPaths::GetCleanFilename(F) == FPaths::GetCleanFilename(Path);
	}));

	// Files already in Trash can't be "deleted" again through the Console.
	if (const FString* Trashed = InTrash.FindByPredicate([&Path](const FString& F) { return FPaths::GetCleanFilename(F) == FPaths::GetCleanFilename(Path); }))
	{
		TestFalse(TEXT("refuses a file inside Trash"), FTAProjectCatalog::MoveToTrash(Dir, *Trashed));
	}

	Cleanup(Root);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAConsoleTwentyProjectsTest,
	"TwinArchitect.Console.TwentyProjects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAConsoleTwentyProjectsTest::RunTest(const FString& Parameters)
{
	using namespace TAConsoleTestUtil;
	const FString Dir = MakeTempDir();
	for (int32 i = 0; i < 20; ++i)
	{
		if (FTAProjectCatalog::CreateProject(Dir, FString::Printf(TEXT("Project %02d"), i), Doha()).IsEmpty())
		{
			AddError(FString::Printf(TEXT("create #%d failed"), i));
			Cleanup(Dir);
			return false;
		}
	}
	TArray<FTAProjectSummary> Rows = FTAProjectCatalog::ListProjects(Dir);
	TestEqual(TEXT("20 projects listed"), Rows.Num(), 20);
	FTAProjectCatalog::FilterAndSort(Rows, TEXT("project 1"), ETAProjectSort::Name);
	TestEqual(TEXT("search 'project 1' → 10..19"), Rows.Num(), 10);
	if (Rows.Num() == 10)
	{
		TestEqual(TEXT("first by name"), Rows[0].Name, FString(TEXT("Project 10")));
	}

	// UI copy used by the Console grid.
	TestTrue(TEXT("empty-state copy"), FString(UTAConsoleWidget::EmptyStateText).StartsWith(TEXT("No projects yet")));
	TestTrue(TEXT("last-edited label"), UTAProjectCardWidget::FormatLastEdited(FDateTime(2026, 12, 3, 9, 5, 0)).StartsWith(TEXT("Edited ")));

	Cleanup(Dir);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAConsoleThumbnailTest,
	"TwinArchitect.Console.Thumbnail",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAConsoleThumbnailTest::RunTest(const FString& Parameters)
{
	using namespace TAConsoleTestUtil;
	const FString Dir = MakeTempDir();
	const FString Path = FTAProjectCatalog::CreateProject(Dir, TEXT("Thumb"), Doha());

	// A 4:3 1024x768 capture is centre-cropped to 16:9 and scaled to 512x288.
	TArray<FColor> Pixels;
	Pixels.Init(FColor(40, 90, 200, 255), 1024 * 768);
	TestFalse(TEXT("rejects bad size"), FTAProjectCatalog::WriteThumbnail(Path, 10, 10, Pixels));
	if (!TestTrue(TEXT("WriteThumbnail"), FTAProjectCatalog::WriteThumbnail(Path, 1024, 768, Pixels)))
	{
		Cleanup(Dir);
		return false;
	}
	TArray<uint8> Png;
	TestTrue(TEXT("thumbnail file"), FFileHelper::LoadFileToArray(Png, *FTAProjectCatalog::GetThumbnailPath(Path)));
	// PNG IHDR: width/height are big-endian at bytes 16..23.
	if (TestTrue(TEXT("PNG header present"), Png.Num() > 24 && Png[1] == 'P' && Png[2] == 'N' && Png[3] == 'G'))
	{
		const int32 W = (Png[16] << 24) | (Png[17] << 16) | (Png[18] << 8) | Png[19];
		const int32 H = (Png[20] << 24) | (Png[21] << 16) | (Png[22] << 8) | Png[23];
		TestEqual(TEXT("thumbnail width"), W, FTAProjectCatalog::ThumbnailWidth);
		TestEqual(TEXT("thumbnail height"), H, FTAProjectCatalog::ThumbnailHeight);
	}
	Cleanup(Dir);
	return true;
}
