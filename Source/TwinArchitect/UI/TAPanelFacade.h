#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "UI/TAPanelEnvironment.h" // FTAEnvTile + TAEnvUI::StyleTile (shared tile look)
#include "Core/TAProjectTypes.h"
#include "TAPanelFacade.generated.h"

class UButton;
class USlider;
class UTextBlock;
class UUniformGridPanel;
class UTABuildingService;

/**
 * "Facade / material" accordion section (BT-39 / card 33, VIDEO_SPEC 01:10-01:50).
 * - 10 preset tiles (2 columns, swatch + name). A click applies the preset at once and saves it.
 * - "Opacity" slider 0-100 % with a value label; the material follows the drag, throttled to 30 Hz.
 * - "Explode floors"/"Collapse floors" and "Hide surroundings"/"Show surroundings" buttons.
 * - The hint is always visible. Without an AI structure every control is disabled.
 * Event-driven from UTABuildingService::OnBuildingViewChanged (build, clear, load, explode, facade, opacity).
 */
UCLASS()
class TWINARCHITECT_API UTAPanelFacade : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	static constexpr float OpacityApplyIntervalSec = 1.f / 30.f;

	/** VIDEO_SPEC 01:10-01:50 hint text. */
	static const TCHAR* HintText;
	/** "Blue glass" ... "Charcoal panel". */
	static FString GetPresetLabel(ETAFacadePreset Preset);
	/** 0.456 -> "46%". */
	static FString FormatPercent(float Value01);
	/** True if a drag update may go to the material now (30 Hz throttle). */
	static bool ShouldApplyNow(double LastApplySec, double NowSec) { return NowSec - LastApplySec >= OpacityApplyIntervalSec; }

	// State read back by tests
	bool GetSelectedPreset(ETAFacadePreset& OutPreset) const;
	float GetSliderValue() const;
	FString GetOpacityLabel() const;
	FString GetExplodeLabel() const;
	FString GetSurroundingsLabel() const;
	FString GetHint() const;
	bool AreControlsEnabled() const { return bControlsEnabled; }
	int32 GetPresetTileCount() const { return PresetTiles.Num(); }
	FLinearColor GetSwatchColor(ETAFacadePreset Preset) const;

	/** UI actions (also used by tests). */
	void ClickPreset(ETAFacadePreset Preset);
	/** One slider change. Applied now or deferred by the 30 Hz throttle; the label updates at once. */
	void DragOpacityTo(float Value01);
	/** Applies a deferred drag value (timer, mouse release, tests). */
	void FlushPendingOpacity();
	void ClickExplode();
	void ClickSurroundings();

protected:
	/** Builds the tree even without a player context (NativeOnInitialized is skipped then, e.g. tests / editor). */
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void BuildWidgetTree();
	void BindService();
	void Refresh();
	UTABuildingService* GetBuildingService() const;
	UButton* MakeActionButton(const TCHAR* Name, TObjectPtr<UTextBlock>& OutLabel);

	UFUNCTION() void OnBlueGlassClicked();
	UFUNCTION() void OnSilverGlassClicked();
	UFUNCTION() void OnGreenGlassClicked();
	UFUNCTION() void OnBronzeGlassClicked();
	UFUNCTION() void OnSmokeGlassClicked();
	UFUNCTION() void OnWhiteConcreteClicked();
	UFUNCTION() void OnGreyStoneClicked();
	UFUNCTION() void OnChampagneMetalClicked();
	UFUNCTION() void OnTerracottaClicked();
	UFUNCTION() void OnCharcoalPanelClicked();
	UFUNCTION() void OnOpacityChanged(float Value);
	UFUNCTION() void OnOpacityCaptureEnd();
	UFUNCTION() void OnExplodeClicked();
	UFUNCTION() void OnSurroundingsClicked();

	UPROPERTY() TArray<FTAEnvTile> PresetTiles; // indexed by ETAFacadePreset
	UPROPERTY() TObjectPtr<UUniformGridPanel> PresetGrid;
	UPROPERTY() TObjectPtr<USlider> OpacitySlider;
	UPROPERTY() TObjectPtr<UTextBlock> OpacityLabel;
	UPROPERTY() TObjectPtr<UButton> ExplodeButton;
	UPROPERTY() TObjectPtr<UTextBlock> ExplodeLabel;
	UPROPERTY() TObjectPtr<UButton> SurroundingsButton;
	UPROPERTY() TObjectPtr<UTextBlock> SurroundingsLabel;
	UPROPERTY() TObjectPtr<UTextBlock> HintLabel;

	bool bControlsEnabled = false;
	bool bHasSelection = false;
	ETAFacadePreset SelectedPreset = ETAFacadePreset::SilverGlass;
	bool bUpdatingUI = false;

	bool bOpacityPending = false;
	float PendingOpacity = 1.f;
	double LastOpacityApplySec = -1.0;
	FTimerHandle OpacityFlushTimer;

	FDelegateHandle ViewHandle;
	TWeakObjectPtr<UTABuildingService> BoundService;
};
