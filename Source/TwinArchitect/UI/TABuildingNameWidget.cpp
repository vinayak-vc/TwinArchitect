#include "UI/TABuildingNameWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "UI/TAGlassTheme.h"
#include "UI/TAStyledControls.h"
#include "UI/TAUITheme.h"

TSharedRef<SWidget> UTABuildingNameWidget::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTABuildingNameWidget::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("NamesRoot"));
	WidgetTree->RootWidget = Root;
	Root->SetVisibility(ESlateVisibility::HitTestInvisible); // names never take a click
	PillBoxes.Reset();
	PillTexts.Reset();
	for (int32 I = 0; I < PoolSize; ++I)
	{
		UBorder* Box = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Box->SetBrush(TAStyledControls::MakeRoundedBrush(FLinearColor(0.03f, 0.05f, 0.10f, 0.78f), FTAGlassTheme::GlassBorder(), 5.f, 1.f));
		Box->SetPadding(FMargin(7.f, 2.f));
		Box->SetVisibility(ESlateVisibility::Collapsed);
		UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Text->SetColorAndOpacity(FSlateColor(FTAGlassTheme::TextPrimary()));
		Text->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::Regular, UTAUITheme::TextSizeCaption));
		Box->SetContent(Text);
		if (UCanvasPanelSlot* S = Root->AddChildToCanvas(Box))
		{
			S->SetAnchors(FAnchors(0.f, 0.f, 0.f, 0.f));
			S->SetAutoSize(true);
			S->SetAlignment(FVector2D(0.5f, 0.5f));
		}
		PillBoxes.Add(Box);
		PillTexts.Add(Text);
	}
}

void UTABuildingNameWidget::Present(const TArray<FTABuildingNames::FPlaced>& Placed)
{
	TakeWidget();
	VisibleCount = 0;
	for (int32 I = 0; I < PillBoxes.Num(); ++I)
	{
		UBorder* Box = PillBoxes[I];
		if (!Box) { continue; }
		if (Placed.IsValidIndex(I))
		{
			PillTexts[I]->SetText(FText::FromString(Placed[I].Text));
			if (UCanvasPanelSlot* S = Cast<UCanvasPanelSlot>(Box->Slot)) { S->SetPosition(Placed[I].Screen); }
			Box->SetVisibility(ESlateVisibility::HitTestInvisible);
			++VisibleCount;
		}
		else
		{
			Box->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

FString UTABuildingNameWidget::GetPillText(int32 Index) const
{
	return PillTexts.IsValidIndex(Index) && PillTexts[Index] ? PillTexts[Index]->GetText().ToString() : FString();
}
