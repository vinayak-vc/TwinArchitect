#include "UI/TAConfirmDialogWidget.h"
#include "UI/TAUITheme.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

void UTAConfirmDialogWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildWidgetTree();
	ApplyContent();
}

TSharedRef<SWidget> UTAConfirmDialogWidget::RebuildWidget()
{
	// NativeOnInitialized needs a player context; build here too (idempotent).
	BuildWidgetTree();
	ApplyContent();
	return Super::RebuildWidget();
}

void UTAConfirmDialogWidget::BuildWidgetTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	const UTAUITheme* Th = GetDefault<UTAUITheme>();

	UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("ConfirmRoot"));
	WidgetTree->RootWidget = Root;

	// Full-screen scrim: blocks clicks to the map/HUD while the dialog is open.
	UBorder* Scrim = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ConfirmScrim"));
	Scrim->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.35f));
	Scrim->SetVisibility(ESlateVisibility::Visible);
	if (UOverlaySlot* ScrimSlot = Root->AddChildToOverlay(Scrim))
	{
		ScrimSlot->SetHorizontalAlignment(HAlign_Fill);
		ScrimSlot->SetVerticalAlignment(VAlign_Fill);
	}

	USizeBox* CardSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ConfirmCardSize"));
	CardSize->SetWidthOverride(400.f);
	if (UOverlaySlot* CardSlot = Root->AddChildToOverlay(CardSize))
	{
		CardSlot->SetHorizontalAlignment(HAlign_Center);
		CardSlot->SetVerticalAlignment(VAlign_Center);
	}

	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ConfirmCard"));
	Card->SetBrushColor(Th->PanelBg);
	Card->SetPadding(FMargin(20.f));
	CardSize->SetContent(Card);

	UVerticalBox* Body = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ConfirmBody"));
	Card->SetContent(Body);

	TitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ConfirmTitle"));
	TitleText->SetColorAndOpacity(FSlateColor(Th->TextPrimary));
	TitleText->SetAutoWrapText(true);
	TitleText->SetWrapTextAt(356.f);
	Body->AddChildToVerticalBox(TitleText);

	MessageText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ConfirmMessage"));
	MessageText->SetColorAndOpacity(FSlateColor(Th->TextMuted));
	MessageText->SetAutoWrapText(true);
	MessageText->SetWrapTextAt(356.f); // an explicit width: the row height is measured for the wrapped lines
	if (UVerticalBoxSlot* MsgSlot = Body->AddChildToVerticalBox(MessageText))
	{
		MsgSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 16.f));
	}

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ConfirmButtons"));
	if (UVerticalBoxSlot* RowSlot = Body->AddChildToVerticalBox(Row))
	{
		RowSlot->SetHorizontalAlignment(HAlign_Right);
	}

	Buttons.Reset();
	ButtonTexts.Reset();
	for (int32 i = 0; i < MaxButtons; ++i)
	{
		UButton* Btn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), *FString::Printf(TEXT("ConfirmButton%d"), i));
		// The first button is the primary action.
		Btn->SetBackgroundColor(i == 0 ? Th->Accent : Th->Neutral);
		UTextBlock* Txt = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *FString::Printf(TEXT("ConfirmButtonText%d"), i));
		Txt->SetColorAndOpacity(FSlateColor(i == 0 ? FLinearColor::White : Th->TextPrimary));
		Btn->SetContent(Txt);
		if (UHorizontalBoxSlot* BtnSlot = Row->AddChildToHorizontalBox(Btn))
		{
			BtnSlot->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
		}
		Buttons.Add(Btn);
		ButtonTexts.Add(Txt);
	}
	Buttons[0]->OnClicked.AddDynamic(this, &UTAConfirmDialogWidget::OnButton0Clicked);
	Buttons[1]->OnClicked.AddDynamic(this, &UTAConfirmDialogWidget::OnButton1Clicked);
	Buttons[2]->OnClicked.AddDynamic(this, &UTAConfirmDialogWidget::OnButton2Clicked);

	UTAUITheme::ApplyPoppinsToWidgetTree(WidgetTree, 12);
	TitleText->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::SemiBold, 15));
}

void UTAConfirmDialogWidget::ShowDialog(const FText& Title, const FText& Message, const TArray<FText>& ButtonLabels, TFunction<void(int32)> OnChoice)
{
	PendingTitle = Title;
	PendingMessage = Message;
	PendingLabels = ButtonLabels;
	PendingCallback = MoveTemp(OnChoice);
	bShowing = true;
	ApplyContent();
	SetVisibility(ESlateVisibility::Visible);
}

void UTAConfirmDialogWidget::HideDialog()
{
	bShowing = false;
	PendingCallback = nullptr;
	SetVisibility(ESlateVisibility::Collapsed);
}

void UTAConfirmDialogWidget::ApplyContent()
{
	if (!TitleText || !MessageText)
	{
		return; // tree not built yet; NativeOnInitialized applies the pending content
	}
	TitleText->SetText(PendingTitle);
	MessageText->SetText(PendingMessage);
	for (int32 i = 0; i < Buttons.Num(); ++i)
	{
		const bool bUsed = PendingLabels.IsValidIndex(i);
		Buttons[i]->SetVisibility(bUsed ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		ButtonTexts[i]->SetText(bUsed ? PendingLabels[i] : FText::GetEmpty());
	}
}

void UTAConfirmDialogWidget::HandleChoice(int32 Index)
{
	if (!bShowing)
	{
		return;
	}
	// Move the callback out first: it may open another dialog on this same widget.
	TFunction<void(int32)> Callback = MoveTemp(PendingCallback);
	HideDialog();
	if (Callback)
	{
		Callback(Index);
	}
}
