#include "UI/TASimPanelWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ProgressBar.h"
#include "Components/Slider.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/TAUITheme.h"

float UTASimPanelWidget::NextSpeed(float Current)
{
	const TArray<float> Steps = SpeedSteps();
	for (int32 i = 0; i < Steps.Num(); ++i)
	{
		if (FMath::IsNearlyEqual(Steps[i], Current, 0.01f))
		{
			return Steps[(i + 1) % Steps.Num()];
		}
	}
	return Steps[0];
}

FString UTASimPanelWidget::FormatClock(const FTASimSnapshot& S)
{
	return FString::Printf(TEXT("t + %d min of %d"), FMath::RoundToInt(S.TimeMin), FMath::RoundToInt(S.DurationMin));
}

FString UTASimPanelWidget::FormatKpis(const FTASimSnapshot& S)
{
	const FTAFloodImpact& I = S.Impact;
	const int32 Minor = I.BuildingsByClass[static_cast<int32>(ETAFloodClass::Minor)];
	const int32 Moderate = I.BuildingsByClass[static_cast<int32>(ETAFloodClass::Moderate)];
	const int32 Severe = I.BuildingsByClass[static_cast<int32>(ETAFloodClass::Severe)];
	FString Out;
	Out += FString::Printf(TEXT("Elapsed  %.2f h\n"), S.TimeMin / 60.f);
	Out += FString::Printf(TEXT("Rain  %.0f mm/h\n"), S.RainMmPerHour);
	Out += FString::Printf(TEXT("Deepest water  %.2f m\n"), S.MaxDepthM);
	Out += FString::Printf(TEXT("Flooded land  %.0f ha\n"), S.WetAreaHa);
	Out += FString::Printf(TEXT("Buildings affected  %d of %d\n"), I.BuildingsAffected, I.BuildingsTotal);
	Out += FString::Printf(TEXT("   minor %d  ·  moderate %d  ·  severe %d\n"), Minor, Moderate, Severe);
	Out += FString::Printf(TEXT("Roads closed  %.1f km of %.0f km\n"), I.RoadsClosedM / 1000.0, I.RoadsTotalM / 1000.0);
	Out += FString::Printf(TEXT("Corniche  %s\n"), *S.CornicheState);
	Out += FString::Printf(TEXT("Trips  %d unaffected  ·  %d rerouted (+%.0f s)  ·  %d cut"), S.Reroutes.Unaffected, S.Reroutes.Rerouted, S.Reroutes.AverageExtraSec, S.Reroutes.Cut);
	return Out;
}

FString UTASimPanelWidget::FormatFacilities(const FTASimSnapshot& S)
{
	const TArray<FString>& Names = S.Impact.FloodedFacilityNames;
	if (Names.Num() == 0)
	{
		return TEXT("Facilities flooded: none");
	}
	return FString::Printf(TEXT("Facilities flooded (%d): %s"), Names.Num(), *FString::Join(Names, TEXT(", ")));
}

FString UTASimPanelWidget::GetClockText() const { return ClockText; }
FString UTASimPanelWidget::GetKpiText() const { return KpiText; }
FString UTASimPanelWidget::GetPlayLabel() const { return PlayText; }

TSharedRef<SWidget> UTASimPanelWidget::RebuildWidget()
{
	// The tree must exist before the Slate widget is made (see UTAColorPickerWidget).
	BuildTree();
	return Super::RebuildWidget();
}

UButton* UTASimPanelWidget::AddButton(UHorizontalBox* Row, const TCHAR* Name, const FString& Label, UTextBlock*& OutLabel)
{
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	UButton* B = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
	B->SetBackgroundColor(Th->Neutral);
	OutLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	OutLabel->SetText(FText::FromString(Label));
	OutLabel->SetColorAndOpacity(FSlateColor(Th->TextPrimary));
	OutLabel->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::Medium, UTAUITheme::TextSizeButton));
	B->SetContent(OutLabel);
	if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(B))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
	}
	return B;
}

void UTASimPanelWidget::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("SimSize"));
	Size->SetWidthOverride(PanelWidth);
	WidgetTree->RootWidget = Size;

	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("SimCard"));
	Card->SetBrushColor(FLinearColor(0.03f, 0.05f, 0.10f, 0.90f));
	Card->SetPadding(FMargin(14.f));
	Size->SetContent(Card);

	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("SimCol"));
	Card->SetContent(Col);

	auto AddText = [&](const TCHAR* Name, const FString& Text, const FLinearColor& Colour, ETAFontWeight Weight, int32 FontSize, float PadBottom) -> UTextBlock*
	{
		UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
		T->SetText(FText::FromString(Text));
		T->SetColorAndOpacity(FSlateColor(Colour));
		T->SetFont(UTAUITheme::GetPoppinsFont(Weight, FontSize));
		T->SetAutoWrapText(true);
		if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(T))
		{
			S->SetPadding(FMargin(0.f, 0.f, 0.f, PadBottom));
		}
		return T;
	};

	AddText(TEXT("SimTitle"), TEXT("Flood simulation"), FLinearColor::White, ETAFontWeight::SemiBold, UTAUITheme::TextSizeTitle, 2.f);
	AddText(TEXT("SimLabel"), SimulationLabel(), FLinearColor(1.f, 0.62f, 0.15f, 1.f), ETAFontWeight::SemiBold, UTAUITheme::TextSizeCaption, 6.f);
	AddText(TEXT("SimIntro"), IntroText(), FLinearColor(0.82f, 0.85f, 0.92f, 1.f), ETAFontWeight::Regular, UTAUITheme::TextSizeCaption, 6.f);
	TerrainBlock = AddText(TEXT("SimTerrain"), EstimatedTerrainNote(), FLinearColor(0.75f, 0.78f, 0.85f, 1.f), ETAFontWeight::Regular, UTAUITheme::TextSizeCaption, 8.f);

	ClockBlock = AddText(TEXT("SimClock"), ClockText.IsEmpty() ? TEXT("t + 0 min") : ClockText, FLinearColor::White, ETAFontWeight::Medium, UTAUITheme::TextSizeBody, 4.f);
	ClockBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("SimBar"));
	ClockBar->SetPercent(0.f);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(ClockBar))
	{
		S->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
	}

	// Timeline scrubber: drag to jump to a storm minute.
	ScrubSlider = WidgetTree->ConstructWidget<USlider>(USlider::StaticClass(), TEXT("SimScrub"));
	ScrubSlider->SetMinValue(0.f);
	ScrubSlider->SetMaxValue(1.f);
	ScrubSlider->SetStepSize(0.0f);
	ScrubSlider->OnValueChanged.AddDynamic(this, &UTASimPanelWidget::HandleScrubValue);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(ScrubSlider)) { S->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f)); }

	// Rainfall scenario: total rain in mm and its multiplier against the data's own storm; letting go re-runs the storm.
	AddText(TEXT("SimRainCaption"), TEXT("RAINFALL SCENARIO"), FLinearColor(0.72f, 0.76f, 0.84f, 1.f), ETAFontWeight::SemiBold, UTAUITheme::TextSizeCaption, 1.f);
	RainfallBlock = AddText(TEXT("SimRainValue"), RainfallText + TEXT("   ") + MultiplierText, FLinearColor::White, ETAFontWeight::SemiBold, UTAUITheme::TextSizeTitle, 2.f);
	RainfallSlider = WidgetTree->ConstructWidget<USlider>(USlider::StaticClass(), TEXT("SimRainSlider"));
	RainfallSlider->SetMinValue(RainMinMm);
	RainfallSlider->SetMaxValue(RainMaxMm);
	RainfallSlider->OnValueChanged.AddDynamic(this, &UTASimPanelWidget::HandleRainValue);
	RainfallSlider->OnMouseCaptureEnd.AddDynamic(this, &UTASimPanelWidget::HandleRainEnd);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(RainfallSlider)) { S->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f)); }

	// Building impact legend (water depth).
	AddText(TEXT("SimLegendCaption"), TEXT("BUILDING IMPACT (WATER DEPTH)"), FLinearColor(0.72f, 0.76f, 0.84f, 1.f), ETAFontWeight::SemiBold, UTAUITheme::TextSizeCaption, 2.f);
	{
		UHorizontalBox* Legend = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("SimLegend"));
		const struct { const TCHAR* Label; FLinearColor Colour; } Items[3] = { { TEXT("0.3-0.8 m"), FLinearColor(0.91f, 0.64f, 0.24f, 1.f) }, { TEXT("0.8-1.5 m"), FLinearColor(0.89f, 0.38f, 0.23f, 1.f) }, { TEXT("> 1.5 m"), FLinearColor(0.78f, 0.13f, 0.23f, 1.f) } };
		for (const auto& It : Items)
		{
			UBorder* Sw = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
			Sw->SetBrushColor(It.Colour);
			Sw->SetPadding(FMargin(5.f));
			if (UHorizontalBoxSlot* S = Legend->AddChildToHorizontalBox(Sw)) { S->SetPadding(FMargin(0.f, 0.f, 4.f, 0.f)); S->SetVerticalAlignment(VAlign_Center); }
			UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			T->SetText(FText::FromString(It.Label));
			T->SetColorAndOpacity(FSlateColor(FLinearColor(0.82f, 0.85f, 0.92f, 1.f)));
			T->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::Regular, UTAUITheme::TextSizeCaption));
			if (UHorizontalBoxSlot* S = Legend->AddChildToHorizontalBox(T)) { S->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f)); }
		}
		if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Legend)) { S->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f)); }
	}

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("SimButtons"));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Row))
	{
		S->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
	}
	UTextBlock* PlayLbl = nullptr;
	UTextBlock* SpeedLbl = nullptr;
	AddButton(Row, TEXT("SimPlay"), PlayText, PlayLbl)->OnClicked.AddDynamic(this, &UTASimPanelWidget::HandlePlayPause);
	UTextBlock* RestartLabel = nullptr;
	UTextBlock* CloseLabel = nullptr;
	AddButton(Row, TEXT("SimRestart"), TEXT("Restart"), RestartLabel)->OnClicked.AddDynamic(this, &UTASimPanelWidget::HandleRestart);
	AddButton(Row, TEXT("SimSpeed"), SpeedText.IsEmpty() ? TEXT("Speed") : SpeedText, SpeedLbl)->OnClicked.AddDynamic(this, &UTASimPanelWidget::HandleSpeed);
	PlayLabel = PlayLbl;
	SpeedLabel = SpeedLbl;
	AddButton(Row, TEXT("SimClose"), TEXT("Close"), CloseLabel)->OnClicked.AddDynamic(this, &UTASimPanelWidget::HandleClose);

	KpiBlock = AddText(TEXT("SimKpis"), KpiText, FLinearColor::White, ETAFontWeight::Regular, UTAUITheme::TextSizeBody, 8.f);
	UHorizontalBox* DisseminateRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("SimDisseminateRow"));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(DisseminateRow))
	{
		S->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
	}
	UTextBlock* DisseminateLabel = nullptr;
	UTextBlock* InsightsLabel = nullptr;
	AddButton(DisseminateRow, TEXT("SimInsights"), TEXT("Insights"), InsightsLabel)->OnClicked.AddDynamic(this, &UTASimPanelWidget::HandleInsights);
	UTextBlock* LabelsLbl = nullptr;
	AddButton(DisseminateRow, TEXT("SimLabels"), bLabelsOn ? TEXT("Labels: On") : TEXT("Labels: Off"), LabelsLbl)->OnClicked.AddDynamic(this, &UTASimPanelWidget::HandleLabels);
	LabelsLabel = LabelsLbl;
	AddButton(DisseminateRow, TEXT("SimDecide"), TEXT("Decide"), DisseminateLabel)->OnClicked.AddDynamic(this, &UTASimPanelWidget::HandleDecide);

	FacilityBlock = AddText(TEXT("SimFacilities"), FacilityText, FLinearColor(1.f, 0.55f, 0.55f, 1.f), ETAFontWeight::Regular, UTAUITheme::TextSizeCaption, 0.f);
}

void UTASimPanelWidget::Refresh(const FTASimSnapshot& S, bool bPlaying, float Speed)
{
	ClockText = FormatClock(S);
	KpiText = FormatKpis(S);
	FacilityText = FormatFacilities(S);
	PlayText = bPlaying ? TEXT("Pause") : (S.bFinished ? TEXT("Replay") : TEXT("Play"));
	SpeedText = FString::Printf(TEXT("%.0f min/s"), Speed);
	Progress = S.DurationMin > 0.f ? FMath::Clamp(S.TimeMin / S.DurationMin, 0.f, 1.f) : 0.f;
	bShowTerrainNote = S.bTerrainEstimated;

	if (ClockBlock) { ClockBlock->SetText(FText::FromString(ClockText)); }
	if (KpiBlock) { KpiBlock->SetText(FText::FromString(KpiText)); }
	if (FacilityBlock) { FacilityBlock->SetText(FText::FromString(FacilityText)); }
	if (ClockBar) { ClockBar->SetPercent(Progress); }
	if (TerrainBlock) { TerrainBlock->SetVisibility(bShowTerrainNote ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	if (PlayLabel) { PlayLabel->SetText(FText::FromString(PlayText)); }
	if (SpeedLabel) { SpeedLabel->SetText(FText::FromString(SpeedText)); }
}

void UTASimPanelWidget::HandlePlayPause() { if (OnPlayPause) { OnPlayPause(); } }
void UTASimPanelWidget::HandleRestart() { if (OnRestart) { OnRestart(); } }
void UTASimPanelWidget::HandleSpeed() { if (OnSpeed) { OnSpeed(); } }
void UTASimPanelWidget::HandleClose() { if (OnClose) { OnClose(); } }
void UTASimPanelWidget::SetLabelsOn(bool bOn)
{
	bLabelsOn = bOn;
	if (LabelsLabel) { LabelsLabel->SetText(FText::FromString(bOn ? TEXT("Labels: On") : TEXT("Labels: Off"))); }
}
void UTASimPanelWidget::HandleLabels() { if (OnLabels) { OnLabels(); } }
void UTASimPanelWidget::HandleInsights() { if (OnInsights) { OnInsights(); } }
void UTASimPanelWidget::HandleDecide() { if (OnDecide) { OnDecide(); } }

FString UTASimPanelWidget::RainfallLabel(float TotalMm)
{
	return FString::Printf(TEXT("%.0f mm"), TotalMm);
}

FString UTASimPanelWidget::MultiplierLabel(float Multiplier)
{
	return FString::Printf(TEXT("×%.2f"), Multiplier);
}

void UTASimPanelWidget::SetRainfall(float TotalMm, float Multiplier, float MinMm, float MaxMm)
{
	RainfallText = RainfallLabel(TotalMm);
	MultiplierText = MultiplierLabel(Multiplier);
	RainMinMm = MinMm;
	RainMaxMm = MaxMm;
	RainfallSliderMm = TotalMm;
	bProgrammatic = true;
	if (RainfallSlider) { RainfallSlider->SetMinValue(MinMm); RainfallSlider->SetMaxValue(MaxMm); RainfallSlider->SetValue(TotalMm); }
	bProgrammatic = false;
	if (RainfallBlock) { RainfallBlock->SetText(FText::FromString(RainfallText + TEXT("   ") + MultiplierText)); }
}

void UTASimPanelWidget::SetScrub(float TimeMin, float DurationMin)
{
	ScrubFraction = DurationMin > 0.f ? FMath::Clamp(TimeMin / DurationMin, 0.f, 1.f) : 0.f;
	bProgrammatic = true;
	if (ScrubSlider) { ScrubSlider->SetValue(ScrubFraction); }
	bProgrammatic = false;
}

void UTASimPanelWidget::UserMovedRainfall(float Mm)
{
	RainfallSliderMm = FMath::Clamp(Mm, RainMinMm, RainMaxMm);
	RainfallText = RainfallLabel(RainfallSliderMm); // the multiplier chip waits for the re-run
	if (OnRainfallMoved) { OnRainfallMoved(RainfallSliderMm); }
	if (RainfallBlock) { RainfallBlock->SetText(FText::FromString(RainfallText + TEXT("   ") + MultiplierText)); }
}

void UTASimPanelWidget::UserReleasedRainfall()
{
	if (OnRainfallReleased) { OnRainfallReleased(RainfallSliderMm); }
}

void UTASimPanelWidget::UserMovedScrubber(float Fraction)
{
	ScrubFraction = FMath::Clamp(Fraction, 0.f, 1.f);
	if (OnScrubbed) { OnScrubbed(ScrubFraction); }
}

void UTASimPanelWidget::HandleRainValue(float Value) { if (!bProgrammatic) { UserMovedRainfall(Value); } }
void UTASimPanelWidget::HandleRainEnd() { UserReleasedRainfall(); }
void UTASimPanelWidget::HandleScrubValue(float Value) { if (!bProgrammatic) { UserMovedScrubber(Value); } }
