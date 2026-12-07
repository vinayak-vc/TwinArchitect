#pragma once

#include "CoreMinimal.h"
#include "AI/TAImageAttachment.h"
#include "UI/TAWidgetBase.h"
#include "Core/TAProjectTypes.h"
#include "TAPanelAiBuilder.generated.h"

class UHorizontalBox;
class UButton;
class UEditableTextBox;
class UMultiLineEditableTextBox;
class UTextBlock;
class UUniformGridPanel;
class UVerticalBox;
class UTAStatusPillWidget;

/** BT-121: what the AI Builder builds. Tower = the 12-form building; Model = any 3D model or a small scene placed at the site pin. */
UENUM(BlueprintType)
enum class ETAAiBuildMode : uint8
{
	Tower,
	Model
};

/**
 * AI Builder accordion section: status pill, prompt, image/plan buttons,
 * 12-form grid, Build/Cancel button, result chip, and floor field.
 */
UCLASS()
class TWINARCHITECT_API UTAPanelAiBuilder : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|AIBuilder")
	void SelectForm(ETABuildingForm Form);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|AIBuilder")
	ETABuildingForm GetSelectedForm() const { return SelectedForm; }

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|AIBuilder")
	static FString FormatResultChip(ETABuildingForm Form, int32 Floors, float HeightM);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|AIBuilder")
	static FString ClampPromptText(const FString& InText);

	/** BT-121: Tower (default) or Model. Model hides the tower form grid and builds models / scenes (FTAAiModelRunner). */
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|AIBuilder")
	void SetBuildMode(ETAAiBuildMode Mode);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|AIBuilder")
	ETAAiBuildMode GetBuildMode() const { return BuildMode; }

	UButton* GetModeButton(ETAAiBuildMode Mode) const { return Mode == ETAAiBuildMode::Tower ? ModeTowerButton : ModeModelButton; }
	bool IsBuilding() const { return bIsBuilding; }

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|AIBuilder")
	void SetBuildResult(ETABuildingForm Form, int32 Floors, float HeightM);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|AIBuilder")
	void ClearBuildResult();

protected:
	virtual void NativeOnInitialized() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void BuildWidgetTree();

	UFUNCTION()
	void OnPromptChanged(const FText& NewText);
	UFUNCTION()
	void OnBuildClicked();

	UFUNCTION()
	void OnModeTowerClicked();
	UFUNCTION()
	void OnModeModelClicked();
	/** Model mode: runs FTAAiModelRunner for the prompt at the build site and reports with a toast. */
	void StartModelBuild();
	void ApplyBuildMode();

	UFUNCTION()
	void OnPickSiteClicked();
	UFUNCTION()
	void OnClearClicked();

	UFUNCTION()
	void OnBuildingImageClicked();

	UFUNCTION()
	void OnPlan2DClicked();

	UFUNCTION()
	void OnFormTileClicked();

	UFUNCTION()
	void OnView2DPlanClicked();

	UFUNCTION()
	void OnClearAttachmentClicked();

	UFUNCTION()
	void OnFloorInputCommitted(const FText& Text, ETextCommit::Type CommitMethod);

	FDelegateHandle FloorSelectedHandle;
public:
	UEditableTextBox* GetFloorInput() const { return FloorInput; }
	UTextBlock* GetFloorLabelText() const { return FloorLabelText; }
	void HandleFloorSelected(int32 TowerIndex, int32 FloorNumber);
private:

	UPROPERTY(Transient)
	TObjectPtr<UHorizontalBox> AttachChipRow;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> AttachChipText;

	TArray<TObjectPtr<UButton>> FormTileButtons;
	TArray<FTAAttachment> PendingAttachments;
	void AttachImageFromPath(const FString& FilePath, ETAAttachmentKind Kind);

	ETABuildingForm SelectedForm = ETABuildingForm::Auto;
	bool bIsBuilding = false;
	ETAAiBuildMode BuildMode = ETAAiBuildMode::Tower;
	/** Bumped on every Model run and on cancel, so a late reply from a cancelled run cannot touch the panel. */
	int32 ModelRunId = 0;

	UPROPERTY()
	TObjectPtr<UButton> ModeTowerButton;

	UPROPERTY()
	TObjectPtr<UButton> ModeModelButton;

	UPROPERTY()
	TObjectPtr<UTextBlock> FormHeaderText;

	UPROPERTY()
	TObjectPtr<UTAStatusPillWidget> StatusPill;

	UPROPERTY()
	TObjectPtr<UMultiLineEditableTextBox> PromptInput;

	UPROPERTY()
	TObjectPtr<UTextBlock> PromptCounterText;

	UPROPERTY()
	TObjectPtr<UUniformGridPanel> FormGrid;

	UPROPERTY()
	TObjectPtr<UButton> PickSiteButton;

	UPROPERTY()
	TObjectPtr<UButton> BuildButton;

	UPROPERTY()
	TObjectPtr<UTextBlock> BuildButtonText;

	UPROPERTY()
	TObjectPtr<UVerticalBox> ResultSection;

	UPROPERTY()
	TObjectPtr<UTextBlock> ResultChipText;

	UPROPERTY()
	TObjectPtr<UEditableTextBox> FloorInput;

	UPROPERTY()
	TObjectPtr<UTextBlock> FloorLabelText;
	FDelegateHandle SettingsChangedHandle;
	void RefreshStatusPill();
};
