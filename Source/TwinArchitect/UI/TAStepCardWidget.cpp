#include "UI/TAStepCardWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/TAFloodInsightsDrawer.h"
#include "UI/TAUITheme.h"

namespace TAStepCardUi
{
	static const FLinearColor Muted(0.72f, 0.76f, 0.84f, 1.f);
	static const FLinearColor RowFill(0.09f, 0.13f, 0.21f, 1.f);
	static const FLinearColor Accent(0.16f, 0.46f, 0.92f, 1.f);
	static const FLinearColor Grey(0.30f, 0.34f, 0.42f, 1.f);
	static const FLinearColor Amber(0.91f, 0.64f, 0.24f, 1.f);
	static const FLinearColor Red(0.78f, 0.13f, 0.23f, 1.f);
}

TSharedRef<SWidget> UTAStepCardWidget::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

UTextBlock* UTAStepCardWidget::MakeText(const FString& Text, int32 Size, const FLinearColor& Colour, bool bBold)
{
	UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	T->SetText(FText::FromString(Text));
	T->SetColorAndOpacity(FSlateColor(Colour));
	T->SetFont(UTAUITheme::GetPoppinsFont(bBold ? ETAFontWeight::SemiBold : ETAFontWeight::Regular, Size));
	T->SetAutoWrapText(true);
	return T;
}

void UTAStepCardWidget::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("StepCardSize"));
	Size->SetWidthOverride(CardWidth);
	WidgetTree->RootWidget = Size;
	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("StepCard"));
	Card->SetBrushColor(FLinearColor(0.03f, 0.05f, 0.10f, 0.92f));
	Card->SetPadding(FMargin(14.f));
	Size->SetContent(Card);
	Body = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("StepBody"));
	Card->SetContent(Body);
	SetVisibility(ESlateVisibility::Collapsed);
}

void UTAStepCardWidget::ShowCard()
{
	bShowing = true;
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	Rebuild();
}

void UTAStepCardWidget::HideCard()
{
	if (!bShowing) { return; }
	bShowing = false;
	SetVisibility(ESlateVisibility::Collapsed);
	if (OnClose) { OnClose(); }
}

void UTAStepCardWidget::SetMinimised(bool bMin)
{
	bMinimised = bMin;
	if (bShowing) { Rebuild(); }
}

void UTAStepCardWidget::SetModel(const FTAStepCardModel& InModel)
{
	Model = InModel;
	if (bShowing && !bEditing) { Rebuild(); }
	else { TitleShown = Model.Title; StatusShown = Model.StatusText; }
}

FString UTAStepCardWidget::ApplyEditorValues(const FString& ThresholdText, const FString& WindowText)
{
	if (!ThresholdText.TrimStartAndEnd().IsNumeric() || !WindowText.TrimStartAndEnd().IsNumeric())
	{
		EditorError = TEXT("Enter numbers for the threshold and the window");
		return EditorError;
	}
	EditorError = OnApplyThreshold ? OnApplyThreshold(FCString::Atof(*ThresholdText), FCString::Atof(*WindowText)) : FString();
	if (EditorError.IsEmpty()) { bEditing = false; }
	if (bShowing) { Rebuild(); }
	return EditorError;
}

void UTAStepCardWidget::Rebuild()
{
	using namespace TAStepCardUi;
	TitleShown = Model.Title;
	CounterShown = Model.CounterText;
	CtaShown = Model.CtaLabel;
	StatusShown = Model.StatusText;
	bCtaEnabledShown = Model.bCtaEnabled;
	SensorRowsShown = 0;
	WatchShown = 0;
	if (!Body) { return; }
	Body->ClearChildren();
	auto Add = [&](UWidget* W, float PadBottom)
	{
		if (UVerticalBoxSlot* S = Body->AddChildToVerticalBox(W)) { S->SetPadding(FMargin(0.f, 0.f, 0.f, PadBottom)); }
	};
	auto SmallButton = [&](const FString& Label, TFunction<void()> Fn, const FLinearColor& Fill) -> UTAInsightsButton*
	{
		UTAInsightsButton* B = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
		B->SetBackgroundColor(Fill);
		B->SetContent(MakeText(Label, UTAUITheme::TextSizeBody, FLinearColor::White, true));
		B->Setup(0, [Fn](int32) { if (Fn) { Fn(); } });
		return B;
	};

	// Header: dot, title, minimise, close.
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UHorizontalBoxSlot* S = Header->AddChildToHorizontalBox(MakeText(FString::Printf(TEXT("●  %s"), *Model.Title), UTAUITheme::TextSizeTitle, FLinearColor::White, true))) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); S->SetVerticalAlignment(VAlign_Center); }
	Header->AddChildToHorizontalBox(SmallButton(bMinimised ? TEXT("+") : TEXT("−"), [this]() { SetMinimised(!bMinimised); }, RowFill));
	Header->AddChildToHorizontalBox(SmallButton(TEXT("×"), [this]() { HideCard(); }, RowFill));
	Add(Header, 4.f);
	if (bMinimised) { return; }

	Add(MakeText(Model.Text, UTAUITheme::TextSizeBody, Muted), 8.f);

	if (Model.Step == ETAFlowStep::ViewSensors)
	{
		Add(MakeText(Model.CounterText, UTAUITheme::TextSizeCaption, FLinearColor::White, true), 4.f);
		for (int32 i = 0; i < Model.Sensors.Num(); ++i)
		{
			const FTAStepSensorRow& Row = Model.Sensors[i];
			++SensorRowsShown;
			UTAInsightsButton* B = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
			B->SetBackgroundColor(Row.bOn ? FLinearColor(0.10f, 0.20f, 0.30f, 1.f) : RowFill);
			UHorizontalBox* L = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			L->AddChildToHorizontalBox(MakeText(TEXT("●  "), UTAUITheme::TextSizeBody, Row.Colour, true));
			if (UHorizontalBoxSlot* S = L->AddChildToHorizontalBox(MakeText(Row.Name, UTAUITheme::TextSizeCaption, FLinearColor::White, true))) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
			L->AddChildToHorizontalBox(MakeText(Row.ValueText + (Row.bOn ? TEXT("   [ON]") : TEXT("   [off]")), UTAUITheme::TextSizeCaption, Row.bOn ? FLinearColor(0.35f, 0.85f, 0.55f, 1.f) : Muted, true));
			B->SetContent(L);
			B->Setup(i, [this](int32 Idx) { if (OnToggleSensor) { OnToggleSensor(Idx); } });
			Add(B, 3.f);
		}
		Add(MakeText(Model.Hint, UTAUITheme::TextSizeCaption, Muted), 8.f);
	}
	else if (Model.Step == ETAFlowStep::Configure)
	{
		Add(MakeText(Model.ObjectiveText, UTAUITheme::TextSizeCaption, Muted), 6.f);
		Add(MakeText(TEXT("USE CASE"), UTAUITheme::TextSizeCaption, Muted, true), 1.f);
		Add(MakeText(TEXT("Flood resilience"), UTAUITheme::TextSizeBody, FLinearColor::White, true), 6.f);
		Add(MakeText(TEXT("WATCH"), UTAUITheme::TextSizeCaption, Muted, true), 1.f);
		for (int32 i = 0; i < Model.WatchOptions.Num(); ++i)
		{
			const FTAStepWatchOption& O = Model.WatchOptions[i];
			++WatchShown;
			UTAInsightsButton* B = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
			B->SetBackgroundColor(O.bSelected ? Accent : RowFill);
			B->SetIsEnabled(O.bSelectable);
			B->SetContent(MakeText(O.Label, UTAUITheme::TextSizeCaption, O.bSelectable ? FLinearColor::White : Muted, O.bSelected));
			B->Setup(i, [this](int32 Idx) { if (OnWatchChosen) { OnWatchChosen(Idx); } });
			Add(B, 2.f);
		}
		Add(MakeText(TEXT("TRIGGER THRESHOLD"), UTAUITheme::TextSizeCaption, Muted, true), 1.f);
		UHorizontalBox* Thr = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		if (UHorizontalBoxSlot* S = Thr->AddChildToHorizontalBox(MakeText(Model.ThresholdText, UTAUITheme::TextSizeBody, FLinearColor::White, true))) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); S->SetVerticalAlignment(VAlign_Center); }
		Thr->AddChildToHorizontalBox(SmallButton(TEXT("Edit"), [this]() { bEditing = !bEditing; Rebuild(); }, RowFill));
		Add(Thr, 2.f);
		if (bEditing)
		{
			UHorizontalBox* Ed = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			ThresholdBox = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass());
			ThresholdBox->SetHintText(FText::FromString(TEXT("cm")));
			ThresholdBox->SetText(FText::FromString(FString::Printf(TEXT("%.0f"), Model.ThresholdCm)));
			WindowBox = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass());
			WindowBox->SetHintText(FText::FromString(TEXT("min")));
			WindowBox->SetText(FText::FromString(FString::Printf(TEXT("%.0f"), Model.WindowMin)));
			if (UHorizontalBoxSlot* S = Ed->AddChildToHorizontalBox(ThresholdBox)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); S->SetPadding(FMargin(0.f, 0.f, 4.f, 0.f)); }
			if (UHorizontalBoxSlot* S = Ed->AddChildToHorizontalBox(WindowBox)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); S->SetPadding(FMargin(0.f, 0.f, 4.f, 0.f)); }
			Ed->AddChildToHorizontalBox(SmallButton(TEXT("Apply"), [this]() { ApplyEditorValues(ThresholdBox ? ThresholdBox->GetText().ToString() : FString(), WindowBox ? WindowBox->GetText().ToString() : FString()); }, Accent));
			Ed->AddChildToHorizontalBox(SmallButton(TEXT("Cancel"), [this]() { bEditing = false; EditorError.Reset(); Rebuild(); }, RowFill));
			Add(Ed, 2.f);
			if (!EditorError.IsEmpty()) { Add(MakeText(EditorError, UTAUITheme::TextSizeCaption, Red), 2.f); }
		}
		bDesignerLinkShown = Model.bDesignerLink;
		if (Model.bDesignerLink)
		{
			Add(SmallButton(TEXT("Open in Use Case Designer"), [this]() { if (OnOpenDesigner) { OnOpenDesigner(); } }, RowFill), 6.f);
		}
		else
		{
			Add(MakeText(TEXT("Set in the Use Case Designer (not built yet)"), 9, Muted), 6.f);
		}
		Add(MakeText(TEXT("ON TRIGGER"), UTAUITheme::TextSizeCaption, Muted, true), 1.f);
		Add(MakeText(Model.OnTriggerText, UTAUITheme::TextSizeBody, FLinearColor::White, true), 8.f);

		// Live trigger watch.
		UBorder* Watch = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Watch->SetBrushColor(FLinearColor(0.07f, 0.10f, 0.17f, 1.f));
		Watch->SetPadding(FMargin(10.f));
		UVerticalBox* W = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Watch->SetContent(W);
		W->AddChildToVerticalBox(MakeText(TEXT("LIVE TRIGGER WATCH"), UTAUITheme::TextSizeCaption, Muted, true));
		W->AddChildToVerticalBox(MakeText(Model.ProgressText, UTAUITheme::TextSizeTitle, FLinearColor::White, true));
		UProgressBar* Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
		Bar->SetPercent(Model.MeterFraction);
		Bar->SetFillColorAndOpacity(FMath::Lerp(Amber, Red, Model.MeterFraction)); // amber to red as it fills
		W->AddChildToVerticalBox(Bar);
		const FLinearColor StatusColour = Model.WatchState == ETAWatchState::Breached ? Accent : (Model.WatchState == ETAWatchState::Disarmed ? Amber : Muted);
		W->AddChildToVerticalBox(MakeText(Model.StatusText, UTAUITheme::TextSizeCaption, StatusColour, true));
		Add(Watch, 8.f);
	}

	// Call to action.
	UTAInsightsButton* Cta = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
	Cta->SetBackgroundColor(Model.bCtaEnabled ? Accent : Grey);
	Cta->SetIsEnabled(Model.bCtaEnabled);
	Cta->SetToolTipText(FText::FromString(Model.bCtaEnabled ? FString() : Model.CtaTooltip));
	Cta->SetContent(MakeText(Model.CtaLabel, UTAUITheme::TextSizeBody, FLinearColor::White, true));
	Cta->Setup(0, [this](int32) { if (OnCta) { OnCta(); } });
	Add(Cta, 0.f);
	if (!Model.bCtaEnabled && !Model.CtaTooltip.IsEmpty()) { Add(MakeText(Model.CtaTooltip, 9, Muted), 0.f); }
}
