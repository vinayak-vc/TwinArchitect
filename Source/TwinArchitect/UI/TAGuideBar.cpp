#include "UI/TAGuideBar.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Misc/ConfigCacheIni.h"
#include "UI/TAGlassTheme.h"
#include "UI/TAScreenUi.h"
#include "UI/TAUITheme.h"

using namespace TADesignerUi;

// ---------------------------------------------------------------------------
// Pure tables
// ---------------------------------------------------------------------------

const TArray<FTAGuide::FEntry>& FTAGuide::Entries()
{
	static const TArray<FEntry> Table = {
		{ ETAGuideAction::Build,       TEXT("Build"),            TEXT("make a building with AI"),      TEXT("Describe a building or a small scene and let the AI build it at your site.") },
		{ ETAGuideAction::Add,         TEXT("Add"),              TEXT("trees, roads, your 3D models"), TEXT("Place components and your own 3D models on the map.") },
		{ ETAGuideAction::Look,        TEXT("Look"),             TEXT("walls, glass, colours"),        TEXT("Change the facade material and colours of your building.") },
		{ ETAGuideAction::TimeWeather, TEXT("Time and weather"), TEXT("sun, sky, rain, fog"),          TEXT("Set the time of day and the weather.") },
		{ ETAGuideAction::Share,       TEXT("Share"),            TEXT("save a picture of this view"),  TEXT("Capture the current view as a picture file.") },
	};
	return Table;
}

ETAAccordionSection FTAGuide::SectionFor(ETAGuideAction Action)
{
	switch (Action)
	{
	case ETAGuideAction::Build: return ETAAccordionSection::AiBuilder;
	case ETAGuideAction::Add: return ETAAccordionSection::Components;
	case ETAGuideAction::Look: return ETAAccordionSection::FacadeMaterial;
	case ETAGuideAction::TimeWeather: return ETAAccordionSection::TimeOfDay;
	default: return ETAAccordionSection::None;
	}
}

const TArray<FTAGuide::FTourStep>& FTAGuide::TourSteps()
{
	static const TArray<FTourStep> Steps = {
		{ TEXT("Pick a place"), TEXT("Open Project location on the left and search for an address, or click the map to set your site. Everything you build goes there.") },
		{ TEXT("Add a building or a model"), TEXT("Press Build below to make a building with AI, or Add to place trees, roads and your own 3D models.") },
		{ TEXT("Change the look"), TEXT("Look changes the walls and glass. Time and weather changes the sun, the sky, rain and fog.") },
		{ TEXT("Save and share"), TEXT("Press Ctrl+S to save your project. Share saves a picture of the view. The Dashboard shows the numbers. F1 lists every shortcut.") },
	};
	return Steps;
}

void FTATourState::Next()
{
	if (!bActive) { return; }
	if (Index + 1 >= FTAGuide::TourSteps().Num()) { bActive = false; bFinished = true; return; }
	++Index;
}

bool FTATourState::IsDone()
{
	bool bDone = false;
	if (GConfig) { GConfig->GetBool(TEXT("TwinArchitect"), TEXT("TourDone"), bDone, GGameUserSettingsIni); }
	return bDone;
}

void FTATourState::SetDone(bool bDone)
{
	if (GConfig) { GConfig->SetBool(TEXT("TwinArchitect"), TEXT("TourDone"), bDone, GGameUserSettingsIni); GConfig->Flush(false, GGameUserSettingsIni); }
}

// ---------------------------------------------------------------------------
// Guide bar
// ---------------------------------------------------------------------------

TSharedRef<SWidget> UTAGuideBar::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTAGuideBar::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	ButtonCount = 0;
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("GuideRoot"));
	WidgetTree->RootWidget = Root;
	Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("GuideCard"));
	Card->SetBrush(TAStyledControls::MakeRoundedBrush(FTAGlassTheme::Glass(), FTAGlassTheme::GlassBorder(), 10.f, 1.f));
	Card->SetPadding(FMargin(12.f, 8.f));
	if (UCanvasPanelSlot* S = Root->AddChildToCanvas(Card))
	{
		S->SetAnchors(FAnchors(0.5f, 1.f, 0.5f, 1.f));
		S->SetAlignment(FVector2D(0.5f, 1.f));
		S->SetPosition(FVector2D(0.f, -44.f)); // above the attribution footer
		S->SetAutoSize(true);
	}
	FullCard = Card;
	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Card->SetContent(Col);

	// The small tab shown while the bar is hidden.
	UBorder* Chip = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("GuideTab"));
	Chip->SetBrush(TAStyledControls::MakeRoundedBrush(FTAGlassTheme::Glass(), FTAGlassTheme::GlassBorder(), 10.f, 1.f));
	Chip->SetPadding(FMargin(4.f));
	Chip->SetContent(Btn(WidgetTree, TEXT("^ Tools"), FTAGlassTheme::ControlFill(), FTAGlassTheme::TextPrimary(), [this]() { SetCollapsed(false); }));
	if (UCanvasPanelSlot* CS = Root->AddChildToCanvas(Chip))
	{
		CS->SetAnchors(FAnchors(0.5f, 1.f, 0.5f, 1.f));
		CS->SetAlignment(FVector2D(0.5f, 1.f));
		CS->SetPosition(FVector2D(0.f, -40.f));
		CS->SetAutoSize(true);
	}
	TabChip = Chip;

	// The status line: what to do next, in plain words.
	HintText = Txt(WidgetTree, FString(), UTAUITheme::TextSizeBody, FTAGlassTheme::TextPrimary(), false, true);
	HintText->SetWrapTextAt(900.f);
	AddV(Col, HintText, FMargin(2.f, 0.f, 2.f, 8.f));

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	const float SavedWrap = GWrapAt;
	GWrapAt = 140.f; // tile text is measured at the tile width, or the lines overlap
	for (const FTAGuide::FEntry& E : FTAGuide::Entries())
	{
		UTAInsightsButton* B = TileButton(WidgetTree, E.Label, E.Caption, FTAGlassTheme::ControlFill(), FTAGlassTheme::TextPrimary(), FTAGlassTheme::TextMuted(),
			[this, A = E.Action]() { Press(A); });
		B->SetToolTipText(FText::FromString(E.Tooltip));
		AddH(Row, Sized(WidgetTree, B, 176.f), FMargin(0.f, 0.f, 6.f, 0.f));
		++ButtonCount;
	}
	GWrapAt = SavedWrap;
	AddH(Row, Btn(WidgetTree, TEXT("?"), FTAGlassTheme::ControlFill(), FTAGlassTheme::TextPrimary(), [this]() { if (OnHelp) { OnHelp(); } }), FMargin(0.f, 0.f, 4.f, 0.f));
	UTAInsightsButton* NamesBtn = Btn(WidgetTree, TEXT("Names: on"), FTAGlassTheme::ControlFill(), FTAGlassTheme::TextPrimary(), [this]() { SetNamesMode((NamesMode + 1) % 3); if (OnNamesModeChanged) { OnNamesModeChanged(NamesMode); } else if (OnToggleNames) { OnToggleNames(bNamesOn); } });
	NamesBtn->SetToolTipText(FText::FromString(TEXT("Building names: smart (a few landmarks from high up, more as you come down), hover (only the name of the building under the mouse), or off")));
	NamesLabel = Cast<UTextBlock>(NamesBtn->GetContent());
	AddH(Row, NamesBtn, FMargin(0.f, 0.f, 4.f, 0.f));
	UTAInsightsButton* HideBtn = Btn(WidgetTree, TEXT("v"), FTAGlassTheme::ControlFill(), FTAGlassTheme::TextPrimary(), [this]() { SetCollapsed(true); });
	HideBtn->SetToolTipText(FText::FromString(TEXT("Hide this bar (a small Tools tab brings it back)")));
	AddH(Row, HideBtn, FMargin(0.f));
	AddV(Col, Row, FMargin(0.f));
	bCollapsed = LoadCollapsed();
	ApplyCollapsed();
	RefreshHint();
}

bool UTAGuideBar::LoadCollapsed()
{
	bool b = false;
	if (GConfig) { GConfig->GetBool(TEXT("TwinArchitect"), TEXT("GuideCollapsed"), b, GGameUserSettingsIni); }
	return b;
}

void UTAGuideBar::SetCollapsed(bool bInCollapsed, bool bSave)
{
	bCollapsed = bInCollapsed;
	if (bSave && GConfig) { GConfig->SetBool(TEXT("TwinArchitect"), TEXT("GuideCollapsed"), bCollapsed, GGameUserSettingsIni); GConfig->Flush(false, GGameUserSettingsIni); }
	ApplyCollapsed();
}

void UTAGuideBar::SetNamesOn(bool bOn)
{
	SetNamesMode(bOn ? 1 : 0);
}

void UTAGuideBar::SetNamesMode(int32 Mode)
{
	NamesMode = FMath::Clamp(Mode, 0, 2);
	bNamesOn = NamesMode != 0;
	if (NamesLabel) { NamesLabel->SetText(FText::FromString(NamesMode == 0 ? TEXT("Names: off") : NamesMode == 1 ? TEXT("Names: smart") : TEXT("Names: hover"))); }
}

void UTAGuideBar::ApplyCollapsed()
{
	if (FullCard) { FullCard->SetVisibility(bCollapsed ? ESlateVisibility::Collapsed : ESlateVisibility::Visible); }
	if (TabChip) { TabChip->SetVisibility(bCollapsed ? ESlateVisibility::Visible : ESlateVisibility::Collapsed); }
}

void UTAGuideBar::RefreshHint()
{
	if (ShouldHide) { SetVisibility(ShouldHide() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible); }
	const FTAHintState State = StateProvider ? StateProvider() : FTAHintState();
	const FString Hint = FTAShortcuts::HintFor(State);
	if (Hint != HintShown)
	{
		HintShown = Hint;
		if (HintText) { HintText->SetText(FText::FromString(HintShown)); }
	}
}

void UTAGuideBar::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	SinceRefresh += InDeltaTime;
	if (SinceRefresh >= 0.25f) { SinceRefresh = 0.f; RefreshHint(); }
}

// ---------------------------------------------------------------------------
// Tour overlay
// ---------------------------------------------------------------------------

TSharedRef<SWidget> UTATourOverlay::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTATourOverlay::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("TourRoot"));
	WidgetTree->RootWidget = Root;
	Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("TourCard"));
	Card->SetBrush(TAStyledControls::MakeRoundedBrush(FTAGlassTheme::GlassSolid(), FTAGlassTheme::GlassBorder(), 12.f, 1.f));
	Card->SetPadding(FMargin(22.f));
	if (UCanvasPanelSlot* S = Root->AddChildToCanvas(Card))
	{
		S->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		S->SetAlignment(FVector2D(0.5f, 0.5f));
		S->SetAutoSize(true);
	}
	Body = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("TourBody"));
	Card->SetContent(Body);
	SetVisibility(ESlateVisibility::Collapsed);
}

void UTATourOverlay::Refresh()
{
	if (!Body) { return; }
	Body->ClearChildren();
	if (!Tour.IsActive()) { SetVisibility(ESlateVisibility::Collapsed); return; }
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	const TArray<FTAGuide::FTourStep>& Steps = FTAGuide::TourSteps();
	const FTAGuide::FTourStep& Step = Steps[FMath::Clamp(Tour.GetIndex(), 0, Steps.Num() - 1)];
	TitleShown = Step.Title;
	const float SavedWrap = GWrapAt;
	GWrapAt = 420.f;
	AddV(Body, Txt(WidgetTree, FString::Printf(TEXT("STEP %d OF %d"), Tour.GetIndex() + 1, Steps.Num()), UTAUITheme::TextSizeCaption, FTAGlassTheme::Warn(), true, false), FMargin(0.f, 0.f, 0.f, 4.f));
	AddV(Body, Txt(WidgetTree, Step.Title, UTAUITheme::TextSizeTitle + 4, FTAGlassTheme::TextPrimary(), true, true), FMargin(0.f, 0.f, 0.f, 8.f));
	AddV(Body, Txt(WidgetTree, Step.Text, UTAUITheme::TextSizeBody, FTAGlassTheme::TextMuted(), false, true), FMargin(0.f, 0.f, 0.f, 16.f));
	GWrapAt = SavedWrap;
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddH(Row, Btn(WidgetTree, TEXT("Skip tour"), FTAGlassTheme::ControlFill(), FTAGlassTheme::TextMuted(), [this]() { SkipTour(); }), FMargin(0.f));
	AddH(Row, WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass()), FMargin(0.f), true);
	if (Tour.GetIndex() > 0) { AddH(Row, Btn(WidgetTree, TEXT("Back"), FTAGlassTheme::ControlFill(), FTAGlassTheme::TextPrimary(), [this]() { BackStep(); }), FMargin(0.f, 0.f, 6.f, 0.f)); }
	const bool bLast = Tour.GetIndex() + 1 >= Steps.Num();
	AddH(Row, Btn(WidgetTree, bLast ? TEXT("Done") : TEXT("Next"), FLinearColor(0.17f, 0.22f, 0.90f, 1.f), FLinearColor::White, [this]() { NextStep(); }), FMargin(0.f));
	AddV(Body, Row, FMargin(0.f));
}

void UTATourOverlay::StartTour()
{
	TakeWidget();
	Tour.Start();
	Refresh();
}

void UTATourOverlay::NextStep()
{
	Tour.Next();
	if (Tour.IsFinished()) { FTATourState::SetDone(true); if (OnClosed) { OnClosed(); } }
	Refresh();
}

void UTATourOverlay::BackStep() { Tour.Back(); Refresh(); }

void UTATourOverlay::SkipTour()
{
	Tour.Skip();
	FTATourState::SetDone(true);
	if (OnClosed) { OnClosed(); }
	Refresh();
}
