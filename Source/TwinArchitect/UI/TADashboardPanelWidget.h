#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Core/TAProjectMetrics.h"
#include "Core/TAProjectTypes.h"
#include "TADashboardPanelWidget.generated.h"

class UButton;
class UBorder;
class USizeBox;
class UTextBlock;
class UVerticalBox;

/**
 * Right-side Dashboard (BT-50): a 360 px panel that slides in under the top bar and shows the project's
 * numbers (AI structure, components, environment) plus "Export summary" (Saved/Exports/Summary_<project>.json + .csv).
 * Built in C++ via WidgetTree. Event-driven: it listens to UTAProjectSubsystem::OnProjectChanged and only
 * recomputes while it is open (a closed panel just notes that it is stale and refreshes when opened).
 */
UCLASS()
class TWINARCHITECT_API UTADashboardPanelWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	static constexpr float PanelWidth = 360.f;
	/** Seconds for a full slide in or out. */
	static constexpr float SlideSeconds = 0.18f;
	/** Longest room-type bar in px (the largest area). */
	static constexpr float BarMaxWidth = 100.f;

	void OpenPanel();
	void ClosePanel();
	void TogglePanel();
	/** Logical state: true from OpenPanel until ClosePanel (the slide animation may still be running). */
	bool IsPanelOpen() const { return bOpen; }
	/** 0 = fully off screen, 1 = fully in. */
	float GetSlideAlpha() const { return SlideAlpha; }
	bool IsSliding() const { return bAnimating; }
	/** Advances the slide (NativeTick calls this only while sliding; tests call it directly). */
	void AdvanceSlide(float DeltaSeconds);

	/** Recomputes the metrics from the project and updates every text and bar. */
	void RefreshNow();
	const FTAProjectMetrics& GetMetrics() const { return Metrics; }
	/** How many times RefreshNow has run (lets tests prove a closed panel does not recompute). */
	int32 GetRefreshCount() const { return RefreshCount; }
	/** True when the project changed while the panel was closed. */
	bool IsStale() const { return bStale; }

	/** Writes the summary files for the numbers now in the project; toasts the result. Returns true on success. */
	bool ExportSummary();
	/** Tests write somewhere other than Saved/Exports. Empty = the default folder. */
	void SetExportDirOverride(const FString& Dir) { ExportDirOverride = Dir; }
	const FString& GetLastExportJsonPath() const { return LastExportJsonPath; }
	const FString& GetLastExportCsvPath() const { return LastExportCsvPath; }
	const FString& GetExportStatusText() const;

	// --- Read-back for tests ---
	/** Displayed text of a fixed row: form, towers, floors, height, footprint, gfa, core, components_total, road_km, park_area, component_gfa, time, weather. */
	FString GetValueText(const FName& Key) const;
	bool IsStructureBodyVisible() const;
	bool IsStructureEmptyStateVisible() const;
	bool IsComponentsEmptyStateVisible() const;
	int32 GetBarCount() const { return BarFills.Num(); }
	FString GetBarLabel(int32 Index) const;
	FString GetBarValueText(int32 Index) const;
	float GetBarFillWidth(int32 Index) const;
	int32 GetCountRowCount() const { return CountRowLabels.Num(); }
	FString GetCountRowLabel(int32 Index) const;
	FString GetCountRowValue(int32 Index) const;
	UButton* GetExportButton() const { return ExportButton; }
	UButton* GetCloseButton() const { return CloseButton; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildWidgetTree();
	void HandleProjectChanged(ETAChangeKind Kind);
	void RebuildDynamicRows();
	void ApplySlide();
	/** Adds a "label ... value" row and registers the value text under Key. */
	void AddValueRow(UVerticalBox* Parent, const FName& Key, const TCHAR* Label);
	UTextBlock* MakeText(const FName& Name, const FString& Text, bool bMuted);

	UFUNCTION()
	void OnCloseClicked();
	UFUNCTION()
	void OnExportClicked();

	FTAProjectMetrics Metrics;
	bool bOpen = false;
	bool bAnimating = false;
	bool bStale = true;
	float SlideAlpha = 0.f;
	int32 RefreshCount = 0;
	FString ExportDirOverride;
	FString LastExportJsonPath;
	FString LastExportCsvPath;
	FString ExportStatus;
	FDelegateHandle ProjectChangedHandle;

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UTextBlock>> ValueTexts;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ProjectNameText;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ExportStatusText;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StructureEmptyText;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ComponentsEmptyText;
	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> StructureBody;
	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> BarsBox;
	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> CountsBox;
	UPROPERTY(Transient)
	TObjectPtr<UButton> ExportButton;
	UPROPERTY(Transient)
	TObjectPtr<UButton> CloseButton;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> BarLabels;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> BarValues;
	UPROPERTY(Transient)
	TArray<TObjectPtr<USizeBox>> BarFills;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> CountRowLabels;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> CountRowValues;
};
