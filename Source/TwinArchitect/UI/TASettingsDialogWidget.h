#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Core/TASettingsSubsystem.h"
#include "Core/TASecretStore.h"
#include "TASettingsDialogWidget.generated.h"

class UButton;
class UComboBoxString;
class UEditableTextBox;
class UHorizontalBox;
class UTextBlock;
class UVerticalBox;
class UWidgetSwitcher;

UENUM(BlueprintType)
enum class ETASettingsTab : uint8
{
	AI,
	Map,
	Graphics,
	About
};

/** The widgets that make up one secret field: input, show/hide, Clear and its inline confirmation. */
USTRUCT()
struct FTASecretField
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> Box;

	UPROPERTY(Transient)
	TObjectPtr<UButton> EyeButton;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EyeText;

	UPROPERTY(Transient)
	TObjectPtr<UButton> ClearButton;

	UPROPERTY(Transient)
	TObjectPtr<UHorizontalBox> ConfirmRow;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ConfirmText;
};

/**
 * Modal settings dialog (AI, Map, Graphics, About).
 * Reads/writes non-secret settings via UTASettingsSubsystem and secrets via UTASecretStore.
 *
 * BT-58: the AI tab starts with an "AI provider" dropdown (Claude API / OpenAI API / MailSocket (agent) / None).
 * Only the selected provider's labelled fields are shown, with Test connection, and one status line under them.
 */
UCLASS()
class TWINARCHITECT_API UTASettingsDialogWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	/** Secrets are saved first, then the settings, so everything listening to OnSettingsChanged sees the new keys. Empty key = leave as is. */
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Settings")
	void SaveChanges(
		const FTASettingsData& NewSettings,
		const FString& NewClaudeKey,
		const FString& NewOpenAiKey,
		const FString& NewMailSocketToken,
		const FString& NewArcGisKey);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Settings")
	void ClearSecret(ETASecretId Id);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Settings")
	FString GetMaskedSecret(ETASecretId Id) const;

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Settings")
	bool ShouldWarnDefaultMailSocketToken() const;

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Settings")
	static void ApplyGraphicsPreset(const FString& PresetName);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Settings")
	void SetActiveTab(ETASettingsTab Tab);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Settings")
	void RefreshFromSubsystems();

	// ---- BT-58 ----

	/** Picks a provider in the dropdown and shows only that provider's fields. */
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Settings")
	void SelectProvider(ETAAiProvider Provider);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Settings")
	ETAAiProvider GetSelectedProvider() const;

	/** True when that provider's field group is on screen (None has a short note instead of fields). */
	bool IsProviderGroupVisible(ETAAiProvider Provider) const;

	/** Recomputes the status line from the dropdown, the typed keys and the stored keys (runs automatically on every edit). */
	void RefreshStatusLine();
	/** The single status line under the provider block ("Claude API ready · model" or what is missing). */
	FString GetStatusLineText() const;
	FString GetProviderHelpText() const;
	FString GetTestResultText() const;

	// ---- 3D city layer (Map tab) ----
	/** Picks a kind in the dropdown and shows only the fields it needs (a URL for the URL kinds, the key for every kind but None). */
	void SelectCityLayerKind(ETACityLayerKind Kind);
	ETACityLayerKind GetSelectedCityLayerKind() const;
	bool IsCityGroupVisible() const;
	bool IsCityUrlVisible() const;
	FString GetCityHelpText() const;
	UEditableTextBox* GetCityUrlBox() const { return CityUrlBox; }

	/** The settings as currently shown in the dialog (saved settings + whatever is selected or typed). Secrets are not part of it. */
	FTASettingsData CollectDraftSettings() const;
	/** False with a user-facing message when the draft cannot be saved (for example a MailSocket URL that is not https or local). */
	bool ValidateDraft(FString& OutError) const;

	/** Show / hide a key's text (password dots). */
	void SetKeyRevealed(ETASecretId Id, bool bRevealed);
	bool IsKeyRevealed(ETASecretId Id) const;

	/** "Clear" asks first: RequestClearSecret shows "Remove the saved ...?", ConfirmClearSecret deletes, CancelClearSecret keeps. */
	void RequestClearSecret(ETASecretId Id);
	void ConfirmClearSecret();
	void CancelClearSecret();
	bool IsClearConfirmVisible(ETASecretId Id) const;

	/** Test connection for the selected provider (uses the typed key, else the stored one). */
	void RunConnectionTest();

	/** The text boxes, so tests and Blueprint can type into them. Null before the tree is built. */
	UEditableTextBox* GetSecretBox(ETASecretId Id) const;
	UEditableTextBox* GetOpenAiModelBox() const { return OpenAiModelBox; }
	UEditableTextBox* GetMailSocketWsBox() const { return MailSocketWsBox; }

	/** BT-63: every input (text box / combo) and its visible label. */
	const TMap<TObjectPtr<UWidget>, TObjectPtr<UTextBlock>>& GetFieldLabels() const { return FieldLabels; }
	UTextBlock* GetFieldLabel(const UWidget* Field) const;
	/** BT-63: the fixed card size (560x640); zero before the tree is built. */
	FVector2D GetCardSize() const;

protected:
	virtual void NativeOnInitialized() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildWidgetTree();
	void ApplyProviderUi();
	void ApplyCityUi();
	/** Masked hints, Clear buttons, the default-token warning and the status line: everything that depends on which secrets are stored. */
	void RefreshSecretStates();
	void ShowTestResult(const FString& Message, bool bOk);
	void HighlightActiveTab(ETASettingsTab Tab);
	/** Typed text, else the stored secret (never shown, only used for the test request). */
	FString GetKeyForTest(ETASecretId Id) const;
	bool HasKey(ETASecretId Id) const;
	static FString SecretDisplayName(ETASecretId Id);

	UFUNCTION()
	void OnTabAIClicked();
	UFUNCTION()
	void OnTabMapClicked();
	UFUNCTION()
	void OnTabGraphicsClicked();
	/** BT-141: the Appearance choice applies at once (open panels update when reopened). */
	UFUNCTION()
	void OnThemeOptionChanged(FString SelectedItem, ESelectInfo::Type SelectionType);
	/** BT-141: shows the guided tour again. */
	UFUNCTION()
	void OnShowTourClicked();
	UFUNCTION()
	void OnTabAboutClicked();
	UFUNCTION()
	void OnProviderSelectionChanged(FString SelectedItem, ESelectInfo::Type SelectionType);
	UFUNCTION()
	void OnDraftTextChanged(const FText& Text);
	UFUNCTION()
	void OnTestClicked();
	UFUNCTION()
	void OnEyeClaudeClicked();
	UFUNCTION()
	void OnEyeOpenAiClicked();
	UFUNCTION()
	void OnEyeMailSocketClicked();
	UFUNCTION()
	void OnEyeArcGisClicked();
	UFUNCTION()
	void OnClearClaudeClicked();
	UFUNCTION()
	void OnClearOpenAiClicked();
	UFUNCTION()
	void OnClearMailSocketClicked();
	UFUNCTION()
	void OnClearArcGisClicked();
	UFUNCTION()
	void OnEyeCityClicked();
	UFUNCTION()
	void OnClearCityClicked();
	UFUNCTION()
	void OnCityKindChanged(FString SelectedItem, ESelectInfo::Type SelectionType);
	UFUNCTION()
	void OnClearConfirmedClicked();
	UFUNCTION()
	void OnClearKeptClicked();
	UFUNCTION()
	void OnSaveClicked();
	UFUNCTION()
	void OnCancelClicked();

	UPROPERTY()
	TObjectPtr<UWidgetSwitcher> TabSwitcher;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> TabButtons;

	UPROPERTY(Transient)
	TObjectPtr<UComboBoxString> ProviderCombo;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> ClaudeGroup;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> OpenAiGroup;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> MailSocketGroup;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> NoneGroup;

	UPROPERTY(Transient)
	TMap<ETASecretId, FTASecretField> SecretFields;

	UPROPERTY()
	TObjectPtr<UComboBoxString> ClaudeModelCombo;

	UPROPERTY()
	TObjectPtr<UComboBoxString> ClaudeEffortCombo;

	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> OpenAiModelBox;

	UPROPERTY()
	TObjectPtr<UEditableTextBox> MailSocketWsBox;

	UPROPERTY()
	TObjectPtr<UEditableTextBox> MailSocketAppBox;

	UPROPERTY()
	TObjectPtr<UTextBlock> DefaultTokenWarningText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ProviderHelpText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StatusLineText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TestResultText;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> TestButtons;

	UPROPERTY()
	TObjectPtr<UComboBoxString> GraphicsPresetCombo;

	UPROPERTY()
	TObjectPtr<UComboBoxString> ThemeCombo;

public:
	/** BT-141 (tests): the Appearance dropdown and what it shows now. */
	UComboBoxString* GetThemeCombo() const { return ThemeCombo; }
private:

	UPROPERTY(Transient)
	TObjectPtr<UComboBoxString> CityKindCombo;

	/** Where the building highlight takes its shape from: the Esri mesh or the OpenStreetMap footprints. */
	UPROPERTY()
	TObjectPtr<UComboBoxString> HighlightSourceCombo;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> CityGroup;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> CityUrlGroup;

	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> CityUrlBox;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CityHelpText;

	UPROPERTY(Transient)
	TObjectPtr<class USizeBox> CardSizeBox;

	UPROPERTY(Transient)
	TMap<TObjectPtr<UWidget>, TObjectPtr<UTextBlock>> FieldLabels;

	/** The key whose "Remove?" row is open, if any. */
	TOptional<ETASecretId> PendingClear;
	bool bTestRunning = false;
	/** Bumped on every test and on close, so a late reply for an old test is ignored. */
	uint32 TestGeneration = 0;
};
