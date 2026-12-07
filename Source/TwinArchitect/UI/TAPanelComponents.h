#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Core/TAProjectTypes.h"
#include "Components/TADrawTool.h"
#include "TAPanelComponents.generated.h"

class UButton;
class UTAComponentListView;
class USizeBox;
class UTextBlock;
class UUniformGridPanel;
class UTAColorPickerWidget;
class UTAComponentListItem;
class UTAComponentRowWidget;
class UTAComponentService;
class UTAComponentEditService;
class UTAPanelComponents;

/** Forwards one type-grid button click with its index (UButton::OnClicked has no parameters). */
UCLASS(Transient)
class TWINARCHITECT_API UTAComponentTypeButtonRelay : public UObject
{
	GENERATED_BODY()

public:
	int32 Index = 0;
	TWeakObjectPtr<UTAPanelComponents> Panel;

	UFUNCTION()
	void HandleClicked();
};

/**
 * Components accordion section (BT-10 / card 38):
 * - a 2-column grid of the 10 component types with a coloured dot. A click selects the type and starts the
 *   draw tool; a second click cancels;
 * - the hint line;
 * - "Placed components (n)": a virtualised list (UTAComponentListView) of UTAComponentRowWidget rows. Only one row is expanded;
 *   selecting a component in the scene expands its row and scrolls to it.
 * The project is the source of truth: the list follows OnProjectChanged(Components), so undo/redo, load,
 * the console and the scene tools all show up here without extra wiring.
 */
UCLASS()
class TWINARCHITECT_API UTAPanelComponents : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	/** Grid click: selects the type and starts drawing; clicking the active type again cancels. */
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Components")
	void SelectComponentType(ETAComponentType Type);

	/** Drops the active type (and cancels the draw tool if it is still running). */
	void CancelActiveType();

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Components")
	bool HasActiveType() const { return bHasActiveType; }

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Components")
	ETAComponentType GetActiveType() const { return ActiveType; }

	/** Type-specific hint shown after a type is picked (card 38 strings). */
	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Components")
	static FString GetHintForType(ETAComponentType Type);

	/** "Pick a component, then click on the map." */
	static FString GetIdleHint();

	static ETADrawMode GetDrawModeForComponentType(ETAComponentType Type);

	/** Grid label, e.g. "Garden / Park". */
	static FString GetTypeLabel(ETAComponentType Type);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Components")
	static FString FormatPlacedHeader(int32 Count);

	FString GetHintString() const;
	FString GetPlacedHeaderString() const;

	// ---- List ----
	/** Re-syncs the list with the project. Keeps item objects (and so the rows) of surviving components. */
	void RefreshList();
	int32 GetItemCount() const { return Items.Num(); }
	int32 FindItemIndex(const FGuid& Id) const;
	UTAComponentListItem* GetItem(int32 Index) const;
	const FTAPlacedComponent* FindComponentData(const FGuid& Id) const;

	const FGuid& GetExpandedId() const { return ExpandedId; }
	/** Expands exactly this row (invalid id = collapse all) and optionally scrolls it into view. */
	void SetExpandedId(const FGuid& Id, bool bScrollIntoView);
	/** Header click: expands and selects in the scene, or collapses when already expanded. */
	void ToggleExpanded(const FGuid& Id);

	/** The displayed row for an id, or null when it is scrolled out of view (virtualised). */
	UTAComponentRowWidget* FindDisplayedRow(const FGuid& Id) const;
	UTAComponentListView* GetListView() const { return PlacedListView; }
	/** The index the list was last asked to scroll to (for tests; -1 = none). */
	int32 GetLastScrollRequestIndex() const { return LastScrollRequestIndex; }

	// ---- Colour picker (card 40 widget, hosted by the HUD) ----
	/** Opens the picker for a component: live preview while picking, one undo step until it closes. */
	void OpenColourPicker(const FGuid& Id);
	void CloseColourPicker();
	bool IsColourSessionOpen() const { return ColourTargetId.IsValid(); }
	const FGuid& GetColourTargetId() const { return ColourTargetId; }
	void SetColourPickerForTest(UTAColorPickerWidget* Picker) { ColourPickerOverride = Picker; }

	UTAComponentService* GetComponentService() const;
	UTAComponentEditService* GetEditService() const;

	/** Called by the player controller when the draw tool finishes or is cancelled. */
	void HandleDrawEnded(bool bCreated);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void BuildWidgetTree();
	void BindServices();
	void UnbindServices();
	void HandleProjectChanged(ETAChangeKind Kind);
	void HandleProjectLoaded();
	void HandleSelectionChanged(const FGuid& Id);
	void HandleColourPicked(const FLinearColor& Colour);
	void HandlePickerVisibility(ESlateVisibility NewVisibility);
	void UpdateTypeButtons();
	void UpdateListHeight();
	void SetHint(const FString& Text);
	UTAColorPickerWidget* ResolveColourPicker() const;

	bool bHasActiveType = false;
	ETAComponentType ActiveType = ETAComponentType::Building;

	UPROPERTY(Transient)
	TObjectPtr<UUniformGridPanel> TypeGrid;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> TypeButtons;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTAComponentTypeButtonRelay>> TypeRelays;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HintText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlacedHeaderText;

	UPROPERTY(Transient)
	TObjectPtr<USizeBox> ListBox;

	UPROPERTY(Transient)
	TObjectPtr<UTAComponentListView> PlacedListView;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTAComponentListItem>> Items;

	TMap<FGuid, int32> IndexById;
	FGuid ExpandedId;
	int32 LastScrollRequestIndex = -1;

	// Colour picker session
	UPROPERTY(Transient)
	TObjectPtr<UTAColorPickerWidget> ColourPickerOverride;
	TWeakObjectPtr<UTAColorPickerWidget> ActivePicker;
	FGuid ColourTargetId;
	FDelegateHandle ColourPickedHandle;
	FDelegateHandle PickerVisibilityHandle;

	FDelegateHandle ProjectChangedHandle;
	FDelegateHandle ProjectLoadedHandle;
	FDelegateHandle SelectionChangedHandle;
	TWeakObjectPtr<class UTAProjectSubsystem> BoundProject;
	TWeakObjectPtr<UTAComponentEditService> BoundEdit;
};
