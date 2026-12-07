#pragma once

#include "CoreMinimal.h"
#include "Geo/TAGeoSubsystem.h"
#include "UI/TAWidgetBase.h"
#include "TAPanelLayers.generated.h"

class UButton;
class UCheckBox;
class UHorizontalBox;
class UVerticalBox;
class UTAPanelLayers;

UCLASS()
class TWINARCHITECT_API UTALayerToggleHandler : public UObject
{
	GENERATED_BODY()

public:
	ETALayer Layer = ETALayer::Satellite;
	TWeakObjectPtr<UTAPanelLayers> Owner;

	UFUNCTION()
	void HandleCheckChanged(bool bIsChecked);
};

UCLASS()
class TWINARCHITECT_API UTARoadSwatchHandler : public UObject
{
	GENERATED_BODY()

public:
	FLinearColor Color = FLinearColor::White;
	TWeakObjectPtr<UTAPanelLayers> Owner;

	UFUNCTION()
	void HandleClicked();
};

/**
 * Layers accordion section: 7 layer toggles, 5 road colour swatches + reset, GeoJSON upload button (BT-47) and the
 * "Uploaded roads" toggle row that appears under Road network once a roads file is part of the project.
 */
UCLASS()
class TWINARCHITECT_API UTAPanelLayers : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	void SetLayerVisibleFromUI(ETALayer Layer, bool bVisible);
	void SetRoadColorFromUI(const FLinearColor& Color);
	UCheckBox* GetLayerCheckBox(ETALayer Layer) const { return LayerCheckBoxes.FindRef(Layer); }
	const TArray<TObjectPtr<UButton>>& GetSwatchButtons() const { return SwatchButtons; }
	UButton* GetResetRoadColorButton() const { return ResetRoadColorButton; }
	UButton* GetUploadRoadsButton() const { return UploadRoadsButton; }
	/** BT-47: the "Uploaded roads" toggle row; collapsed until the project has an uploaded roads file. */
	UHorizontalBox* GetUploadedRoadsRow() const { return UploadedRoadsRow; }
	bool IsUploadedRoadsRowVisible() const;
	/** BT-47: imports the roads GeoJSON at Path through UTAGeoSubsystem (the Upload button picks the file, then calls this). */
	void ImportRoadsFromPath(const FString& Path);

	UFUNCTION()
	void OnResetRoadColorClicked();

	UFUNCTION()
	void OnUploadRoadsClicked();

	/** BT-48: sets every toggle from saved layer state (no events fire). Called on construct, New and Load. */
	void SyncFromState(const FTALayerState& State);
	void SyncFromProject();
	/** BT-48: the swatch matching the saved road colour, or INDEX_NONE. */
	int32 GetSelectedSwatchIndex() const { return SelectedSwatch; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void BuildTree();
	void UpdateUploadedRoadsRow(const FString& UploadedRoadsPath);
	void HandleProjectChanged(ETAChangeKind Kind);
	FDelegateHandle ProjectChangedHandle;
	int32 SelectedSwatch = INDEX_NONE;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> RootBox;

	UPROPERTY(Transient)
	TMap<ETALayer, TObjectPtr<UCheckBox>> LayerCheckBoxes;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTALayerToggleHandler>> ToggleHandlers;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTARoadSwatchHandler>> SwatchHandlers;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> SwatchButtons;

	UPROPERTY(Transient)
	TObjectPtr<UButton> ResetRoadColorButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> UploadRoadsButton;

	UPROPERTY(Transient)
	TObjectPtr<UHorizontalBox> UploadedRoadsRow;
};
