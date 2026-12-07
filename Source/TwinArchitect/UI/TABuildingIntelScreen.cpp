#include "UI/TABuildingIntelScreen.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ProgressBar.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Framework/Application/SlateApplication.h"
#include "UI/TAFloodInsightsDrawer.h"
#include "UI/TAUITheme.h"

namespace TAIntelUi
{
	static const FLinearColor Muted(0.72f, 0.76f, 0.84f, 1.f);
	static const FLinearColor Panel(0.03f, 0.05f, 0.10f, 0.90f);
	static const FLinearColor RowOff(0.09f, 0.13f, 0.21f, 1.f);
	static const FLinearColor RowOn(0.16f, 0.46f, 0.92f, 1.f);
	static const FLinearColor TileFill(0.07f, 0.10f, 0.17f, 1.f);
}

FString UTABuildingIntelScreen::ColorByLabel(ETAIntelGroup G)
{
	return FString::Printf(TEXT("Color by: %s"), FTABuildingIntel::GroupTitle(G));
}

TSharedRef<SWidget> UTABuildingIntelScreen::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

UTextBlock* UTABuildingIntelScreen::MakeText(const FString& Text, int32 Size, const FLinearColor& Colour, bool bBold)
{
	UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	T->SetText(FText::FromString(Text));
	T->SetColorAndOpacity(FSlateColor(Colour));
	T->SetFont(UTAUITheme::GetPoppinsFont(bBold ? ETAFontWeight::SemiBold : ETAFontWeight::Regular, Size));
	T->SetAutoWrapText(true);
	return T;
}

void UTABuildingIntelScreen::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	Root = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("IntelRoot"));
	WidgetTree->RootWidget = Root;
	SetVisibility(ESlateVisibility::Collapsed);
}

void UTABuildingIntelScreen::ShowScreen()
{
	bShowing = true;
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	Rebuild();
}

void UTABuildingIntelScreen::HideScreen()
{
	if (!bShowing) { return; }
	bShowing = false;
	SetVisibility(ESlateVisibility::Collapsed);
	if (OnClose) { OnClose(); }
}

void UTABuildingIntelScreen::SetModel(const FTAIntelModel& InModel, ETAIntelGroup InColorBy, const TArray<FTAIntelSelection>& InSelections, int32 InMatchingCount)
{
	Model = InModel;
	ColorBy = InColorBy;
	Selections = InSelections;
	MatchingCount = InMatchingCount;
	bLoadingShown = Model.BuildingCount == 0;
	if (bShowing) { Rebuild(); }
}

void UTABuildingIntelScreen::AddGroup(UVerticalBox* Into, const FTAIntelGroupModel& G)
{
	using namespace TAIntelUi;
	FString Head = G.Title.ToUpper();
	if (G.EstimatedCount > 0) { Head += FString::Printf(TEXT("   ·   EST %d"), G.EstimatedCount); }
	if (G.bSynthetic) { Head += TEXT("   ·   SYN"); ++SynGroupsShown; }
	if (UVerticalBoxSlot* S = Into->AddChildToVerticalBox(MakeText(Head, UTAUITheme::TextSizeCaption, Muted, true))) { S->SetPadding(FMargin(0.f, 8.f, 0.f, 3.f)); }
	int32 Max = 1;
	for (const FTAIntelBucket& B : G.Buckets) { Max = FMath::Max(Max, B.Count); }
	for (int32 i = 0; i < G.Buckets.Num(); ++i)
	{
		const FTAIntelBucket& B = G.Buckets[i];
		++RowsShown;
		const FTAIntelSelection Sel{ G.Group, i };
		const bool bSelected = Selections.Contains(Sel);
		UTAInsightsButton* Btn = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
		Btn->SetBackgroundColor(bSelected ? RowOn : RowOff);
		Btn->SetIsEnabled(B.Count > 0);
		UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		if (UHorizontalBoxSlot* S = Line->AddChildToHorizontalBox(MakeText(B.Label, UTAUITheme::TextSizeCaption, FLinearColor::White))) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
		Line->AddChildToHorizontalBox(MakeText(FString::FromInt(B.Count), UTAUITheme::TextSizeCaption, FLinearColor::White, true));
		V->AddChildToVerticalBox(Line);
		UProgressBar* Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
		Bar->SetPercent(static_cast<float>(B.Count) / Max);
		Bar->SetFillColorAndOpacity(B.Colour);
		V->AddChildToVerticalBox(Bar);
		Btn->SetContent(V);
		const ETAIntelGroup Group = G.Group;
		Btn->Setup(i, [this, Group](int32 Bucket)
		{
			const bool bCtrl = FSlateApplication::IsInitialized() && FSlateApplication::Get().GetModifierKeys().IsControlDown();
			if (OnRowChosen) { OnRowChosen(Group, Bucket, bCtrl); }
		});
		if (UVerticalBoxSlot* S = Into->AddChildToVerticalBox(Btn)) { S->SetPadding(FMargin(0.f, 0.f, 0.f, 2.f)); }
	}
}

void UTABuildingIntelScreen::Rebuild()
{
	using namespace TAIntelUi;
	RowsShown = 0;
	FacilitiesShown = 0;
	LegendShown = 0;
	SynGroupsShown = 0;
	bSynChip = true;
	TitleShown = TEXT("West Bay · building intelligence");
	HintShown = Selections.Num() == 0 ? FString(TEXT("Click a row to isolate those buildings. Ctrl adds to the selection."))
		: FString::Printf(TEXT("%d buildings isolated - click the same row again to clear."), MatchingCount);
	if (!Root) { return; }
	Root->ClearChildren();

	// Top bar.
	UBorder* Top = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Top->SetBrushColor(Panel);
	Top->SetPadding(FMargin(14.f, 8.f));
	UHorizontalBox* TopRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Top->SetContent(TopRow);
	auto TopButton = [&](const FString& Label, TFunction<void()> Fn) -> UTAInsightsButton*
	{
		UTAInsightsButton* B = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
		B->SetBackgroundColor(RowOff);
		B->SetContent(MakeText(Label, UTAUITheme::TextSizeBody, FLinearColor::White, true));
		B->Setup(0, [Fn](int32) { if (Fn) { Fn(); } });
		return B;
	};
	if (UHorizontalBoxSlot* S = TopRow->AddChildToHorizontalBox(TopButton(TEXT("← Console"), [this]() { HideScreen(); }))) { S->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f)); }
	if (UHorizontalBoxSlot* S = TopRow->AddChildToHorizontalBox(MakeText(TitleShown, UTAUITheme::TextSizeTitle, FLinearColor::White, true))) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); S->SetVerticalAlignment(VAlign_Center); }
	if (UBorder* Chip = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass()))
	{
		Chip->SetBrushColor(FLinearColor(0.91f, 0.64f, 0.24f, 1.f));
		Chip->SetPadding(FMargin(8.f, 3.f));
		Chip->SetContent(MakeText(TEXT("SYN: approval, zone, BIM are synthetic demo values"), UTAUITheme::TextSizeCaption, FLinearColor(0.03f, 0.05f, 0.10f, 1.f), true));
		if (UHorizontalBoxSlot* S = TopRow->AddChildToHorizontalBox(Chip)) { S->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f)); S->SetVerticalAlignment(VAlign_Center); }
	}
	if (UHorizontalBoxSlot* S = TopRow->AddChildToHorizontalBox(TopButton(ColorByLabel(ColorBy), [this]() { if (OnColorByClicked) { OnColorByClicked(); } }))) { S->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f)); }
	TopRow->AddChildToHorizontalBox(TopButton(TEXT("Reset"), [this]() { if (OnReset) { OnReset(); } }));
	Root->AddChildToVerticalBox(Top);

	// Middle: left panel, spacer, right panel.
	UHorizontalBox* Mid = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UVerticalBoxSlot* S = Root->AddChildToVerticalBox(Mid)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); S->SetPadding(FMargin(0.f, 8.f, 0.f, 8.f)); }

	auto MakePanel = [&](UHorizontalBox* Parent, bool bLeft) -> UVerticalBox*
	{
		USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Size->SetWidthOverride(PanelWidth);
		UBorder* B = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		B->SetBrushColor(Panel);
		B->SetPadding(FMargin(12.f));
		Size->SetContent(B);
		UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
		B->SetContent(Scroll);
		UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Scroll->AddChild(Col);
		if (bLeft) { if (UHorizontalBoxSlot* S = Parent->AddChildToHorizontalBox(Size)) { S->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f)); } }
		else { Parent->AddChildToHorizontalBox(Size); }
		return Col;
	};
	auto Tile = [&](UHorizontalBox* Row, const FString& Value, const FString& Caption)
	{
		UBorder* T = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		T->SetBrushColor(TileFill);
		T->SetPadding(FMargin(8.f));
		UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		V->AddChildToVerticalBox(MakeText(Value, UTAUITheme::TextSizeTitle, FLinearColor::White, true));
		V->AddChildToVerticalBox(MakeText(Caption, 9, Muted));
		T->SetContent(V);
		if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(T)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); S->SetPadding(FMargin(0.f, 0.f, 4.f, 0.f)); }
	};

	UVerticalBox* Left = MakePanel(Mid, true);
	if (bLoadingShown)
	{
		Left->AddChildToVerticalBox(MakeText(TEXT("Loading the building twin…"), UTAUITheme::TextSizeBody, Muted));
	}
	else
	{
		Left->AddChildToVerticalBox(MakeText(TEXT("CADASTRAL OVERVIEW"), UTAUITheme::TextSizeCaption, FLinearColor::White, true));
		UHorizontalBox* Tiles = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		Tile(Tiles, FString::FromInt(Model.BuildingCount), TEXT("BUILDINGS"));
		Tile(Tiles, FString::FromInt(Model.FacilityCount), TEXT("FACILITIES"));
		Tile(Tiles, FString::FromInt(Model.NamedCount), TEXT("NAMED"));
		Left->AddChildToVerticalBox(Tiles);
		for (const ETAIntelGroup G : { ETAIntelGroup::ApprovalStatus, ETAIntelGroup::LandUse, ETAIntelGroup::MasterPlanZone, ETAIntelGroup::FootprintBand, ETAIntelGroup::HeightSource })
		{
			if (const FTAIntelGroupModel* GM = Model.Find(G)) { AddGroup(Left, *GM); }
		}
	}
	if (UHorizontalBoxSlot* S = Mid->AddChildToHorizontalBox(MakeText(HintShown, UTAUITheme::TextSizeCaption, Muted)))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetHorizontalAlignment(HAlign_Center);
		S->SetVerticalAlignment(VAlign_Bottom);
	}
	UVerticalBox* Right = MakePanel(Mid, false);
	if (!bLoadingShown)
	{
		Right->AddChildToVerticalBox(MakeText(TEXT("BUILDING DATA"), UTAUITheme::TextSizeCaption, FLinearColor::White, true));
		UHorizontalBox* Tiles = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		Tile(Tiles, FString::Printf(TEXT("%.0f%%"), Model.MeasuredHeightShare * 100.f), TEXT("HEIGHT FROM DATA"));
		Tile(Tiles, FString::Printf(TEXT("%.0f%%"), Model.BimShare * 100.f), TEXT("HAVE BIM (SYN)"));
		Tile(Tiles, FString::Printf(TEXT("%.0f m"), Model.AverageHeightM), TEXT("AVG HEIGHT (incl. EST)"));
		Right->AddChildToVerticalBox(Tiles);
		// "41% have BIM" isolates the BIM buildings: a button under the tiles.
		if (const FTAIntelGroupModel* Bim = Model.Find(ETAIntelGroup::Bim)) { AddGroup(Right, *Bim); }
		for (const ETAIntelGroup G : { ETAIntelGroup::HeightBand, ETAIntelGroup::FloorBand })
		{
			if (const FTAIntelGroupModel* GM = Model.Find(G)) { AddGroup(Right, *GM); }
		}
		if (UVerticalBoxSlot* S = Right->AddChildToVerticalBox(MakeText(TEXT("CRITICAL FACILITIES"), UTAUITheme::TextSizeCaption, Muted, true))) { S->SetPadding(FMargin(0.f, 8.f, 0.f, 3.f)); }
		for (int32 i = 0; i < FMath::Min(Model.Facilities.Num(), 40); ++i)
		{
			const FTAIntelFacilityRow Row = Model.Facilities[i];
			++FacilitiesShown;
			UTAInsightsButton* B = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
			B->SetBackgroundColor(RowOff);
			UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
			UTextBlock* NameText = MakeText(Row.Name, UTAUITheme::TextSizeCaption, FLinearColor::White, true);
			NameText->SetWrapTextAt(PanelWidth - 56.f); // measured at the panel width or a long name overlaps its type line
			V->AddChildToVerticalBox(NameText);
			V->AddChildToVerticalBox(MakeText(Row.TypeLabel, 9, Muted));
			B->SetContent(V);
			B->Setup(i, [this, Row](int32) { if (OnFacilityChosen) { OnFacilityChosen(Row); } });
			if (UVerticalBoxSlot* S = Right->AddChildToVerticalBox(B)) { S->SetPadding(FMargin(0.f, 0.f, 0.f, 2.f)); }
		}
		if (UVerticalBoxSlot* S = Right->AddChildToVerticalBox(MakeText(SimulationFreeNote(), 9, Muted))) { S->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f)); }
	}

	// Legend bar that follows Color by.
	UBorder* Legend = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Legend->SetBrushColor(Panel);
	Legend->SetPadding(FMargin(14.f, 6.f));
	UHorizontalBox* LRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Legend->SetContent(LRow);
	if (UHorizontalBoxSlot* S = LRow->AddChildToHorizontalBox(MakeText(FString(FTABuildingIntel::GroupTitle(ColorBy)).ToUpper(), UTAUITheme::TextSizeCaption, FLinearColor::White, true))) { S->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f)); }
	for (const FTAIntelBucket& B : FTABuildingIntel::Legend(ColorBy))
	{
		++LegendShown;
		UBorder* Swatch = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Swatch->SetBrushColor(B.Colour);
		Swatch->SetPadding(FMargin(6.f));
		if (UHorizontalBoxSlot* S = LRow->AddChildToHorizontalBox(Swatch)) { S->SetPadding(FMargin(0.f, 0.f, 4.f, 0.f)); S->SetVerticalAlignment(VAlign_Center); }
		if (UHorizontalBoxSlot* S = LRow->AddChildToHorizontalBox(MakeText(B.Label, UTAUITheme::TextSizeCaption, Muted))) { S->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f)); }
	}
	Root->AddChildToVerticalBox(Legend);
}
