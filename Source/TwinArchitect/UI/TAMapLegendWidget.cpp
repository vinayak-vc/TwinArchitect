#include "UI/TAMapLegendWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/TAFloodInsightsDrawer.h"
#include "UI/TAGlassTheme.h"
#include "UI/TAUITheme.h"

TArray<FTALegendEntry> UTAMapLegendWidget::Entries()
{
	return {
		{ TEXT("WATER DEPTH"), TEXT("Shallow, under 0.3 m"), FLinearColor(0.35f, 0.70f, 0.95f, 1.f) },
		{ TEXT("WATER DEPTH"), TEXT("Deep, 0.3 to 1 m"), FLinearColor(0.12f, 0.42f, 0.85f, 1.f) },
		{ TEXT("WATER DEPTH"), TEXT("Very deep, over 1 m"), FLinearColor(0.05f, 0.18f, 0.62f, 1.f) },
		{ TEXT("BUILDINGS"), TEXT("Minor, 5 to 30 cm"), FLinearColor(0.80f, 0.36f, 0.05f, 1.f) },
		{ TEXT("BUILDINGS"), TEXT("Moderate, 30 cm to 1 m"), FLinearColor(0.76f, 0.12f, 0.04f, 1.f) },
		{ TEXT("BUILDINGS"), TEXT("Severe, over 1 m"), FLinearColor(0.58f, 0.03f, 0.04f, 1.f) },
		{ TEXT("ROADS"), TEXT("Closed road"), FLinearColor(0.85f, 0.05f, 0.12f, 1.f) },
		{ TEXT("ROADS"), TEXT("Reroute"), FLinearColor(1.0f, 0.62f, 0.10f, 1.f) },
		{ TEXT("SENSORS"), TEXT("Rain gauge"), FLinearColor(0.20f, 0.60f, 0.95f, 1.f) },
		{ TEXT("SENSORS"), TEXT("Water level"), FLinearColor(0.15f, 0.75f, 0.70f, 1.f) },
		{ TEXT("SENSORS"), TEXT("Breached"), FLinearColor(0.85f, 0.10f, 0.15f, 1.f) } };
}

TSharedRef<SWidget> UTAMapLegendWidget::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTAMapLegendWidget::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("LegendRoot"));
	WidgetTree->RootWidget = Root;
	Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	LegendBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("LegendBox"));
	if (UCanvasPanelSlot* S = Root->AddChildToCanvas(LegendBox))
	{
		S->SetAnchors(FAnchors(0.f, 1.f, 0.f, 1.f));
		S->SetAlignment(FVector2D(0.f, 1.f));
		S->SetAutoSize(true);
		S->SetPosition(FVector2D(16.f, -16.f));
	}
	UTAInsightsButton* Insights = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass(), TEXT("LegendInsights"));
	Insights->SetBackgroundColor(FLinearColor(0.16f, 0.46f, 0.92f, 1.f));
	UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	T->SetText(FText::FromString(TEXT("  Insights  ")));
	T->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	T->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::SemiBold, UTAUITheme::TextSizeBody));
	Insights->SetContent(T);
	Insights->Setup(0, [this](int32) { if (OnInsights) { OnInsights(); } });
	Insights->SetVisibility(ESlateVisibility::Collapsed);
	InsightsButton = Insights;
	if (UCanvasPanelSlot* S = Root->AddChildToCanvas(Insights))
	{
		S->SetAnchors(FAnchors(1.f, 1.f, 1.f, 1.f));
		S->SetAlignment(FVector2D(1.f, 1.f));
		S->SetAutoSize(true);
		S->SetPosition(FVector2D(-24.f, -96.f)); // above the chat button
	}
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	Rebuild();
}

void UTAMapLegendWidget::SetOpen(bool bInOpen)
{
	bOpen = bInOpen;
	Rebuild();
}

void UTAMapLegendWidget::SetShowReroutes(bool bShow)
{
	bShowReroutes = bShow;
	Rebuild();
}

void UTAMapLegendWidget::SetInsightsButtonVisible(bool bVisible)
{
	bInsightsVisible = bVisible;
	if (InsightsButton) { InsightsButton->SetVisibility(bVisible ? ESlateVisibility::Visible : ESlateVisibility::Collapsed); }
}

void UTAMapLegendWidget::Rebuild()
{
	EntriesShown = 0;
	if (!LegendBox) { return; }
	LegendBox->ClearChildren();
	auto Text = [this](const FString& S, int32 Size, const FLinearColor& C, bool bBold) -> UTextBlock*
	{
		UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		T->SetText(FText::FromString(S));
		T->SetColorAndOpacity(FSlateColor(C));
		T->SetFont(UTAUITheme::GetPoppinsFont(bBold ? ETAFontWeight::SemiBold : ETAFontWeight::Regular, Size));
		return T;
	};
	const FLinearColor Panel = FTAGlassTheme::GlassSolid();
	UTAInsightsButton* Toggle = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
	Toggle->SetBackgroundColor(Panel);
	Toggle->SetContent(Text(bOpen ? TEXT("Map legend  ▴") : TEXT("Map legend  ▾"), UTAUITheme::TextSizeBody, FLinearColor::White, true));
	Toggle->Setup(0, [this](int32) { SetOpen(!bOpen); });
	if (bOpen)
	{
		UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Card->SetBrushColor(Panel);
		Card->SetPadding(FMargin(12.f));
		UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Card->SetContent(Col);
		FString LastGroup;
		for (const FTALegendEntry& E : Entries())
		{
			if (E.Group != LastGroup)
			{
				LastGroup = E.Group;
				if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Text(E.Group, UTAUITheme::TextSizeCaption, FLinearColor(0.72f, 0.76f, 0.84f, 1.f), true))) { S->SetPadding(FMargin(0.f, 6.f, 0.f, 2.f)); }
			}
			++EntriesShown;
			UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			UBorder* Sw = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
			Sw->SetBrushColor(E.Colour);
			Sw->SetPadding(FMargin(6.f));
			if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(Sw)) { S->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f)); S->SetVerticalAlignment(VAlign_Center); }
			Row->AddChildToHorizontalBox(Text(E.Label, UTAUITheme::TextSizeCaption, FLinearColor::White, false));
			Col->AddChildToVerticalBox(Row);
		}
		UTAInsightsButton* Reroutes = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
		Reroutes->SetBackgroundColor(bShowReroutes ? FLinearColor(0.16f, 0.46f, 0.92f, 1.f) : FLinearColor(0.10f, 0.14f, 0.22f, 1.f));
		Reroutes->SetContent(Text(bShowReroutes ? TEXT("Show reroutes: on") : TEXT("Show reroutes: off"), UTAUITheme::TextSizeCaption, FLinearColor::White, true));
		Reroutes->Setup(0, [this](int32) { SetShowReroutes(!bShowReroutes); if (OnShowReroutes) { OnShowReroutes(bShowReroutes); } });
		if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Reroutes)) { S->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f)); }
		LegendBox->AddChildToVerticalBox(Card);
	}
	LegendBox->AddChildToVerticalBox(Toggle);
}
