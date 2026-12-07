#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Core/TAProjectTypes.h"
#include "Geo/TAGeoSubsystem.h"
#include "TAAttributionFooterWidget.generated.h"

class UBorder;
class UTextBlock;
class UButton;

/**
 * Dynamic attribution footer widget (built in C++ via WidgetTree).
 * Shows active data sources (>=11 px), "Sources ⓘ" button, and right-aligned "Powered by Esri".
 */
UCLASS()
class TWINARCHITECT_API UTAAttributionFooterWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|UI")
	void RefreshAttribution(const FTALayerState& Layers);

	const FString& GetDisplayedSourcesText() const { return CachedSourcesText; }

	UFUNCTION()
	void OnSourcesClicked();

	UFUNCTION()
	void OnSourcesCloseClicked();

	UBorder* GetSourcesPopup() const { return SourcesPopup; }
	FString GetSourcesPopupText() const;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void HandleLayersChanged(ETALayer Layer, bool bVisible);
	void HandleSettingsChanged();
	FDelegateHandle LayersChangedHandle;
	FDelegateHandle SettingsChangedHandle;
	TWeakObjectPtr<class UTASettingsSubsystem> BoundSettings;
	/** The layer state the text was last built from (so a settings change can rebuild it). */
	FTALayerState LastLayers;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SourcesText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EsriText;

	UPROPERTY(Transient)
	TObjectPtr<UButton> SourcesButton;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> SourcesPopup;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SourcesPopupText;

	FString CachedSourcesText;
};
