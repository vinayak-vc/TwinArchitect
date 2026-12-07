#include "Misc/AutomationTest.h"
#include "Building/TABuildingActor.h"
#include "Building/TABuildingService.h"
#include "Building/TAFacadeLibrary.h"
#include "Building/TAFloorComponent.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Geo/TAGeoSubsystem.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Paths.h"
#include "Tests/AutomationEditorCommon.h"
#include "UI/TAHudWidget.h"
#include "UI/TAPanelFacade.h"

// BT-39 / card 33: Facade / material section.

namespace TAFacadePanelTestUtil
{
	static UMaterialInstanceDynamic* FloorMID(UTABuildingService* Service)
	{
		ATABuildingActor* Actor = Service ? Service->GetActiveBuilding() : nullptr;
		if (!Actor || Actor->GetFloorComponents().Num() == 0 || !Actor->GetFloorComponents()[0])
		{
			return nullptr;
		}
		return Cast<UMaterialInstanceDynamic>(Actor->GetFloorComponents()[0]->GetMaterial(0));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAFacadeHelpersTest,
	"TwinArchitect.UI.FacadeHelpers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAFacadeHelpersTest::RunTest(const FString& Parameters)
{
	// VIDEO_SPEC 01:10-01:50 strings, in grid order.
	static const TCHAR* Expected[10] = {
		TEXT("Blue glass"), TEXT("Silver glass"), TEXT("Green glass"), TEXT("Bronze glass"), TEXT("Smoke glass"),
		TEXT("White concrete"), TEXT("Grey stone"), TEXT("Champagne metal"), TEXT("Terracotta"), TEXT("Charcoal panel") };
	for (int32 i = 0; i < 10; ++i)
	{
		TestEqual(FString::Printf(TEXT("label %d"), i), UTAPanelFacade::GetPresetLabel((ETAFacadePreset)i), FString(Expected[i]));
	}
	TestEqual(TEXT("hint"), FString(UTAPanelFacade::HintText),
		FString(TEXT("Build a structure, then pick a facade. Drag opacity, explode the stack — or click any floor in the scene to see its plan.")));
	TestEqual(TEXT("0%"), UTAPanelFacade::FormatPercent(0.f), FString(TEXT("0%")));
	TestEqual(TEXT("46%"), UTAPanelFacade::FormatPercent(0.456f), FString(TEXT("46%")));
	TestEqual(TEXT("100% clamps"), UTAPanelFacade::FormatPercent(1.5f), FString(TEXT("100%")));
	TestFalse(TEXT("throttle: 10 ms is too soon"), UTAPanelFacade::ShouldApplyNow(1.0, 1.010));
	TestTrue(TEXT("throttle: 34 ms is fine"), UTAPanelFacade::ShouldApplyNow(1.0, 1.034));
	TestTrue(TEXT("throttle: first change applies"), UTAPanelFacade::ShouldApplyNow(-1.0, 0.0));
	TestEqual(TEXT("100% keeps the preset's glass opacity"),
		UTABuildingService::ComputeEffectiveOpacity(ETAFacadePreset::SilverGlass, 1.f), UTAFacadeLibrary::GetPresetData(ETAFacadePreset::SilverGlass).DefaultOpacity);
	TestEqual(TEXT("50% of white concrete"), UTABuildingService::ComputeEffectiveOpacity(ETAFacadePreset::WhiteConcrete, 0.5f), 0.5f, 1e-4f);
	TestEqual(TEXT("0% is invisible"), UTABuildingService::ComputeEffectiveOpacity(ETAFacadePreset::BlueGlass, 0.f), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAFacadePanelTest,
	"TwinArchitect.UI.FacadePanel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAFacadePanelTest::RunTest(const FString& Parameters)
{
	using namespace TAFacadePanelTestUtil;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTABuildingService* Service = World ? World->GetSubsystem<UTABuildingService>() : nullptr;
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("service"), Service) || !TestNotNull(TEXT("geo"), Geo))
	{
		return false;
	}
	// Layer defaults are set at BeginPlay, which a test map never runs.
	Geo->SetLayerVisible(ETALayer::Buildings3D, true);
	Geo->SetLayerVisible(ETALayer::Landmarks, true);

	UTAPanelFacade* Panel = CreateWidget<UTAPanelFacade>(World, UTAPanelFacade::StaticClass());
	if (!TestNotNull(TEXT("panel"), Panel))
	{
		return false;
	}
	TSharedRef<SWidget> PanelSlate = Panel->TakeWidget(); // keep alive: NativeDestruct unbinds

	// --- No AI structure: disabled, hint visible, nothing selected.
	ETAFacadePreset Sel;
	TestEqual(TEXT("10 preset tiles"), Panel->GetPresetTileCount(), 10);
	TestFalse(TEXT("disabled without a structure"), Panel->AreControlsEnabled());
	TestFalse(TEXT("no tile selected"), Panel->GetSelectedPreset(Sel));
	TestEqual(TEXT("hint shown"), Panel->GetHint(), FString(UTAPanelFacade::HintText));
	TestEqual(TEXT("explode label"), Panel->GetExplodeLabel(), FString(TEXT("Explode floors")));
	TestEqual(TEXT("surroundings label"), Panel->GetSurroundingsLabel(), FString(TEXT("Hide surroundings")));
	TestEqual(TEXT("swatch = preset colour"), Panel->GetSwatchColor(ETAFacadePreset::Terracotta),
		UTAFacadeLibrary::GetPresetData(ETAFacadePreset::Terracotta).BaseColor);
	Panel->ClickExplode();
	Panel->ClickSurroundings();
	TestFalse(TEXT("surroundings click ignored while disabled"), Service->AreSurroundingsHidden());

	// --- After a build: enabled, spec.facade (Silver glass) selected, 100 %.
	FTABuildingInstance Inst;
	Inst.Id = FGuid::NewGuid();
	Inst.Spec.Floors = 12;
	ATABuildingActor* Actor = Service->SpawnFromInstance(Inst, false);
	if (!TestNotNull(TEXT("building"), Actor))
	{
		return false;
	}
	TestTrue(TEXT("enabled after a build"), Panel->AreControlsEnabled());
	TestTrue(TEXT("Silver glass selected"), Panel->GetSelectedPreset(Sel) && Sel == ETAFacadePreset::SilverGlass);
	TestEqual(TEXT("slider 100%"), Panel->GetSliderValue(), 1.f, 1e-4f);
	TestEqual(TEXT("label 100%"), Panel->GetOpacityLabel(), FString(TEXT("100%")));
	UMaterialInstanceDynamic* MID = FloorMID(Service);
	if (!TestNotNull(TEXT("floors carry the facade MID"), MID))
	{
		return false;
	}
	TestEqual(TEXT("MID: silver glass opacity"), MID->K2_GetScalarParameterValue(TEXT("Opacity")),
		UTAFacadeLibrary::GetPresetData(ETAFacadePreset::SilverGlass).DefaultOpacity, 1e-3f);

	// --- Preset click applies at once.
	Panel->ClickPreset(ETAFacadePreset::WhiteConcrete);
	TestEqual(TEXT("service preset"), Service->GetFacadePreset(), ETAFacadePreset::WhiteConcrete);
	TestTrue(TEXT("White concrete selected"), Panel->GetSelectedPreset(Sel) && Sel == ETAFacadePreset::WhiteConcrete);
	MID = FloorMID(Service);
	TestTrue(TEXT("MID base colour = white concrete"), MID && MID->K2_GetVectorParameterValue(TEXT("BaseColor"))
		.Equals(UTAFacadeLibrary::GetPresetData(ETAFacadePreset::WhiteConcrete).BaseColor, 1e-3f));

	// --- Opacity drag: first change applies, a fast second one waits for the 30 Hz flush.
	const double TBefore = FPlatformTime::Seconds();
	Panel->DragOpacityTo(0.5f);
	TestEqual(TEXT("service opacity 50%"), Service->GetBuildingOpacity(), 0.5f, 1e-4f);
	TestEqual(TEXT("MID opacity 0.5"), MID ? MID->K2_GetScalarParameterValue(TEXT("Opacity")) : -1.f, 0.5f, 1e-3f);
	TestEqual(TEXT("label 50%"), Panel->GetOpacityLabel(), FString(TEXT("50%")));
	Panel->DragOpacityTo(0.3f);
	TestEqual(TEXT("label follows the drag at once"), Panel->GetOpacityLabel(), FString(TEXT("30%")));
	if (FPlatformTime::Seconds() - TBefore < UTAPanelFacade::OpacityApplyIntervalSec)
	{
		TestEqual(TEXT("throttled: material not yet updated"), Service->GetBuildingOpacity(), 0.5f, 1e-4f);
	}
	Panel->FlushPendingOpacity(); // mouse release / timer
	TestEqual(TEXT("flushed: 30%"), Service->GetBuildingOpacity(), 0.3f, 1e-4f);
	TestEqual(TEXT("slider 30%"), Panel->GetSliderValue(), 0.3f, 1e-4f);

	// --- A preset change keeps the opacity.
	Panel->ClickPreset(ETAFacadePreset::GreenGlass);
	MID = FloorMID(Service);
	TestEqual(TEXT("green glass at 30%"), MID ? MID->K2_GetScalarParameterValue(TEXT("Opacity")) : -1.f,
		UTAFacadeLibrary::GetPresetData(ETAFacadePreset::GreenGlass).DefaultOpacity * 0.3f, 1e-3f);
	TestEqual(TEXT("opacity kept"), Panel->GetOpacityLabel(), FString(TEXT("30%")));

	// --- Explode + surroundings buttons.
	Panel->ClickExplode();
	TestTrue(TEXT("exploded"), Service->IsExploded());
	TestEqual(TEXT("Collapse floors"), Panel->GetExplodeLabel(), FString(TEXT("Collapse floors")));
	Panel->ClickExplode();
	TestEqual(TEXT("Explode floors again"), Panel->GetExplodeLabel(), FString(TEXT("Explode floors")));
	Panel->ClickSurroundings();
	TestTrue(TEXT("surroundings hidden"), Service->AreSurroundingsHidden());
	TestEqual(TEXT("Show surroundings"), Panel->GetSurroundingsLabel(), FString(TEXT("Show surroundings")));
	Panel->ClickSurroundings();
	TestEqual(TEXT("Hide surroundings again"), Panel->GetSurroundingsLabel(), FString(TEXT("Hide surroundings")));

	// --- Restore path (project load respawns from the saved instance).
	FTABuildingInstance Saved = Inst;
	Saved.Spec.Facade = ETAFacadePreset::BronzeGlass;
	Saved.Opacity = 0.4f;
	Service->SpawnFromInstance(Saved, false);
	TestTrue(TEXT("restored Bronze glass"), Panel->GetSelectedPreset(Sel) && Sel == ETAFacadePreset::BronzeGlass);
	TestEqual(TEXT("restored 40%"), Panel->GetOpacityLabel(), FString(TEXT("40%")));
	MID = FloorMID(Service);
	TestEqual(TEXT("restored material opacity"), MID ? MID->K2_GetScalarParameterValue(TEXT("Opacity")) : -1.f,
		UTAFacadeLibrary::GetPresetData(ETAFacadePreset::BronzeGlass).DefaultOpacity * 0.4f, 1e-3f);

	// --- Clear: disabled again.
	Service->Clear();
	TestFalse(TEXT("disabled after Clear"), Panel->AreControlsEnabled());
	TestFalse(TEXT("no selection after Clear"), Panel->GetSelectedPreset(Sel));

	// --- Mounted in the HUD accordion.
	UTAHudWidget* Hud = CreateWidget<UTAHudWidget>(World, UTAHudWidget::StaticClass());
	if (TestNotNull(TEXT("hud"), Hud))
	{
		TSharedRef<SWidget> HudSlate = Hud->TakeWidget();
		TestNotNull(TEXT("HUD has the Facade panel"), Hud->GetPanelFacade());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAFacadePersistenceTest,
	"TwinArchitect.Project.FacadePersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAFacadePersistenceTest::RunTest(const FString& Parameters)
{
	auto MakeSub = []()
	{
		UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
		UTAProjectSubsystem* Sub = NewObject<UTAProjectSubsystem>(GI);
		Sub->NewProject();
		return Sub;
	};
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Automation") / FGuid::NewGuid().ToString();
	const FString Path = Dir / TEXT("facade.tajson");

	UTAProjectSubsystem* Writer = MakeSub();
	Writer->SetBuildingOpacity(0.2f); // no structure: no-op
	FTABuildingInstance Inst;
	Inst.Id = FGuid::NewGuid();
	Inst.Spec.Facade = ETAFacadePreset::SmokeGlass;
	Writer->SetAiStructure(Inst);
	TestEqual(TEXT("a build sets the project facade to spec.facade"), Writer->GetProject().Facade, ETAFacadePreset::SmokeGlass);

	TArray<ETAChangeKind> Kinds;
	Writer->OnProjectChanged.AddLambda([&Kinds](ETAChangeKind K) { Kinds.Add(K); });
	Writer->SetFacade(ETAFacadePreset::Terracotta);
	TestEqual(TEXT("project facade"), Writer->GetProject().Facade, ETAFacadePreset::Terracotta);
	TestEqual(TEXT("spec facade synced"), Writer->GetProject().AiStructure->Spec.Facade, ETAFacadePreset::Terracotta);
	TestTrue(TEXT("one Facade change (no respawn)"), Kinds.Num() == 1 && Kinds[0] == ETAChangeKind::Facade);
	TestTrue(TEXT("dirty"), Writer->IsDirty());
	Writer->SetFacade(ETAFacadePreset::Terracotta);
	TestEqual(TEXT("same preset -> no event"), Kinds.Num(), 1);

	Writer->SetBuildingOpacity(0.35f);
	TestTrue(TEXT("opacity is a BuildingView change"), Kinds.Num() == 2 && Kinds[1] == ETAChangeKind::BuildingView);
	Writer->SetBuildingOpacity(0.35f);
	TestEqual(TEXT("same opacity -> no event"), Kinds.Num(), 2);

	if (!TestTrue(TEXT("save"), Writer->SaveAs(Path)))
	{
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		return false;
	}
	UTAProjectSubsystem* Reader = MakeSub();
	TestTrue(TEXT("load"), Reader->Load(Path));
	TestEqual(TEXT("facade round-trips"), Reader->GetProject().Facade, ETAFacadePreset::Terracotta);
	TestTrue(TEXT("spec facade round-trips"), Reader->GetProject().AiStructure.IsSet()
		&& Reader->GetProject().AiStructure->Spec.Facade == ETAFacadePreset::Terracotta);
	TestTrue(TEXT("opacity round-trips"), Reader->GetProject().AiStructure.IsSet()
		&& FMath::IsNearlyEqual(Reader->GetProject().AiStructure->Opacity, 0.35f, 1e-4f));

	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}
