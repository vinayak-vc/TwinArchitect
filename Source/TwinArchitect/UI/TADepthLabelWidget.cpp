#include "UI/TADepthLabelWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "UI/TAUITheme.h"

TSharedRef<SWidget> UTADepthLabelWidget::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTADepthLabelWidget::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("LabelsRoot"));
	WidgetTree->RootWidget = Root;
	Root->SetVisibility(ESlateVisibility::HitTestInvisible);

	auto MakePill = [&](const TCHAR* Name, const FLinearColor& Fill, const FLinearColor& TextColour, int32 Size, UTextBlock*& OutText) -> UBorder*
	{
		UBorder* Box = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), Name);
		Box->SetBrushColor(Fill);
		Box->SetPadding(FMargin(8.f, 2.f));
		Box->SetVisibility(ESlateVisibility::Collapsed);
		OutText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		OutText->SetColorAndOpacity(FSlateColor(TextColour));
		OutText->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::SemiBold, Size));
		Box->SetContent(OutText);
		if (UCanvasPanelSlot* S = Root->AddChildToCanvas(Box))
		{
			S->SetAutoSize(true);
			S->SetAlignment(FVector2D(0.5f, 1.f)); // centred above the point
		}
		return Box;
	};

	PillBoxes.Reset();
	PillTexts.Reset();
	Pills.Reset();
	for (int32 i = 0; i < FTADepthLabels::MaxLabels; ++i)
	{
		UTextBlock* T = nullptr;
		UBorder* B = MakePill(*FString::Printf(TEXT("Pill%d"), i), FLinearColor(1.f, 1.f, 1.f, 0.94f), FLinearColor(0.05f, 0.08f, 0.14f, 1.f), UTAUITheme::TextSizeCaption, T);
		PillBoxes.Add(B);
		PillTexts.Add(T);
		Pills.Add(i);
	}
	for (int32 i = 0; i < MaxSensorLabels; ++i)
	{
		UTextBlock* T = nullptr;
		UBorder* B = MakePill(*FString::Printf(TEXT("SensorPill%d"), i), FLinearColor(0.03f, 0.05f, 0.10f, 0.92f), FLinearColor::White, UTAUITheme::TextSizeCaption, T);
		SensorBoxes.Add(B);
		SensorTexts.Add(T);
	}
	UTextBlock* FocusT = nullptr;
	FocusBox = MakePill(TEXT("FocusPill"), FLinearColor(1.f, 0.85f, 0.2f, 0.96f), FLinearColor(0.05f, 0.08f, 0.14f, 1.f), UTAUITheme::TextSizeBody, FocusT);
	FocusTextBlock = FocusT;
}

FString UTADepthLabelWidget::GetPillText(int32 Index) const
{
	return PillTexts.IsValidIndex(Index) && PillTexts[Index] ? PillTexts[Index]->GetText().ToString() : FString();
}

void UTADepthLabelWidget::Present(const TArray<FTADepthLabelPlaced>& Placed)
{
	VisibleCount = FMath::Min(Placed.Num(), PillBoxes.Num());
	for (int32 i = 0; i < PillBoxes.Num(); ++i)
	{
		UBorder* Box = PillBoxes[i];
		if (!Box)
		{
			continue;
		}
		if (i < VisibleCount)
		{
			PillTexts[i]->SetText(FText::FromString(Placed[i].Text));
			if (UCanvasPanelSlot* S = Cast<UCanvasPanelSlot>(Box->Slot)) { S->SetPosition(Placed[i].Screen); }
			if (Box->GetVisibility() != ESlateVisibility::HitTestInvisible) { Box->SetVisibility(ESlateVisibility::HitTestInvisible); }
		}
		else if (Box->GetVisibility() != ESlateVisibility::Collapsed)
		{
			Box->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

void UTADepthLabelWidget::PresentSensorLabels(const TArray<FTASensorLabel>& Labels)
{
	SensorShown = FMath::Min(Labels.Num(), SensorBoxes.Num());
	for (int32 i = 0; i < SensorBoxes.Num(); ++i)
	{
		UBorder* Box = SensorBoxes[i];
		if (!Box) { continue; }
		if (i < SensorShown)
		{
			SensorTexts[i]->SetText(FText::FromString(Labels[i].Text));
			SensorTexts[i]->SetColorAndOpacity(FSlateColor(Labels[i].Colour));
			if (UCanvasPanelSlot* S = Cast<UCanvasPanelSlot>(Box->Slot)) { S->SetPosition(Labels[i].Screen); }
			Box->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			Box->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

void UTADepthLabelWidget::HideAll()
{
	Present({});
	PresentSensorLabels({});
	SetFocusLabel(FString(), FVector2D::ZeroVector, false);
}

void UTADepthLabelWidget::SetFocusLabel(const FString& Text, const FVector2D& Screen, bool bVisible)
{
	FocusText = Text;
	bFocusVisible = bVisible && !Text.IsEmpty();
	if (!FocusBox)
	{
		return;
	}
	if (FocusTextBlock) { FocusTextBlock->SetText(FText::FromString(Text)); }
	if (UCanvasPanelSlot* S = Cast<UCanvasPanelSlot>(FocusBox->Slot)) { S->SetPosition(Screen); }
	FocusBox->SetVisibility(bFocusVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}
