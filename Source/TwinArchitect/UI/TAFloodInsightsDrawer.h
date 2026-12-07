#pragma once

#include "CoreMinimal.h"
#include "Components/Button.h"
#include "UI/TAWidgetBase.h"
#include "Twin/TAInsightsModel.h"
#include "TAFloodInsightsDrawer.generated.h"

class UBorder;
class UProgressBar;
class UScrollBox;
class UTextBlock;
class UVerticalBox;
class UHorizontalBox;
class USizeBox;

/** A button that tells its owner which one (by index) was clicked. Used for tabs, chips and list rows. */
UCLASS()
class TWINARCHITECT_API UTAInsightsButton : public UButton
{
	GENERATED_BODY()

public:
	void Setup(int32 InIndex, TFunction<void(int32)> InCallback);
	int32 GetIndex() const { return Index; }
	/** BT-138: press / release hooks for press-and-drag. The release says whether the cursor was still over the button (then it is a click, not a drag). */
	void SetPressReleaseCallbacks(TFunction<void(int32)> InPressed, TFunction<void(int32, bool /*bOverButton*/)> InReleased);

private:
	UFUNCTION()
	void HandleClicked();
	UFUNCTION()
	void HandlePressed();
	UFUNCTION()
	void HandleReleased();

	int32 Index = 0;
	TFunction<void(int32)> Callback;
	TFunction<void(int32)> PressedCallback;
	TFunction<void(int32, bool)> ReleasedCallback;
};

/**
 * G3 Flood insights drawer (BT-83): a right-side drawer with Buildings / Roads / Facilities / Sensors tabs. Each tab shows a
 * proportional bar with the total, filter chips, distribution bars or a list; choosing a class tells the owner (the simulation
 * service), which isolates it on the map and frames the camera. A snapshot line sits under every tab. Always labelled
 * "SIMULATION - not an official alert". Event-driven: the service calls SetModel when the run changes and only while open.
 */
UCLASS()
class TWINARCHITECT_API UTAFloodInsightsDrawer : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	static constexpr float DrawerWidth = 380.f;
	static constexpr float SlideSeconds = 0.18f;

	void OpenDrawer();
	void CloseDrawer();
	void ToggleDrawer();
	bool IsDrawerOpen() const { return bOpen; }
	float GetSlideAlpha() const { return SlideAlpha; }
	/** Moves the slide animation (NativeTick calls this; tests call it directly). */
	void Advance(float DeltaSeconds);

	/** Shows this model and filter. Rebuilds the content only while the drawer is open (a closed drawer refreshes when it opens). */
	void SetModel(const FTAInsightsModel& InModel, const FTAInsightsFilter& InFilter);
	void SetTab(ETAInsightsTab NewTab);
	ETAInsightsTab GetTab() const { return Filter.Tab; }
	const FTAInsightsFilter& GetFilter() const { return Filter; }

	TFunction<void(ETAInsightsTab)> OnTabChosen;
	TFunction<void(int32)> OnSliceChosen;
	TFunction<void()> OnShowAll;
	TFunction<void(const FTAInsightsRow&)> OnRowChosen;
	TFunction<void()> OnClosed;

	// ---- Pure text helpers (tested) ----
	static const TCHAR* TabName(ETAInsightsTab Tab);
	/** "Buildings 370" */
	static FString TabChipLabel(ETAInsightsTab Tab, const FTAInsightsModel& Model);
	static FString HintText(const FTAInsightsModel& Model, const FTAInsightsFilter& Filter);
	static FString SnapshotText(const FTAInsightsModel& Model);
	static FString EmptyText() { return TEXT("Run a flood simulation to see insights."); }
	static const TCHAR* SimulationLabel() { return TEXT("SIMULATION - not an official alert"); }

	/** What is on screen, for tests. */
	FString GetHintShown() const { return HintShown; }
	int32 GetRowCountShown() const { return RowsShown; }
	bool IsEmptyShown() const { return bEmptyShown; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildTree();
	void RebuildContent();
	UTAInsightsButton* MakeButton(const FString& Label, int32 Index, TFunction<void(int32)> Cb, const FLinearColor& Fill);
	UTextBlock* MakeText(const FString& Text, int32 Size, const FLinearColor& Colour, bool bBold = false);
	void ApplySlide();

	bool bOpen = false;
	float SlideAlpha = 0.f;
	FTAInsightsModel Model;
	FTAInsightsFilter Filter;
	FString HintShown;
	int32 RowsShown = 0;
	bool bEmptyShown = false;

	UPROPERTY(Transient) TObjectPtr<USizeBox> RootSize;
	UPROPERTY(Transient) TObjectPtr<UHorizontalBox> TabRow;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> ContentBox;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> HintBlock;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SnapshotBlock;
};
