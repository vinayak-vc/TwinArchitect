#include "UI/TAAgencyDashboard.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/TAFloodInsightsDrawer.h"
#include "UI/TAUITheme.h"

namespace TADashboardUi
{
	static const FLinearColor Muted(0.72f, 0.76f, 0.84f, 1.f);
	static const FLinearColor Tile(0.07f, 0.10f, 0.17f, 1.f);
	static const FLinearColor RowFill(0.09f, 0.13f, 0.21f, 1.f);
}

TSharedRef<SWidget> UTAAgencyDashboard::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

UTextBlock* UTAAgencyDashboard::MakeText(const FString& Text, int32 Size, const FLinearColor& Colour, bool bBold)
{
	UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	T->SetText(FText::FromString(Text));
	T->SetColorAndOpacity(FSlateColor(Colour));
	T->SetFont(UTAUITheme::GetPoppinsFont(bBold ? ETAFontWeight::SemiBold : ETAFontWeight::Regular, Size));
	T->SetAutoWrapText(true);
	return T;
}

void UTAAgencyDashboard::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	// A full-screen dim layer with the card centred on it.
	UBorder* Dim = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("DashDim"));
	Dim->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.5f));
	Dim->SetHorizontalAlignment(HAlign_Center);
	Dim->SetVerticalAlignment(VAlign_Center);
	WidgetTree->RootWidget = Dim;

	USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("DashSize"));
	Size->SetWidthOverride(CardWidth);
	Size->SetHeightOverride(CardHeight);
	Dim->SetContent(Size);
	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("DashCard"));
	Card->SetBrushColor(FLinearColor(0.03f, 0.05f, 0.10f, 0.98f));
	Card->SetPadding(FMargin(14.f));
	Size->SetContent(Card);
	CardBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("DashBox"));
	Card->SetContent(CardBox);
	SetVisibility(ESlateVisibility::Collapsed);
}

void UTAAgencyDashboard::ShowDashboard(const FTADashboardModel& InModel)
{
	Model = InModel;
	bShowing = true;
	SetVisibility(ESlateVisibility::Visible);
	Rebuild();
}

void UTAAgencyDashboard::HideDashboard()
{
	if (!bShowing) { return; }
	bShowing = false;
	SetVisibility(ESlateVisibility::Collapsed);
	if (OnClosed) { OnClosed(); }
}

void UTAAgencyDashboard::Rebuild()
{
	using namespace TADashboardUi;
	TitleShown = Model.Title;
	TilesShown = 0;
	SectionsShown = 0;
	RowsShown = 0;
	bBannerShown = !Model.Banner.IsEmpty();
	if (!CardBox) { return; }
	CardBox->ClearChildren();

	// Header: name (+ DRAFT), close.
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UHorizontalBoxSlot* S = Header->AddChildToHorizontalBox(MakeText(Model.Title + (Model.bDraft ? TEXT("  ·  DRAFT") : TEXT("")), UTAUITheme::TextSizeTitle, FLinearColor::White, true)))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
	UTAInsightsButton* Close = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
	Close->SetBackgroundColor(FLinearColor(0.10f, 0.14f, 0.22f, 1.f));
	Close->SetContent(MakeText(TEXT("×"), UTAUITheme::TextSizeBody, FLinearColor::White));
	Close->Setup(0, [this](int32) { HideDashboard(); });
	Header->AddChildToHorizontalBox(Close);
	CardBox->AddChildToVerticalBox(Header);
	if (UVerticalBoxSlot* S = CardBox->AddChildToVerticalBox(MakeText(Model.Banner, UTAUITheme::TextSizeCaption, FLinearColor(1.f, 0.62f, 0.15f, 1.f), true))) { S->SetPadding(FMargin(0.f, 2.f, 0.f, 2.f)); }
	if (UVerticalBoxSlot* S = CardBox->AddChildToVerticalBox(MakeText(Model.Subtitle, UTAUITheme::TextSizeCaption, Muted))) { S->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f)); }

	// Four KPI tiles.
	UHorizontalBox* Tiles = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	for (int32 i = 0; i < FMath::Min(Model.Tiles.Num(), 4); ++i)
	{
		++TilesShown;
		UBorder* T = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		T->SetBrushColor(Tile);
		T->SetPadding(FMargin(6.f));
		UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		V->AddChildToVerticalBox(MakeText(Model.Tiles[i].ValueText, UTAUITheme::TextSizeBody, FLinearColor::White, true));
		V->AddChildToVerticalBox(MakeText(Model.Tiles[i].Caption, 9, Muted));
		T->SetContent(V);
		if (UHorizontalBoxSlot* S = Tiles->AddChildToHorizontalBox(T)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); S->SetPadding(FMargin(0.f, 0.f, 4.f, 0.f)); }
	}
	if (UVerticalBoxSlot* S = CardBox->AddChildToVerticalBox(Tiles)) { S->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f)); }

	// Sections.
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	if (UVerticalBoxSlot* S = CardBox->AddChildToVerticalBox(Scroll)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
	UVerticalBox* Body = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Scroll->AddChild(Body);
	for (const FTADashSection& Sec : Model.Sections)
	{
		++SectionsShown;
		if (UVerticalBoxSlot* S = Body->AddChildToVerticalBox(MakeText(Sec.Title, UTAUITheme::TextSizeCaption, Muted, true))) { S->SetPadding(FMargin(0.f, 4.f, 0.f, 4.f)); }
		if (Sec.Rows.Num() == 0)
		{
			if (UVerticalBoxSlot* S = Body->AddChildToVerticalBox(MakeText(Sec.EmptyText, UTAUITheme::TextSizeCaption, Muted))) { S->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f)); }
			continue;
		}
		const int32 Limit = FMath::Min(Sec.Rows.Num(), 40);
		for (int32 i = 0; i < Limit; ++i)
		{
			const FTADashRow Row = Sec.Rows[i];
			++RowsShown;
			UHorizontalBox* R = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			UTAInsightsButton* B = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
			B->SetBackgroundColor(RowFill);
			B->SetIsEnabled(Row.Action != ETADashAction::None);
			UVerticalBox* Text = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
			Text->AddChildToVerticalBox(MakeText(Row.Label, UTAUITheme::TextSizeBody, FLinearColor::White, true));
			if (!Row.Sub.IsEmpty()) { Text->AddChildToVerticalBox(MakeText(Row.Sub, UTAUITheme::TextSizeCaption, Muted)); }
			B->SetContent(Text);
			B->Setup(0, [this, Row](int32) { if (OnRowChosen) { OnRowChosen(Row); } });
			if (UHorizontalBoxSlot* S = R->AddChildToHorizontalBox(B)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
			if (!Row.Badge.IsEmpty())
			{
				UBorder* Badge = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
				Badge->SetBrushColor(Row.BadgeColour);
				Badge->SetPadding(FMargin(6.f, 2.f));
				Badge->SetVerticalAlignment(VAlign_Center);
				Badge->SetContent(MakeText(Row.Badge, UTAUITheme::TextSizeCaption, FLinearColor(0.03f, 0.05f, 0.10f, 1.f), true));
				if (UHorizontalBoxSlot* S = R->AddChildToHorizontalBox(Badge)) { S->SetPadding(FMargin(4.f, 0.f, 0.f, 0.f)); S->SetVerticalAlignment(VAlign_Center); }
			}
			if (UVerticalBoxSlot* S = Body->AddChildToVerticalBox(R)) { S->SetPadding(FMargin(0.f, 0.f, 0.f, 3.f)); }
		}
	}
	UTextBlock* FooterText = MakeText(Model.Footer, 9, Muted);
	FooterText->SetWrapTextAt(CardWidth - 40.f); // measured at the card width, or the wrapped lines spill below the card
	if (UVerticalBoxSlot* S = CardBox->AddChildToVerticalBox(FooterText)) { S->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f)); }
}
