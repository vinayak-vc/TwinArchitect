#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Core/TAProjectTypes.h"
#include "TAHudWidget.generated.h"

class UCanvasPanel;
class UButton;
class UTextBlock;
class UVerticalBox;
class UTAAccordionWidget;
class UTAAttributionFooterWidget;
class UTASettingsDialogWidget;
class UTAPanelLocation;
class UTAPanelAiBuilder;
class UTAPanelComponents;
class UTAColorPickerWidget;
class UTAPanelTimeOfDay;
class UTAPanelWeather;
class UTAPanelLayers;
class UTAPanelModels; // BT-52
class UTAPanelFacade;
class UTAFloorPlanPopupWidget;
class UTAConfirmDialogWidget;
class UTAConsoleWidget;
class UTAChatPanelWidget;
class UTADashboardPanelWidget;
class UTAGuideBar;

/**
 * Root HUD widget: top bar, left accordion, 5 map nav buttons,
 * corner theme/chat buttons, and footer slot. Built in C++ via WidgetTree.
 */
UCLASS()
class TWINARCHITECT_API UTAHudWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|HUD")
	void OnSaveClicked();

	/** "← Console": asks about unsaved changes, then shows the full-screen Console (BT-49). */
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|HUD")
	void OnConsoleClicked();

	UTAConsoleWidget* GetConsole() const { return ConsoleWidget; }
	/** BT-132: the bottom guide bar (a child of the HUD canvas, below the toasts). */
	UTAGuideBar* GetGuideBar() const { return GuideBar; }

	/** Bottom-right chat button: opens/closes the assistant panel (BT-51). */
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|HUD")
	void OnChatClicked();

	UTAChatPanelWidget* GetChatPanel() const { return ChatPanel; }

	/** Top-right "Dashboard" button (BT-50): slides the project metrics panel in / out. Opening it closes the chat panel. */
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|HUD")
	void OnDashboardClicked();

	UTADashboardPanelWidget* GetDashboardPanel() const { return DashboardPanel; }
	UButton* GetDashboardButton() const { return DashboardButton; }

	/** Saves the project and captures a 512x288 thumbnail of the current view next to it. */
	bool SaveProjectWithThumbnail();

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|HUD")
	void OnRenameCommitted(const FString& NewName);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|HUD")
	void CloseAllPopups();

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|HUD")
	void OnZoomInClicked();

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|HUD")
	void OnZoomOutClicked();

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|HUD")
	void OnNorthClicked();

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|HUD")
	void OnPedestrianClicked();

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|HUD")
	void OnCaptureViewClicked();

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|HUD")
	void OnSettingsClicked();

	/** BT-37: opens the 2D plan of Tower / Floor of the active building. False (and a toast) when there is no building. */
	bool OpenFloorPlan(int32 TowerIndex, int32 FloorNumber);
	UTAFloorPlanPopupWidget* GetFloorPlanPopup() const { return FloorPlanPopup; }

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|HUD")
	void OpenFloorPlanPopup(int32 TowerIndex, int32 FloorNumber);

	/**
	 * Runs Continue immediately when the project is clean; otherwise asks
	 * "Save changes to <name>?" Save / Don't save / Cancel first (BT-13).
	 * Use before leaving to the Console, loading another project, or quitting.
	 */
	void ConfirmUnsavedThen(TFunction<void()> Continue);

	UTAConfirmDialogWidget* GetConfirmDialog() const { return ConfirmDialog; }
	// BT-10: the Components panel rows open this picker for a component colour.
	UTAColorPickerWidget* GetColorPicker() const { return ColorPickerWidget; }

	UVerticalBox* GetToastStack() const { return ToastStack; }
	UTASettingsDialogWidget* GetSettingsDialog() const { return SettingsDialog; }

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|HUD")
	static FString ComputeProjectInitials(const FString& ProjectName);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|HUD")
	static FString FormatScreenshotPath(const FString& ProjectName, const FDateTime& Now);

	UTAAccordionWidget* GetAccordion() const { return AccordionWidget; }
	/** BT-46: the Time of day / Weather section panels (null until the tree is built). */
	UTAPanelTimeOfDay* GetPanelTimeOfDay() const { return PanelTimeOfDay; }
	UTAPanelWeather* GetPanelWeather() const { return PanelWeather; }
	UTAPanelLayers* GetPanelLayers() const { return PanelLayers; }
	/** BT-52: the "My 3D models" section panel (null until the tree is built). */
	UTAPanelModels* GetPanelModels() const { return PanelModels; }
	UTAPanelFacade* GetPanelFacade() const { return PanelFacade; }
	UTAPanelAiBuilder* GetPanelAiBuilder() const { return PanelAiBuilder; }
	UTAPanelComponents* GetPanelComponents() const { return PanelComponents; }
	const TArray<TObjectPtr<UButton>>& GetNavButtons() const { return NavButtons; }

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|HUD")
	UTAAttributionFooterWidget* GetAttributionFooter() const { return AttributionFooter; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UFUNCTION(BlueprintImplementableEvent, Category = "TwinArchitect|HUD")
	void OnProjectHeaderUpdated(const FString& ProjectName, const FString& Initials, bool bIsDirty);

	UFUNCTION(BlueprintImplementableEvent, Category = "TwinArchitect|HUD")
	void OnPopupsClosed();

private:
	void BuildHudTree();
	void HandleProjectChanged(ETAChangeKind Kind);
	void RebuildToastStack();
	void HandleFloorSelected(int32 TowerIndex, int32 FloorNumber);
	bool HandleWindowCloseRequested();
	void OfferAutosaveRecovery();
	bool bQuitConfirmed = false;
	void HandleThumbnailCaptured(int32 Width, int32 Height, const TArray<FColor>& Pixels);
	FDelegateHandle ThumbnailCaptureHandle;
	FString PendingThumbnailProjectPath;
	/** Set when "Save" was chosen on the way to the Console: open it only after the map was captured. */
	bool bOpenConsoleAfterThumbnail = false;
	void OpenConsoleNow();
	FDelegateHandle ProjectChangedHandle;
	FDelegateHandle ToastsChangedHandle;
	FDelegateHandle FloorSelectedHandle;

	UPROPERTY(Transient)
	TObjectPtr<UTAAccordionWidget> AccordionWidget;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> NavButtons;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ProjectNameText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SaveButtonText;

	UPROPERTY(Transient)
	TObjectPtr<UTAAttributionFooterWidget> AttributionFooter;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> ToastStack;

	UPROPERTY(Transient)
	TObjectPtr<UTASettingsDialogWidget> SettingsDialog;

	UPROPERTY(Transient)
	TObjectPtr<UTAPanelLocation> PanelLocation;

	UPROPERTY(Transient)
	TObjectPtr<UTAPanelAiBuilder> PanelAiBuilder;

	UPROPERTY(Transient)
	TObjectPtr<UTAPanelComponents> PanelComponents;

	UPROPERTY(Transient)
	TObjectPtr<UTAPanelTimeOfDay> PanelTimeOfDay;

	UPROPERTY(Transient)
	TObjectPtr<UTAPanelWeather> PanelWeather;

	UPROPERTY(Transient)
	TObjectPtr<UTAPanelLayers> PanelLayers;

	UPROPERTY(Transient)
	TObjectPtr<UTAPanelModels> PanelModels;

	UPROPERTY(Transient)
	TObjectPtr<UTAPanelFacade> PanelFacade;

	UPROPERTY(Transient)
	TObjectPtr<UTAFloorPlanPopupWidget> FloorPlanPopup;

	UPROPERTY(Transient)
	TObjectPtr<class UTAColorPickerWidget> ColorPickerWidget;

	UPROPERTY(Transient)
	TObjectPtr<UTAConfirmDialogWidget> ConfirmDialog;

	UPROPERTY(Transient)
	TObjectPtr<UTAConsoleWidget> ConsoleWidget;

	UPROPERTY()
	TObjectPtr<UTAGuideBar> GuideBar;

	UPROPERTY(Transient)
	TObjectPtr<UTAChatPanelWidget> ChatPanel;

	UPROPERTY(Transient)
	TObjectPtr<UTADashboardPanelWidget> DashboardPanel;

	UPROPERTY(Transient)
	TObjectPtr<UButton> DashboardButton;

};
