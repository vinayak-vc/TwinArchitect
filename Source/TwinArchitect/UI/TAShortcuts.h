#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "TAShortcuts.generated.h"

class UVerticalBox;

/** BT-132: one line of the shortcuts overlay. */
struct TWINARCHITECT_API FTAShortcut
{
	FString Group;
	FString Keys;
	FString Action;
};

/** What the user is doing right now; the status line turns it into the next step in plain words. */
struct TWINARCHITECT_API FTAHintState
{
	bool bDrawing = false;
	bool bPickingSite = false;
	bool bPlacingBuilding = false;
	bool bComponentSelected = false;
	bool bFloorSelected = false;
	bool bSimulating = false;
	bool bInsightsOpen = false;
};

/** BT-132: the single table of keyboard shortcuts (shown on F1) and the plain-words hint line. Pure and tested. */
struct TWINARCHITECT_API FTAShortcuts
{
	/** Every shortcut the app really has, grouped; the test checks the keys that must be present. */
	static const TArray<FTAShortcut>& All();
	static TArray<FString> Groups();
	/** The next step in plain words for the current state ("Click the map to place the building."), never empty. */
	static FString HintFor(const FTAHintState& State);
};

/** The F1 overlay: the table above on one dark glass card. F1 or Esc closes it. */
UCLASS()
class TWINARCHITECT_API UTAShortcutsOverlay : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	int32 GetRowCount() const { return RowCount; }
	/** BT-141: the "Show the tour" button on the card (the owner starts the tour and hides the card). */
	TFunction<void()> OnShowTour;
	void PressShowTour() { if (OnShowTour) { OnShowTour(); } }
	void Toggle();
	bool IsShowing() const { return bShowing; }
	void Hide();

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	UFUNCTION()
	void HandleTourClicked();
	void BuildTree();
	int32 RowCount = 0;
	bool bShowing = false;
};
