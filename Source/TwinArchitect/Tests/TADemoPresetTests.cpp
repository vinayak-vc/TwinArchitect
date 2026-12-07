#include "Misc/AutomationTest.h"
#include "Components/TAComponentMeshBuilder.h"
#include "Components/TAComponentService.h"
#include "Core/TAProjectCatalog.h"
#include "Core/TAProjectSubsystem.h"
#include "Demo/TADemoLand.h"
#include "Demo/TADemoPreset.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Geo/TAElevationService.h"
#include "Geo/TAGeoSubsystem.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Models/TAGltfParser.h"
#include "Models/TAModelLibrary.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/TAModelTestKit.h"

// The built-in demo preset: a ready-made Doha project for one real district (BT-127: placed from the real OSM roads, footprints,
// parks and coastline; nothing in the sea) plus 16 bundled 3D models, so a demonstration never starts on an empty map.

using namespace TAModelTestKit;

namespace TADemoTestsPrivate
{
	static bool IsPointType(ETAComponentType Type)
	{
		return Type == ETAComponentType::Trees || Type == ETAComponentType::Vehicles || Type == ETAComponentType::PoiSigns
			|| Type == ETAComponentType::StreetLight || Type == ETAComponentType::Model;
	}

	/** The test map for the scene test: east = +X, north = -Y, centred on the demo's centre. */
	static FVector DemoGeoToWorld(const FTAGeoPoint& P)
	{
		const double MetresPerDegLon = 111320.0 * FMath::Cos(FMath::DegreesToRadians(FTADemoPreset::CentreLat));
		return FVector((P.Lon - FTADemoPreset::CentreLon) * MetresPerDegLon * 100.0, -(P.Lat - FTADemoPreset::CentreLat) * 110540.0 * 100.0, P.Alt * 100.0);
	}

	static TArray<uint8> BoxGlb(const FVector3f& Half)
	{
		FGlbSpec S;
		S.Meshes.Add(MakeBox(Half));
		return BuildGlb(S);
	}

	/** A game instance whose model library and project folder are throw-away. */
	struct FDemoFixture
	{
		UGameInstance* GI = nullptr;
		UTAModelLibrary* Lib = nullptr;
		UTADemoSubsystem* Demo = nullptr;
		UTAProjectSubsystem* Project = nullptr;
		FString Dir;
		FString ProjectsDir;

		explicit FDemoFixture(const TCHAR* Label)
		{
			Dir = MakeTempDir(Label);
			ProjectsDir = Dir / TEXT("Projects");
			GI = NewObject<UGameInstance>(GetTransientPackage());
			GI->Init();
			Lib = GI->GetSubsystem<UTAModelLibrary>();
			Demo = GI->GetSubsystem<UTADemoSubsystem>();
			Project = GI->GetSubsystem<UTAProjectSubsystem>();
			if (Lib)
			{
				Lib->SetRootDirOverride(Dir / TEXT("Models")); // never the real Saved/Models
			}
			if (Demo)
			{
				Demo->SetMarkerPathOverrideForTest(Dir / TEXT("Demo") / TEXT("installed.txt"));
			}
		}

		bool IsOk() const { return GI && Lib && Demo && Project; }

		~FDemoFixture()
		{
			if (GI)
			{
				GI->Shutdown();
			}
			IFileManager::Get().DeleteDirectory(*Dir, false, true);
		}
	};
}

// ---------------------------------------------------------------------------------------------
// The generated project
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADemoPresetBuildTest, "TwinArchitect.Demo.Preset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADemoPresetBuildTest::RunTest(const FString& Parameters)
{
	using namespace TADemoTestsPrivate;
	const FTAProjectData Data = FTADemoPreset::Build();

	// Deterministic: the committed file can only stay in sync if two runs agree.
	const FString Json = FTADemoPreset::ToJson(Data);
	TestFalse(TEXT("serialises"), Json.IsEmpty());
	TestEqual(TEXT("two builds are identical"), FTADemoPreset::ToJson(FTADemoPreset::Build()), Json);

	// The project itself.
	TestTrue(TEXT("a fixed project id"), Data.ProjectId.IsValid() && Data.ProjectId == FTADemoPreset::GetProjectId());
	TestEqual(TEXT("its name"), Data.Name, FTADemoPreset::GetProjectName());
	TestTrue(TEXT("the project file name is the id"), FTADemoPreset::GetProjectFileName().StartsWith(Data.ProjectId.ToString(EGuidFormats::DigitsWithHyphens)));
	TestTrue(TEXT("the camera looks at the project"), FMath::Abs(Data.CameraTarget.Lat - Data.Location.Lat) < 1e-9 && FMath::Abs(Data.CameraTarget.Lon - Data.Location.Lon) < 1e-9);
	TestTrue(TEXT("a sensible camera distance"), Data.CameraDistance > 200.f && Data.CameraDistance < 3000.f);
	TestEqual(TEXT("late afternoon"), Data.Environment.TimeOfDayHours, 16.5f);

	// The AI tower: the demo shows that feature too.
	if (TestTrue(TEXT("an AI structure"), Data.AiStructure.IsSet()))
	{
		const FTABuildingInstance& Tower = Data.AiStructure.GetValue();
		TestTrue(TEXT("with an id"), Tower.Id.IsValid());
		TestEqual(TEXT("a twin tower"), Tower.Spec.Form, ETABuildingForm::Twin);
		TestTrue(TEXT("its site is in the district"), UTAGeoSubsystem::IsValidLatLon(Tower.Site.Lat, Tower.Site.Lon)
			&& FMath::Abs(Tower.Site.Lat - FTADemoPreset::CentreLat) < 0.01 && FMath::Abs(Tower.Site.Lon - FTADemoPreset::CentreLon) < 0.01);
		TestTrue(TEXT("and it is the build site"), Data.BuildSite.IsSet() && Data.BuildSite->Lat == Tower.Site.Lat && Data.BuildSite->Lon == Tower.Site.Lon);
	}

	// Components.
	TestTrue(TEXT("a populated project"), Data.Components.Num() >= 300);
	TestTrue(TEXT("but not an unmanageable one"), Data.Components.Num() <= 900);
	double MinLat, MaxLat, MinLon, MaxLon;
	FTADemoPreset::GetAreaBounds(MinLat, MaxLat, MinLon, MaxLon);
	TestEqual(TEXT("the area is 50 km tall"), (MaxLat - MinLat) * 111320.0 / 1000.0, FTADemoPreset::AreaKm, 0.01);

	TSet<FGuid> Ids;
	TSet<ETAComponentType> TypesUsed;
	TSet<FString> ModelIdsUsed;
	TSet<FString> LibraryIds;
	for (const FTADemoModel& M : FTADemoPreset::GetModels()) { LibraryIds.Add(M.Id); }
	int32 ModelCount = 0;
	int32 BadPoints = 0, BadShape = 0, BadModel = 0, BadValues = 0, Outside = 0, BadNames = 0, DuplicateIds = 0;
	double FarthestKm = 0.0;
	for (const FTAPlacedComponent& C : Data.Components)
	{
		TypesUsed.Add(C.Type);
		bool bAlreadyThere = false;
		Ids.Add(C.Id, &bAlreadyThere);
		DuplicateIds += (!C.Id.IsValid() || bAlreadyThere || C.Id == Data.ProjectId) ? 1 : 0;
		BadNames += C.Name.TrimStartAndEnd().IsEmpty() ? 1 : 0;
		for (const FTAGeoPoint& P : C.Points)
		{
			BadPoints += (!UTAGeoSubsystem::IsValidLatLon(P.Lat, P.Lon) || !FMath::IsFinite(P.Alt)) ? 1 : 0;
			Outside += (P.Lat < MinLat || P.Lat > MaxLat || P.Lon < MinLon || P.Lon > MaxLon) ? 1 : 0;
			FarthestKm = FMath::Max(FarthestKm, FMath::Max(FMath::Abs(P.Lat - FTADemoPreset::CentreLat) * 111.32, FMath::Abs(P.Lon - FTADemoPreset::CentreLon) * 100.6));
		}
		if (FTAComponentMeshBuilder::IsAreaType(C.Type))
		{
			BadShape += C.Points.Num() < 3 ? 1 : 0;
			if (C.Type == ETAComponentType::Building)
			{
				BadValues += (C.Height < FTAComponentMeshBuilder::MinBuildingHeightM || C.Height > FTAComponentMeshBuilder::MaxBuildingHeightM) ? 1 : 0;
			}
		}
		else if (FTAComponentMeshBuilder::IsLineType(C.Type))
		{
			BadShape += C.Points.Num() < 2 ? 1 : 0;
			BadValues += FMath::Abs(FTAComponentMeshBuilder::ClampWidth(C.Type, C.Width) - C.Width) > 1e-3f ? 1 : 0;
		}
		else
		{
			BadShape += C.Points.Num() != 1 ? 1 : 0;
		}
		if (C.Type == ETAComponentType::Model)
		{
			++ModelCount;
			ModelIdsUsed.Add(C.ModelId);
			BadModel += (!LibraryIds.Contains(C.ModelId) || !(C.Scale >= UTAComponentService::MinModelScale && C.Scale <= UTAComponentService::MaxModelScale)) ? 1 : 0;
		}
		else
		{
			BadModel += C.ModelId.IsEmpty() ? 0 : 1;
		}
	}
	TestEqual(TEXT("ids are valid and unique"), DuplicateIds, 0);
	TestEqual(TEXT("every component has a name"), BadNames, 0);
	TestEqual(TEXT("every coordinate is a real place"), BadPoints, 0);
	TestEqual(TEXT("every coordinate is inside the 50 x 50 km box"), Outside, 0);
	TestEqual(TEXT("every shape has enough points"), BadShape, 0);
	TestEqual(TEXT("sizes and widths are in range"), BadValues, 0);
	TestEqual(TEXT("models name a bundled model, others none"), BadModel, 0);
	TestTrue(TEXT("it fills a real district, not one cluster"), FarthestKm > 0.6);
	TestTrue(TEXT("and stays inside that district (BT-127: district only, not the 50 km box)"), FarthestKm <= 2.3);

	// Every kind of component is shown; every bundled model is used.
	// (No Road / Waterway components: the real roads are already on the map and there is no real canal in the district.)
	for (const ETAComponentType Type : { ETAComponentType::Building, ETAComponentType::Pedestrian,
		ETAComponentType::GardenPark, ETAComponentType::Plaza, ETAComponentType::Trees, ETAComponentType::Vehicles, ETAComponentType::PoiSigns,
		ETAComponentType::StreetLight, ETAComponentType::Model })
	{
		TestTrue(*FString::Printf(TEXT("type %d is in the demo"), static_cast<int32>(Type)), TypesUsed.Contains(Type));
	}
	for (const FTADemoModel& M : FTADemoPreset::GetModels())
	{
		TestTrue(*FString::Printf(TEXT("model %s is placed somewhere"), M.Name), ModelIdsUsed.Contains(M.Id));
	}
	TestTrue(TEXT("a few hundred model placements, not thousands (one actor each)"), ModelCount >= 100 && ModelCount <= 300);

	// The elevation points the demo asks ArcGIS for stay well under what the service is willing to watch.
	const int32 Nodes = FTADemoPreset::EstimateElevationNodes(Data);
	AddInfo(FString::Printf(TEXT("Demo preset: %d components, %d model placements, %d elevation points (limit %d), farthest %.1f km"),
		Data.Components.Num(), ModelCount, Nodes, UTAElevationService::MaxMonitors, FarthestKm));
	TestTrue(TEXT("a real number of elevation points"), Nodes > 300);
	TestTrue(TEXT("well below the monitor limit"), Nodes <= UTAElevationService::MaxMonitors * 3 / 4);
	TestTrue(TEXT("and inside the 3,500 budget of the card"), Nodes <= 3500);

	// Saving and loading keeps all of it.
	FTAProjectData Reloaded;
	if (TestTrue(TEXT("the JSON reads back"), UTAProjectSubsystem::DeserializeProjectFromJson(Json, Reloaded)))
	{
		TestEqual(TEXT("same components"), Reloaded.Components.Num(), Data.Components.Num());
		TestTrue(TEXT("same AI structure"), Reloaded.AiStructure.IsSet() && Reloaded.AiStructure->Id == Data.AiStructure->Id);
		TestEqual(TEXT("and written out again, the same text"), FTADemoPreset::ToJson(Reloaded), Json);
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// The committed file is the generator's output
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADemoPresetFileTest, "TwinArchitect.Demo.CommittedFile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADemoPresetFileTest::RunTest(const FString& Parameters)
{
	const FString Expected = FTADemoPreset::ToJson(FTADemoPreset::Build());
	const FString Path = FTADemoPreset::GetBundledProjectPath();
	// Developers: after changing the layout, TA_DEMO_WRITE=1 rewrites the file (as does the ta.demo.export console command).
	if (FPlatformMisc::GetEnvironmentVariable(TEXT("TA_DEMO_WRITE")) == TEXT("1"))
	{
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
		TestTrue(TEXT("the preset file was written"), UTAProjectSubsystem::WriteFileAtomic(Path, Expected));
		AddInfo(FString::Printf(TEXT("Wrote %s"), *Path));
	}
	FString Actual;
	if (!TestTrue(TEXT("Content/Data/Demo/DohaDemo.tajson exists"), FFileHelper::LoadFileToString(Actual, *Path)))
	{
		return false;
	}
	TestTrue(TEXT("the file is exactly what the generator produces (run ta.demo.export, or TA_DEMO_WRITE=1 with this test, after a change)"), Actual.Replace(TEXT("\r\n"), TEXT("\n")) == Expected.Replace(TEXT("\r\n"), TEXT("\n"))); // git may convert line endings
	FTAProjectData FromFile;
	TestTrue(TEXT("the file loads"), UTAProjectSubsystem::DeserializeProjectFromJson(Actual, FromFile));
	TestEqual(TEXT("with all its components"), FromFile.Components.Num(), FTADemoPreset::Build().Components.Num());
	return true;
}

// ---------------------------------------------------------------------------------------------
// The bundled models
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADemoModelsTest, "TwinArchitect.Demo.Models",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADemoModelsTest::RunTest(const FString& Parameters)
{
	const TArray<FTADemoModel>& Models = FTADemoPreset::GetModels();
	TestEqual(TEXT("16 models"), Models.Num(), 16);
	TSet<FString> Ids, Files, Names;
	int32 TotalTriangles = 0;
	for (const FTADemoModel& M : Models)
	{
		const FString Id = M.Id;
		TestTrue(*FString::Printf(TEXT("%s: a valid library id"), M.Name), UTAModelLibrary::IsValidId(Id));
		TestTrue(*FString::Printf(TEXT("%s: unique id"), M.Name), !Ids.Contains(Id));
		TestTrue(*FString::Printf(TEXT("%s: unique file"), M.Name), !Files.Contains(FString(M.File)));
		TestTrue(*FString::Printf(TEXT("%s: unique name"), M.Name), !Names.Contains(FString(M.Name)));
		Ids.Add(Id); Files.Add(M.File); Names.Add(M.Name);
		TestTrue(*FString::Printf(TEXT("%s: a .glb"), M.Name), UTAModelLibrary::IsSupportedExtension(M.File));
		TestEqual(*FString::Printf(TEXT("%s: the name survives sanitising"), M.Name), UTAModelLibrary::SanitizeName(M.Name), FString(M.Name));

		const FString Path = FTADemoPreset::GetBundledModelPath(M);
		if (!TestTrue(*FString::Printf(TEXT("%s: the file is in Content/Data/Demo/Models (run Tools/MakeDemoModels.py)"), M.Name), IFileManager::Get().FileExists(*Path)))
		{
			continue;
		}
		const FTAGltfResult Parsed = FTAGltf::ParseFile(Path);
		if (!TestTrue(*FString::Printf(TEXT("%s: parses (%s)"), M.Name, *Parsed.Error), Parsed.bOk))
		{
			continue;
		}
		const FVector Size = Parsed.Model.GetSizeM();
		TestTrue(*FString::Printf(TEXT("%s: a real size (%.1f x %.1f x %.1f m)"), M.Name, Size.X, Size.Y, Size.Z),
			Size.GetMax() >= 1.0 && Size.GetMax() <= 200.0 && Size.GetMin() > 0.05);
		TestTrue(*FString::Printf(TEXT("%s: light enough for hundreds of copies (%d triangles)"), M.Name, Parsed.Model.TriangleCount),
			Parsed.Model.TriangleCount >= 100 && Parsed.Model.TriangleCount <= 6000);
		TestTrue(*FString::Printf(TEXT("%s: several materials, so it is not a single-colour blob"), M.Name), Parsed.Model.Materials.Num() >= 2);
		TestTrue(*FString::Printf(TEXT("%s: no warnings that something was dropped"), M.Name), Parsed.Warnings.Num() == 0);
		TotalTriangles += Parsed.Model.TriangleCount;
	}
	TestTrue(TEXT("the whole set is small"), TotalTriangles < 40000);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Installing a bundled model under a fixed id
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAImportBundledTest, "TwinArchitect.Demo.ImportBundled",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAImportBundledTest::RunTest(const FString& Parameters)
{
	using namespace TADemoTestsPrivate;
	FDemoFixture F(TEXT("ImportBundled"));
	if (!TestTrue(TEXT("fixture"), F.IsOk())) { return false; }
	const FTADemoModel& Palm = FTADemoPreset::GetModels()[0];
	const FString PalmPath = FTADemoPreset::GetBundledModelPath(Palm);

	// First time: stored under the fixed id.
	FTAModelImportResult R = F.Lib->ImportBundled(Palm.Id, PalmPath, Palm.Name);
	TestTrue(TEXT("imported"), R.bOk);
	TestFalse(TEXT("new, not 'already present'"), R.bAlreadyPresent);
	TestEqual(TEXT("under the fixed id"), R.Entry.Id, FString(Palm.Id));
	TestEqual(TEXT("with the display name"), R.Entry.Name, FString(Palm.Name));
	TestTrue(TEXT("a thumbnail was made"), IFileManager::Get().FileSize(*F.Lib->GetThumbnailPath(Palm.Id)) > 100);
	TestEqual(TEXT("one model in the library"), F.Lib->GetCount(), 1);
	TestTrue(TEXT("and it loads"), F.Lib->LoadModel(Palm.Id).IsValid());

	// Again: same bytes, nothing rewritten.
	const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*F.Lib->GetModelFilePath(Palm.Id));
	R = F.Lib->ImportBundled(Palm.Id, PalmPath, Palm.Name);
	TestTrue(TEXT("second time ok"), R.bOk);
	TestTrue(TEXT("already present"), R.bAlreadyPresent);
	TestEqual(TEXT("still one model"), F.Lib->GetCount(), 1);
	TestEqual(TEXT("the stored file was not touched"), IFileManager::Get().GetTimeStamp(*F.Lib->GetModelFilePath(Palm.Id)), Stamp);

	// A different file under the same id (a newer bundled version) replaces it.
	const FString Newer = WriteTempFile(F.Dir, TEXT("newer.glb"), BoxGlb(FVector3f(2.f, 1.5f, 1.f)));
	R = F.Lib->ImportBundled(Palm.Id, Newer, TEXT("Date Palm v2"));
	TestTrue(TEXT("replaced"), R.bOk);
	TestFalse(TEXT("not 'already present'"), R.bAlreadyPresent);
	TestEqual(TEXT("still one model"), F.Lib->GetCount(), 1);
	TestEqual(TEXT("with the new name"), F.Lib->Find(Palm.Id)->Name, FString(TEXT("Date Palm v2")));
	TSharedPtr<const FTAGltfModel> Loaded = F.Lib->LoadModel(Palm.Id);
	TestTrue(TEXT("the loaded model is the new one (a 12-triangle box)"), Loaded.IsValid() && Loaded->TriangleCount == 12);

	// Refusals change nothing.
	TestFalse(TEXT("an invalid id is refused"), F.Lib->ImportBundled(TEXT("../evil"), PalmPath, TEXT("x")).bOk);
	TestFalse(TEXT("an upper-case id is refused"), F.Lib->ImportBundled(TEXT("Palm"), PalmPath, TEXT("x")).bOk);
	TestFalse(TEXT("a missing file is refused"), F.Lib->ImportBundled(TEXT("demomissing"), F.Dir / TEXT("nope.glb"), TEXT("x")).bOk);
	const FString NotGlb = WriteTempFile(F.Dir, TEXT("junk.glb"), Utf8Bytes(TEXT("this is not a model")));
	TestFalse(TEXT("a corrupt file is refused"), F.Lib->ImportBundled(TEXT("demojunk"), NotGlb, TEXT("x")).bOk);
	TestFalse(TEXT("another extension is refused"), F.Lib->ImportBundled(TEXT("demoobj"), F.Dir / TEXT("model.obj"), TEXT("x")).bOk);
	TestEqual(TEXT("and none of them left a model behind"), F.Lib->GetCount(), 1);
	TestFalse(TEXT("no folder for a refused id"), IFileManager::Get().DirectoryExists(*(F.Lib->GetRootDir() / TEXT("demojunk"))));

	// A normal import still gets a random id.
	FTAModelImportResult Random = F.Lib->ImportFile(Newer);
	TestTrue(TEXT("a user import works"), Random.bOk && Random.Entry.Id != FString(Palm.Id) && Random.Entry.Id.Len() == 16);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Installing the preset: models + project
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADemoInstallTest, "TwinArchitect.Demo.Install",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADemoInstallTest::RunTest(const FString& Parameters)
{
	using namespace TADemoTestsPrivate;
	FDemoFixture F(TEXT("DemoInstall"));
	if (!TestTrue(TEXT("fixture"), F.IsOk())) { return false; }
	const FString ProjectPath = F.ProjectsDir / FTADemoPreset::GetProjectFileName();

	// A first install brings in every model and the project.
	UTADemoSubsystem::FInstallResult R = F.Demo->Install(F.ProjectsDir);
	TestTrue(*FString::Printf(TEXT("installed (%s)"), *R.Message), R.bOk);
	TestEqual(TEXT("16 models installed"), R.ModelsInstalled, 16);
	TestEqual(TEXT("none were there before"), R.ModelsPresent, 0);
	TestTrue(TEXT("the project was written"), R.bProjectWritten);
	TestEqual(TEXT("and the library has all 16"), F.Lib->GetCount(), 16);
	TestTrue(TEXT("the project file is there"), IFileManager::Get().FileExists(*ProjectPath));
	for (const FTADemoModel& M : FTADemoPreset::GetModels())
	{
		TestTrue(*FString::Printf(TEXT("%s is in the library under its fixed id"), M.Name), F.Lib->Find(M.Id) != nullptr);
	}

	// The Console lists it.
	const TArray<FTAProjectSummary> Rows = FTAProjectCatalog::ListProjects(F.ProjectsDir);
	if (TestEqual(TEXT("one project in the Console"), Rows.Num(), 1))
	{
		TestEqual(TEXT("with the demo's name"), Rows[0].Name, FTADemoPreset::GetProjectName());
		TestEqual(TEXT("and all its components"), Rows[0].ComponentCount, FTADemoPreset::Build().Components.Num());
		TestTrue(TEXT("and the twin tower"), Rows[0].BuildingSummary.Contains(TEXT("22 floors")));
	}

	// Opening it gives the whole project.
	if (TestTrue(TEXT("the project opens"), F.Project->Load(ProjectPath)))
	{
		TestEqual(TEXT("components"), F.Project->GetProject().Components.Num(), FTADemoPreset::Build().Components.Num());
		TestTrue(TEXT("the AI structure"), F.Project->GetProject().AiStructure.IsSet());
	}

	// A second install changes nothing; the user's edits to the demo are kept.
	FTAPlacedComponent Extra;
	Extra.Id = FGuid::NewGuid();
	Extra.Type = ETAComponentType::Trees;
	Extra.Name = TEXT("My own tree");
	Extra.Points = { { 25.31, 51.52, 0.0 } };
	F.Project->AddComponent(Extra);
	TestTrue(TEXT("saved"), F.Project->Save());
	R = F.Demo->Install(F.ProjectsDir);
	TestTrue(TEXT("second install ok"), R.bOk);
	TestEqual(TEXT("all models already there"), R.ModelsPresent, 16);
	TestEqual(TEXT("none new"), R.ModelsInstalled, 0);
	TestFalse(TEXT("the project was not rewritten"), R.bProjectWritten);
	FTAProjectData Kept;
	FString Text;
	TestTrue(TEXT("read it back"), FFileHelper::LoadFileToString(Text, *ProjectPath) && UTAProjectSubsystem::DeserializeProjectFromJson(Text, Kept));
	TestTrue(TEXT("the user's own tree is still in it"), Kept.Components.ContainsByPredicate([](const FTAPlacedComponent& C) { return C.Name == TEXT("My own tree"); }));

	// Deleted project: put back. Missing model: put back. Reset: the bundled version again.
	IFileManager::Get().Delete(*ProjectPath);
	F.Lib->RemoveModel(TEXT("demobus"));
	R = F.Demo->Install(F.ProjectsDir);
	TestTrue(TEXT("reinstall ok"), R.bOk);
	TestTrue(TEXT("the project is back"), R.bProjectWritten && IFileManager::Get().FileExists(*ProjectPath));
	TestEqual(TEXT("one model reinstalled"), R.ModelsInstalled, 1);
	TestEqual(TEXT("the other 15 were there"), R.ModelsPresent, 15);
	R = F.Demo->Install(F.ProjectsDir, /*bResetProject=*/true);
	TestTrue(TEXT("reset rewrites the project"), R.bOk && R.bProjectWritten);
	TestTrue(TEXT("and the user's tree is gone from it"), FFileHelper::LoadFileToString(Text, *ProjectPath)
		&& UTAProjectSubsystem::DeserializeProjectFromJson(Text, Kept)
		&& !Kept.Components.ContainsByPredicate([](const FTAPlacedComponent& C) { return C.Name == TEXT("My own tree"); }));

	// The "first start" install runs once.
	const FString Marker = F.Demo->GetMarkerPath();
	IFileManager::Get().Delete(*Marker);
	TestTrue(TEXT("the first start installs"), F.Demo->EnsureInstalledOnce(F.ProjectsDir));
	TestTrue(TEXT("and leaves its marker"), IFileManager::Get().FileExists(*Marker));
	TestFalse(TEXT("the next start does nothing"), F.Demo->EnsureInstalledOnce(F.ProjectsDir));
	return true;
}

// ---------------------------------------------------------------------------------------------
// In the scene
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADemoSceneTest, "TwinArchitect.Demo.Scene",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADemoSceneTest::RunTest(const FString& Parameters)
{
	using namespace TADemoTestsPrivate;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTAComponentService* Service = World ? World->GetSubsystem<UTAComponentService>() : nullptr;
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("component service"), Service) || !TestNotNull(TEXT("geo subsystem"), Geo)) { return false; }
	FDemoFixture F(TEXT("DemoScene"));
	if (!TestTrue(TEXT("fixture"), F.IsOk())) { return false; }
	World->SetGameInstance(F.GI);
	Service->SetGeoToWorldOverrideForTest(&DemoGeoToWorld);
	Geo->SetGeoToWorldOverrideForTest(&DemoGeoToWorld);

	const UTADemoSubsystem::FInstallResult Installed = F.Demo->Install(F.ProjectsDir);
	TestTrue(TEXT("demo installed"), Installed.bOk);
	TestTrue(TEXT("demo project loads"), F.Project->Load(Installed.ProjectPath));
	const FTAProjectData& Project = F.Project->GetProject();

	int32 Areas = 0, Lines = 0, Models = 0, Buildings = 0, Points = 0;
	for (const FTAPlacedComponent& C : Project.Components)
	{
		if (C.Type == ETAComponentType::Model) { ++Models; }
		else if (FTAComponentMeshBuilder::IsAreaType(C.Type)) { ++Areas; Buildings += C.Type == ETAComponentType::Building ? 1 : 0; }
		else if (FTAComponentMeshBuilder::IsLineType(C.Type)) { ++Lines; }
		else { ++Points; }
	}

	const double Start = FPlatformTime::Seconds();
	Service->Reconcile(true);
	const double Seconds = FPlatformTime::Seconds() - Start;
	AddInfo(FString::Printf(TEXT("Demo scene: %d areas, %d lines, %d models, %d instanced points built in %.2f s"), Areas, Lines, Models, Points, Seconds));

	TestEqual(TEXT("an actor for every area and line"), Service->GetActorCount(), Areas + Lines);
	TestEqual(TEXT("an actor for every model"), Service->GetModelActorCount(), Models);
	TestNotNull(TEXT("the instanced points (trees, lamps, cars, signs)"), Service->GetPointLayer());
	TestEqual(TEXT("every Building hides the city's building under it"), Geo->GetSourceFootprints(UTAGeoSubsystem::ComponentsFootprintSource()).Num(), Buildings);
	TestTrue(TEXT("a few seconds at most, not minutes"), Seconds < 30.0);

	// Nothing is left behind in the next project.
	F.Project->NewProject();
	TestEqual(TEXT("a new project clears the scene"), Service->GetActorCount() + Service->GetModelActorCount(), 0);
	TestEqual(TEXT("and the footprints"), Geo->GetRequestedFootprints().Num(), 0);
	Service->SetGeoToWorldOverrideForTest(nullptr);
	Geo->SetGeoToWorldOverrideForTest(nullptr);
	World->SetGameInstance(nullptr);
	return true;
}

// ---------------------------------------------------------------------------------------------
// BT-127: the preset follows the real map
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADemoLandGeometryTest, "TwinArchitect.Demo.LandGeometry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADemoLandGeometryTest::RunTest(const FString& Parameters)
{
	// A tiny hand-made district: a coastline running west to east along y = 0 (land on the LEFT = north), one road along y = 100,
	// one 20 x 20 m building, one 100 x 100 m park and one water polygon.
	const FString Json = TEXT("{\"districtE\":0,\"districtN\":200,\"radiusM\":600,"
		"\"roads\":[{\"class\":\"local\",\"name\":\"Test Street\",\"width\":10,\"pts\":[[-300,100],[300,100]]}],"
		"\"buildings\":[[[40,150],[60,150],[60,170],[40,170],[40,150]]],"
		"\"parks\":[[[-200,200],[-100,200],[-100,300],[-200,300],[-200,200]]],"
		"\"water\":[[[200,300],[260,300],[260,360],[200,360],[200,300]]],"
		"\"coast\":[[[-500,0],[500,0]]]}");
	FTADemoLand Land;
	if (!TestTrue(TEXT("the small district parses"), Land.LoadFromJson(Json))) { return false; }
	TestEqual(TEXT("one road"), Land.GetRoads().Num(), 1);
	TestEqual(TEXT("one building"), Land.GetBuildings().Num(), 1);

	// The sea is on the right of the coastline direction (south of an eastbound coast); a water polygon is sea too.
	TestTrue(TEXT("south of the coast is sea"), Land.IsSea(FVector2D(0.0, -50.0)));
	TestFalse(TEXT("north of the coast is land"), Land.IsSea(FVector2D(0.0, 50.0)));
	TestTrue(TEXT("inside a water polygon is sea"), Land.IsSea(FVector2D(230.0, 330.0)));
	TestEqual(TEXT("distance to the coast"), Land.DistanceToCoast(FVector2D(10.0, 40.0)), 40.0, 0.01);

	// Buildings and roads.
	TestEqual(TEXT("inside a footprint = 0"), Land.DistanceToBuilding(FVector2D(50.0, 160.0)), 0.0, 0.01);
	TestEqual(TEXT("10 m from a footprint edge"), Land.DistanceToBuilding(FVector2D(70.0, 160.0)), 10.0, 0.01);
	TestTrue(TEXT("on the carriageway is negative"), Land.DistanceToRoadEdge(FVector2D(0.0, 102.0)) < 0.0);
	TestEqual(TEXT("20 m from the centreline = 15 m from the edge"), Land.DistanceToRoadEdge(FVector2D(0.0, 120.0)), 15.0, 0.01);
	TestTrue(TEXT("a park contains its middle"), Land.InPark(FVector2D(-150.0, 250.0)));
	TestFalse(TEXT("but not a point outside"), Land.InPark(FVector2D(0.0, 250.0)));

	// IsFree combines them.
	TestTrue(TEXT("empty land is free"), Land.IsFree(FVector2D(-50.0, 200.0), 10.0, 10.0, 30.0));
	TestFalse(TEXT("the sea is not"), Land.IsFree(FVector2D(0.0, -50.0), 0.0, 0.0, 0.0));
	TestFalse(TEXT("a footprint is not"), Land.IsFree(FVector2D(50.0, 160.0), 5.0, 5.0, 30.0));
	TestFalse(TEXT("a road is not"), Land.IsFree(FVector2D(0.0, 101.0), 5.0, 5.0, 30.0));
	TestFalse(TEXT("too near the shore is not"), Land.IsFree(FVector2D(-50.0, 20.0), 5.0, 5.0, 30.0));
	TestFalse(TEXT("outside the district circle is not"), Land.IsFree(FVector2D(0.0, 900.0), 0.0, 0.0, 0.0));

	// Geometry helpers and a hostile file.
	TestEqual(TEXT("segment distance"), FTADemoLand::DistanceToSegment(FVector2D(5.0, 5.0), FVector2D(0.0, 0.0), FVector2D(10.0, 0.0)), 5.0, 1e-6);
	TestEqual(TEXT("ring area"), FTADemoLand::RingArea({ FVector2D(0, 0), FVector2D(10, 0), FVector2D(10, 10), FVector2D(0, 10) }), 100.0, 1e-6);
	FTADemoLand Bad;
	TestFalse(TEXT("garbage is refused"), Bad.LoadFromJson(TEXT("not json")));
	TestFalse(TEXT("a district whose only road is malformed is refused"), Bad.LoadFromJson(TEXT("{\"roads\":[{\"pts\":[[1,\"x\"]]}]}")));
	TestFalse(TEXT("so nothing is loaded"), Bad.IsLoaded());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADemoRealMapTest, "TwinArchitect.Demo.RealMap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADemoRealMapTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<const FTADemoLand> Land = FTADemoLand::GetShared();
	if (!TestTrue(TEXT("Content/Data/Demo/district_source.json is there (run Tools/FetchDemoDistrict.py)"), Land.IsValid())) { return false; }
	TestTrue(TEXT("the real map has roads"), Land->GetRoads().Num() > 200);
	TestTrue(TEXT("real building footprints"), Land->GetBuildings().Num() > 100);
	TestTrue(TEXT("a real coastline"), Land->GetCoastSegmentCount() > 10);
	TestTrue(TEXT("the district centre is land"), !Land->IsSea(Land->GetDistrictCentre()));

	const FTAProjectData Data = FTADemoPreset::Build();
	const double CosLat = FMath::Cos(FMath::DegreesToRadians(FTADemoPreset::CentreLat));
	auto ToMetres = [CosLat](const FTAGeoPoint& P)
	{
		return FVector2D((P.Lon - FTADemoPreset::CentreLon) * 111320.0 * CosLat, (P.Lat - FTADemoPreset::CentreLat) * 111320.0);
	};

	int32 InSea = 0, InFootprint = 0, OnRoad = 0, Checked = 0;
	TArray<FVector2D> Villas;
	for (const FTAPlacedComponent& C : Data.Components)
	{
		const bool bStands = C.Type == ETAComponentType::Model || C.Type == ETAComponentType::Trees || C.Type == ETAComponentType::StreetLight
			|| C.Type == ETAComponentType::PoiSigns || C.Type == ETAComponentType::Building;
		for (const FTAGeoPoint& G : C.Points)
		{
			const FVector2D M = ToMetres(G);
			++Checked;
			InSea += Land->IsSea(M) ? 1 : 0;
			// Things that STAND (models, trees, lamps, signs, new buildings) are never inside a real footprint.
			if (bStands)
			{
				InFootprint += Land->DistanceToBuilding(M, 5.0) <= 0.0 ? 1 : 0;
			}
			// Models, trees and lamps are never on a road (traffic - cars and buses - belongs there).
			if (C.Type == ETAComponentType::Trees || C.Type == ETAComponentType::StreetLight || (C.Type == ETAComponentType::Model && C.ModelId != TEXT("demobus")))
			{
				OnRoad += Land->DistanceToRoadEdge(M, 5.0) < 0.0 ? 1 : 0;
			}
		}
		if (C.Type == ETAComponentType::Model && C.ModelId == TEXT("demovilla") && C.Points.Num() == 1)
		{
			Villas.Add(ToMetres(C.Points[0]));
		}
	}
	TestTrue(TEXT("points were checked"), Checked > 300);
	TestEqual(TEXT("nothing in the sea"), InSea, 0);
	TestEqual(TEXT("nothing inside a real building footprint"), InFootprint, 0);
	TestEqual(TEXT("no tree, lamp or model on a road"), OnRoad, 0);

	// Not a grid: the villas follow the streets, so the gap to the nearest neighbour varies, and they do not sit on a few
	// east-west / north-south lines.
	if (TestTrue(TEXT("villas along the real streets"), Villas.Num() >= 30))
	{
		TArray<double> Gaps;
		for (int32 I = 0; I < Villas.Num(); ++I)
		{
			double Best = 1.0e9;
			for (int32 J = 0; J < Villas.Num(); ++J)
			{
				if (I != J) { Best = FMath::Min(Best, static_cast<double>(FVector2D::Distance(Villas[I], Villas[J]))); }
			}
			Gaps.Add(Best);
		}
		double Mean = 0.0, Var = 0.0;
		for (const double G : Gaps) { Mean += G; }
		Mean /= Gaps.Num();
		for (const double G : Gaps) { Var += (G - Mean) * (G - Mean); }
		const double Cv = FMath::Sqrt(Var / Gaps.Num()) / Mean;
		TSet<int32> EastLines, NorthLines;
		for (const FVector2D& V : Villas) { EastLines.Add(FMath::RoundToInt(V.X / 5.0)); NorthLines.Add(FMath::RoundToInt(V.Y / 5.0)); }
		AddInfo(FString::Printf(TEXT("Villas: %d, nearest-neighbour gap mean %.1f m, variation %.2f, %d distinct east / %d north lines"), Villas.Num(), Mean, Cv, EastLines.Num(), NorthLines.Num()));
		TestTrue(TEXT("the spacing is irregular (not a stamped grid)"), Cv > 0.08);
		TestTrue(TEXT("the villas are not on a few grid lines"), EastLines.Num() > Villas.Num() / 3 && NorthLines.Num() > Villas.Num() / 3);
	}

	// The AI tower stands on land too.
	if (TestTrue(TEXT("an AI structure"), Data.AiStructure.IsSet()))
	{
		const FVector2D T = ToMetres(Data.AiStructure->Site);
		TestTrue(TEXT("the AI tower is on free land"), Land->IsFree(T, 20.0, 10.0, 30.0));
	}
	return true;
}
