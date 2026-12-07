#include "Misc/AutomationTest.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Models/TAGltfParser.h"
#include "Models/TAModelLibrary.h"
#include "Tests/TAModelTestKit.h"

// BT-52 (card 51): the model library (Saved/Models/<id>) - import, persistence, refusals, path safety, caps.
// Every test points the library at a throw-away folder (SetRootDirOverride): the real Saved/Models is never written.

using namespace TAModelTestKit;

namespace TAModelLibraryTestsPrivate
{
	/** A game instance with a model library rooted in a temp folder; cleans up after itself. */
	struct FLibraryFixture
	{
		UGameInstance* GI = nullptr;
		UTAModelLibrary* Lib = nullptr;
		FString Dir;
		FString Root;
		FString Sources;

		explicit FLibraryFixture(const TCHAR* Label)
		{
			Dir = MakeTempDir(Label);
			Root = Dir / TEXT("Models");
			Sources = Dir / TEXT("Sources");
			IFileManager::Get().MakeDirectory(*Sources, true);
			GI = NewObject<UGameInstance>(GetTransientPackage());
			GI->Init();
			Lib = GI->GetSubsystem<UTAModelLibrary>();
			if (Lib)
			{
				Lib->SetRootDirOverride(Root);
			}
		}

		~FLibraryFixture()
		{
			if (GI)
			{
				GI->Shutdown();
			}
			IFileManager::Get().DeleteDirectory(*Dir, false, true);
		}

		FString Write(const FString& Name, const TArray<uint8>& Bytes) const { return WriteTempFile(Sources, Name, Bytes); }

		/** Sub-folders of the library root. */
		TArray<FString> Folders() const
		{
			TArray<FString> Out;
			IFileManager::Get().FindFiles(Out, *(Root / TEXT("*")), false, true);
			return Out;
		}
	};

	static TArray<uint8> BoxGlb(const FVector3f& Half = FVector3f(2.f, 1.5f, 1.f))
	{
		FGlbSpec S;
		S.Meshes.Add(MakeBox(Half));
		return BuildGlb(S);
	}
}

// ---------------------------------------------------------------------------------------------
// Pure helpers
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelLibraryHelpersTest, "TwinArchitect.Models.Library.Helpers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAModelLibraryHelpersTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Good : { TEXT("a"), TEXT("0123456789abcdef"), TEXT("z9"), TEXT("abcdefghijklmnopqrstuvwxyz012345") })
	{
		TestTrue(*FString::Printf(TEXT("'%s' is a valid id"), Good), UTAModelLibrary::IsValidId(Good));
	}
	for (const TCHAR* Bad : { TEXT(""), TEXT("."), TEXT(".."), TEXT("../x"), TEXT("a/b"), TEXT("a\\b"), TEXT("A"), TEXT("ab cd"), TEXT("ab.cd"),
		TEXT("ab-cd"), TEXT("ab_cd"), TEXT("abc\n"), TEXT("%2e%2e"), TEXT("C:"), TEXT("con:"), TEXT("café") })
	{
		TestFalse(*FString::Printf(TEXT("'%s' is not a valid id"), Bad), UTAModelLibrary::IsValidId(Bad));
	}
	TestFalse(TEXT("33 characters is too long"), UTAModelLibrary::IsValidId(FString::ChrN(33, TEXT('a'))));
	TestTrue(TEXT("32 characters is fine"), UTAModelLibrary::IsValidId(FString::ChrN(32, TEXT('a'))));

	TestTrue(TEXT(".glb"), UTAModelLibrary::IsSupportedExtension(TEXT("C:/x/model.glb")));
	TestTrue(TEXT(".GLTF in capitals"), UTAModelLibrary::IsSupportedExtension(TEXT("model.GLTF")));
	TestFalse(TEXT(".obj"), UTAModelLibrary::IsSupportedExtension(TEXT("model.obj")));
	TestFalse(TEXT(".fbx"), UTAModelLibrary::IsSupportedExtension(TEXT("model.fbx")));
	TestFalse(TEXT("no extension"), UTAModelLibrary::IsSupportedExtension(TEXT("model")));
	TestFalse(TEXT("double extension"), UTAModelLibrary::IsSupportedExtension(TEXT("model.glb.exe")));
	TestFalse(TEXT("empty"), UTAModelLibrary::IsSupportedExtension(FString()));

	TestEqual(TEXT("plain name kept"), UTAModelLibrary::SanitizeName(TEXT("Tower")), FString(TEXT("Tower")));
	TestEqual(TEXT("spaces collapsed and trimmed"), UTAModelLibrary::SanitizeName(TEXT("  big   old\ttower  ")), FString(TEXT("big old tower")));
	TestEqual(TEXT("control characters dropped"), UTAModelLibrary::SanitizeName(FString::Printf(TEXT("a%cb%cc"), 1, 127)), FString(TEXT("abc")));
	TestEqual(TEXT("empty -> Model"), UTAModelLibrary::SanitizeName(FString()), FString(TEXT("Model")));
	TestEqual(TEXT("only spaces -> Model"), UTAModelLibrary::SanitizeName(TEXT("    ")), FString(TEXT("Model")));
	TestEqual(TEXT("only control characters -> Model"), UTAModelLibrary::SanitizeName(FString::Printf(TEXT("%c%c"), 2, 3)), FString(TEXT("Model")));
	TestEqual(TEXT("cut at 40 characters"), UTAModelLibrary::SanitizeName(FString::ChrN(100, TEXT('x'))).Len(), 40);
	TestEqual(TEXT("accented letters are kept"), UTAModelLibrary::SanitizeName(TEXT("Café Bar")), FString(TEXT("Café Bar")));

	TestEqual(TEXT("at most 200 models"), UTAModelLibrary::MaxModels, 200);
	TestEqual(TEXT("at most 4 parsed models in memory"), UTAModelLibrary::MaxCachedModels, 4);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Import, files on disk, reload, remove, cache
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelLibraryImportTest, "TwinArchitect.Models.Library.Import",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAModelLibraryImportTest::RunTest(const FString& Parameters)
{
	using namespace TAModelLibraryTestsPrivate;

	FLibraryFixture F(TEXT("LibImport"));
	if (!TestNotNull(TEXT("library subsystem"), F.Lib)) { return false; }
	TestEqual(TEXT("starts empty"), F.Lib->GetCount(), 0);
	TestEqual(TEXT("root is the override"), FPaths::ConvertRelativePathToFull(F.Lib->GetRootDir()), FPaths::ConvertRelativePathToFull(F.Root));

	int32 Changes = 0;
	const FDelegateHandle Handle = F.Lib->OnChanged.AddLambda([&Changes]() { ++Changes; });

	const TArray<uint8> Source = BoxGlb();
	const FString Path = F.Write(TEXT("my   tower.glb"), Source);
	const FTAModelImportResult R = F.Lib->ImportFile(Path);
	if (!TestTrue(TEXT("import succeeds"), R.bOk)) { AddError(R.Error); return false; }
	TestEqual(TEXT("one change event per import"), Changes, 1);
	TestTrue(TEXT("valid id"), UTAModelLibrary::IsValidId(R.Entry.Id));
	TestEqual(TEXT("name = tidy file name"), R.Entry.Name, FString(TEXT("my tower")));
	TestEqual(TEXT("stored as model.glb"), R.Entry.FileName, FString(TEXT("model.glb")));
	TestEqual(TEXT("size in bytes"), R.Entry.SizeBytes, static_cast<int64>(Source.Num()));
	TestEqual(TEXT("triangles"), R.Entry.Triangles, 12);
	TestEqual(TEXT("vertices"), R.Entry.Vertices, 8);
	TestTrue(TEXT("size in metres (front 2, side 4, up 3)"), R.Entry.SizeM.Equals(FVector(2.0, 4.0, 3.0), 0.02));
	TestTrue(TEXT("imported just now"), (FDateTime::UtcNow() - R.Entry.ImportedUtc).GetTotalSeconds() < 60.0);
	TestEqual(TEXT("one model"), F.Lib->GetCount(), 1);
	TestNotNull(TEXT("Find"), F.Lib->Find(R.Entry.Id));
	TestNull(TEXT("Find unknown"), F.Lib->Find(TEXT("0000")));

	// Exactly the validated bytes are stored, next to a thumbnail and the metadata. Nothing half-written is left.
	const FString ModelDir = F.Root / R.Entry.Id;
	TArray<uint8> Stored;
	TestTrue(TEXT("model.glb exists"), FFileHelper::LoadFileToArray(Stored, *(ModelDir / TEXT("model.glb"))));
	TestTrue(TEXT("stored bytes are the imported bytes"), Stored == Source);
	TestTrue(TEXT("thumb.png exists"), IFileManager::Get().FileSize(*(ModelDir / TEXT("thumb.png"))) > 100);
	TestTrue(TEXT("meta.json exists"), IFileManager::Get().FileSize(*(ModelDir / TEXT("meta.json"))) > 10);
	TArray<FString> Leftovers;
	IFileManager::Get().FindFiles(Leftovers, *(ModelDir / TEXT("*.tmp")), true, false);
	TestEqual(TEXT("no .tmp files left"), Leftovers.Num(), 0);
	TestEqual(TEXT("the source file is untouched"), IFileManager::Get().FileSize(*Path), static_cast<int64>(Source.Num()));
	TestEqual(TEXT("model path"), FPaths::ConvertRelativePathToFull(F.Lib->GetModelFilePath(R.Entry.Id)), FPaths::ConvertRelativePathToFull(ModelDir / TEXT("model.glb")));
	TestEqual(TEXT("thumbnail path"), FPaths::ConvertRelativePathToFull(F.Lib->GetThumbnailPath(R.Entry.Id)), FPaths::ConvertRelativePathToFull(ModelDir / TEXT("thumb.png")));

	// Parsed model: served from the cache, the same object on every call.
	FString Error;
	const TSharedPtr<const FTAGltfModel> M1 = F.Lib->LoadModel(R.Entry.Id, &Error);
	if (TestTrue(TEXT("LoadModel"), M1.IsValid()))
	{
		TestEqual(TEXT("loaded triangles"), M1->TriangleCount, 12);
		TestTrue(TEXT("cached: same object"), F.Lib->LoadModel(R.Entry.Id) == M1);
	}

	// A .gltf is stored as model.gltf.
	const FTAModelImportResult G = F.Lib->ImportFile(F.Write(TEXT("tower.gltf"), BuildGltfText([] { FGlbSpec S; S.Meshes.Add(MakePyramid(2, 2, 2)); return S; }())));
	if (TestTrue(TEXT(".gltf import"), G.bOk))
	{
		TestEqual(TEXT("stored as model.gltf"), G.Entry.FileName, FString(TEXT("model.gltf")));
		TestTrue(TEXT("model.gltf exists"), IFileManager::Get().FileExists(*(F.Root / G.Entry.Id / TEXT("model.gltf"))));
		TestFalse(TEXT("no model.glb for it"), IFileManager::Get().FileExists(*(F.Root / G.Entry.Id / TEXT("model.glb"))));
		TestEqual(TEXT("pyramid triangles"), F.Lib->LoadModel(G.Entry.Id).IsValid() ? F.Lib->LoadModel(G.Entry.Id)->TriangleCount : -1, 6);
	}
	TestEqual(TEXT("two models, two changes"), Changes, 2);
	TestTrue(TEXT("ids are unique"), R.Entry.Id != G.Entry.Id);

	// Same file twice: two separate library entries.
	const FTAModelImportResult Again = F.Lib->ImportFile(Path);
	TestTrue(TEXT("the same file can be imported again"), Again.bOk && Again.Entry.Id != R.Entry.Id);
	TestEqual(TEXT("three models"), F.Lib->GetCount(), 3);

	// A new session (new GameInstance on the same folder) sees the library as it was.
	{
		UGameInstance* GI2 = NewObject<UGameInstance>(GetTransientPackage());
		GI2->Init();
		UTAModelLibrary* Lib2 = GI2->GetSubsystem<UTAModelLibrary>();
		if (TestNotNull(TEXT("second library"), Lib2))
		{
			Lib2->SetRootDirOverride(F.Root);
			TestEqual(TEXT("survives a restart: 3 models"), Lib2->GetCount(), 3);
			const FTAModelEntry* E = Lib2->Find(R.Entry.Id);
			if (TestNotNull(TEXT("entry survives"), E))
			{
				TestEqual(TEXT("name survives"), E->Name, FString(TEXT("my tower")));
				TestEqual(TEXT("triangles survive"), E->Triangles, 12);
				TestEqual(TEXT("vertices survive"), E->Vertices, 8);
				TestTrue(TEXT("size survives"), E->SizeM.Equals(R.Entry.SizeM, 0.01));
				TestEqual(TEXT("file name survives"), E->FileName, FString(TEXT("model.glb")));
				TestEqual(TEXT("bytes survive"), E->SizeBytes, static_cast<int64>(Source.Num()));
			}
			TestTrue(TEXT("the reloaded model parses"), Lib2->LoadModel(R.Entry.Id).IsValid());
			// Order = import order.
			if (TestEqual(TEXT("3 entries listed"), Lib2->GetModels().Num(), 3))
			{
				TestEqual(TEXT("first imported first"), Lib2->GetModels()[0].Id, R.Entry.Id);
				TestEqual(TEXT("last imported last"), Lib2->GetModels()[2].Id, Again.Entry.Id);
			}
		}
		GI2->Shutdown();
	}

	// Remove: files, entry, cache and event all go; the neighbours stay.
	const int32 Before = Changes;
	TestTrue(TEXT("remove"), F.Lib->RemoveModel(R.Entry.Id));
	TestEqual(TEXT("one change event"), Changes, Before + 1);
	TestFalse(TEXT("folder deleted"), IFileManager::Get().DirectoryExists(*ModelDir));
	TestNull(TEXT("entry gone"), F.Lib->Find(R.Entry.Id));
	TestNull(TEXT("cannot load a removed model"), F.Lib->LoadModel(R.Entry.Id, &Error).Get());
	TestFalse(TEXT("a reason is given"), Error.IsEmpty());
	TestFalse(TEXT("removing twice fails"), F.Lib->RemoveModel(R.Entry.Id));
	TestEqual(TEXT("two models left"), F.Lib->GetCount(), 2);
	TestTrue(TEXT("the other models are untouched"), F.Lib->LoadModel(G.Entry.Id).IsValid() && F.Lib->LoadModel(Again.Entry.Id).IsValid());

	// A model file that was damaged after import: no crash, a reason, the entry stays so the user can delete it.
	{
		FFileHelper::SaveArrayToFile(TArray<uint8>({ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13 }), *(F.Root / Again.Entry.Id / TEXT("model.glb")));
		F.Lib->SetRootDirOverride(F.Root); // new session: nothing cached
		FString Why;
		TestNull(TEXT("damaged file does not load"), F.Lib->LoadModel(Again.Entry.Id, &Why).Get());
		TestFalse(TEXT("damaged file: reason"), Why.IsEmpty());
		TestNotNull(TEXT("damaged file: still listed"), F.Lib->Find(Again.Entry.Id));
		TestTrue(TEXT("damaged file can be deleted"), F.Lib->RemoveModel(Again.Entry.Id));
	}

	F.Lib->OnChanged.Remove(Handle);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Refusals and path safety
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelLibraryRefusalTest, "TwinArchitect.Models.Library.Refusals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAModelLibraryRefusalTest::RunTest(const FString& Parameters)
{
	using namespace TAModelLibraryTestsPrivate;

	FLibraryFixture F(TEXT("LibRefuse"));
	if (!TestNotNull(TEXT("library subsystem"), F.Lib)) { return false; }
	int32 Changes = 0;
	F.Lib->OnChanged.AddLambda([&Changes]() { ++Changes; });

	// A sentinel next to the library: nothing below may ever touch it.
	const FString Sentinel = WriteTempFile(F.Dir, TEXT("sentinel.txt"), Utf8Bytes(TEXT("keep me")));
	IFileManager::Get().MakeDirectory(*(F.Dir / TEXT("neighbour")), true);
	const FString NeighbourFile = WriteTempFile(F.Dir / TEXT("neighbour"), TEXT("file.txt"), Utf8Bytes(TEXT("keep me too")));

	auto ExpectRefused = [&](const TCHAR* Name, const FString& Path)
	{
		const FTAModelImportResult R = F.Lib->ImportFile(Path);
		TestFalse(*FString::Printf(TEXT("%s: refused"), Name), R.bOk);
		TestFalse(*FString::Printf(TEXT("%s: reason given"), Name), R.Error.IsEmpty());
		TestEqual(*FString::Printf(TEXT("%s: nothing imported"), Name), F.Lib->GetCount(), 0);
		TestEqual(*FString::Printf(TEXT("%s: no folder created"), Name), F.Folders().Num(), 0);
		TestEqual(*FString::Printf(TEXT("%s: no change event"), Name), Changes, 0);
	};

	ExpectRefused(TEXT("empty path"), FString());
	ExpectRefused(TEXT("missing file"), F.Sources / TEXT("nope.glb"));
	IFileManager::Get().MakeDirectory(*(F.Sources / TEXT("folder.glb")), true);
	ExpectRefused(TEXT("a folder named like a model"), F.Sources / TEXT("folder.glb"));
	ExpectRefused(TEXT("wrong extension, valid content"), F.Write(TEXT("model.txt"), BoxGlb()));
	ExpectRefused(TEXT("no extension"), F.Write(TEXT("model"), BoxGlb()));
	ExpectRefused(TEXT("double extension"), F.Write(TEXT("model.glb.exe"), BoxGlb()));
	ExpectRefused(TEXT("empty file"), F.Write(TEXT("empty.glb"), TArray<uint8>()));
	ExpectRefused(TEXT("garbage"), F.Write(TEXT("junk.glb"), Utf8Bytes(TEXT("definitely not a glb file, just text"))));
	{
		TArray<uint8> Cut = BoxGlb();
		Cut.SetNum(Cut.Num() / 2);
		ExpectRefused(TEXT("truncated glb"), F.Write(TEXT("cut.glb"), Cut));
	}
	ExpectRefused(TEXT("external reference"), F.Write(TEXT("ref.gltf"), Utf8Bytes(
		TEXT("{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"byteLength\":4,\"uri\":\"../sentinel.txt\"}],\"meshes\":[],\"nodes\":[],\"scenes\":[{}]}"))));
	{
		FTriJson Bad;
		Bad.Extra = TEXT(",\"extensionsRequired\":[\"KHR_draco_mesh_compression\"]");
		ExpectRefused(TEXT("draco"), F.Write(TEXT("draco.glb"), MakeGlb(Bad.ToString(), TriBin())));
	}
	{
		FTriJson Bad;
		Bad.Accessors = TEXT("[{\"bufferView\":0,\"componentType\":5126,\"count\":2000000000,\"type\":\"VEC3\"},{\"bufferView\":1,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}]");
		ExpectRefused(TEXT("claims 2 billion vertices"), F.Write(TEXT("huge.glb"), MakeGlb(Bad.ToString(), TriBin())));
	}
	TestEqual(TEXT("the user is told what to pick"), F.Lib->ImportFile(F.Write(TEXT("a.obj"), BoxGlb())).Error, FString(TEXT("Pick a .glb or .gltf file.")));

	// Library ids never reach a path unchecked.
	TestTrue(TEXT("sentinel exists before"), IFileManager::Get().FileExists(*Sentinel));
	const FTAModelImportResult Ok = F.Lib->ImportFile(F.Write(TEXT("ok.glb"), BoxGlb()));
	if (!TestTrue(TEXT("a good file still imports afterwards"), Ok.bOk)) { return false; }
	for (const TCHAR* Id : { TEXT(".."), TEXT("../Models"), TEXT("..\\neighbour"), TEXT("."), TEXT(""), TEXT("a/../.."), TEXT("%2e%2e%2f") })
	{
		TestFalse(*FString::Printf(TEXT("RemoveModel('%s') refused"), Id), F.Lib->RemoveModel(Id));
		TestNull(*FString::Printf(TEXT("Find('%s')"), Id), F.Lib->Find(Id));
		TestTrue(*FString::Printf(TEXT("GetModelFilePath('%s') is empty"), Id), F.Lib->GetModelFilePath(Id).IsEmpty());
		TestTrue(*FString::Printf(TEXT("GetThumbnailPath('%s') is empty"), Id), F.Lib->GetThumbnailPath(Id).IsEmpty());
		FString Why;
		TestNull(*FString::Printf(TEXT("LoadModel('%s')"), Id), F.Lib->LoadModel(Id, &Why).Get());
	}
	// A well-formed id that is simply not in the library resolves inside the library root and removes nothing.
	TestFalse(TEXT("RemoveModel of an unknown but well-formed id"), F.Lib->RemoveModel(TEXT("neighbour")));
	TestTrue(TEXT("its path stays under the library root"),
		FPaths::ConvertRelativePathToFull(F.Lib->GetModelFilePath(TEXT("neighbour"))).StartsWith(FPaths::ConvertRelativePathToFull(F.Root)));
	TestTrue(TEXT("sentinel survived"), IFileManager::Get().FileExists(*Sentinel));
	TestTrue(TEXT("neighbour folder survived"), IFileManager::Get().FileExists(*NeighbourFile));
	TestEqual(TEXT("the good model is still there"), F.Lib->GetCount(), 1);

	// Stray folders in the library root are ignored (not loaded, not deleted).
	IFileManager::Get().MakeDirectory(*(F.Root / TEXT("Not A Model")), true);
	IFileManager::Get().MakeDirectory(*(F.Root / TEXT("emptyfolder")), true);
	WriteTempFile(F.Root / TEXT("emptyfolder"), TEXT("model.glb.txt"), Utf8Bytes(TEXT("x")));
	F.Lib->Reload();
	TestEqual(TEXT("stray folders are not models"), F.Lib->GetCount(), 1);
	TestTrue(TEXT("stray folders are left alone"), IFileManager::Get().DirectoryExists(*(F.Root / TEXT("emptyfolder"))));
	return true;
}

// ---------------------------------------------------------------------------------------------
// Caps: 200 models, 4 parsed models in memory
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelLibraryCapsTest, "TwinArchitect.Models.Library.Caps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAModelLibraryCapsTest::RunTest(const FString& Parameters)
{
	using namespace TAModelLibraryTestsPrivate;

	FLibraryFixture F(TEXT("LibCaps"));
	if (!TestNotNull(TEXT("library subsystem"), F.Lib)) { return false; }

	FGlbSpec Tiny;
	Tiny.Meshes.Add(MakePyramid(1, 1, 1));
	const FString Path = F.Write(TEXT("tiny.glb"), BuildGlb(Tiny));

	TArray<FString> Ids;
	for (int32 i = 0; i < UTAModelLibrary::MaxModels; ++i)
	{
		const FTAModelImportResult R = F.Lib->ImportFile(Path);
		if (!R.bOk)
		{
			AddError(FString::Printf(TEXT("import %d failed: %s"), i, *R.Error));
			return false;
		}
		Ids.Add(R.Entry.Id);
	}
	TestEqual(TEXT("200 models"), F.Lib->GetCount(), 200);
	TestTrue(TEXT("200 distinct ids"), TSet<FString>(Ids).Num() == 200);

	const FTAModelImportResult Over = F.Lib->ImportFile(Path);
	TestFalse(TEXT("the 201st import is refused"), Over.bOk);
	TestTrue(TEXT("the reason says the library is full"), Over.Error.Contains(TEXT("full")));
	TestEqual(TEXT("still 200 models"), F.Lib->GetCount(), 200);
	TestEqual(TEXT("still 200 folders"), F.Folders().Num(), 200);

	// A restart on 250 folders still loads at most 200.
	for (int32 i = 0; i < 50; ++i)
	{
		const FString Extra = F.Root / FString::Printf(TEXT("extra%02d"), i);
		IFileManager::Get().MakeDirectory(*Extra, true);
		IFileManager::Get().Copy(*(Extra / TEXT("model.glb")), *(F.Root / Ids[0] / TEXT("model.glb")));
	}
	F.Lib->Reload();
	TestEqual(TEXT("a reload never lists more than 200"), F.Lib->GetCount(), 200);

	// Deleting one makes room again.
	TestTrue(TEXT("remove one"), F.Lib->RemoveModel(F.Lib->GetModels()[0].Id));
	TestTrue(TEXT("room for one more"), F.Lib->ImportFile(Path).bOk);

	// Memory: only the 4 most recently used models stay parsed.
	for (int32 i = 0; i < 12; ++i)
	{
		F.Lib->LoadModel(F.Lib->GetModels()[i].Id);
		TestTrue(TEXT("never more than 4 parsed models"), F.Lib->GetCachedModelCount() <= UTAModelLibrary::MaxCachedModels);
	}
	TestEqual(TEXT("exactly 4 parsed models after many loads"), F.Lib->GetCachedModelCount(), UTAModelLibrary::MaxCachedModels);
	return true;
}
