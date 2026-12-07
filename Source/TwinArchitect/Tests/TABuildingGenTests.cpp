#include "Misc/AutomationTest.h"
#include "Camera/TAPlayerController.h"
#include "Core/TAProjectSubsystem.h"
#include "Building/TABuildingGenerator.h"
#include "Building/TABuildingService.h"
#include "Building/TABuildingActor.h"
#include "Building/TABuildAnimator.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Geo/TASitePinActor.h"
#include "Tests/AutomationEditorCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTABuildingGenBoxTest,
	"TwinArchitect.Gen.Box",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTABuildingGenBoxTest::RunTest(const FString& Parameters)
{
	FTABuildingSpec Spec;
	Spec.Form = ETABuildingForm::Box;
	Spec.Floors = 18;
	Spec.FloorHeight = 4.6f;
	Spec.FootprintWidth = 32.f;
	Spec.FootprintDepth = 28.f;
	Spec.PodiumFloors = 0;

	const double StartTime = FPlatformTime::Seconds();
	const FTABuildingMeshData Data = UTABuildingGenerator::Generate(Spec);
	const double ElapsedMs = (FPlatformTime::Seconds() - StartTime) * 1000.0;

	TestEqual(TEXT("18 floors generated"), Data.Floors.Num(), 18);
	TestTrue(TEXT("Generation under 50 ms"), ElapsedMs < 50.0);
	TestTrue(TEXT("TotalHeightM == 18 * 4.6"), FMath::IsNearlyEqual(Data.TotalHeightM, 18.f * 4.6f, 0.01f));

	for (const FTAFloorMeshData& F : Data.Floors)
	{
		TestTrue(TEXT("Vertex count > 0"), F.Mesh.VertexCount() > 0);
		TestTrue(TEXT("Triangle count > 0"), F.Mesh.TriangleCount() > 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTABuildingGenFormsATest,
	"TwinArchitect.Gen.FormsA",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTABuildingGenFormsATest::RunTest(const FString& Parameters)
{
	const ETABuildingForm Forms[] = {
		ETABuildingForm::Box, ETABuildingForm::Taper, ETABuildingForm::Twist,
		ETABuildingForm::Setback, ETABuildingForm::Round, ETABuildingForm::Oval
	};
	const int32 FloorCounts[] = { 1, 18, 150 };

	for (ETABuildingForm Form : Forms)
	{
		for (int32 Count : FloorCounts)
		{
			FTABuildingSpec Spec;
			Spec.Form = Form;
			Spec.Floors = Count;
			Spec.PodiumFloors = (Count > 3) ? 3 : 0;

			const FTABuildingMeshData Data = UTABuildingGenerator::Generate(Spec);
			TestEqual(TEXT("Floor count matches"), Data.Floors.Num(), Count);
			if (Data.Floors.Num() > 0)
			{
				TestTrue(TEXT("First floor has triangles"), Data.Floors[0].Mesh.TriangleCount() > 0);
				TestTrue(TEXT("Last floor has triangles"), Data.Floors.Last().Mesh.TriangleCount() > 0);
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTABuildingGenFormsBTest,
	"TwinArchitect.Gen.FormsB",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTABuildingGenFormsBTest::RunTest(const FString& Parameters)
{
	const ETABuildingForm Forms[] = {
		ETABuildingForm::Crystal, ETABuildingForm::Bulge,
		ETABuildingForm::Lean, ETABuildingForm::Twin, ETABuildingForm::Podium
	};
	const int32 FloorCounts[] = { 1, 18, 150 };

	for (ETABuildingForm Form : Forms)
	{
		for (int32 Count : FloorCounts)
		{
			FTABuildingSpec Spec;
			Spec.Form = Form;
			Spec.Floors = Count;
			Spec.PodiumFloors = (Count > 3) ? 3 : 0;

			const FTABuildingMeshData Data = UTABuildingGenerator::Generate(Spec);
			TestTrue(TEXT("Has floors"), Data.Floors.Num() >= Count);
			TestTrue(TEXT("First floor has triangles"), Data.Floors[0].Mesh.TriangleCount() > 0);
		}
	}

	// Twin 18-floor check: 3 shared podium + 15 tower A + 13 tower B = 31 floor meshes
	FTABuildingSpec TwinSpec;
	TwinSpec.Form = ETABuildingForm::Twin;
	TwinSpec.Floors = 18;
	TwinSpec.PodiumFloors = 3;
	const FTABuildingMeshData TwinData = UTABuildingGenerator::Generate(TwinSpec);
	TestEqual(TEXT("Twin 18fl mesh count"), TwinData.Floors.Num(), 31);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTABuildingGenFeaturesTest,
	"TwinArchitect.Gen.Features",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTABuildingGenFeaturesTest::RunTest(const FString& Parameters)
{
	FTABuildingSpec Spec;
	Spec.Form = ETABuildingForm::Twin;
	Spec.Floors = 18;
	Spec.PodiumFloors = 3;
	Spec.SkyGardenFloors = { 9, 13 };
	Spec.bHelipad = true;

	const FTABuildingMeshData Data = UTABuildingGenerator::Generate(Spec, 42);
	TestEqual(TEXT("6 trees for 2 sky gardens"), Data.Trees.Num(), 6);
	TestEqual(TEXT("5 extras (2 gardens, helipad, plantbox, canopy)"), Data.Extras.Num(), 5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTABuildingLifecycleTest,
	"TwinArchitect.Building.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTABuildingLifecycleTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTABuildingService* Service = World ? World->GetSubsystem<UTABuildingService>() : nullptr;
	if (!TestNotNull(TEXT("UTABuildingService exists"), Service))
	{
		return false;
	}

	FTABuildingInstance Inst;
	Inst.Id = FGuid::NewGuid();
	Inst.Spec.Form = ETABuildingForm::Box;
	Inst.Spec.Floors = 10;

	for (int32 i = 0; i < 20; ++i)
	{
		ATABuildingActor* Actor = Service->SpawnFromInstance(Inst, false);
		TestNotNull(TEXT("Spawned building actor"), Actor);
	}

	int32 ActorCount = 0;
	for (TActorIterator<ATABuildingActor> It(World); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed()) { ++ActorCount; }
	}
	TestEqual(TEXT("Only 1 active building actor after 20 rebuilds"), ActorCount, 1);

	Service->Clear();
	TestNull(TEXT("ActiveBuilding cleared"), Service->GetActiveBuilding());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTABuildAnimatorTest,
	"TwinArchitect.Building.Animator",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTABuildAnimatorTest::RunTest(const FString& Parameters)
{
	const float Stagger18 = UTABuildAnimator::ComputeStaggerSec(18);
	TestTrue(TEXT("18fl total <= 3.0s"), 17.f * Stagger18 + 0.25f <= 3.0f);

	const float Stagger150 = UTABuildAnimator::ComputeStaggerSec(150);
	TestTrue(TEXT("150fl total <= 4.0s"), 149.f * Stagger150 + 0.25f <= 4.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTABuildAnimatorPhasesTest,
	"TwinArchitect.Building.AnimatorPhases",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTABuildAnimatorPhasesTest::RunTest(const FString& Parameters)
{
	UTABuildAnimator* Anim = NewObject<UTABuildAnimator>();
	TestEqual(TEXT("Phase 0s is Floors"), Anim->GetPhaseAtTime(0.05f, 18), ETABuildAnimPhase::Floors);
	const float Stagger = UTABuildAnimator::ComputeStaggerSec(18);
	const float FEnd = 17.f * Stagger + 0.25f;
	TestEqual(TEXT("Phase after floors is Trees"), Anim->GetPhaseAtTime(FEnd + 0.05f, 18), ETABuildAnimPhase::Trees);
	TestEqual(TEXT("Phase after trees is Helipad"), Anim->GetPhaseAtTime(FEnd + 0.25f, 18), ETABuildAnimPhase::Helipad);
	TestEqual(TEXT("Phase at end is Finished"), Anim->GetPhaseAtTime(FEnd + 0.50f, 18), ETABuildAnimPhase::Finished);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAFloorSelectionTest,
	"TwinArchitect.Building.FloorSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAFloorSelectionTest::RunTest(const FString& Parameters)
{
	UTABuildingService* Service = NewObject<UTABuildingService>();
	TestNotNull(TEXT("BuildingService"), Service);

	int32 NotifiedTower = -1;
	int32 NotifiedFloor = -1;
	Service->OnFloorSelected.AddLambda([&](int32 Tower, int32 Floor)
	{
		NotifiedTower = Tower;
		NotifiedFloor = Floor;
	});

	Service->SelectFloor(1, 7);
	TestEqual(TEXT("SelectedTower"), Service->GetSelectedTower(), 1);
	TestEqual(TEXT("SelectedFloor"), Service->GetSelectedFloor(), 7);
	TestEqual(TEXT("NotifiedTower"), NotifiedTower, 1);
	TestEqual(TEXT("NotifiedFloor"), NotifiedFloor, 7);

	Service->ClearFloorSelection();
	TestEqual(TEXT("Cleared floor"), Service->GetSelectedFloor(), 0);

	const FVector PlinthScale = UTABuildingService::ComputePlinthScale(32.f, 28.f, 250.f);
	TestEqual(TEXT("Plinth X"), PlinthScale.X, 34.0);
	TestEqual(TEXT("Plinth Y"), PlinthScale.Y, 30.0);
	TestEqual(TEXT("Plinth Z"), PlinthScale.Z, 2.5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTABuildSiteTest,
	"TwinArchitect.Building.BuildSite",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTABuildSiteTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>();
	UTAProjectSubsystem* ProjSub = NewObject<UTAProjectSubsystem>(GI);
	if (!TestNotNull(TEXT("ProjectSubsystem created"), ProjSub))
	{
		return false;
	}

	const FTAGeoPoint DefaultLoc = ProjSub->GetProject().Location;
	const FTAGeoPoint InitialSite = ProjSub->GetBuildSite();
	TestEqual(TEXT("Default GetBuildSite Lat == Project.Location.Lat"), InitialSite.Lat, DefaultLoc.Lat);
	TestEqual(TEXT("Default GetBuildSite Lon == Project.Location.Lon"), InitialSite.Lon, DefaultLoc.Lon);

	FTAGeoPoint CustomSite;
	CustomSite.Lat = 25.3100;
	CustomSite.Lon = 51.5200;
	ProjSub->SetBuildSite(CustomSite);
	TestEqual(TEXT("Custom GetBuildSite Lat"), ProjSub->GetBuildSite().Lat, 25.3100);
	TestEqual(TEXT("Custom GetBuildSite Lon"), ProjSub->GetBuildSite().Lon, 51.5200);

	ProjSub->ClearBuildSite();
	TestEqual(TEXT("Cleared GetBuildSite Lat == Project.Location.Lat"), ProjSub->GetBuildSite().Lat, DefaultLoc.Lat);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAMoveAiStructureSiteTest,
	"TwinArchitect.Building.MoveAiStructureSite",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAMoveAiStructureSiteTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>();
	if (!TestNotNull(TEXT("GameInstance created"), GI))
	{
		return false;
	}
	GI->Init();

	UTAProjectSubsystem* PS = GI->GetSubsystem<UTAProjectSubsystem>();
	if (!TestNotNull(TEXT("ProjectSubsystem exists"), PS))
	{
		GI->Shutdown();
		return false;
	}

	FTABuildingInstance Initial;
	Initial.Id = FGuid::NewGuid();
	Initial.Site = { 25.2867, 51.5333, 0.0 };
	PS->SetAiStructure(Initial);

	const FTAGeoPoint NewSite = { 25.3200, 51.5400, 0.0 };
	ATAPlayerController::MoveAiStructureTo(GI, NewSite);

	TestTrue(TEXT("AiStructure still set"), PS->GetProject().AiStructure.IsSet());
	if (PS->GetProject().AiStructure.IsSet())
	{
		TestEqual(TEXT("AiStructure.Site.Lat updated"), PS->GetProject().AiStructure->Site.Lat, 25.3200);
		TestEqual(TEXT("AiStructure.Site.Lon updated"), PS->GetProject().AiStructure->Site.Lon, 51.5400);
	}

	GI->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTABuildSitePersistenceTest,
	"TwinArchitect.Building.BuildSitePersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTABuildSitePersistenceTest::RunTest(const FString& Parameters)
{
	FTAProjectData Data;
	FTAGeoPoint Site;
	Site.Lat = 25.3311;
	Site.Lon = 51.5122;
	Data.BuildSite = Site;

	FString Json;
	TestTrue(TEXT("SerializeProjectToJson succeeds"), UTAProjectSubsystem::SerializeProjectToJson(Data, Json));
	TestTrue(TEXT("JSON contains buildSite"), Json.Contains(TEXT("\"buildSite\"")));

	FTAProjectData Loaded;
	TestTrue(TEXT("DeserializeProjectFromJson succeeds"), UTAProjectSubsystem::DeserializeProjectFromJson(Json, Loaded));
	TestTrue(TEXT("Loaded.BuildSite is set"), Loaded.BuildSite.IsSet());
	if (Loaded.BuildSite.IsSet())
	{
		TestEqual(TEXT("Loaded BuildSite.Lat"), Loaded.BuildSite->Lat, 25.3311);
		TestEqual(TEXT("Loaded BuildSite.Lon"), Loaded.BuildSite->Lon, 51.5122);
	}
	return true;
}

// BT-60: the instance BuildWithAI spawns keeps the requested (picked) site.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTABuildWithAiSiteTest,
	"TwinArchitect.Building.BuildWithAiKeepsSite",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTABuildWithAiSiteTest::RunTest(const FString& Parameters)
{
	FTABuildRequest Req;
	Req.Site = { 25.3205, 51.5291, 0.0 };
	FTABuildResult Result;
	Result.Status = ETABuildResultStatus::Success;
	Result.Spec.Floors = 22;
	const FTABuildingInstance A = UTABuildingService::MakeInstanceFromResult(Result, Req.Site);
	const FTABuildingInstance B = UTABuildingService::MakeInstanceFromResult(Result, Req.Site);
	TestEqual(TEXT("Site.Lat == Req.Site.Lat"), A.Site.Lat, Req.Site.Lat);
	TestEqual(TEXT("Site.Lon == Req.Site.Lon"), A.Site.Lon, Req.Site.Lon);
	TestEqual(TEXT("Spec copied"), A.Spec.Floors, 22);
	TestTrue(TEXT("Id is valid"), A.Id.IsValid());
	TestNotEqual(TEXT("each build gets a new Id"), A.Id, B.Id);
	return true;
}

// BT-60: the site pin follows Project.BuildSite (placed when set, removed for a project without one).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTASitePinRestoreTest,
	"TwinArchitect.Building.SitePinRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTASitePinRestoreTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("World"), World)) { return false; }
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	GI->Init();
	World->SetGameInstance(GI);
	UTAProjectSubsystem* PS = GI->GetSubsystem<UTAProjectSubsystem>();
	ATAPlayerController* PC = World->SpawnActor<ATAPlayerController>();
	if (!TestNotNull(TEXT("ProjectSubsystem"), PS) || !TestNotNull(TEXT("PlayerController"), PC))
	{
		World->SetGameInstance(nullptr);
		GI->Shutdown();
		return false;
	}

	auto CountPins = [World]()
	{
		int32 N = 0;
		for (TActorIterator<ATASitePinActor> It(World); It; ++It) { ++N; }
		return N;
	};

	PS->ClearBuildSite();
	PC->RestoreSitePinFromProject();
	TestEqual(TEXT("no site → no pin"), CountPins(), 0);

	PS->SetBuildSite({ 25.3205, 51.5291, 0.0 });
	PC->RestoreSitePinFromProject();
	TestEqual(TEXT("site → exactly one pin"), CountPins(), 1);
	TestNotNull(TEXT("controller holds the pin"), PC->GetSitePinActor());
	PC->RestoreSitePinFromProject();
	TestEqual(TEXT("restore again reuses the pin"), CountPins(), 1);

	PS->ClearBuildSite();
	PC->RestoreSitePinFromProject();
	TestEqual(TEXT("project without site (New) → pin removed"), CountPins(), 0);
	TestNull(TEXT("controller pin cleared"), PC->GetSitePinActor());

	PC->Destroy();
	World->SetGameInstance(nullptr);
	GI->Shutdown();
	return true;
}
