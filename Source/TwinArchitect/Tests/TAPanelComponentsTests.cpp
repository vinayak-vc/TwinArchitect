#include "Misc/AutomationTest.h"
#include "UI/TAPanelComponents.h"
#include "UI/TAComponentRowWidget.h"
#include "UI/TAColorPickerWidget.h"
#include "Components/TADrawTool.h"
#include "Components/TAComponentEditService.h"
#include "Components/TAComponentService.h"
#include "Core/TAProjectSubsystem.h"
#include "UI/TAComponentListView.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Tests/AutomationEditorCommon.h"

// BT-10 (card 38): Components panel — type grid, hints, placed-components list and row controls.

namespace TAPanelComponentsTestsPrivate
{
	static FVector TestGeoToWorld(const FTAGeoPoint& P)
	{
		constexpr double Lat0 = 25.30;
		constexpr double Lon0 = 51.52;
		const double X = (P.Lon - Lon0) * 111320.0 * FMath::Cos(FMath::DegreesToRadians(Lat0)) * 100.0;
		const double Y = -(P.Lat - Lat0) * 110540.0 * 100.0;
		return FVector(X, Y, P.Alt * 100.0);
	}

	/** A point EastM / NorthM metres from the test origin. */
	static FTAGeoPoint At(double EastM, double NorthM)
	{
		return { 25.30 + NorthM / 110540.0, 51.52 + EastM / (111320.0 * FMath::Cos(FMath::DegreesToRadians(25.30))), 0.0 };
	}

	static const FTAPlacedComponent* Find(const UTAProjectSubsystem* Project, const FGuid& Id)
	{
		return Project->GetProject().Components.FindByPredicate([&Id](const FTAPlacedComponent& C) { return C.Id == Id; });
	}
}

// ---------------------------------------------------------------------------------------------
// Pure: strings, modes, row helpers, grid toggle
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAPanelComponentsTest,
	"TwinArchitect.UI.Components",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAPanelComponentsTest::RunTest(const FString& Parameters)
{
	// Card 38 strings
	TestEqual(TEXT("Idle hint"), UTAPanelComponents::GetIdleHint(), FString(TEXT("Pick a component, then click on the map.")));
	TestEqual(TEXT("Header"), UTAPanelComponents::FormatPlacedHeader(300), FString(TEXT("Placed components (300)")));

	const ETAComponentType Points[] = { ETAComponentType::Trees, ETAComponentType::Vehicles, ETAComponentType::PoiSigns, ETAComponentType::StreetLight };
	const ETAComponentType Lines[] = { ETAComponentType::Road, ETAComponentType::Waterway, ETAComponentType::Pedestrian };
	const ETAComponentType Areas[] = { ETAComponentType::Building, ETAComponentType::GardenPark, ETAComponentType::Plaza };
	for (ETAComponentType T : Points)
	{
		TestEqual(TEXT("Point hint"), UTAPanelComponents::GetHintForType(T), FString(TEXT("Click on the map to place.")));
		TestEqual(TEXT("Point mode"), UTAPanelComponents::GetDrawModeForComponentType(T), ETADrawMode::Point);
		TestEqual(TEXT("Point: no size slider"), UTAComponentRowWidget::GetSizeSliderKind(T), ETARowSizeSlider::None);
	}
	for (ETAComponentType T : Lines)
	{
		TestEqual(TEXT("Line hint"), UTAPanelComponents::GetHintForType(T), FString(TEXT("Draw on the map, double-click to finish.")));
		TestEqual(TEXT("Line mode"), UTAPanelComponents::GetDrawModeForComponentType(T), ETADrawMode::Polyline);
		TestEqual(TEXT("Line: Width slider"), UTAComponentRowWidget::GetSizeSliderKind(T), ETARowSizeSlider::Width);
	}
	for (ETAComponentType T : Areas)
	{
		TestEqual(TEXT("Area hint"), UTAPanelComponents::GetHintForType(T), FString(TEXT("Draw on the map, double-click to finish.")));
		TestEqual(TEXT("Area mode"), UTAPanelComponents::GetDrawModeForComponentType(T), ETADrawMode::Polygon);
	}
	TestEqual(TEXT("Building: Height slider"), UTAComponentRowWidget::GetSizeSliderKind(ETAComponentType::Building), ETARowSizeSlider::Height);
	TestEqual(TEXT("Plaza: no size slider"), UTAComponentRowWidget::GetSizeSliderKind(ETAComponentType::Plaza), ETARowSizeSlider::None);
	TestEqual(TEXT("Grid label"), UTAPanelComponents::GetTypeLabel(ETAComponentType::GardenPark), FString(TEXT("Garden / Park")));
	TestEqual(TEXT("Grid label 10"), UTAPanelComponents::GetTypeLabel(ETAComponentType::StreetLight), FString(TEXT("Street Light")));

	float MinV = 0.f;
	float MaxV = 0.f;
	UTAComponentRowWidget::GetSizeRange(ETAComponentType::Road, MinV, MaxV);
	TestEqual(TEXT("Road width min"), MinV, 4.f);
	TestEqual(TEXT("Road width max"), MaxV, 30.f);
	UTAComponentRowWidget::GetSizeRange(ETAComponentType::Building, MinV, MaxV);
	TestEqual(TEXT("Building height min"), MinV, 3.f);
	TestEqual(TEXT("Building height max"), MaxV, 300.f);
	TestEqual(TEXT("128 m"), UTAComponentRowWidget::FormatMetres(127.6f), FString(TEXT("128 m")));
	TestEqual(TEXT("80%"), UTAComponentRowWidget::FormatPercent(0.8f), FString(TEXT("80%")));
	TestEqual(TEXT("clamped %"), UTAComponentRowWidget::FormatPercent(1.4f), FString(TEXT("100%")));

	// Grid toggle (no player controller here: the state still follows the clicks)
	UTAPanelComponents* Panel = NewObject<UTAPanelComponents>();
	Panel->SelectComponentType(ETAComponentType::Road);
	TestTrue(TEXT("Active after select"), Panel->HasActiveType());
	TestEqual(TEXT("Active type is Road"), Panel->GetActiveType(), ETAComponentType::Road);
	Panel->SelectComponentType(ETAComponentType::Trees);
	TestEqual(TEXT("Switching type"), Panel->GetActiveType(), ETAComponentType::Trees);
	Panel->SelectComponentType(ETAComponentType::Trees);
	TestFalse(TEXT("Inactive after second click"), Panel->HasActiveType());
	Panel->SelectComponentType(ETAComponentType::Building);
	Panel->HandleDrawEnded(true);
	TestFalse(TEXT("Released after the shape is placed"), Panel->HasActiveType());
	return true;
}

// ---------------------------------------------------------------------------------------------
// World: list, rows, expand/scroll, undo, colour picker, 300 components
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAPanelComponentsListTest,
	"TwinArchitect.UI.ComponentsList",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAPanelComponentsListTest::RunTest(const FString& Parameters)
{
	using namespace TAPanelComponentsTestsPrivate;

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTAComponentService* Service = World ? World->GetSubsystem<UTAComponentService>() : nullptr;
	UTAComponentEditService* Edit = World ? World->GetSubsystem<UTAComponentEditService>() : nullptr;
	if (!TestNotNull(TEXT("Services"), Service) || !TestNotNull(TEXT("Edit service"), Edit))
	{
		return false;
	}
	// Create the widgets before the GameInstance is attached: their outer is then the world, so GetWorld() works
	// (a bare test GameInstance has no world context).
	UTAPanelComponents* Panel = CreateWidget<UTAPanelComponents>(World, UTAPanelComponents::StaticClass());
	UTAComponentRowWidget* Row = CreateWidget<UTAComponentRowWidget>(World, UTAComponentRowWidget::StaticClass());
	UTAColorPickerWidget* Picker = CreateWidget<UTAColorPickerWidget>(World, UTAColorPickerWidget::StaticClass());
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
	Service->SetGeoToWorldOverrideForTest(&TestGeoToWorld);
	Edit->ClearHistory();

	if (!TestNotNull(TEXT("Panel"), Panel) || !TestNotNull(TEXT("Row"), Row) || !TestNotNull(TEXT("Picker"), Picker))
	{
		Service->SetGeoToWorldOverrideForTest(nullptr);
		World->SetGameInstance(nullptr);
		GI->Shutdown();
		return false;
	}
	// Keep the Slate widgets alive: dropping them runs NativeDestruct, which unbinds the panel.
	TSharedRef<SWidget> PanelSlate = Panel->TakeWidget();
	TSharedRef<SWidget> RowSlate = Row->TakeWidget();
	TSharedRef<SWidget> PickerSlate = Picker->TakeWidget();
	Panel->SetColourPickerForTest(Picker);

	TestEqual(TEXT("Empty header"), Panel->GetPlacedHeaderString(), FString(TEXT("Placed components (0)")));
	TestEqual(TEXT("Idle hint shown"), Panel->GetHintString(), UTAPanelComponents::GetIdleHint());
	TestNotNull(TEXT("List view built"), Panel->GetListView());
	TestTrue(TEXT("Entry class is the row widget"),
		Panel->GetListView() && Panel->GetListView()->GetEntryWidgetClass() == UTAComponentRowWidget::StaticClass());

	// ---- The list follows the project (no manual refresh) ----
	const FGuid BuildingId = Service->CreateFromDraw(ETAComponentType::Building, { At(0, 0), At(40, 0), At(40, 20), At(0, 20) }, false);
	const FGuid RoadId = Service->CreateFromDraw(ETAComponentType::Road, { At(0, 50), At(120, 50) }, false);
	const FGuid TreeId = Service->CreateFromDraw(ETAComponentType::Trees, { At(80, 0) }, false);
	TestEqual(TEXT("3 items"), Panel->GetItemCount(), 3);
	TestEqual(TEXT("Header (3)"), Panel->GetPlacedHeaderString(), FString(TEXT("Placed components (3)")));
	TestEqual(TEXT("Order = project order"), Panel->FindItemIndex(RoadId), 1);
	UTAComponentListItem* BuildingItem = Panel->GetItem(0);
	UTAComponentListItem* RoadItem = Panel->GetItem(1);

	// ---- The rows really render (owner PIE found the list empty: UListView refused the C++ entry class in the editor) ----
	if (UTAComponentListView* List = Panel->GetListView())
	{
		TestTrue(TEXT("Slate list is built (not an error text)"), List->IsListBuilt());
		TestEqual(TEXT("List holds the 3 items"), List->GetItemCount(), 3);
		List->LayoutForTest(FVector2D(340.0, 440.0));
		const TArray<UUserWidget*>& Shown = List->GetDisplayedEntryWidgets();
		TestEqual(TEXT("3 row widgets are generated"), Shown.Num(), 3);
		TSet<FGuid> ShownIds;
		for (UUserWidget* Entry : Shown)
		{
			const UTAComponentRowWidget* Shown_Row = Cast<UTAComponentRowWidget>(Entry);
			if (TestNotNull(TEXT("entry is a component row"), Shown_Row))
			{
				ShownIds.Add(Shown_Row->GetComponentId());
				const FTAPlacedComponent* Data = Find(Project, Shown_Row->GetComponentId());
				if (TestNotNull(TEXT("row is bound to a project component"), Data))
				{
					TestEqual(TEXT("row shows the component name"), Shown_Row->GetDisplayedName(), Data->Name);
				}
			}
		}
		TestTrue(TEXT("every component has a row"), ShownIds.Contains(BuildingId) && ShownIds.Contains(RoadId) && ShownIds.Contains(TreeId));
	}

	// ---- Building row ----
	Row->BindToItem(BuildingItem);
	const FTAPlacedComponent* B = Find(Project, BuildingId);
	TestEqual(TEXT("Row name"), Row->GetDisplayedName(), B->Name);
	TestEqual(TEXT("Height label"), Row->GetSizeLabelText(), FString(TEXT("Height")));
	TestEqual(TEXT("Height value"), Row->GetSizeValueText(), UTAComponentRowWidget::FormatMetres(B->Height));
	TestEqual(TEXT("Hex shown"), Row->GetHexText(), UTAColorPickerWidget::ToHexColor(B->Colour));
	TestFalse(TEXT("Collapsed by default"), Row->IsExpanded());

	// Slider drag = one undo step, value shown as "128 m"
	const int32 UndoBeforeDrag = Edit->GetUndoCount();
	Row->OnSliderCaptureBegin();
	Row->OnSizeChanged(90.f);
	Row->OnSizeChanged(110.f);
	Row->OnSizeChanged(128.f);
	Row->OnSliderCaptureEnd();
	TestEqual(TEXT("Height applied"), Find(Project, BuildingId)->Height, 128.f);
	TestEqual(TEXT("One drag = one undo step"), Edit->GetUndoCount(), UndoBeforeDrag + 1);
	TestEqual(TEXT("128 m label"), Row->GetSizeValueText(), FString(TEXT("128 m")));

	Row->OnSliderCaptureBegin();
	Row->OnOpacityChanged(0.5f);
	Row->OnSliderCaptureEnd();
	TestEqual(TEXT("Opacity applied"), Find(Project, BuildingId)->Opacity, 0.5f);
	TestEqual(TEXT("50%"), Row->GetOpacityValueText(), FString(TEXT("50%")));

	Row->OnVisibilityToggled(false);
	TestFalse(TEXT("Hidden"), Find(Project, BuildingId)->bVisible);
	TestFalse(TEXT("Checkbox follows"), Row->IsVisibleChecked());
	Row->OnVisibilityToggled(true);

	// Rename: double-click opens the field, Enter commits, Esc keeps the name
	Row->BeginRename();
	TestTrue(TEXT("Renaming"), Row->IsRenaming());
	Row->OnNameCommitted(FText::FromString(TEXT("  Tower A  ")), ETextCommit::OnEnter);
	TestFalse(TEXT("Rename closed"), Row->IsRenaming());
	TestEqual(TEXT("Renamed (trimmed)"), Find(Project, BuildingId)->Name, FString(TEXT("Tower A")));
	TestEqual(TEXT("Row shows new name"), Row->GetDisplayedName(), FString(TEXT("Tower A")));
	Row->BeginRename();
	Row->OnNameCommitted(FText::FromString(TEXT("Nope")), ETextCommit::OnCleared);
	TestEqual(TEXT("Esc keeps the name"), Find(Project, BuildingId)->Name, FString(TEXT("Tower A")));

	// Hex field: valid input applies, invalid input snaps back
	FLinearColor Expected;
	TestTrue(TEXT("Parse #336699"), UTAColorPickerWidget::ParseHexColor(TEXT("#336699"), Expected));
	Row->OnHexCommitted(FText::FromString(TEXT("#336699")), ETextCommit::OnEnter);
	TestTrue(TEXT("Hex colour applied"), Find(Project, BuildingId)->Colour.Equals(Expected.CopyWithNewOpacity(1.f), 0.002f));
	const int32 UndoBeforeBadHex = Edit->GetUndoCount();
	Row->OnHexCommitted(FText::FromString(TEXT("not-a-colour")), ETextCommit::OnEnter);
	TestEqual(TEXT("Bad hex = no change"), Edit->GetUndoCount(), UndoBeforeBadHex);
	TestEqual(TEXT("Bad hex snaps back"), Row->GetHexText(), UTAColorPickerWidget::ToHexColor(Find(Project, BuildingId)->Colour));

	// ---- Road row: Width, clamped ----
	Row->BindToItem(RoadItem);
	TestEqual(TEXT("Width label"), Row->GetSizeLabelText(), FString(TEXT("Width")));
	Row->OnSizeChanged(100.f);
	TestEqual(TEXT("Road width clamped"), Find(Project, RoadId)->Width, 30.f);

	// ---- Expand: one row at a time, selects in the scene ----
	Panel->ToggleExpanded(BuildingId);
	TestEqual(TEXT("Building expanded"), Panel->GetExpandedId(), BuildingId);
	TestEqual(TEXT("Building selected in scene"), Edit->GetSelectedId(), BuildingId);
	Row->BindToItem(BuildingItem);
	TestTrue(TEXT("Bound row reads expanded state"), Row->IsExpanded());
	Panel->ToggleExpanded(RoadId);
	TestEqual(TEXT("Only one expanded"), Panel->GetExpandedId(), RoadId);
	Panel->ToggleExpanded(RoadId);
	TestFalse(TEXT("Collapsed again"), Panel->GetExpandedId().IsValid());
	TestFalse(TEXT("Collapse clears the selection"), Edit->GetSelectedId().IsValid());

	// Selecting in the scene expands that row and scrolls to it
	Edit->Select(TreeId);
	TestEqual(TEXT("Scene pick expands"), Panel->GetExpandedId(), TreeId);
	TestEqual(TEXT("Scene pick scrolls"), Panel->GetLastScrollRequestIndex(), 2);
	Edit->ClearSelection();

	// ---- Header double-click = rename, single click = expand ----
	Row->BindToItem(RoadItem);
	Row->OnHeaderClicked();
	TestEqual(TEXT("First click expands"), Panel->GetExpandedId(), RoadId);
	Row->OnHeaderClicked();
	TestTrue(TEXT("Second quick click renames"), Row->IsRenaming());
	TestEqual(TEXT("Double-click keeps it expanded"), Panel->GetExpandedId(), RoadId);
	Row->OnNameCommitted(FText::FromString(TEXT("Corniche")), ETextCommit::OnEnter);

	// ---- Delete from the row, undo brings it back ----
	Row->OnDeleteClicked();
	TestEqual(TEXT("Deleted"), Panel->GetItemCount(), 2);
	TestFalse(TEXT("Expanded cleared with the deleted row"), Panel->GetExpandedId().IsValid());
	TestTrue(TEXT("Undo"), Edit->Undo());
	TestEqual(TEXT("Back after undo"), Panel->GetItemCount(), 3);
	TestEqual(TEXT("Same place"), Panel->FindItemIndex(RoadId), 1);

	// ---- Colour picker: live preview, one undo step for the session ----
	const FLinearColor Before = Find(Project, BuildingId)->Colour;
	const int32 UndoBeforePicker = Edit->GetUndoCount();
	Panel->OpenColourPicker(BuildingId);
	TestTrue(TEXT("Session open"), Panel->IsColourSessionOpen());
	TestTrue(TEXT("Picker shown"), Picker->GetVisibility() == ESlateVisibility::Visible);
	TestTrue(TEXT("Opening is not an edit"), Find(Project, BuildingId)->Colour.Equals(Before, 0.002f));
	Picker->SetColor(FLinearColor(1.f, 0.f, 0.f));
	TestTrue(TEXT("Live preview red"), Find(Project, BuildingId)->Colour.Equals(FLinearColor(1.f, 0.f, 0.f), 0.002f));
	Picker->SetColor(FLinearColor(0.f, 1.f, 0.f));
	TestTrue(TEXT("Live preview green"), Find(Project, BuildingId)->Colour.Equals(FLinearColor(0.f, 1.f, 0.f), 0.002f));
	Picker->SetVisibility(ESlateVisibility::Collapsed); // Esc / CloseAllPopups
	TestFalse(TEXT("Session closed with the picker"), Panel->IsColourSessionOpen());
	TestEqual(TEXT("Picker session = one undo step"), Edit->GetUndoCount(), UndoBeforePicker + 1);
	Picker->SetColor(FLinearColor(0.f, 0.f, 1.f));
	TestTrue(TEXT("Closed picker no longer edits"), Find(Project, BuildingId)->Colour.Equals(FLinearColor(0.f, 1.f, 0.f), 0.002f));
	TestTrue(TEXT("Undo picker"), Edit->Undo());
	TestTrue(TEXT("Colour restored"), Find(Project, BuildingId)->Colour.Equals(Before, 0.002f));

	// ---- 300 components: one list rebuild, header and height cap ----
	Service->BeginBatch();
	Edit->BeginInteraction();
	for (int32 i = 0; i < 300; ++i)
	{
		Service->CreateFromDraw(ETAComponentType::Trees, { At(200.0 + (i % 20) * 12.0, 200.0 + (i / 20) * 12.0) }, false);
	}
	Edit->EndInteraction();
	Service->EndBatch();
	TestEqual(TEXT("303 items"), Panel->GetItemCount(), 303);
	TestEqual(TEXT("Header (303)"), Panel->GetPlacedHeaderString(), FString(TEXT("Placed components (303)")));
	TestEqual(TEXT("Last index"), Panel->FindItemIndex(Project->GetProject().Components.Last().Id), 302);

	// A value edit on a big list must not rebuild it: the item objects are kept.
	AddInfo(FString::Printf(TEXT("Project components: %d, panel items: %d"), Project->GetProject().Components.Num(), Panel->GetItemCount()));
	UTAComponentListItem* ItemBefore = Panel->GetItem(150);
	if (!TestNotNull(TEXT("Item 150"), ItemBefore))
	{
		Service->SetGeoToWorldOverrideForTest(nullptr);
		World->SetGameInstance(nullptr);
		GI->Shutdown();
		return false;
	}
	const double T0 = FPlatformTime::Seconds();
	Service->SetComponentOpacity(ItemBefore->Id, 0.3f);
	const double EditMs = (FPlatformTime::Seconds() - T0) * 1000.0;
	TestTrue(TEXT("Items reused on value edit"), Panel->GetItem(150) == ItemBefore);
	AddInfo(FString::Printf(TEXT("Opacity edit with 303 rows: %.2f ms"), EditMs));

	const double T1 = FPlatformTime::Seconds();
	Panel->RefreshList();
	const double RefreshMs = (FPlatformTime::Seconds() - T1) * 1000.0;
	AddInfo(FString::Printf(TEXT("RefreshList with 303 rows: %.3f ms"), RefreshMs));
	TestTrue(TEXT("RefreshList is cheap (< 5 ms)"), RefreshMs < 5.0);

	// Select the last one from the scene: expands and scrolls to the end
	const FGuid LastId = Project->GetProject().Components.Last().Id;
	Edit->Select(LastId);
	TestEqual(TEXT("Scroll to last"), Panel->GetLastScrollRequestIndex(), 302);

	// ---- New project empties the list and the expand state ----
	Project->NewProject();
	TestEqual(TEXT("Empty after new project"), Panel->GetItemCount(), 0);
	TestFalse(TEXT("Nothing expanded"), Panel->GetExpandedId().IsValid());
	TestEqual(TEXT("Header (0)"), Panel->GetPlacedHeaderString(), FString(TEXT("Placed components (0)")));

	Service->SetGeoToWorldOverrideForTest(nullptr);
	World->SetGameInstance(nullptr);
	GI->Shutdown();
	return true;
}
