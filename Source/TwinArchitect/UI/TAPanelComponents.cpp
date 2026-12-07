#include "UI/TAPanelComponents.h"
#include "UI/TAGlassSkin.h"
#include "UI/TAComponentRowWidget.h"
#include "UI/TAColorPickerWidget.h"
#include "UI/TAHudWidget.h"
#include "UI/TAUITheme.h"
#include "Camera/TAPlayerController.h"
#include "Core/TAProjectSubsystem.h"
#include "Components/TAComponentService.h"
#include "Components/TAComponentEditService.h"
#include "Components/TAComponentMeshBuilder.h"
#include "Components/TAPointComponentParts.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "UI/TAComponentListView.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UObject/UnrealType.h"

namespace TAPanelComponentsPrivate
{
	constexpr int32 TypeCount = 10;
	/** Approximate row heights, only used to size the list box (the list itself measures each row). */
	constexpr float CollapsedRowHeight = 34.f;
	constexpr float ExpandedExtraHeight = 120.f;
	constexpr float MinListHeight = 40.f;
	constexpr float MaxListHeight = 440.f;

	const UTAUITheme* ResolveTheme(const UTAUITheme* Theme)
	{
		return Theme ? Theme : GetDefault<UTAUITheme>();
	}
}

void UTAComponentTypeButtonRelay::HandleClicked()
{
	if (UTAPanelComponents* P = Panel.Get())
	{
		P->SelectComponentType(static_cast<ETAComponentType>(Index));
	}
}

// ---------------------------------------------------------------------------------------------
// Static helpers
// ---------------------------------------------------------------------------------------------

FString UTAPanelComponents::GetIdleHint()
{
	return TEXT("Pick a component, then click on the map.");
}

FString UTAPanelComponents::GetHintForType(ETAComponentType Type)
{
	return FTAPointComponentParts::IsPointType(Type)
		? TEXT("Click on the map to place.")
		: TEXT("Draw on the map, double-click to finish.");
}

ETADrawMode UTAPanelComponents::GetDrawModeForComponentType(ETAComponentType Type)
{
	if (FTAPointComponentParts::IsPointType(Type))
	{
		return ETADrawMode::Point;
	}
	return FTAComponentMeshBuilder::IsLineType(Type) ? ETADrawMode::Polyline : ETADrawMode::Polygon;
}

FString UTAPanelComponents::GetTypeLabel(ETAComponentType Type)
{
	switch (Type)
	{
	case ETAComponentType::Building:    return TEXT("Building");
	case ETAComponentType::Road:        return TEXT("Road");
	case ETAComponentType::Waterway:    return TEXT("Waterway");
	case ETAComponentType::Pedestrian:  return TEXT("Pedestrian");
	case ETAComponentType::GardenPark:  return TEXT("Garden / Park");
	case ETAComponentType::Plaza:       return TEXT("Plaza");
	case ETAComponentType::Trees:       return TEXT("Trees");
	case ETAComponentType::Vehicles:    return TEXT("Vehicles");
	case ETAComponentType::PoiSigns:    return TEXT("POI / Signs");
	case ETAComponentType::StreetLight: return TEXT("Street Light");
	case ETAComponentType::Model:       return TEXT("3D models");
	default:                            return TEXT("Component");
	}
}

FString UTAPanelComponents::FormatPlacedHeader(int32 Count)
{
	return FString::Printf(TEXT("Placed components (%d)"), Count);
}

// ---------------------------------------------------------------------------------------------
// Construction / lifetime
// ---------------------------------------------------------------------------------------------

TSharedRef<SWidget> UTAPanelComponents::RebuildWidget()
{
	// CreateWidget'd native widgets may have no tree yet in NativeOnInitialized: build here too (no-op once built).
	BuildWidgetTree();
	UTAUITheme::ApplyTextStyles(WidgetTree); // BT-63 theme text styles
	return Super::RebuildWidget();
}

void UTAPanelComponents::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildWidgetTree();
	UTAUITheme::ApplyTextStyles(WidgetTree); // BT-63 theme text styles
}

void UTAPanelComponents::NativeConstruct()
{
	Super::NativeConstruct();
	BindServices();
	RefreshList();
}

void UTAPanelComponents::NativeDestruct()
{
	CloseColourPicker();
	UnbindServices();
	Super::NativeDestruct();
}

void UTAPanelComponents::BuildWidgetTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	using namespace TAPanelComponentsPrivate;
	const UTAUITheme* T = ResolveTheme(Theme);

	UVerticalBox* RootBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ComponentsRoot"));
	WidgetTree->RootWidget = RootBox;

	// ---- Type grid: 2 columns, coloured dot + label ----
	TypeGrid = WidgetTree->ConstructWidget<UUniformGridPanel>(UUniformGridPanel::StaticClass(), TEXT("TypeGrid"));
	TypeGrid->SetSlotPadding(FMargin(2.f));
	RootBox->AddChildToVerticalBox(TypeGrid);

	TypeButtons.Reset();
	TypeRelays.Reset();
	for (int32 i = 0; i < TypeCount; ++i)
	{
		const ETAComponentType Type = static_cast<ETAComponentType>(i);
		UButton* Btn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), *FString::Printf(TEXT("CompTypeBtn_%d"), i));
		UHorizontalBox* Content = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		USizeBox* DotBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		DotBox->SetWidthOverride(10.f);
		DotBox->SetHeightOverride(10.f);
		UBorder* Dot = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Dot->SetBrushColor(FTAComponentMeshBuilder::GetDefaultColour(Type).CopyWithNewOpacity(1.f));
		DotBox->AddChild(Dot);
		if (UHorizontalBoxSlot* S = Content->AddChildToHorizontalBox(DotBox))
		{
			S->SetVerticalAlignment(VAlign_Center);
			S->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
		}
		UTextBlock* Txt = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Txt->SetText(FText::FromString(GetTypeLabel(Type)));
		Txt->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::Medium, 10));
		Txt->SetColorAndOpacity(FSlateColor(T->TextPrimary));
		if (UHorizontalBoxSlot* S = Content->AddChildToHorizontalBox(Txt))
		{
			S->SetVerticalAlignment(VAlign_Center);
		}
		Btn->AddChild(Content);

		UTAComponentTypeButtonRelay* Relay = NewObject<UTAComponentTypeButtonRelay>(this);
		Relay->Index = i;
		Relay->Panel = this;
		Btn->OnClicked.AddDynamic(Relay, &UTAComponentTypeButtonRelay::HandleClicked);
		TypeRelays.Add(Relay);
		TypeButtons.Add(Btn);

		if (UUniformGridSlot* GS = TypeGrid->AddChildToUniformGrid(Btn, i / UTAUITheme::TileGridColumns, i % UTAUITheme::TileGridColumns))
		{
			GS->SetHorizontalAlignment(HAlign_Fill);
		}
	}

	// ---- Hint ----
	HintText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("HintText"));
	HintText->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::Regular, 10));
	HintText->SetColorAndOpacity(FSlateColor(T->TextMuted));
	HintText->SetAutoWrapText(true);
	HintText->SetText(FText::FromString(GetIdleHint()));
	if (UVerticalBoxSlot* S = RootBox->AddChildToVerticalBox(HintText))
	{
		S->SetPadding(FMargin(2.f, 6.f));
	}

	// ---- Placed components ----
	PlacedHeaderText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PlacedHeaderText"));
	PlacedHeaderText->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::SemiBold, 11));
	PlacedHeaderText->SetColorAndOpacity(FSlateColor(T->TextPrimary));
	PlacedHeaderText->SetText(FText::FromString(FormatPlacedHeader(0)));
	if (UVerticalBoxSlot* S = RootBox->AddChildToVerticalBox(PlacedHeaderText))
	{
		S->SetPadding(FMargin(2.f, 6.f, 2.f, 2.f));
	}

	// The list needs a bounded height to virtualise; UpdateListHeight sizes it to the content, capped.
	ListBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("PlacedListBox"));
	RootBox->AddChildToVerticalBox(ListBox);

	// Our own virtual list: UListView shows "EntryWidgetClass ... is not a Blueprint class" in the editor for C++ rows.
	PlacedListView = WidgetTree->ConstructWidget<UTAComponentListView>(UTAComponentListView::StaticClass(), TEXT("PlacedListView"));
	PlacedListView->SetEntryWidgetClass(UTAComponentRowWidget::StaticClass());
	PlacedListView->SetEntryBinder([](UUserWidget& Entry, UObject* Item)
	{
		if (UTAComponentRowWidget* Row = Cast<UTAComponentRowWidget>(&Entry))
		{
			Row->BindToItem(Cast<UTAComponentListItem>(Item));
		}
	});
	ListBox->AddChild(PlacedListView);
	UpdateListHeight();
}

void UTAPanelComponents::BindServices()
{
	if (UTAProjectSubsystem* Proj = GetProjectSubsystem(); Proj && !BoundProject.IsValid())
	{
		ProjectChangedHandle = Proj->OnProjectChanged.AddUObject(this, &UTAPanelComponents::HandleProjectChanged);
		ProjectLoadedHandle = Proj->OnProjectLoaded.AddUObject(this, &UTAPanelComponents::HandleProjectLoaded);
		BoundProject = Proj;
	}
	if (UTAComponentEditService* Edit = GetEditService(); Edit && !BoundEdit.IsValid())
	{
		SelectionChangedHandle = Edit->OnSelectionChanged.AddUObject(this, &UTAPanelComponents::HandleSelectionChanged);
		BoundEdit = Edit;
	}
}

void UTAPanelComponents::UnbindServices()
{
	if (UTAProjectSubsystem* Proj = BoundProject.Get())
	{
		Proj->OnProjectChanged.Remove(ProjectChangedHandle);
		Proj->OnProjectLoaded.Remove(ProjectLoadedHandle);
	}
	if (UTAComponentEditService* Edit = BoundEdit.Get())
	{
		Edit->OnSelectionChanged.Remove(SelectionChangedHandle);
	}
	BoundProject.Reset();
	BoundEdit.Reset();
}

UTAComponentService* UTAPanelComponents::GetComponentService() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UTAComponentService>() : nullptr;
}

UTAComponentEditService* UTAPanelComponents::GetEditService() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UTAComponentEditService>() : nullptr;
}

// ---------------------------------------------------------------------------------------------
// Type grid + draw tool
// ---------------------------------------------------------------------------------------------

void UTAPanelComponents::SelectComponentType(ETAComponentType Type)
{
	if (bHasActiveType && ActiveType == Type)
	{
		CancelActiveType();
		return;
	}
	bHasActiveType = true;
	ActiveType = Type;
	SetHint(GetHintForType(Type));
	UpdateTypeButtons();
	if (ATAPlayerController* PC = Cast<ATAPlayerController>(GetOwningPlayer()))
	{
		PC->StartDrawingComponent(Type, this);
	}
}

void UTAPanelComponents::CancelActiveType()
{
	const bool bWasActive = bHasActiveType;
	bHasActiveType = false;
	SetHint(GetIdleHint());
	UpdateTypeButtons();
	if (bWasActive)
	{
		if (ATAPlayerController* PC = Cast<ATAPlayerController>(GetOwningPlayer()))
		{
			PC->CancelDrawing();
		}
	}
}

void UTAPanelComponents::HandleDrawEnded(bool bCreated)
{
	// One shape per pick, as in the video: the type is released after each placement or cancel.
	bHasActiveType = false;
	SetHint(GetIdleHint());
	UpdateTypeButtons();
}

void UTAPanelComponents::UpdateTypeButtons()
{
	const UTAUITheme* T = TAPanelComponentsPrivate::ResolveTheme(Theme);
	for (int32 i = 0; i < TypeButtons.Num(); ++i)
	{
		if (UButton* Btn = TypeButtons[i])
		{
			const bool bActive = bHasActiveType && static_cast<int32>(ActiveType) == i;
			Btn->SetBackgroundColor(bActive ? FTAGlassSkin::SelectedFill(T->Accent) : FTAGlassSkin::IdleFill());
		}
	}
}

void UTAPanelComponents::SetHint(const FString& Text)
{
	if (HintText)
	{
		HintText->SetText(FText::FromString(Text));
	}
}

FString UTAPanelComponents::GetHintString() const
{
	return HintText ? HintText->GetText().ToString() : FString();
}

FString UTAPanelComponents::GetPlacedHeaderString() const
{
	return PlacedHeaderText ? PlacedHeaderText->GetText().ToString() : FString();
}

// ---------------------------------------------------------------------------------------------
// List
// ---------------------------------------------------------------------------------------------

void UTAPanelComponents::HandleProjectChanged(ETAChangeKind Kind)
{
	if (Kind == ETAChangeKind::Components || Kind == ETAChangeKind::ProjectLoaded)
	{
		RefreshList();
	}
}

void UTAPanelComponents::HandleProjectLoaded()
{
	CloseColourPicker();
	ExpandedId.Invalidate();
	RefreshList();
}

const FTAPlacedComponent* UTAPanelComponents::FindComponentData(const FGuid& Id) const
{
	const UTAProjectSubsystem* Proj = GetProjectSubsystem();
	if (!Proj || !Id.IsValid())
	{
		return nullptr;
	}
	const TArray<FTAPlacedComponent>& Comps = Proj->GetProject().Components;
	if (const int32* Idx = IndexById.Find(Id); Idx && Comps.IsValidIndex(*Idx) && Comps[*Idx].Id == Id)
	{
		return &Comps[*Idx];
	}
	return Comps.FindByPredicate([&Id](const FTAPlacedComponent& C) { return C.Id == Id; });
}

int32 UTAPanelComponents::FindItemIndex(const FGuid& Id) const
{
	const int32* Idx = IndexById.Find(Id);
	return Idx ? *Idx : INDEX_NONE;
}

UTAComponentListItem* UTAPanelComponents::GetItem(int32 Index) const
{
	return Items.IsValidIndex(Index) ? Items[Index].Get() : nullptr;
}

void UTAPanelComponents::RefreshList()
{
	const UTAProjectSubsystem* Proj = GetProjectSubsystem();
	static const TArray<FTAPlacedComponent> Empty;
	const TArray<FTAPlacedComponent>& Comps = Proj ? Proj->GetProject().Components : Empty;

	bool bSameIds = Comps.Num() == Items.Num();
	for (int32 i = 0; bSameIds && i < Comps.Num(); ++i)
	{
		bSameIds = Items[i] && Items[i]->Id == Comps[i].Id;
	}

	if (!bSameIds)
	{
		// Reuse the item object of every surviving component, so its row (if displayed) is kept.
		TMap<FGuid, TObjectPtr<UTAComponentListItem>> Old;
		Old.Reserve(Items.Num());
		for (const TObjectPtr<UTAComponentListItem>& It : Items)
		{
			if (It)
			{
				Old.Add(It->Id, It);
			}
		}
		Items.Reset(Comps.Num());
		IndexById.Reset();
		for (int32 i = 0; i < Comps.Num(); ++i)
		{
			TObjectPtr<UTAComponentListItem> It = Old.FindRef(Comps[i].Id);
			if (!It)
			{
				It = NewObject<UTAComponentListItem>(this);
				It->Id = Comps[i].Id;
				It->Panel = this;
			}
			Items.Add(It);
			IndexById.Add(Comps[i].Id, i);
		}
		if (ExpandedId.IsValid() && !IndexById.Contains(ExpandedId))
		{
			ExpandedId.Invalidate();
		}
		if (ColourTargetId.IsValid() && !IndexById.Contains(ColourTargetId))
		{
			CloseColourPicker();
		}
		if (PlacedListView)
		{
			PlacedListView->SetListItems(Items);
		}
	}

	// Values may have changed (slider, undo, scene tools): refresh only the rows on screen.
	if (PlacedListView)
	{
		for (UUserWidget* Entry : PlacedListView->GetDisplayedEntryWidgets())
		{
			if (UTAComponentRowWidget* Row = Cast<UTAComponentRowWidget>(Entry))
			{
				Row->RefreshFromData();
			}
		}
	}
	if (PlacedHeaderText)
	{
		PlacedHeaderText->SetText(FText::FromString(FormatPlacedHeader(Items.Num())));
	}
	UpdateListHeight();
}

void UTAPanelComponents::UpdateListHeight()
{
	using namespace TAPanelComponentsPrivate;
	if (!ListBox)
	{
		return;
	}
	ListBox->SetVisibility(Items.Num() > 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	const float Wanted = Items.Num() * CollapsedRowHeight + (ExpandedId.IsValid() ? ExpandedExtraHeight : 0.f);
	ListBox->SetHeightOverride(FMath::Clamp(Wanted, MinListHeight, MaxListHeight));
}

UTAComponentRowWidget* UTAPanelComponents::FindDisplayedRow(const FGuid& Id) const
{
	if (!PlacedListView)
	{
		return nullptr;
	}
	for (UUserWidget* Entry : PlacedListView->GetDisplayedEntryWidgets())
	{
		UTAComponentRowWidget* Row = Cast<UTAComponentRowWidget>(Entry);
		if (Row && Row->GetComponentId() == Id)
		{
			return Row;
		}
	}
	return nullptr;
}

void UTAPanelComponents::SetExpandedId(const FGuid& Id, bool bScrollIntoView)
{
	const FGuid NewId = (Id.IsValid() && IndexById.Contains(Id)) ? Id : FGuid();
	if (NewId != ExpandedId)
	{
		if (UTAComponentRowWidget* OldRow = FindDisplayedRow(ExpandedId))
		{
			OldRow->SetExpanded(false);
		}
		ExpandedId = NewId;
		if (UTAComponentRowWidget* NewRow = FindDisplayedRow(ExpandedId))
		{
			NewRow->SetExpanded(true);
		}
		UpdateListHeight();
	}
	if (bScrollIntoView && ExpandedId.IsValid() && PlacedListView)
	{
		LastScrollRequestIndex = FindItemIndex(ExpandedId);
		PlacedListView->RequestScrollItemIntoView(Items[LastScrollRequestIndex]);
	}
}

void UTAPanelComponents::ToggleExpanded(const FGuid& Id)
{
	UTAComponentEditService* Edit = GetEditService();
	if (ExpandedId == Id)
	{
		SetExpandedId(FGuid(), false);
		if (Edit && Edit->GetSelectedId() == Id)
		{
			Edit->ClearSelection();
		}
		return;
	}
	SetExpandedId(Id, false);
	if (Edit)
	{
		Edit->Select(Id); // highlights it in the scene; HandleSelectionChanged keeps this row expanded
	}
}

void UTAPanelComponents::HandleSelectionChanged(const FGuid& Id)
{
	// Picking in the scene expands that row and scrolls to it. Clearing the selection leaves the list as is.
	if (Id.IsValid())
	{
		SetExpandedId(Id, true);
	}
}

// ---------------------------------------------------------------------------------------------
// Colour picker session
// ---------------------------------------------------------------------------------------------

UTAColorPickerWidget* UTAPanelComponents::ResolveColourPicker() const
{
	if (ColourPickerOverride)
	{
		return ColourPickerOverride;
	}
	const UTAHudWidget* Hud = GetTypedOuter<UTAHudWidget>();
	return Hud ? Hud->GetColorPicker() : nullptr;
}

void UTAPanelComponents::OpenColourPicker(const FGuid& Id)
{
	const FTAPlacedComponent* Data = FindComponentData(Id);
	UTAColorPickerWidget* Picker = ResolveColourPicker();
	if (!Data || !Picker)
	{
		return;
	}
	if (ColourTargetId == Id)
	{
		CloseColourPicker(); // the swatch toggles the picker
		return;
	}
	CloseColourPicker();

	ActivePicker = Picker;
	ColourTargetId = Id;
	// One undo step for the whole picking session (closed in CloseColourPicker).
	if (UTAComponentEditService* Edit = GetEditService())
	{
		Edit->BeginInteraction();
	}
	// SetColor broadcasts OnColorPicked: bind after it, so opening is not an edit.
	Picker->SetColorSilently(Data->Colour); // BT-44: opening is not an edit
	ColourPickedHandle = Picker->OnColorPicked.AddUObject(this, &UTAPanelComponents::HandleColourPicked);
	PickerVisibilityHandle = Picker->OnNativeVisibilityChanged.AddUObject(this, &UTAPanelComponents::HandlePickerVisibility);
	Picker->SetVisibility(ESlateVisibility::Visible);
}

void UTAPanelComponents::CloseColourPicker()
{
	if (!ColourTargetId.IsValid())
	{
		return;
	}
	ColourTargetId.Invalidate();
	if (UTAColorPickerWidget* Picker = ActivePicker.Get())
	{
		Picker->OnColorPicked.Remove(ColourPickedHandle);
		Picker->OnNativeVisibilityChanged.Remove(PickerVisibilityHandle);
		Picker->AddRecentColor(Picker->GetColor());
		Picker->SetVisibility(ESlateVisibility::Collapsed);
	}
	ActivePicker.Reset();
	if (UTAComponentEditService* Edit = GetEditService())
	{
		Edit->EndInteraction();
	}
}

void UTAPanelComponents::HandleColourPicked(const FLinearColor& Colour)
{
	if (UTAComponentService* Svc = GetComponentService(); Svc && ColourTargetId.IsValid())
	{
		Svc->SetComponentColour(ColourTargetId, Colour.CopyWithNewOpacity(1.f)); // live preview
	}
}

void UTAPanelComponents::HandlePickerVisibility(ESlateVisibility NewVisibility)
{
	// Closed from outside (Esc / CloseAllPopups): end the session.
	if (NewVisibility == ESlateVisibility::Collapsed || NewVisibility == ESlateVisibility::Hidden)
	{
		CloseColourPicker();
	}
}
