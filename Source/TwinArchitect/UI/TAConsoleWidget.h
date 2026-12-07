#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Core/TAProjectCatalog.h"
#include "Types/SlateEnums.h"
#include "TAConsoleWidget.generated.h"

class UComboBoxString;
class UEditableTextBox;
class UHorizontalBox;
class UTextBlock;
class UWrapBox;
class UTAHudWidget;
class UVerticalBox;

/**
 * Full-screen Console view (BT-49): project grid with search/sort and New / Open / Rename / Duplicate / Delete.
 * Built in C++ via WidgetTree. While open, world rendering is turned off (the map stays loaded).
 */
UCLASS()
class TWINARCHITECT_API UTAConsoleWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	void OpenConsole();
	void CloseConsole();
	bool IsConsoleOpen() const { return bOpen; }

	/** Re-reads the projects dir and rebuilds the grid. */
	void Refresh();

	/** Overrides the directory (tests). Defaults to UTAProjectSubsystem::GetProjectsDir(). */
	void SetProjectsDir(const FString& InDir) { ProjectsDir = InDir; }
	const FString& GetProjectsDir() const { return ProjectsDir; }
	int32 GetVisibleCardCount() const { return VisibleCount; }

	// ---- Console home (BT-91) and templates (BT-92) ----
	/** Creates a project from a bundled template and opens it. False (OutError says why) when the template is missing or invalid. */
	/** Opens the project a showcase needs and plays the showcase once the map is ready (Id = the script name, see FTAShowcase::GetCatalog). */
	bool PlayShowcase(const FString& Id);
	int32 GetShowcaseCardCount() const { return ShowcaseCards; }
	bool CreateFromTemplateAndOpen(const FString& TemplateId, FString* OutError = nullptr);
	/** Rebuilds the status chips and the notification list. */
	void RefreshHome();
	FString GetChipText(const FString& Which) const;
	int32 GetNotificationRowCount() const { return NotificationRows; }
	bool IsNotificationListOpen() const { return bNotificationsOpen; }
	void ToggleNotifications();
	int32 GetCapabilityCardCount() const { return CapabilityCards; }
	static const TCHAR* HeroEyebrow() { return TEXT("DIGITAL TWIN"); }
	static const TCHAR* HeroTitle() { return TEXT("Digital Twin Builder"); }
	static const TCHAR* HeroLine() { return TEXT("Create live digital replicas of environments, systems and assets on a real ESRI map. Link data, run simulations, and decide from one place."); }

	// Called by the cards.
	void RequestOpen(const FTAProjectSummary& Row);
	void RequestRename(const FTAProjectSummary& Row, const FString& NewName);
	void RequestDuplicate(const FTAProjectSummary& Row);
	void RequestDelete(const FTAProjectSummary& Row);

	static const TCHAR* EmptyStateText;

protected:
	virtual void NativeOnInitialized() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildWidgetTree();
	void SetWorldRenderingEnabled(bool bEnabled);
	bool IsCurrentProject(const FString& Path) const;
	UTAHudWidget* GetHud() const;

	UFUNCTION()
	void OnBellClicked();
	UFUNCTION()
	void OnTemplateClicked();
	UFUNCTION()
	void OnFloodTemplateClicked();
	UFUNCTION()
	void OnSemanticClicked();
	void OpenProjectPath(const FString& Path);
	bool IsAiConfigured() const;
	void RebuildNotificationList();

	UFUNCTION()
	void OnBackClicked();
	UFUNCTION()
	void OnNewClicked();
	UFUNCTION()
	void OnCreateClicked();
	UFUNCTION()
	void OnCancelNewClicked();
	UFUNCTION()
	void OnSearchChanged(const FText& Text);
	UFUNCTION()
	void OnSortChanged(FString SelectedItem, ESelectInfo::Type SelectionType);

	FString ProjectsDir;
	FString SearchText;
	ETAProjectSort SortMode = ETAProjectSort::LastEdited;
	bool bOpen = false;
	int32 VisibleCount = 0;

	UPROPERTY(Transient)
	TObjectPtr<UWrapBox> Grid;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EmptyText;
	UPROPERTY(Transient)
	TObjectPtr<UHorizontalBox> NewRow;
	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> NewNameBox;
	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> NewLatBox;
	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> NewLonBox;
	UPROPERTY(Transient)
	TObjectPtr<UComboBoxString> SortBox;
	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> NotificationBox;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> BellBadge;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ChipSystem;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ChipTwins;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ChipLayers;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ChipAlerts;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ChipTime;
	bool bNotificationsOpen = false;
	int32 NotificationRows = 0;
	int32 CapabilityCards = 0;
	int32 ShowcaseCards = 0;
};
