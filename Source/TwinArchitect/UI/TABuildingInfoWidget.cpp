#include "UI/TABuildingInfoWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/TAGlassTheme.h"
#include "UI/TAUITheme.h"

TSharedRef<SWidget> UTABuildingInfoWidget::RebuildWidget()
{
	BuildTree(); // before the Slate widget exists (see UTAColorPickerWidget)
	return Super::RebuildWidget();
}

void UTABuildingInfoWidget::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("InfoRoot"));
	WidgetTree->RootWidget = Root;
	Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("InfoCard"));
	Card->SetBrushColor(FTAGlassTheme::GlassSolid());
	Card->SetPadding(FMargin(14.f, 10.f));
	Card->SetVisibility(ESlateVisibility::Collapsed);
	USizeBox* Sized = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	Sized->SetWidthOverride(330.f);
	Sized->AddChild(Card);
	if (UCanvasPanelSlot* S = Root->AddChildToCanvas(Sized))
	{
		S->SetAnchors(FAnchors(1.f, 0.f, 1.f, 0.f));
		S->SetAlignment(FVector2D(1.f, 0.f));
		S->SetAutoSize(true);
		S->SetPosition(FVector2D(-16.f, 150.f)); // under the Dashboard button
	}

	UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Card->SetContent(V);
	UHorizontalBox* Head = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	V->AddChildToVerticalBox(Head);
	TitleBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("InfoTitle"));
	TitleBlock->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::SemiBold, 16));
	TitleBlock->SetColorAndOpacity(FSlateColor(FTAGlassTheme::TextPrimary()));
	TitleBlock->SetAutoWrapText(true);
	TitleBlock->SetWrapTextAt(270.f);
	if (UHorizontalBoxSlot* TS = Head->AddChildToHorizontalBox(TitleBlock)) { TS->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
	UButton* Close = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("InfoClose"));
	UTextBlock* X = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	X->SetText(FText::FromString(TEXT("X")));
	X->SetColorAndOpacity(FSlateColor(FTAGlassTheme::TextPrimary()));
	Close->AddChild(X);
	Close->OnClicked.AddDynamic(this, &UTABuildingInfoWidget::OnCloseClicked);
	if (UHorizontalBoxSlot* CS = Head->AddChildToHorizontalBox(Close)) { CS->SetVerticalAlignment(VAlign_Top); CS->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f)); }
	RowsBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("InfoRows"));
	if (UVerticalBoxSlot* RS = V->AddChildToVerticalBox(RowsBox)) { RS->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f)); }
}

void UTABuildingInfoWidget::ShowInfo(const FString& Title, const TArray<TPair<FString, FString>>& Rows)
{
	TakeWidget(); // builds the tree if it is not built yet
	if (!Card || !TitleBlock || !RowsBox) { return; }
	TitleText = Title;
	TitleBlock->SetText(FText::FromString(Title));
	RowsBox->ClearChildren();
	RowCount = 0;
	for (const TPair<FString, FString>& R : Rows)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UTextBlock* K = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		K->SetText(FText::FromString(R.Key));
		K->SetColorAndOpacity(FSlateColor(FTAGlassTheme::TextMuted()));
		K->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::Regular, 13));
		USizeBox* KBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		KBox->SetWidthOverride(84.f);
		KBox->AddChild(K);
		Row->AddChildToHorizontalBox(KBox);
		UTextBlock* Val = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Val->SetText(FText::FromString(R.Value));
		Val->SetColorAndOpacity(FSlateColor(FTAGlassTheme::TextPrimary()));
		Val->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::Regular, 13));
		Val->SetAutoWrapText(true);
		Val->SetWrapTextAt(180.f);
		if (UHorizontalBoxSlot* VS = Row->AddChildToHorizontalBox(Val)) { VS->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
		if (UVerticalBoxSlot* RS = RowsBox->AddChildToVerticalBox(Row)) { RS->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f)); }
		++RowCount;
	}
	Card->SetVisibility(ESlateVisibility::Visible);
	bShowing = true;
}

void UTABuildingInfoWidget::HideInfo()
{
	if (Card) { Card->SetVisibility(ESlateVisibility::Collapsed); }
	bShowing = false;
}

void UTABuildingInfoWidget::OnCloseClicked() { HideInfo(); if (OnClosed) { OnClosed(); } }
