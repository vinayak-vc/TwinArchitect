#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Twin/TAUseCaseFlow.h"
#include "TAStepCardWidget.generated.h"

class UVerticalBox;
class UTextBlock;
class UEditableTextBox;

struct TWINARCHITECT_API FTAStepSensorRow
{
	FString Name;
	/** "12.4 cm", or "–" when the sensor is off. */
	FString ValueText;
	bool bOn = false;
	FLinearColor Colour = FLinearColor::White;
};

struct TWINARCHITECT_API FTAStepWatchOption
{
	FString Label;
	bool bSelectable = true;
	bool bSelected = false;
};

/** Everything the card shows, so the widget is pure rendering and the content is testable. */
struct TWINARCHITECT_API FTAStepCardModel
{
	ETAFlowStep Step = ETAFlowStep::Build;
	FString Title;
	FString Text;
	FString CtaLabel;
	bool bCtaEnabled = true;
	FString CtaTooltip;
	// View sensors step.
	TArray<FTAStepSensorRow> Sensors;
	FString CounterText;
	FString Hint;
	// Configure step.
	FString ObjectiveText;
	TArray<FTAStepWatchOption> WatchOptions;
	FString ThresholdText;
	/** The current trigger, used to pre-fill the inline editor. */
	float ThresholdCm = FTAWatchMeter::DefaultThresholdCm;
	float WindowMin = FTAWatchMeter::DefaultWindowMin;
	FString OnTriggerText;
	float MeterFraction = 0.f;
	FString ProgressText;
	FString StatusText;
	ETAWatchState WatchState = ETAWatchState::Disarmed;
	/** A Use Case Designer is registered: the Configure card shows a link to it instead of the "not built yet" note. */
	bool bDesignerLink = false;
};

/**
 * The use-case step card (BT-71, BT-73): floats at the top right with the step title, a minimise (-) and close (x) button, the step text,
 * a body (sensor toggles with live values, or the Configure form with the live trigger meter) and the call-to-action. Pure rendering of
 * a model; UTAUseCaseService feeds it and handles the callbacks. All sensor values are simulated and the card says so.
 */
UCLASS()
class TWINARCHITECT_API UTAStepCardWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	static constexpr float CardWidth = 340.f;

	void SetModel(const FTAStepCardModel& InModel);
	void SetMinimised(bool bMin);
	bool IsMinimised() const { return bMinimised; }
	void ShowCard();
	void HideCard();
	bool IsShowing() const { return bShowing; }

	TFunction<void(int32)> OnToggleSensor;
	TFunction<void(int32)> OnWatchChosen;
	TFunction<void()> OnCta;
	TFunction<void()> OnClose;
	TFunction<void()> OnOpenDesigner;
	/** Apply from the inline threshold editor: returns an error text to show (empty = accepted). */
	TFunction<FString(float /*Threshold cm*/, float /*Window min*/)> OnApplyThreshold;

	// What is on screen, for tests.
	FString GetTitleShown() const { return TitleShown; }
	int32 GetSensorRowsShown() const { return SensorRowsShown; }
	FString GetCounterShown() const { return CounterShown; }
	bool IsCtaEnabledShown() const { return bCtaEnabledShown; }
	FString GetCtaLabelShown() const { return CtaShown; }
	FString GetStatusShown() const { return StatusShown; }
	FString GetEditorErrorShown() const { return EditorError; }
	int32 GetWatchOptionsShown() const { return WatchShown; }
	bool IsDesignerLinkShown() const { return bDesignerLinkShown; }

	/** Tests and the inline editor: parse two numbers and apply them; the error (or empty) is shown under the editor. */
	FString ApplyEditorValues(const FString& ThresholdText, const FString& WindowText);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();
	void Rebuild();
	UTextBlock* MakeText(const FString& Text, int32 Size, const FLinearColor& Colour, bool bBold = false);

	FTAStepCardModel Model;
	bool bShowing = false;
	bool bMinimised = false;
	bool bEditing = false;
	bool bDesignerLinkShown = false;
	FString TitleShown, CounterShown, CtaShown, StatusShown, EditorError;
	int32 SensorRowsShown = 0;
	int32 WatchShown = 0;
	bool bCtaEnabledShown = false;
	FString PendingThreshold;
	FString PendingWindow;

	UPROPERTY(Transient) TObjectPtr<UVerticalBox> Body;
	UPROPERTY(Transient) TObjectPtr<UEditableTextBox> ThresholdBox;
	UPROPERTY(Transient) TObjectPtr<UEditableTextBox> WindowBox;
};
