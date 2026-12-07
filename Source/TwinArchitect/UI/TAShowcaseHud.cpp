#include "UI/TAShowcaseHud.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/TAUITheme.h"

namespace TAShowcaseHudPrivate
{
	static const FLinearColor Glass(0.04f, 0.09f, 0.18f, 0.62f);
	static const FLinearColor Cyan(0.55f, 0.95f, 1.f, 1.f);
	static const FLinearColor Soft(0.80f, 0.88f, 0.96f, 1.f);
	static const FLinearColor Muted(0.58f, 0.68f, 0.80f, 1.f);
}

TSharedRef<SWidget> UTAShowcaseHud::RebuildWidget()
{
	BuildTree(); // before the Slate widget exists (see UTAColorPickerWidget)
	return Super::RebuildWidget();
}

UBorder* UTAShowcaseHud::MakeCard(UCanvasPanel* Root, const TCHAR* Name, const FAnchors& Anchors, const FVector2D& Alignment, const FVector2D& Position)
{
	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), Name);
	Card->SetBrushColor(TAShowcaseHudPrivate::Glass);
	Card->SetPadding(FMargin(14.f, 10.f));
	if (UCanvasPanelSlot* S = Root->AddChildToCanvas(Card))
	{
		S->SetAnchors(Anchors);
		S->SetAlignment(Alignment);
		S->SetAutoSize(true);
		S->SetPosition(Position);
	}
	return Card;
}

UTextBlock* UTAShowcaseHud::AddText(UVerticalBox* Into, const FString& Text, int32 Size, bool bBold, const FLinearColor& Colour, float PadTop)
{
	UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	T->SetText(FText::FromString(Text));
	T->SetColorAndOpacity(FSlateColor(Colour));
	T->SetFont(UTAUITheme::GetPoppinsFont(bBold ? ETAFontWeight::SemiBold : ETAFontWeight::Regular, Size));
	if (UVerticalBoxSlot* S = Into->AddChildToVerticalBox(T)) { S->SetPadding(FMargin(0.f, PadTop, 0.f, 0.f)); }
	return T;
}

void UTAShowcaseHud::BuildTree()
{
	using namespace TAShowcaseHudPrivate;
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("ShowRoot"));
	WidgetTree->RootWidget = RootCanvas;
	RootCanvas->SetVisibility(ESlateVisibility::HitTestInvisible);

	// Place (top centre).
	PlaceCard = MakeCard(RootCanvas, TEXT("PlaceCard"), FAnchors(0.5f, 0.f, 0.5f, 0.f), FVector2D(0.5, 0.0), FVector2D(0.0, 84.0));
	PlaceText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PlaceText"));
	PlaceText->SetText(FText::FromString(Place));
	PlaceText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	PlaceText->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::SemiBold, 20));
	PlaceCard->SetContent(PlaceText);

	// Layers card (left).
	LayersCard = MakeCard(RootCanvas, TEXT("LayersCard"), FAnchors(0.f, 0.f, 0.f, 0.f), FVector2D(0.0, 0.0), FVector2D(24.0, 96.0));
	UVerticalBox* LayersBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	LayersCard->SetContent(LayersBox);
	AddText(LayersBox, TEXT("INFRASTRUCTURE"), 10, true, Muted);
	for (const TCHAR* Label : { TEXT("Water supply lines"), TEXT("Drainage lines"), TEXT("Flood hazard risk") })
	{
		LayerTexts.Add(AddText(LayersBox, FString(TEXT("o  ")) + Label, 12, false, Soft, 6.f));
	}

	// Weather card (right).
	WeatherCard = MakeCard(RootCanvas, TEXT("WeatherCard"), FAnchors(1.f, 0.f, 1.f, 0.f), FVector2D(1.0, 0.0), FVector2D(-24.0, 96.0));
	UVerticalBox* WBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	WeatherCard->SetContent(WBox);
	TimeText = AddText(WBox, TEXT("--:--"), 11, false, Muted);
	TempText = AddText(WBox, TEXT("--"), 30, true, FLinearColor::White, 2.f);
	CondText = AddText(WBox, TEXT(""), 12, false, Cyan);
	AddText(WBox, TEXT("SIMULATED"), 9, true, Muted, 2.f);

	// Affected areas (right, under the weather card).
	AffectedCard = MakeCard(RootCanvas, TEXT("AffectedCard"), FAnchors(1.f, 0.f, 1.f, 0.f), FVector2D(1.0, 0.0), FVector2D(-24.0, 252.0));
	AffectedBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	AffectedCard->SetContent(AffectedBox);
	AffectedCard->SetVisibility(ESlateVisibility::Collapsed);

	// Risk legend (bottom centre).
	LegendCard = MakeCard(RootCanvas, TEXT("LegendCard"), FAnchors(0.5f, 0.f, 0.5f, 0.f), FVector2D(0.5, 0.0), FVector2D(0.0, 156.0)); // under the place card, clear of the callouts
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		LegendCard->SetContent(Row);
		auto Item = [&](const TCHAR* Label, const FLinearColor& C)
		{
			UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			T->SetText(FText::FromString(Label));
			T->SetColorAndOpacity(FSlateColor(C));
			T->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::SemiBold, 13));
			if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(T)) { S->SetPadding(FMargin(8.f, 0.f)); }
		};
		Item(TEXT("RISK ZONE"), Muted);
		Item(TEXT("High"), FLinearColor(1.f, 0.35f, 0.35f));
		Item(TEXT("Medium"), FLinearColor(1.f, 0.65f, 0.65f));
		Item(TEXT("Low"), FLinearColor(0.60f, 1.f, 0.55f));
	}
	LegendCard->SetVisibility(ESlateVisibility::Collapsed);

	// Callouts (bottom row).
	CalloutRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("CalloutRow"));
	if (UCanvasPanelSlot* S = RootCanvas->AddChildToCanvas(CalloutRow))
	{
		S->SetAnchors(FAnchors(0.5f, 1.f, 0.5f, 1.f));
		S->SetAlignment(FVector2D(0.5, 1.0));
		S->SetAutoSize(true);
		S->SetPosition(FVector2D(0.0, -96.0));
	}
	SetShown(bShown);
}

void UTAShowcaseHud::Show(UWidget* W, bool bOn)
{
	if (W) { W->SetVisibility(bOn ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
}

void UTAShowcaseHud::SetShown(bool bOn)
{
	bShown = bOn;
	Show(PlaceCard, bOn);
	Show(LayersCard, bOn);
	Show(WeatherCard, bOn);
	if (!bOn) { Show(AffectedCard, false); Show(LegendCard, false); }
	else { Show(LegendCard, bLegend); }
	if (CalloutRow) { CalloutRow->SetVisibility(bOn && CalloutCount > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
}

void UTAShowcaseHud::SetPlace(const FString& Text)
{
	Place = Text.ToUpper();
	if (PlaceText) { PlaceText->SetText(FText::FromString(Place)); }
}

void UTAShowcaseHud::SetLayers(bool bWater, bool bDrain, bool bRisk)
{
	const bool On[3] = { bWater, bDrain, bRisk };
	const TCHAR* Labels[3] = { TEXT("Water supply lines"), TEXT("Drainage lines"), TEXT("Flood hazard risk") };
	for (int32 i = 0; i < LayerTexts.Num() && i < 3; ++i)
	{
		if (!LayerTexts[i]) { continue; }
		LayerTexts[i]->SetText(FText::FromString(FString(On[i] ? TEXT("[x]  ") : TEXT("[ ]  ")) + Labels[i]));
		LayerTexts[i]->SetColorAndOpacity(FSlateColor(On[i] ? TAShowcaseHudPrivate::Cyan : TAShowcaseHudPrivate::Soft));
	}
}

void UTAShowcaseHud::SetWeatherCard(const FString& Time, const FString& Date, int32 TempC, const FString& Condition)
{
	WeatherLine = FString::Printf(TEXT("%s  %d C  %s"), *Time, TempC, *Condition);
	if (TimeText) { TimeText->SetText(FText::FromString(Time + TEXT("   ") + Date)); }
	if (TempText) { TempText->SetText(FText::FromString(FString::Printf(TEXT("%d C"), TempC))); }
	if (CondText) { CondText->SetText(FText::FromString(Condition)); }
}

void UTAShowcaseHud::SetAffectedAreas(const TArray<FString>& Names)
{
	if (!AffectedBox) { return; }
	AffectedBox->ClearChildren();
	if (Names.Num() == 0) { Show(AffectedCard, false); return; }
	AddText(AffectedBox, TEXT("AFFECTED AREAS"), 10, true, TAShowcaseHudPrivate::Muted);
	for (const FString& N : Names) { AddText(AffectedBox, N, 12, false, TAShowcaseHudPrivate::Soft, 5.f); }
	Show(AffectedCard, bShown);
}

void UTAShowcaseHud::SetRiskLegend(bool bShow)
{
	bLegend = bShow;
	Show(LegendCard, bShown && bShow);
}

void UTAShowcaseHud::SetCallouts(const TArray<FCallout>& Cards)
{
	using namespace TAShowcaseHudPrivate;
	if (!CalloutRow) { return; }
	CalloutRow->ClearChildren();
	CalloutCount = Cards.Num();
	for (const FCallout& C : Cards)
	{
		UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Card->SetBrushColor(Glass);
		Card->SetPadding(FMargin(14.f, 10.f));
		UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Card->SetContent(Box);
		AddText(Box, C.Title, 13, true, FLinearColor::White);
		for (const FString& L : C.Lines) { AddText(Box, L, 11, false, Soft, 4.f); }
		if (UHorizontalBoxSlot* S = CalloutRow->AddChildToHorizontalBox(Card)) { S->SetPadding(FMargin(6.f, 0.f)); }
	}
	CalloutRow->SetVisibility(bShown && CalloutCount > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}
