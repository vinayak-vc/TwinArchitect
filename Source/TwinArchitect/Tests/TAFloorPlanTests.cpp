#include "Misc/AutomationTest.h"
#include "Building/TAFloorPlanGenerator.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAFloorPlanGenTest,
	"TwinArchitect.Plan.Gen",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAFloorPlanGenTest::RunTest(const FString& Parameters)
{
	FTABuildingSpec Spec;
	Spec.Floors = 18;
	Spec.PodiumFloors = 3;
	const FGuid Id = FGuid::NewGuid();

	const FTAFloorPlan PlanA = UTAFloorPlanGenerator::Generate(Spec, 0, 9, Id);
	const FTAFloorPlan PlanB = UTAFloorPlanGenerator::Generate(Spec, 0, 9, Id);

	TestEqual(TEXT("Deterministic room count"), PlanA.Rooms.Num(), PlanB.Rooms.Num());
	TestTrue(TEXT("Has 8 rooms (2 core + 6 ring)"), PlanA.Rooms.Num() == 8);

	float SumArea = 0.f;
	const FBox2D Plate(FVector2D(-18.01f, -18.01f), FVector2D(18.01f, 18.01f));
	for (int32 i = 0; i < PlanA.Rooms.Num(); ++i)
	{
		TestEqual(TEXT("Deterministic label"), PlanA.Rooms[i].Label, PlanB.Rooms[i].Label);
		const FBox2D BoxA(PlanA.Rooms[i].Polygon);
		TestTrue(TEXT("Inside plate"), Plate.IsInside(BoxA.Min) && Plate.IsInside(BoxA.Max));
		SumArea += PlanA.Rooms[i].AreaM2;

		for (int32 j = i + 1; j < PlanA.Rooms.Num(); ++j)
		{
			const FBox2D BoxB(PlanA.Rooms[j].Polygon);
			const bool bOverlap = (BoxA.Min.X < BoxB.Max.X - 0.01f) && (BoxA.Max.X > BoxB.Min.X + 0.01f)
				&& (BoxA.Min.Y < BoxB.Max.Y - 0.01f) && (BoxA.Max.Y > BoxB.Min.Y + 0.01f);
			TestFalse(TEXT("No overlapping rooms"), bOverlap);
		}
	}

	TestTrue(TEXT("Total area matches plate"), FMath::IsNearlyEqual(SumArea, PlanA.GrossAreaM2, 1.0f));

	FTABuildingSpec RoundSpec = Spec;
	RoundSpec.Form = ETABuildingForm::Round;
	RoundSpec.SkyGardenFloors = { 9 };
	const FTAFloorPlan RoundPlan = UTAFloorPlanGenerator::Generate(RoundSpec, 0, 9, Id);
	TestTrue(TEXT("Round sky-garden has VOID"), RoundPlan.Rooms.ContainsByPredicate([](const FTARoom& R) { return R.Type == ETARoomType::Void; }));
	float RoundSum = 0.f;
	for (const FTARoom& R : RoundPlan.Rooms) { RoundSum += R.AreaM2; }
	TestTrue(TEXT("Round room areas within 10% of GrossAreaM2"), FMath::Abs(RoundSum - RoundPlan.GrossAreaM2) <= RoundPlan.GrossAreaM2 * 0.10f);

	FTABuildingSpec OvalSpec = Spec;
	OvalSpec.Form = ETABuildingForm::Oval;
	const FTAFloorPlan OvalPlan = UTAFloorPlanGenerator::Generate(OvalSpec, 0, 5, Id);
	float OvalSum = 0.f;
	for (const FTARoom& R : OvalPlan.Rooms) { OvalSum += R.AreaM2; }
	TestTrue(TEXT("Oval room areas within 10% of GrossAreaM2"), FMath::Abs(OvalSum - OvalPlan.GrossAreaM2) <= OvalPlan.GrossAreaM2 * 0.10f);
	return true;
}

#include "Building/TAFloorPlanOverlay.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAFloorPlanOverlayTest,
	"TwinArchitect.Plan.Overlay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAFloorPlanOverlayTest::RunTest(const FString& Parameters)
{
	const FVector Loc = ATAFloorPlanOverlay::ComputeOverlayLocation(
		FVector::ZeroVector, FVector(1.f, 0.f, 0.f), 36.f, 1200.f);
	TestTrue(TEXT("Offset >= 44m"), FMath::IsNearlyEqual(Loc.X, 4400.f, 1.0f));
	TestTrue(TEXT("FloorZ preserved"), FMath::IsNearlyEqual(Loc.Z, 1200.f, 1.0f));
	return true;
}

#include "UI/TAFloorPlanPopupWidget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAFloorPlanPopupTest,
	"TwinArchitect.Plan.Popup2D",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAFloorPlanPopupTest::RunTest(const FString& Parameters)
{
	const FString Title = UTAFloorPlanPopupWidget::FormatTitle(9, ETABuildingForm::Twin);
	TestTrue(TEXT("Title has Floor 9"), Title.Contains(TEXT("Floor 9")));

	const FString Footer = UTAFloorPlanPopupWidget::FormatFooter(1296.f, 158.f);
	TestTrue(TEXT("Footer has Gross area"), Footer.Contains(TEXT("Gross area 1296")));
	TestTrue(TEXT("Footer has Core"), Footer.Contains(TEXT("Core 158")));

	const FString Path = UTAFloorPlanPopupWidget::GetExportPath(TEXT("Doha"), 9);
	TestTrue(TEXT("Export path ends with Plan_Doha_9.png"), Path.EndsWith(TEXT("Plan_Doha_9.png")));
	return true;
}

// ---------------------------------------------------------------- BT-35 / BT-36 / BT-37

#include "Building/TABuildingActor.h"
#include "Building/TABuildingService.h"
#include "Building/TAFloorComponent.h"
#include "Blueprint/UserWidget.h"
#include "Components/Button.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Tests/AutomationEditorCommon.h"

namespace TAPlanTestUtil
{
	static float SumArea(const FTAFloorPlan& Plan)
	{
		float Sum = 0.f;
		for (const FTARoom& R : Plan.Rooms) { Sum += R.AreaM2; }
		return Sum;
	}

	static bool AnyOverlap(const FTAFloorPlan& Plan)
	{
		for (int32 i = 0; i < Plan.Rooms.Num(); ++i)
		{
			const FBox2D A(Plan.Rooms[i].Polygon);
			for (int32 j = i + 1; j < Plan.Rooms.Num(); ++j)
			{
				const FBox2D B(Plan.Rooms[j].Polygon);
				if (A.Min.X < B.Max.X - 0.01 && A.Max.X > B.Min.X + 0.01 && A.Min.Y < B.Max.Y - 0.01 && A.Max.Y > B.Min.Y + 0.01)
				{
					return true;
				}
			}
		}
		return false;
	}

	static int32 CountOverlays(UWorld* World)
	{
		int32 N = 0;
		for (TActorIterator<ATAFloorPlanOverlay> It(World); It; ++It)
		{
			if (IsValid(*It)) { ++N; }
		}
		return N;
	}

	static UTAFloorComponent* FindFloor(ATABuildingActor* Actor, int32 Tower, int32 FloorIndex)
	{
		for (UTAFloorComponent* C : Actor->GetFloorComponents())
		{
			if (C && C->TowerIndex == Tower && C->FloorIndex == FloorIndex) { return C; }
		}
		return nullptr;
	}
}

// BT-35: every form and floor -> no overlapping rooms (rectangular forms), rooms + core within 10% of the plate area,
// and the core uses the Lift / Stair types.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAFloorPlanAllFloorsTest,
	"TwinArchitect.Plan.GenAllFloors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAFloorPlanAllFloorsTest::RunTest(const FString& Parameters)
{
	using namespace TAPlanTestUtil;
	const ETABuildingForm Forms[] = { ETABuildingForm::Box, ETABuildingForm::Twin, ETABuildingForm::Setback, ETABuildingForm::Round, ETABuildingForm::Oval };
	const FGuid Id = FGuid::NewGuid();
	int32 Checked = 0;
	int32 Overlaps = 0;
	int32 AreaMisses = 0;
	for (const ETABuildingForm Form : Forms)
	{
		FTABuildingSpec Spec;
		Spec.Form = Form;
		Spec.Floors = 18;
		Spec.PodiumFloors = 3;
		Spec.FootprintWidth = 24.f;
		Spec.FootprintDepth = 22.f;
		Spec.SkyGardenFloors = { 9, 13 };
		const bool bCurved = Form == ETABuildingForm::Round || Form == ETABuildingForm::Oval;
		for (int32 Floor = 1; Floor <= Spec.Floors; ++Floor)
		{
			const FTAFloorPlan Plan = UTAFloorPlanGenerator::Generate(Spec, 0, Floor, Id);
			++Checked;
			if (!bCurved && AnyOverlap(Plan)) { ++Overlaps; }
			if (FMath::Abs(SumArea(Plan) - Plan.GrossAreaM2) > Plan.GrossAreaM2 * 0.10f) { ++AreaMisses; }
			const int32 Lifts = Plan.Rooms.FilterByPredicate([](const FTARoom& R) { return R.Type == ETARoomType::Lift; }).Num();
			const int32 Stairs = Plan.Rooms.FilterByPredicate([](const FTARoom& R) { return R.Type == ETARoomType::Stair; }).Num();
			if (Lifts != 1 || Stairs != 1)
			{
				AddError(FString::Printf(TEXT("form %d floor %d: core needs 1 lift + 1 stair (got %d / %d)"), static_cast<int32>(Form), Floor, Lifts, Stairs));
			}
			if (UTAFloorPlanGenerator::GetCoreArea(Plan) <= 0.f)
			{
				AddError(FString::Printf(TEXT("form %d floor %d: core area is 0"), static_cast<int32>(Form), Floor));
			}
		}
	}
	TestEqual(TEXT("90 plans checked"), Checked, 90);
	TestEqual(TEXT("no overlapping rooms"), Overlaps, 0);
	TestEqual(TEXT("rooms + core within 10% of the plate"), AreaMisses, 0);
	TestEqual(TEXT("legend name"), UTAFloorPlanGenerator::GetRoomTypeName(ETARoomType::Lift), FString(TEXT("Lift")));
	return true;
}

// BT-35 + BT-36: one overlay at a time, owned by the building service; slabs share M_TA_RoomTile (no MIDs) with the
// colour in custom primitive data; slabs rise; Z follows the selected floor through explode; hover tooltip; deselect.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAFloorPlanOverlayLifecycleTest,
	"TwinArchitect.Plan.OverlayLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAFloorPlanOverlayLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace TAPlanTestUtil;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTABuildingService* Service = World ? World->GetSubsystem<UTABuildingService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Service)) { return false; }

	FTABuildingInstance Inst;
	Inst.Id = FGuid::NewGuid();
	Inst.Spec.Form = ETABuildingForm::Twin;
	Inst.Spec.TowerCount = 2;
	Inst.Spec.Floors = 18;
	ATABuildingActor* Actor = Service->SpawnFromInstance(Inst, false);
	if (!TestNotNull(TEXT("twin spawned"), Actor)) { return false; }

	TestEqual(TEXT("no overlay before selecting"), CountOverlays(World), 0);
	Service->SelectFloor(0, 5);
	TestEqual(TEXT("select A5 -> 1 overlay"), CountOverlays(World), 1);
	ATAFloorPlanOverlay* Overlay = Service->GetActiveOverlay();
	if (!TestNotNull(TEXT("service owns it"), Overlay)) { return false; }
	TestTrue(TEXT("overlay ticks"), Overlay->PrimaryActorTick.bCanEverTick);

	// Shared material, colour in CPD, never a MID.
	UMaterialInterface* Tile = ATAFloorPlanOverlay::GetRoomTileMaterial();
	TestNotNull(TEXT("M_TA_RoomTile exists"), Tile);
	TestEqual(TEXT("one slab per room"), Overlay->GetSlabCount(), Overlay->GetPlan().Rooms.Num());
	TestEqual(TEXT("one label per room"), Overlay->GetLabelCount(), Overlay->GetPlan().Rooms.Num());
	int32 Shared = 0;
	int32 Mids = 0;
	int32 ColourOk = 0;
	for (int32 i = 0; i < Overlay->GetSlabCount(); ++i)
	{
		UDynamicMeshComponent* Slab = Overlay->GetSlab(i);
		if (!Slab) { continue; }
		UMaterialInterface* M = Slab->GetMaterial(0);
		if (M && M == Tile) { ++Shared; }
		if (Cast<UMaterialInstanceDynamic>(M)) { ++Mids; }
		const TArray<float>& D = Slab->GetCustomPrimitiveData().Data;
		const FLinearColor Expect = UTAFloorPlanGenerator::GetRoomColor(Overlay->GetPlan().Rooms[i].Type);
		if (D.Num() >= 5 && FMath::IsNearlyEqual(D[0], Expect.R) && FMath::IsNearlyEqual(D[1], Expect.G)
			&& FMath::IsNearlyEqual(D[2], Expect.B) && FMath::IsNearlyEqual(D[3], Expect.A) && D[4] == 0.f)
		{
			++ColourOk;
		}
	}
	TestEqual(TEXT("every slab uses the shared M_TA_RoomTile"), Shared, Overlay->GetSlabCount());
	TestEqual(TEXT("no per-tile MIDs"), Mids, 0);
	TestEqual(TEXT("room colour in CPD 0..3, hover 0 in CPD 4"), ColourOk, Overlay->GetSlabCount());

	// Rise animation.
	if (UDynamicMeshComponent* First = Overlay->GetSlab(0))
	{
		TestTrue(TEXT("slab starts flat"), First->GetRelativeScale3D().Z < 0.05);
		TestTrue(TEXT("rise not done at 0.1 s"), Overlay->StepRise(0.1f) < 1.f);
		TestEqual(TEXT("rise done after 2 s"), Overlay->StepRise(2.f), 1.f);
		TestEqual(TEXT("slab full height"), First->GetRelativeScale3D().Z, 1.0, 0.001);
	}

	// Z follows the selected floor (FloorIndex 4), also when exploded.
	UTAFloorComponent* F4 = FindFloor(Actor, 0, 4);
	if (TestNotNull(TEXT("A floor idx 4"), F4))
	{
		F4->UpdateBounds();
		TestEqual(TEXT("overlay Z = floor Z"), Overlay->GetActorLocation().Z, F4->Bounds.GetBox().Min.Z, 1.0);
		const double ZBefore = Overlay->GetActorLocation().Z;
		Actor->SetExploded(true, false);
		F4->UpdateBounds();
		TestTrue(TEXT("explode lifts the overlay"), Overlay->GetActorLocation().Z > ZBefore + 1.0);
		TestEqual(TEXT("overlay Z follows exploded floor"), Overlay->GetActorLocation().Z, F4->Bounds.GetBox().Min.Z, 1.0);
		Actor->SetExploded(false, false);
	}

	// Labels face the camera (yaw only).
	if (UTextRenderComponent* L0 = Overlay->GetLabel(0))
	{
		const FVector View = L0->GetComponentLocation() + FVector(0.0, 5000.0, 3000.0);
		Overlay->FaceLabelsTo(View);
		TestEqual(TEXT("label yaw faces +Y camera"), static_cast<double>(L0->GetComponentRotation().Yaw), 90.0, 0.5);
		TestEqual(TEXT("label stays upright"), static_cast<double>(L0->GetComponentRotation().Pitch), 0.0, 0.01);
	}

	// Hover: ray straight down onto a room centre -> that room; tooltip text.
	int32 RoomIdx = INDEX_NONE;
	for (int32 i = 0; i < Overlay->GetPlan().Rooms.Num(); ++i)
	{
		const ETARoomType T = Overlay->GetPlan().Rooms[i].Type;
		if (T != ETARoomType::Lift && T != ETARoomType::Stair) { RoomIdx = i; break; }
	}
	if (TestTrue(TEXT("plan has a non-core room"), RoomIdx != INDEX_NONE))
	{
		UDynamicMeshComponent* Slab = Overlay->GetSlab(RoomIdx);
		Slab->UpdateBounds();
		const FVector Top = Slab->Bounds.Origin + FVector(0.0, 0.0, 5000.0);
		TestEqual(TEXT("hit test finds the room"), Overlay->HitTestRoom(Top, FVector(0.0, 0.0, -1.0)), RoomIdx);
		TestEqual(TEXT("ray into the sky hits nothing"), Overlay->HitTestRoom(Top, FVector(0.0, 0.0, 1.0)), static_cast<int32>(INDEX_NONE));
		Overlay->SetHoveredRoom(RoomIdx);
		const FTARoom& Room = Overlay->GetPlan().Rooms[RoomIdx];
		const FString Tip = ATAFloorPlanOverlay::FormatRoomTooltip(Room);
		TestEqual(TEXT("tooltip format"), Tip, FString::Printf(TEXT("%s · %d m²"), *Room.Label.ToUpper(), FMath::RoundToInt(Room.AreaM2)));
		TestTrue(TEXT("hovered label shows tooltip"), Overlay->GetLabel(RoomIdx)->Text.ToString().StartsWith(Tip));
		TestTrue(TEXT("hovered label offers the 2D plan"), Overlay->GetLabel(RoomIdx)->Text.ToString().Contains(TEXT("open 2D plan")));
		TestEqual(TEXT("hover CPD 4 = 1"), Slab->GetCustomPrimitiveData().Data[ATAFloorPlanOverlay::HoveredDataIndex], 1.f);
		Overlay->SetHoveredRoom(INDEX_NONE);
		TestEqual(TEXT("unhover restores label"), Overlay->GetLabel(RoomIdx)->Text.ToString(), Room.Label);
	}

	// Select A then B -> still exactly one overlay; deselect -> none.
	Service->SelectFloor(1, 7);
	TestEqual(TEXT("select B7 -> still 1 overlay"), CountOverlays(World), 1);
	TestEqual(TEXT("overlay shows floor 7"), Service->GetActiveOverlay() ? Service->GetActiveOverlay()->GetPlan().Floor : -1, 7);
	Service->ClearFloorSelection();
	TestEqual(TEXT("deselect -> 0 overlays"), CountOverlays(World), 0);
	TestNull(TEXT("service overlay cleared"), Service->GetActiveOverlay());

	Actor->Destroy();
	return true;
}

// BT-37: popup with a real widget tree - title, legend, footer, prev / next clamp, close, PNG export.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAFloorPlanPopupWidgetTest,
	"TwinArchitect.Plan.PopupWidget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAFloorPlanPopupWidgetTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTAFloorPlanPopupWidget* Popup = CreateWidget<UTAFloorPlanPopupWidget>(World, UTAFloorPlanPopupWidget::StaticClass());
	if (!TestNotNull(TEXT("popup"), Popup)) { return false; }
	TSharedRef<SWidget> Keep = Popup->TakeWidget();

	FTABuildingSpec Spec;
	Spec.Form = ETABuildingForm::Twin;
	Spec.TowerCount = 2;
	Spec.Floors = 18;
	Spec.FootprintWidth = 24.f;
	Spec.FootprintDepth = 22.f;
	const FGuid Id = FGuid::NewGuid();

	Popup->ShowBuildingFloor(Spec, Id, 1, 9);
	TestEqual(TEXT("floor 9"), Popup->GetFloor(), 9);
	TestTrue(TEXT("title names tower B"), Popup->GetTitleString().StartsWith(TEXT("Tower B")));
	TestTrue(TEXT("title names floor 9"), Popup->GetTitleString().Contains(TEXT("Floor 9")));
	TestTrue(TEXT("footer has gross area"), Popup->GetFooterString().Contains(TEXT("Gross area")));
	TestTrue(TEXT("footer has core"), Popup->GetFooterString().Contains(TEXT("Core")));
	TArray<ETARoomType> Unique;
	for (const FTARoom& R : Popup->GetPlan().Rooms) { Unique.AddUnique(R.Type); }
	TestEqual(TEXT("legend: one entry per room type"), Popup->GetLegendCount(), Unique.Num());
	TestNotNull(TEXT("plan canvas"), Popup->GetCanvas());
	TestEqual(TEXT("canvas holds the plan"), Popup->GetCanvas() ? Popup->GetCanvas()->Plan.Rooms.Num() : -1, Popup->GetPlan().Rooms.Num());

	// Prev / next through the real buttons, clamped to 1..Floors.
	Popup->GetNextButton()->OnClicked.Broadcast();
	TestEqual(TEXT("next -> 10"), Popup->GetFloor(), 10);
	Popup->GetPrevButton()->OnClicked.Broadcast();
	Popup->GetPrevButton()->OnClicked.Broadcast();
	TestEqual(TEXT("prev x2 -> 8"), Popup->GetFloor(), 8);
	Popup->ShowBuildingFloor(Spec, Id, 1, 1);
	TestFalse(TEXT("prev disabled on floor 1"), Popup->GetPrevButton()->GetIsEnabled());
	Popup->GetPrevButton()->OnClicked.Broadcast();
	TestEqual(TEXT("prev clamps at 1"), Popup->GetFloor(), 1);
	Popup->ShowBuildingFloor(Spec, Id, 1, 99);
	TestEqual(TEXT("open clamps to 18"), Popup->GetFloor(), 18);
	TestFalse(TEXT("next disabled on top floor"), Popup->GetNextButton()->GetIsEnabled());

	// Canvas mapping: plate centre -> canvas centre, +Y up.
	const FVector2D C = UTAFloorPlanCanvas::PlanToCanvas(FVector2D::ZeroVector, FVector2D(24.0, 22.0), FVector2D(460.0, 460.0));
	TestTrue(TEXT("centre maps to centre"), C.Equals(FVector2D(230.0, 230.0), 0.01));
	TestTrue(TEXT("+Y is up"), UTAFloorPlanCanvas::PlanToCanvas(FVector2D(0.0, 5.0), FVector2D(24.0, 22.0), FVector2D(460.0, 460.0)).Y < 230.0);

	// Raster + PNG export.
	Popup->ShowBuildingFloor(Spec, Id, 0, 9);
	const TArray<FColor> Px = UTAFloorPlanPopupWidget::RasterizePlan(Popup->GetPlan(), FVector2D(24.0, 22.0), 256);
	TestEqual(TEXT("raster size"), Px.Num(), 256 * 256);
	TestTrue(TEXT("corner outside the plate is white"), Px[0] == FColor::White);
	int32 Coloured = 0;
	for (const FColor& P : Px) { if (P != FColor::White) { ++Coloured; } }
	TestTrue(TEXT("most of the plate is filled"), Coloured > 256 * 256 / 2);

	const FString Path = Popup->ExportPng(TEXT("BT37 Test"));
	TestTrue(TEXT("export path is Plan_BT37_Test_9.png"), Path.EndsWith(TEXT("Plan_BT37_Test_9.png")));
	TArray<uint8> Bytes;
	if (TestTrue(TEXT("PNG written"), !Path.IsEmpty() && FFileHelper::LoadFileToArray(Bytes, *Path)))
	{
		TestTrue(TEXT("PNG signature"), Bytes.Num() > 8 && Bytes[0] == 0x89 && Bytes[1] == 'P' && Bytes[2] == 'N' && Bytes[3] == 'G');
		IFileManager::Get().Delete(*Path);
	}

	// The close button hides it.
	Popup->SetVisibility(ESlateVisibility::Visible);
	Popup->GetCloseButton()->OnClicked.Broadcast();
	TestEqual(TEXT("close hides the popup"), Popup->GetVisibility(), ESlateVisibility::Collapsed);
	Popup->RemoveFromParent();
	return true;
}
