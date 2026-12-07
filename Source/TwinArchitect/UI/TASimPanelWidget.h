#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Twin/TASimDriver.h"
#include "TASimPanelWidget.generated.h"

class UBorder;
class UButton;
class UProgressBar;
class USlider;
class UTextBlock;

/**
 * G3 Simulate panel (BT-80): play / pause / restart / speed for the flood simulation, the storm clock, and the live numbers
 * (rain, depth, wet area, buildings by class, closed roads, reroutes, flooded facilities). Always carries the label
 * "SIMULATION - not an official alert" and says when the terrain is an estimate. Event-driven: UTATwinSimService calls Refresh.
 */
UCLASS()
class TWINARCHITECT_API UTASimPanelWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	static constexpr float PanelWidth = 340.f;
	static const TCHAR* SimulationLabel() { return TEXT("SIMULATION - not an official alert"); }
	static const TCHAR* EstimatedTerrainNote() { return TEXT("Terrain is an estimate until the map's elevation has loaded."); }

	/** Speeds the speed button cycles through (storm minutes per real second). */
	static TArray<float> SpeedSteps() { return { 3.f, 6.f, 12.f, 30.f }; }
	/** The next speed after Current in SpeedSteps (wraps; an unknown value goes to the first). */
	static float NextSpeed(float Current);

	/** "t + 45 min of 180" */
	static FString FormatClock(const FTASimSnapshot& S);
	/** The KPI block, one line per number. */
	static FString FormatKpis(const FTASimSnapshot& S);
	/** Names of flooded facilities, "none" when empty. */
	static FString FormatFacilities(const FTASimSnapshot& S);

	void Refresh(const FTASimSnapshot& S, bool bPlaying, float Speed);

	// ---- Rainfall slider and timeline scrubber (BT-80) ----
	/** "66 mm" */
	static FString RainfallLabel(float TotalMm);
	/** "×1.00" */
	static FString MultiplierLabel(float Multiplier);
	static const TCHAR* IntroText() { return TEXT("Cloudburst over West Bay. Water rises over the real surface; flooded buildings turn amber to red with live depth labels, the closed roads show and traffic reroutes."); }
	/** Shows the rainfall total and its multiplier (does not re-run anything). */
	void SetRainfall(float TotalMm, float Multiplier, float MinMm, float MaxMm);
	/** Moves the scrubber to a storm time (does not seek). */
	void SetScrub(float TimeMin, float DurationMin);
	FString GetRainfallText() const { return RainfallText; }
	FString GetMultiplierText() const { return MultiplierText; }
	float GetScrubFraction() const { return ScrubFraction; }
	float GetRainfallSliderMm() const { return RainfallSliderMm; }
	/** What the user does with the sliders (called by the slider events; public so tests can drive them). */
	void UserMovedRainfall(float Mm);
	void UserReleasedRainfall();
	void UserMovedScrubber(float Fraction);
	TFunction<void(float /*TotalMm*/)> OnRainfallMoved;
	TFunction<void(float /*TotalMm*/)> OnRainfallReleased;
	TFunction<void(float /*Fraction 0..1*/)> OnScrubbed;

	TFunction<void()> OnPlayPause;
	TFunction<void()> OnRestart;
	TFunction<void()> OnSpeed;
	TFunction<void()> OnClose;
	TFunction<void()> OnDecide;
	TFunction<void()> OnInsights;
	TFunction<void()> OnLabels;
	/** Updates the Labels button text ("Labels: On" / "Labels: Off"). */
	void SetLabelsOn(bool bOn);
	bool GetLabelsOn() const { return bLabelsOn; }

	FString GetClockText() const;
	FString GetKpiText() const;
	FString GetPlayLabel() const;
	float GetProgress() const { return Progress; }
	bool IsTerrainNoteVisible() const { return bShowTerrainNote; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();
	UFUNCTION() void HandlePlayPause();
	UFUNCTION() void HandleRestart();
	UFUNCTION() void HandleSpeed();
	UFUNCTION() void HandleClose();
	UFUNCTION() void HandleDecide();
	UFUNCTION() void HandleInsights();
	UFUNCTION() void HandleLabels();
	UFUNCTION() void HandleRainValue(float Value);
	UFUNCTION() void HandleRainEnd();
	UFUNCTION() void HandleScrubValue(float Value);
	UButton* AddButton(class UHorizontalBox* Row, const TCHAR* Name, const FString& Label, UTextBlock*& OutLabel);

	float Progress = 0.f;
	bool bShowTerrainNote = true;
	FString ClockText;
	FString KpiText;
	FString FacilityText;
	FString PlayText = TEXT("Play");
	FString SpeedText;

	UPROPERTY(Transient) TObjectPtr<UTextBlock> ClockBlock;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> KpiBlock;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> FacilityBlock;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TerrainBlock;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PlayLabel;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SpeedLabel;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> LabelsLabel;
	bool bLabelsOn = false;
	FString RainfallText = TEXT("– mm");
	FString MultiplierText = TEXT("×1.00");
	float ScrubFraction = 0.f;
	float RainfallSliderMm = 0.f;
	float RainMinMm = 25.f;
	float RainMaxMm = 300.f;
	bool bProgrammatic = false;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> RainfallBlock;
	UPROPERTY(Transient) TObjectPtr<USlider> RainfallSlider;
	UPROPERTY(Transient) TObjectPtr<USlider> ScrubSlider;
	UPROPERTY(Transient) TObjectPtr<UProgressBar> ClockBar;
};
