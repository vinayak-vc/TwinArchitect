#include "UI/TADecideDrawer.h"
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
#include "UI/TAFloodInsightsDrawer.h"
#include "UI/TAUITheme.h"

namespace TADecideDrawerPrivate
{
	static const FLinearColor Muted(0.72f, 0.76f, 0.84f, 1.f);
	static const FLinearColor CardFill(0.07f, 0.10f, 0.17f, 1.f);
	static const FLinearColor ButtonFill(0.16f, 0.46f, 0.92f, 1.f);
}

TSharedRef<SWidget> UTADecideDrawer::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

UTextBlock* UTADecideDrawer::MakeText(const FString& Text, int32 Size, const FLinearColor& Colour, bool bBold)
{
	UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	T->SetText(FText::FromString(Text));
	T->SetColorAndOpacity(FSlateColor(Colour));
	T->SetFont(UTAUITheme::GetPoppinsFont(bBold ? ETAFontWeight::SemiBold : ETAFontWeight::Regular, Size));
	T->SetAutoWrapText(true);
	return T;
}

void UTADecideDrawer::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	RootSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("DecideSize"));
	RootSize->SetWidthOverride(DrawerWidth);
	RootSize->SetHeightOverride(700.f);
	WidgetTree->RootWidget = RootSize;

	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("DecideCard"));
	Card->SetBrushColor(FLinearColor(0.03f, 0.05f, 0.10f, 0.92f));
	Card->SetPadding(FMargin(14.f));
	RootSize->SetContent(Card);

	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("DecideCol"));
	Card->SetContent(Col);

	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("DecideHeader"));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Header)) { S->SetPadding(FMargin(0.f, 0.f, 0.f, 2.f)); }
	if (UHorizontalBoxSlot* S = Header->AddChildToHorizontalBox(MakeText(TEXT("Decide"), UTAUITheme::TextSizeTitle, FLinearColor::White, true)))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
	UTAInsightsButton* Close = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
	Close->SetBackgroundColor(FLinearColor(0.10f, 0.14f, 0.22f, 1.f));
	Close->SetContent(MakeText(TEXT("×"), UTAUITheme::TextSizeBody, FLinearColor::White));
	Close->Setup(0, [this](int32) { CloseDrawer(); });
	Header->AddChildToHorizontalBox(Close);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(MakeText(SimulationLabel(), UTAUITheme::TextSizeCaption, FLinearColor(1.f, 0.62f, 0.15f, 1.f), true)))
	{
		S->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
	}
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("DecideScroll"));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Scroll)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
	ContentBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("DecideContent"));
	Scroll->AddChild(ContentBox);

	SetVisibility(ESlateVisibility::Collapsed);
	ApplySlide();
}

void UTADecideDrawer::ApplySlide()
{
	const float Eased = SlideAlpha * SlideAlpha * (3.f - 2.f * SlideAlpha);
	SetRenderTranslation(FVector2D((1.f - Eased) * DrawerWidth, 0.f));
	SetRenderOpacity(SlideAlpha);
}

void UTADecideDrawer::Advance(float DeltaSeconds)
{
	const float Target = bOpen ? 1.f : 0.f;
	const float Step = DeltaSeconds / SlideSeconds;
	SlideAlpha = SlideAlpha < Target ? FMath::Min(Target, SlideAlpha + Step) : FMath::Max(Target, SlideAlpha - Step);
	ApplySlide();
	if (!bOpen && SlideAlpha <= 0.f && GetVisibility() != ESlateVisibility::Collapsed)
	{
		SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UTADecideDrawer::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (SlideAlpha != (bOpen ? 1.f : 0.f)) { Advance(InDeltaTime); }
}

void UTADecideDrawer::OpenDrawer()
{
	bOpen = true;
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	RebuildContent();
}

void UTADecideDrawer::CloseDrawer()
{
	if (!bOpen) { return; }
	bOpen = false;
	if (OnClosed) { OnClosed(); }
}

void UTADecideDrawer::SetModel(const FTADecideModel& InModel)
{
	Model = InModel;
	if (bOpen) { RebuildContent(); }
}

void UTADecideDrawer::RebuildContent()
{
	using namespace TADecideDrawerPrivate;
	CardsShown = 0;
	BarsShown = 0;
	StatusShown.Reset();
	bEmptyShown = !Model.bHasRun;
	if (!ContentBox) { return; }
	ContentBox->ClearChildren();
	auto Add = [&](UWidget* W, float PadBottom)
	{
		if (UVerticalBoxSlot* S = ContentBox->AddChildToVerticalBox(W)) { S->SetPadding(FMargin(0.f, 0.f, 0.f, PadBottom)); }
	};
	if (!Model.bHasRun)
	{
		Add(MakeText(EmptyText(), UTAUITheme::TextSizeBody, Muted), 0.f);
		return;
	}
	Add(MakeText(IntroText(), UTAUITheme::TextSizeBody, Muted), 8.f);
	Add(MakeText(FString::Printf(TEXT("DECISION KPIS  ·  %s"), *Model.RunLabel.ToUpper()), UTAUITheme::TextSizeCaption, FLinearColor::White, true), 8.f);

	// Buildings by flood depth: proportional bar + legend.
	Add(MakeText(TEXT("BUILDINGS BY FLOOD DEPTH"), UTAUITheme::TextSizeCaption, Muted, true), 3.f);
	Add(MakeText(FString::Printf(TEXT("%d EXPOSED"), Model.Buildings.CentreValue), UTAUITheme::TextSizeTitle, FLinearColor::White, true), 3.f);
	UHorizontalBox* Bar = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	for (const FTAInsightsSlice& S : Model.Buildings.Slices)
	{
		if (S.Count <= 0) { continue; }
		UBorder* Seg = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Seg->SetBrushColor(S.Colour);
		Seg->SetPadding(FMargin(0.f, 7.f));
		if (UHorizontalBoxSlot* HS = Bar->AddChildToHorizontalBox(Seg))
		{
			FSlateChildSize W(ESlateSizeRule::Fill);
			W.Value = static_cast<float>(S.Count);
			HS->SetSize(W);
		}
	}
	Add(Bar, 4.f);
	for (const FTAInsightsSlice& S : Model.Buildings.Slices)
	{
		Add(MakeText(FString::Printf(TEXT("●  %s     %d"), *S.Label, S.Count), UTAUITheme::TextSizeCaption, S.Colour), 1.f);
	}

	// KPI bars.
	for (const FTADecideKpiBar& K : Model.Bars)
	{
		++BarsShown;
		UHorizontalBox* Head = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		if (UHorizontalBoxSlot* S = Head->AddChildToHorizontalBox(MakeText(K.Caption, UTAUITheme::TextSizeCaption, Muted, true))) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
		Head->AddChildToHorizontalBox(MakeText(K.ValueText, UTAUITheme::TextSizeCaption, FLinearColor::White, true));
		Add(Head, 2.f);
		UProgressBar* PB = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
		PB->SetPercent(K.Fraction);
		PB->SetFillColorAndOpacity(K.Colour);
		Add(PB, 6.f);
	}

	// Cross-department insights.
	UHorizontalBox* Title = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UHorizontalBoxSlot* S = Title->AddChildToHorizontalBox(MakeText(TEXT("CROSS-DEPARTMENT INSIGHTS"), UTAUITheme::TextSizeCaption, FLinearColor::White, true))) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
	UTAInsightsButton* Send = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
	Send->SetBackgroundColor(ButtonFill);
	Send->SetContent(MakeText(TEXT("Disseminate"), UTAUITheme::TextSizeBody, FLinearColor::White, true));
	Send->Setup(0, [this](int32) { if (OnDisseminate) { OnDisseminate(); } });
	Title->AddChildToHorizontalBox(Send);
	Add(Title, 6.f);

	for (const FTADecideCard& C : Model.Cards)
	{
		++CardsShown;
		StatusShown.Add(C.StatusLabel);
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UBorder* Stripe = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Stripe->SetBrushColor(C.SeverityColour); // the left accent stripe
		Stripe->SetPadding(FMargin(3.f, 0.f));
		Row->AddChildToHorizontalBox(Stripe);
		UBorder* Body = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Body->SetBrushColor(CardFill);
		Body->SetPadding(FMargin(10.f));
		if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(Body)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
		UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Body->SetContent(V);

		UHorizontalBox* Top = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		FString Name = C.Name;
		if (UHorizontalBoxSlot* S = Top->AddChildToHorizontalBox(MakeText(Name, UTAUITheme::TextSizeBody, FLinearColor::White, true))) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
		UBorder* Chip = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Chip->SetBrushColor(C.SeverityColour);
		Chip->SetPadding(FMargin(6.f, 1.f));
		Chip->SetContent(MakeText(C.SeverityLabel, UTAUITheme::TextSizeCaption, FLinearColor(0.03f, 0.05f, 0.10f, 1.f), true));
		Top->AddChildToHorizontalBox(Chip);
		V->AddChildToVerticalBox(Top);
		if (UVerticalBoxSlot* S = V->AddChildToVerticalBox(MakeText(C.Action, UTAUITheme::TextSizeCaption, Muted))) { S->SetPadding(FMargin(0.f, 2.f, 0.f, 6.f)); }

		UHorizontalBox* Kpis = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		for (int32 i = 0; i < FMath::Min(C.Kpis.Num(), 3); ++i)
		{
			UVerticalBox* Tile = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
			Tile->AddChildToVerticalBox(MakeText(C.Kpis[i].ValueText, UTAUITheme::TextSizeBody, FLinearColor::White, true));
			Tile->AddChildToVerticalBox(MakeText(C.Kpis[i].Caption, 9, Muted));
			if (UHorizontalBoxSlot* S = Kpis->AddChildToHorizontalBox(Tile)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
		}
		if (UVerticalBoxSlot* S = V->AddChildToVerticalBox(Kpis)) { S->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f)); }

		FString Status = C.StatusLabel;
		if (C.bDraft) { Status += TEXT("   ·   DRAFT"); }
		if (!C.StatusDetail.IsEmpty() && C.StatusLabel != TEXT("SENT")) { Status += TEXT("   ·   ") + C.StatusDetail; }
		const FLinearColor StatusColour = C.StatusLabel == TEXT("FAILED") ? FLinearColor(0.95f, 0.35f, 0.35f, 1.f) : (C.StatusLabel == TEXT("SENT") ? FLinearColor(0.35f, 0.85f, 0.55f, 1.f) : Muted);
		V->AddChildToVerticalBox(MakeText(Status, UTAUITheme::TextSizeCaption, StatusColour, true));
		UTAInsightsButton* Open = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
		Open->SetBackgroundColor(FLinearColor(0.10f, 0.14f, 0.22f, 1.f));
		Open->SetContent(MakeText(TEXT("Open dashboard →"), UTAUITheme::TextSizeCaption, FLinearColor::White, true));
		const FString AgencyId = C.AgencyId;
		Open->Setup(0, [this, AgencyId](int32) { if (OnOpenDashboard) { OnOpenDashboard(AgencyId); } });
		if (UVerticalBoxSlot* OS = V->AddChildToVerticalBox(Open)) { OS->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f)); }
		Add(Row, 6.f);
	}
}
