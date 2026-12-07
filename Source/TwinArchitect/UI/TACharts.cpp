#include "UI/TACharts.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/TALog.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "UI/TAFloodInsightsDrawer.h"
#include "UI/TAGlassTheme.h"
#include "UI/TAUITheme.h"

namespace
{
	const FLinearColor TextWhite = FTAGlassTheme::TextPrimary();
	const FLinearColor TextDim = FTAGlassTheme::TextMuted();
	const FLinearColor ChipOff = FTAGlassTheme::ControlFill();
	const FLinearColor ChipOn = FTAGlassTheme::Accent();

	UTextBlock* MakeText(UWidgetTree* Tree, const FString& S, int32 Size, const FLinearColor& C, bool bBold)
	{
		UTextBlock* T = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		T->SetText(FText::FromString(S));
		T->SetColorAndOpacity(FSlateColor(C));
		T->SetFont(UTAUITheme::GetPoppinsFont(bBold ? ETAFontWeight::SemiBold : ETAFontWeight::Regular, Size));
		return T;
	}

	/** Width and height of a text in a font (0 when Slate is not running, e.g. in headless tests). */
	FVector2D MeasureText(const FString& S, const FSlateFontInfo& Font)
	{
		if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer())
		{
			return FVector2D::ZeroVector;
		}
		return FVector2D(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(S, Font));
	}

	void DrawTextAt(FSlateWindowElementList& List, int32 Layer, const FGeometry& G, const FString& S, const FSlateFontInfo& Font, const FLinearColor& C, const FVector2D& TopLeft)
	{
		FSlateDrawElement::MakeText(List, Layer, G.ToPaintGeometry(FVector2f(1.f, 1.f), FSlateLayoutTransform(FVector2f(TopLeft))), S, Font, ESlateDrawEffect::None, C);
	}
}

// -------------------------------------------------------------------------------------------------
// UTAPaintedChart
// -------------------------------------------------------------------------------------------------

void UTAPaintedChart::SetChartSize(float InWidth, float InHeight)
{
	ChartWidth = FMath::Max(20.f, InWidth);
	ChartHeight = FMath::Max(20.f, InHeight);
	if (WidgetTree && WidgetTree->RootWidget)
	{
		if (USizeBox* Box = Cast<USizeBox>(WidgetTree->RootWidget))
		{
			Box->SetWidthOverride(ChartWidth);
			Box->SetHeightOverride(ChartHeight);
		}
	}
}

void UTAPaintedChart::SetFillSize(float MinW, float MinH)
{
	bFillSize = true;
	ChartWidth = FMath::Max(20.f, MinW);
	ChartHeight = FMath::Max(20.f, MinH);
	if (WidgetTree && WidgetTree->RootWidget)
	{
		if (USizeBox* Box = Cast<USizeBox>(WidgetTree->RootWidget))
		{
			Box->ClearWidthOverride();
			Box->ClearHeightOverride();
			Box->SetMinDesiredWidth(ChartWidth);
			Box->SetMinDesiredHeight(ChartHeight);
		}
	}
}

TSharedRef<SWidget> UTAPaintedChart::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTAPaintedChart::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ChartBox"));
	if (bFillSize) { Box->SetMinDesiredWidth(ChartWidth); Box->SetMinDesiredHeight(ChartHeight); }
	else { Box->SetWidthOverride(ChartWidth); Box->SetHeightOverride(ChartHeight); }
	WidgetTree->RootWidget = Box;
}

FVector2D UTAPaintedChart::LocalMouse(const FGeometry& G, const FPointerEvent& E)
{
	return FVector2D(G.AbsoluteToLocal(E.GetScreenSpacePosition()));
}

// -------------------------------------------------------------------------------------------------
// UTADonutChart
// -------------------------------------------------------------------------------------------------

UTADonutChart::UTADonutChart()
{
	ChartWidth = 180.f;
	ChartHeight = 180.f;
}

void UTADonutChart::SetSegments(const TArray<FTAChartSegment>& InSegments)
{
	bool bChanged = InSegments.Num() != Segments.Num();
	for (int32 i = 0; !bChanged && i < InSegments.Num(); ++i)
	{
		bChanged = !FMath::IsNearlyEqual(InSegments[i].Value, Segments[i].Value) || InSegments[i].Label != Segments[i].Label;
	}
	Segments = InSegments;
	TArray<float> Values;
	for (const FTAChartSegment& S : Segments) { Values.Add(S.Value); }
	Slices = FTAChartMath::SliceAngles(Values);
	if (Selected >= Segments.Num()) { Selected = INDEX_NONE; }
	if (Hovered >= Segments.Num()) { Hovered = INDEX_NONE; }
	if (bChanged) { SweepAlpha = 0.f; } // the 0.3 s sweep runs when the data really changed
}

void UTADonutChart::SetCentre(const FString& Value, const FString& Caption)
{
	CentreValue = Value;
	CentreCaption = Caption;
}

void UTADonutChart::SetSelected(int32 Index)
{
	Selected = (Index >= 0 && Index < Segments.Num()) ? Index : INDEX_NONE;
}

void UTADonutChart::Advance(float DeltaSeconds)
{
	if (SweepAlpha < 1.f)
	{
		SweepAlpha = FMath::Min(1.f, SweepAlpha + FMath::Max(0.f, DeltaSeconds) / SweepSeconds);
	}
}

void UTADonutChart::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	Advance(InDeltaTime);
}

int32 UTADonutChart::HitTestLocal(const FVector2D& LocalPos) const
{
	const float Outer = FMath::Min(ChartWidth, ChartHeight) * 0.5f;
	return FTAChartMath::HitSlice(Slices, FVector2D(ChartWidth * 0.5f, ChartHeight * 0.5f), Outer - Thickness, Outer, LocalPos);
}

FReply UTADonutChart::NativeOnMouseMove(const FGeometry& G, const FPointerEvent& E)
{
	const int32 Hit = HitTestLocal(LocalMouse(G, E));
	if (Hit != Hovered)
	{
		Hovered = Hit;
		if (OnHovered) { OnHovered(Hovered); }
	}
	return Super::NativeOnMouseMove(G, E);
}

void UTADonutChart::NativeOnMouseLeave(const FPointerEvent& E)
{
	Super::NativeOnMouseLeave(E);
	if (Hovered != INDEX_NONE)
	{
		Hovered = INDEX_NONE;
		if (OnHovered) { OnHovered(INDEX_NONE); }
	}
}

FReply UTADonutChart::NativeOnMouseButtonDown(const FGeometry& G, const FPointerEvent& E)
{
	if (E.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		const int32 Hit = HitTestLocal(LocalMouse(G, E));
		if (Hit != INDEX_NONE)
		{
			Selected = (Selected == Hit) ? INDEX_NONE : Hit; // a second click on the same segment clears it
			if (OnSelected) { OnSelected(Selected); }
			return FReply::Handled();
		}
	}
	return Super::NativeOnMouseButtonDown(G, E);
}

int32 UTADonutChart::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled) + 1;
	const FVector2D Centre(ChartWidth * 0.5f, ChartHeight * 0.5f);
	const float Outer = FMath::Min(ChartWidth, ChartHeight) * 0.5f;
	const float MidR = Outer - Thickness * 0.5f;
	const float Limit = 360.f * SweepAlpha;
	for (int32 i = 0; i < Slices.Num() && i < Segments.Num(); ++i)
	{
		const FTADonutSlice& S = Slices[i];
		if (S.SweepDeg <= 0.f || S.StartDeg >= Limit) { continue; }
		const float End = FMath::Min(S.StartDeg + S.SweepDeg, Limit);
		FLinearColor C = Segments[i].Colour;
		if (Selected != INDEX_NONE && Selected != i) { C.A *= 0.35f; }       // the others dim when one is selected
		const bool bHot = (i == Hovered) || (i == Selected);
		const float Th = Thickness + (bHot ? 4.f : 0.f);
		TArray<FVector2f> Pts;
		const int32 Steps = FMath::Max(2, FMath::CeilToInt((End - S.StartDeg) / 2.f));
		for (int32 k = 0; k <= Steps; ++k)
		{
			const float A = FMath::DegreesToRadians(S.StartDeg + (End - S.StartDeg) * k / Steps);
			Pts.Add(FVector2f(Centre.X + MidR * FMath::Sin(A), Centre.Y - MidR * FMath::Cos(A)));
		}
		FSlateDrawElement::MakeLines(OutDrawElements, Layer, AllottedGeometry.ToPaintGeometry(), Pts, ESlateDrawEffect::None, C, true, Th);
	}
	++Layer;
	const FSlateFontInfo BigFont = UTAUITheme::GetPoppinsFont(ETAFontWeight::SemiBold, 24);
	const FSlateFontInfo SmallFont = UTAUITheme::GetPoppinsFont(ETAFontWeight::Regular, UTAUITheme::TextSizeCaption);
	const FVector2D BigSize = MeasureText(CentreValue, BigFont);
	const FVector2D SmallSize = MeasureText(CentreCaption, SmallFont);
	const float Total = BigSize.Y + SmallSize.Y;
	DrawTextAt(OutDrawElements, Layer, AllottedGeometry, CentreValue, BigFont, TextWhite, FVector2D(Centre.X - BigSize.X * 0.5f, Centre.Y - Total * 0.5f));
	DrawTextAt(OutDrawElements, Layer, AllottedGeometry, CentreCaption, SmallFont, TextDim, FVector2D(Centre.X - SmallSize.X * 0.5f, Centre.Y - Total * 0.5f + BigSize.Y));
	return Layer;
}

// -------------------------------------------------------------------------------------------------
// UTABarDistribution
// -------------------------------------------------------------------------------------------------

UTABarDistribution::UTABarDistribution()
{
	ChartWidth = 260.f;
	ChartHeight = 150.f;
}

void UTABarDistribution::SetBars(const TArray<FTAChartSegment>& InBars)
{
	Bars = InBars;
	if (Selected >= Bars.Num()) { Selected = INDEX_NONE; }
	Relayout();
}

void UTABarDistribution::Relayout()
{
	TArray<float> Values;
	for (const FTAChartSegment& B : Bars) { Values.Add(B.Value); }
	Rects = FTAChartMath::BarLayout(Values, ChartWidth, ChartHeight, BarGap, LabelHeight);
}

void UTABarDistribution::SetSelected(int32 Index)
{
	Selected = (Index >= 0 && Index < Bars.Num()) ? Index : INDEX_NONE;
}

int32 UTABarDistribution::HitTestLocal(const FVector2D& LocalPos) const
{
	return FTAChartMath::HitBar(Rects, LocalPos);
}

FReply UTABarDistribution::NativeOnMouseButtonDown(const FGeometry& G, const FPointerEvent& E)
{
	if (E.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		const int32 Hit = HitTestLocal(LocalMouse(G, E));
		if (Hit != INDEX_NONE)
		{
			Selected = (Selected == Hit) ? INDEX_NONE : Hit;
			if (OnClicked) { OnClicked(Hit); }
			return FReply::Handled();
		}
	}
	return Super::NativeOnMouseButtonDown(G, E);
}

int32 UTABarDistribution::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled) + 1;
	static const FSlateColorBrush Fill(FLinearColor::White);
	const FSlateFontInfo SmallFont = UTAUITheme::GetPoppinsFont(ETAFontWeight::Regular, UTAUITheme::TextSizeCaption);
	for (int32 i = 0; i < Rects.Num() && i < Bars.Num(); ++i)
	{
		const FTABarRect& R = Rects[i];
		FLinearColor C = Bars[i].Colour;
		if (Selected != INDEX_NONE && Selected != i) { C.A *= 0.35f; }
		const float BarBottom = R.Max.Y - LabelHeight;
		const float H = FMath::Max(2.f, BarBottom - R.BarTop);
		FSlateDrawElement::MakeBox(OutDrawElements, Layer, AllottedGeometry.ToPaintGeometry(FVector2f(R.Max.X - R.Min.X, H), FSlateLayoutTransform(FVector2f(R.Min.X, BarBottom - H))), &Fill, ESlateDrawEffect::None, C);
		const FString Val = FTAChartMath::FormatNumber(Bars[i].Value, FMath::IsNearlyEqual(Bars[i].Value, FMath::RoundToFloat(Bars[i].Value)) ? 0 : 1);
		const FVector2D VS = MeasureText(Val, SmallFont);
		DrawTextAt(OutDrawElements, Layer + 1, AllottedGeometry, Val, SmallFont, TextWhite, FVector2D((R.Min.X + R.Max.X - VS.X) * 0.5f, FMath::Max(0.f, R.BarTop - LabelHeight)));
		const FVector2D LS = MeasureText(Bars[i].Label, SmallFont);
		DrawTextAt(OutDrawElements, Layer + 1, AllottedGeometry, Bars[i].Label, SmallFont, TextDim, FVector2D((R.Min.X + R.Max.X - LS.X) * 0.5f, BarBottom + 2.f));
	}
	return Layer + 1;
}

// -------------------------------------------------------------------------------------------------
// UTAKpiBar
// -------------------------------------------------------------------------------------------------

TSharedRef<SWidget> UTAKpiBar::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTAKpiBar::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("KpiRoot"));
	WidgetTree->RootWidget = Col;
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	LabelBlock = MakeText(WidgetTree, LabelShown, UTAUITheme::TextSizeBody, TextDim, false);
	ValueBlock = MakeText(WidgetTree, ValueShown, UTAUITheme::TextSizeBody, TextWhite, true);
	if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(LabelBlock)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
	Row->AddChildToHorizontalBox(ValueBlock);
	Col->AddChildToVerticalBox(Row);
	Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Bar)) { S->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f)); }
	Apply();
}

void UTAKpiBar::SetData(const FString& Label, const FString& ValueText, float Fraction, const FLinearColor& Colour)
{
	LabelShown = Label;
	ValueShown = ValueText;
	FractionShown = FMath::IsFinite(Fraction) ? FMath::Clamp(Fraction, 0.f, 1.f) : 0.f;
	ColourShown = Colour;
	Apply();
}

void UTAKpiBar::Apply()
{
	if (LabelBlock) { LabelBlock->SetText(FText::FromString(LabelShown)); }
	if (ValueBlock) { ValueBlock->SetText(FText::FromString(ValueShown)); }
	if (Bar) { Bar->SetPercent(FractionShown); Bar->SetFillColorAndOpacity(ColourShown); }
}

// -------------------------------------------------------------------------------------------------
// UTAStatTile
// -------------------------------------------------------------------------------------------------

TSharedRef<SWidget> UTAStatTile::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTAStatTile::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("TileRoot"));
	Card->SetBrushColor(FTAGlassTheme::GlassSolid());
	Card->SetPadding(FMargin(12.f, 8.f));
	WidgetTree->RootWidget = Card;
	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Card->SetContent(Col);
	CaptionBlock = MakeText(WidgetTree, CaptionShown, UTAUITheme::TextSizeCaption, TextDim, true);
	ValueBlock = MakeText(WidgetTree, ValueShown, 22, ColourShown, true);
	Col->AddChildToVerticalBox(CaptionBlock);
	Col->AddChildToVerticalBox(ValueBlock);
	Apply();
}

void UTAStatTile::SetData(const FString& Caption, const FString& Value, const FLinearColor& ValueColour)
{
	CaptionShown = Caption.ToUpper();
	ValueShown = Value;
	ColourShown = ValueColour;
	Apply();
}

void UTAStatTile::Apply()
{
	if (CaptionBlock) { CaptionBlock->SetText(FText::FromString(CaptionShown)); }
	if (ValueBlock) { ValueBlock->SetText(FText::FromString(ValueShown)); ValueBlock->SetColorAndOpacity(FSlateColor(ColourShown)); }
}

// -------------------------------------------------------------------------------------------------
// UTAFilterChip
// -------------------------------------------------------------------------------------------------

TSharedRef<SWidget> UTAFilterChip::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTAFilterChip::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	Button = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass(), TEXT("ChipRoot"));
	WidgetTree->RootWidget = Button;
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Button->SetContent(Row);
	UBorder* Dot = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ChipDot"));
	Dot->SetBrushColor(DotShown);
	Dot->SetPadding(FMargin(5.f));
	if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(Dot)) { S->SetPadding(FMargin(4.f, 0.f, 8.f, 0.f)); S->SetVerticalAlignment(VAlign_Center); }
	TextBlock = MakeText(WidgetTree, TextShown, UTAUITheme::TextSizeCaption, TextWhite, true);
	Row->AddChildToHorizontalBox(TextBlock);
	Button->Setup(0, [this](int32) { Click(); });
	Apply();
}

void UTAFilterChip::SetData(const FString& Label, int32 Count, const FLinearColor& Dot, bool bSelected)
{
	LabelShown = Label;
	CountShown = Count;
	TextShown = FString::Printf(TEXT("%s  %s"), *Label, *FTAChartMath::FormatCount(Count));
	DotShown = Dot;
	bSelectedShown = bSelected;
	Apply();
}

void UTAFilterChip::SetSelected(bool bSelected)
{
	bSelectedShown = bSelected;
	Apply();
}

void UTAFilterChip::Click()
{
	bSelectedShown = !bSelectedShown;
	Apply();
	if (OnClicked) { OnClicked(); }
}

void UTAFilterChip::Apply()
{
	if (TextBlock) { TextBlock->SetText(FText::FromString(TextShown)); }
	if (Button) { Button->SetBackgroundColor(bSelectedShown ? ChipOn : ChipOff); }
	if (WidgetTree)
	{
		if (UBorder* Dot = Cast<UBorder>(WidgetTree->FindWidget(TEXT("ChipDot")))) { Dot->SetBrushColor(DotShown); }
	}
}

// -------------------------------------------------------------------------------------------------
// UTAHorizontalStatRow
// -------------------------------------------------------------------------------------------------

TSharedRef<SWidget> UTAHorizontalStatRow::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTAHorizontalStatRow::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	Button = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass(), TEXT("RowRoot"));
	WidgetTree->RootWidget = Button;
	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Button->SetContent(Col);
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	LabelBlock = MakeText(WidgetTree, LabelShown, UTAUITheme::TextSizeBody, TextWhite, false);
	ValueBlock = MakeText(WidgetTree, ValueShown, UTAUITheme::TextSizeBody, TextWhite, true);
	if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(LabelBlock)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
	Row->AddChildToHorizontalBox(ValueBlock);
	Col->AddChildToVerticalBox(Row);
	Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Bar)) { S->SetPadding(FMargin(0.f, 3.f, 0.f, 0.f)); }
	Button->Setup(0, [this](int32) { Click(); });
	Apply();
}

void UTAHorizontalStatRow::SetData(const FString& Label, const FString& ValueText, float Fraction, const FLinearColor& Colour, bool bSelected)
{
	LabelShown = Label;
	ValueShown = ValueText;
	FractionShown = FMath::IsFinite(Fraction) ? FMath::Clamp(Fraction, 0.f, 1.f) : 0.f;
	ColourShown = Colour;
	bSelectedShown = bSelected;
	Apply();
}

void UTAHorizontalStatRow::SetSelected(bool bSelected)
{
	bSelectedShown = bSelected;
	Apply();
}

void UTAHorizontalStatRow::Click()
{
	bSelectedShown = !bSelectedShown;
	Apply();
	if (OnClicked) { OnClicked(); }
}

void UTAHorizontalStatRow::Apply()
{
	if (LabelBlock) { LabelBlock->SetText(FText::FromString(LabelShown)); }
	if (ValueBlock) { ValueBlock->SetText(FText::FromString(ValueShown)); }
	if (Bar) { Bar->SetPercent(FractionShown); Bar->SetFillColorAndOpacity(ColourShown); }
	if (Button) { Button->SetBackgroundColor(bSelectedShown ? FLinearColor(0.16f, 0.46f, 0.92f, 0.55f) : FLinearColor(0.f, 0.f, 0.f, 0.f)); }
}

// -------------------------------------------------------------------------------------------------
// UTAChartGallery + console command
// -------------------------------------------------------------------------------------------------

TSharedRef<SWidget> UTAChartGallery::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTAChartGallery::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	ChartCount = 0;
	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("GalleryRoot"));
	Card->SetBrushColor(FLinearColor(0.02f, 0.03f, 0.07f, 0.95f));
	Card->SetPadding(FMargin(20.f));
	WidgetTree->RootWidget = Card;
	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Card->SetContent(Col);
	Col->AddChildToVerticalBox(MakeText(WidgetTree, TEXT("Chart gallery (sample data, ta.ChartGallery to close)"), UTAUITheme::TextSizeTitle, TextWhite, true));

	const FLinearColor Blue(0.12f, 0.42f, 0.85f, 1.f), Amber(0.80f, 0.36f, 0.05f, 1.f), Red(0.76f, 0.12f, 0.04f, 1.f), Teal(0.15f, 0.75f, 0.70f, 1.f);
	const TArray<FTAChartSegment> Sample = {
		{ TEXT("Shallow"), 1220.f, Blue }, { TEXT("Deep"), 410.f, Amber }, { TEXT("Very deep"), 96.f, Red }, { TEXT("Dry"), 4.f, Teal } };

	UHorizontalBox* Top = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTADonutChart* Donut = WidgetTree->ConstructWidget<UTADonutChart>(UTADonutChart::StaticClass(), TEXT("GalleryDonut"));
	Donut->SetSegments(Sample);
	Donut->SetCentre(FTAChartMath::FormatCount(1730), TEXT("buildings"));
	Top->AddChildToHorizontalBox(Donut);
	++ChartCount;
	UTABarDistribution* Bars = WidgetTree->ConstructWidget<UTABarDistribution>(UTABarDistribution::StaticClass(), TEXT("GalleryBars"));
	Bars->SetBars(Sample);
	if (UHorizontalBoxSlot* S = Top->AddChildToHorizontalBox(Bars)) { S->SetPadding(FMargin(24.f, 0.f, 0.f, 0.f)); }
	++ChartCount;
	Col->AddChildToVerticalBox(Top);

	UHorizontalBox* Tiles = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTAStatTile* Tile = WidgetTree->ConstructWidget<UTAStatTile>(UTAStatTile::StaticClass(), TEXT("GalleryTile1"));
	Tile->SetData(TEXT("Corniche"), TEXT("Closed"), Red);
	Tiles->AddChildToHorizontalBox(Tile);
	++ChartCount;
	UTAStatTile* Tile2 = WidgetTree->ConstructWidget<UTAStatTile>(UTAStatTile::StaticClass(), TEXT("GalleryTile2"));
	Tile2->SetData(TEXT("Airport road"), TEXT("Open"), FLinearColor(0.2f, 0.8f, 0.4f, 1.f));
	Tiles->AddChildToHorizontalBox(Tile2);
	++ChartCount;
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Tiles)) { S->SetPadding(FMargin(0.f, 16.f, 0.f, 0.f)); }

	UTAKpiBar* Kpi = WidgetTree->ConstructWidget<UTAKpiBar>(UTAKpiBar::StaticClass(), TEXT("GalleryKpi"));
	Kpi->SetData(TEXT("Peak depth"), TEXT("2.6 m"), 0.65f, Blue);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Kpi)) { S->SetPadding(FMargin(0.f, 16.f, 0.f, 0.f)); }
	++ChartCount;

	UHorizontalBox* Chips = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	for (int32 i = 0; i < Sample.Num(); ++i)
	{
		UTAFilterChip* Chip = WidgetTree->ConstructWidget<UTAFilterChip>(UTAFilterChip::StaticClass());
		Chip->SetData(Sample[i].Label, FMath::RoundToInt(Sample[i].Value), Sample[i].Colour, i == 0);
		if (UHorizontalBoxSlot* S = Chips->AddChildToHorizontalBox(Chip)) { S->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f)); }
		++ChartCount;
	}
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Chips)) { S->SetPadding(FMargin(0.f, 16.f, 0.f, 0.f)); }

	UTAHorizontalStatRow* Row = WidgetTree->ConstructWidget<UTAHorizontalStatRow>(UTAHorizontalStatRow::StaticClass(), TEXT("GalleryRow"));
	Row->SetData(TEXT("Residential"), FTAChartMath::FormatCount(1220), 1.f, Blue, false);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Row)) { S->SetPadding(FMargin(0.f, 16.f, 0.f, 0.f)); }
	++ChartCount;
	SetVisibility(ESlateVisibility::Visible);
}

static TWeakObjectPtr<UTAChartGallery> GTAGallery;

static FAutoConsoleCommandWithWorld GTAChartGalleryCmd(
	TEXT("ta.ChartGallery"),
	TEXT("Toggles a debug screen showing every chart widget with sample data."),
	FConsoleCommandWithWorldDelegate::CreateStatic([](UWorld* World)
	{
		if (GTAGallery.IsValid())
		{
			GTAGallery->RemoveFromParent();
			GTAGallery.Reset();
			return;
		}
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (!PC)
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("ta.ChartGallery: no player controller in this world"));
			return;
		}
		UTAChartGallery* G = CreateWidget<UTAChartGallery>(PC, UTAChartGallery::StaticClass());
		if (G)
		{
			G->AddToViewport(60);
			GTAGallery = G;
		}
	}));
