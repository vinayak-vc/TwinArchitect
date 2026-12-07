#include "UI/TAShortcuts.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/TAGlassTheme.h"
#include "UI/TAUITheme.h"

const TArray<FTAShortcut>& FTAShortcuts::All()
{
	static const TArray<FTAShortcut> Table = {
		{ TEXT("General"), TEXT("F1"), TEXT("Show or hide this list") },
		{ TEXT("General"), TEXT("Esc"), TEXT("Cancel the current tool, close the open card or screen") },
		{ TEXT("General"), TEXT("Ctrl + S"), TEXT("Save the project") },
		{ TEXT("General"), TEXT("Ctrl + Z / Ctrl + Y"), TEXT("Undo / redo") },
		{ TEXT("Edit"), TEXT("Delete"), TEXT("Delete the selected component") },
		{ TEXT("Edit"), TEXT("Enter / double-click"), TEXT("Finish the shape you are drawing") },
		{ TEXT("Edit"), TEXT("Backspace"), TEXT("Remove the last point while drawing") },
		{ TEXT("Building"), TEXT("Page Up / Page Down"), TEXT("Select the floor above / below") },
		{ TEXT("Flood simulation"), TEXT("F6"), TEXT("Start or stop the flood simulation") },
		{ TEXT("Flood simulation"), TEXT("F7"), TEXT("Open the insights drawer") },
		{ TEXT("Flood simulation"), TEXT("F8"), TEXT("Open the decide step") },
		{ TEXT("Flood simulation"), TEXT("F9"), TEXT("Open building intelligence") },
		{ TEXT("Camera"), TEXT("F"), TEXT("Fly to the selected (or hovered) building and centre it") },
		{ TEXT("Camera"), TEXT("K"), TEXT("Add a camera path keyframe at this view") },
		{ TEXT("Camera"), TEXT("P"), TEXT("Show or hide the camera paths panel") },
		{ TEXT("Camera"), TEXT("F5"), TEXT("Play or stop the camera tour") },
		{ TEXT("Camera"), TEXT("Space"), TEXT("Pause or resume the camera tour") },
	};
	return Table;
}

TArray<FString> FTAShortcuts::Groups()
{
	TArray<FString> Out;
	for (const FTAShortcut& S : All()) { Out.AddUnique(S.Group); }
	return Out;
}

FString FTAShortcuts::HintFor(const FTAHintState& S)
{
	if (S.bPickingSite) { return TEXT("Click the map where the building should go: a ring shows the area. Esc cancels."); }
	if (S.bDrawing) { return TEXT("Click to add points. Press Enter or double-click to finish, Backspace to undo a point, Esc to cancel."); }
	if (S.bPlacingBuilding) { return TEXT("Click the map to place the building. Esc cancels."); }
	if (S.bFloorSelected) { return TEXT("Use Page Up and Page Down to walk the floors. Esc clears the floor."); }
	if (S.bComponentSelected) { return TEXT("Delete removes it, Ctrl+Z undoes. Click empty map to deselect."); }
	if (S.bInsightsOpen) { return TEXT("Pick a depth class or an agency to see what is affected. Esc closes the drawer."); }
	if (S.bSimulating) { return TEXT("The storm is running. Open Insights (F7) for the numbers or Decide (F8) to act."); }
	return TEXT("Click the map to pick a place, then add a building or a model. Press F1 for the shortcuts.");
}

TSharedRef<SWidget> UTAShortcutsOverlay::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTAShortcutsOverlay::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	RowCount = 0;
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("ShortcutsRoot"));
	WidgetTree->RootWidget = Root;
	Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ShortcutsCard"));
	Card->SetBrushColor(FTAGlassTheme::GlassSolid());
	Card->SetPadding(FMargin(20.f));
	if (UCanvasPanelSlot* S = Root->AddChildToCanvas(Card))
	{
		S->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		S->SetAlignment(FVector2D(0.5f, 0.5f));
		S->SetAutoSize(true);
	}
	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Card->SetContent(Col);
	auto Text = [this](const FString& T, int32 Size, const FLinearColor& C, bool bBold)
	{
		UTextBlock* B = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		B->SetText(FText::FromString(T));
		B->SetColorAndOpacity(FSlateColor(C));
		B->SetFont(UTAUITheme::GetPoppinsFont(bBold ? ETAFontWeight::SemiBold : ETAFontWeight::Regular, Size));
		return B;
	};
	Col->AddChildToVerticalBox(Text(TEXT("Keyboard shortcuts"), UTAUITheme::TextSizeTitle, FTAGlassTheme::TextPrimary(), true));
	FString LastGroup;
	for (const FTAShortcut& Sc : FTAShortcuts::All())
	{
		if (Sc.Group != LastGroup)
		{
			LastGroup = Sc.Group;
			if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Text(Sc.Group.ToUpper(), UTAUITheme::TextSizeCaption, FTAGlassTheme::TextMuted(), true))) { S->SetPadding(FMargin(0.f, 10.f, 0.f, 2.f)); }
		}
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UTextBlock* Keys = Text(Sc.Keys, UTAUITheme::TextSizeBody, FTAGlassTheme::Warn(), true);
		if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(Keys)) { S->SetPadding(FMargin(0.f, 0.f, 16.f, 0.f)); }
		Row->AddChildToHorizontalBox(Text(Sc.Action, UTAUITheme::TextSizeBody, FTAGlassTheme::TextPrimary(), false));
		Col->AddChildToVerticalBox(Row);
		++RowCount;
	}
	// BT-141: the tour can be shown again from here (the "?" in the guide bar opens this card).
	UButton* TourBtn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ShortcutsTourButton"));
	TourBtn->SetBackgroundColor(FTAGlassTheme::ControlFill());
	UTextBlock* TourLabel = Text(TEXT("Show the tour"), UTAUITheme::TextSizeBody, FTAGlassTheme::TextPrimary(), true);
	TourBtn->SetContent(TourLabel);
	TourBtn->OnClicked.AddDynamic(this, &UTAShortcutsOverlay::HandleTourClicked);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(TourBtn)) { S->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f)); S->SetHorizontalAlignment(HAlign_Left); }
	SetVisibility(ESlateVisibility::Collapsed);
}

void UTAShortcutsOverlay::HandleTourClicked()
{
	PressShowTour();
}

void UTAShortcutsOverlay::Toggle()
{
	bShowing = !bShowing;
	SetVisibility(bShowing ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
}

void UTAShortcutsOverlay::Hide()
{
	bShowing = false;
	SetVisibility(ESlateVisibility::Collapsed);
}
