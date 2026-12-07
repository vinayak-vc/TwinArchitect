#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Blueprint/IUserObjectListEntry.h"
#include "Core/TAProjectTypes.h"
#include "TAComponentRowWidget.generated.h"

class UBorder;
class UButton;
class UCheckBox;
class UEditableTextBox;
class USlider;
class UTextBlock;
class UVerticalBox;
class UWidgetSwitcher;
class UTAPanelComponents;
class UTAComponentService;
class UTAComponentEditService;

/** List item for one placed component (BT-10 / card 38). Holds only the id; the row reads the data from the project. */
UCLASS(Transient)
class TWINARCHITECT_API UTAComponentListItem : public UObject
{
	GENERATED_BODY()

public:
	FGuid Id;
	TWeakObjectPtr<UTAPanelComponents> Panel;
};

/** Which size slider a row shows: Height (buildings), Width (lines), Scale (3D models, BT-52) or none (other areas, points). */
UENUM()
enum class ETARowSizeSlider : uint8
{
	None,
	Height,
	Width,
	Scale
};

/**
 * One row of the "Placed components (n)" list (BT-10 / card 38). Virtualised by UListView, so it is
 * re-bound to other items while scrolling: every value comes from the project, never from the row.
 * Header: colour dot, name (double-click to rename), visibility toggle.
 * Body (expanded row only): Focus / Rotate / Move / Delete, Height or Width, Opacity, Colour bar with hex.
 * Slider drags are wrapped in BeginInteraction/EndInteraction, so one drag is one undo step.
 */
UCLASS()
class TWINARCHITECT_API UTAComponentRowWidget : public UTAWidgetBase, public IUserObjectListEntry
{
	GENERATED_BODY()

public:
	/** Binds the row to an item (also what UListView calls through NativeOnListItemObjectSet). */
	void BindToItem(UTAComponentListItem* InItem);

	/** Re-reads the component from the project. Skips the slider being dragged. */
	void RefreshFromData();

	void SetExpanded(bool bInExpanded);
	bool IsExpanded() const { return bExpanded; }
	FGuid GetComponentId() const;

	FString GetDisplayedName() const;
	FString GetSizeLabelText() const;
	FString GetSizeValueText() const;
	FString GetOpacityValueText() const;
	FString GetHexText() const;
	bool IsVisibleChecked() const;
	bool IsRenaming() const;
	ETARowSizeSlider GetSizeSliderKind() const { return SizeKind; }

	static ETARowSizeSlider GetSizeSliderKind(ETAComponentType Type);
	static void GetSizeRange(ETAComponentType Type, float& OutMin, float& OutMax);
	/** "128 m" */
	static FString FormatMetres(float ValueM);
	/** "80%" */
	static FString FormatPercent(float Opacity01);

	/**
	 * BT-52: the Scale slider is logarithmic (0.01x .. 1000x spans five orders of magnitude, a linear slider would
	 * make everything below 10x one pixel wide). Slider 0..1 <-> scale.
	 */
	static float SliderToScale(float Slider01);
	static float ScaleToSlider(float Scale);
	/** "x1.50", "x12.5", "x250" */
	static FString FormatScale(float Scale);

	/** Starts inline rename (double-click on the name). */
	void BeginRename();

	// Row actions. Public so the panel tests can drive them exactly as a click would.
	UFUNCTION()
	void OnHeaderClicked();
	UFUNCTION()
	void OnFocusClicked();
	UFUNCTION()
	void OnRotateClicked();
	UFUNCTION()
	void OnMoveClicked();
	UFUNCTION()
	void OnDeleteClicked();
	UFUNCTION()
	void OnColourClicked();
	UFUNCTION()
	void OnVisibilityToggled(bool bIsChecked);
	UFUNCTION()
	void OnSizeChanged(float Value);
	UFUNCTION()
	void OnOpacityChanged(float Value);
	UFUNCTION()
	void OnSliderCaptureBegin();
	UFUNCTION()
	void OnSliderCaptureEnd();
	UFUNCTION()
	void OnNameCommitted(const FText& Text, ETextCommit::Type CommitMethod);
	UFUNCTION()
	void OnHexCommitted(const FText& Text, ETextCommit::Type CommitMethod);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnListItemObjectSet(UObject* ListItemObject) override;

private:
	void BuildWidgetTree();
	UButton* MakeTextButton(const TCHAR* Name, const TCHAR* Label, const TCHAR* Tooltip);
	UTextBlock* MakeLabel(const FString& Text, int32 Size, bool bMuted);
	const FTAPlacedComponent* FindData() const;
	UTAPanelComponents* GetPanel() const;
	UTAComponentService* GetComponentService() const;
	UTAComponentEditService* GetEditService() const;
	void EndSliderInteraction();

	UPROPERTY(Transient)
	TObjectPtr<UTAComponentListItem> Item;

	UPROPERTY(Transient)
	TObjectPtr<UButton> HeaderButton;
	UPROPERTY(Transient)
	TObjectPtr<UBorder> Dot;
	UPROPERTY(Transient)
	TObjectPtr<UWidgetSwitcher> NameSwitcher;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NameText;
	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> NameInput;
	UPROPERTY(Transient)
	TObjectPtr<UCheckBox> VisibleCheck;
	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> Body;
	UPROPERTY(Transient)
	TObjectPtr<UWidget> SizeRow;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SizeLabel;
	UPROPERTY(Transient)
	TObjectPtr<USlider> SizeSlider;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SizeValue;
	UPROPERTY(Transient)
	TObjectPtr<USlider> OpacitySlider;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> OpacityValue;
	/** The whole Colour row (hidden for 3D models, which keep their own materials). */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> ColourRowWidget;
	UPROPERTY(Transient)
	TObjectPtr<UBorder> ColourSwatch;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ColourSwatchText;
	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> HexInput;

	ETARowSizeSlider SizeKind = ETARowSizeSlider::None;
	bool bExpanded = false;
	bool bRefreshing = false;
	/** A slider drag is open (BeginInteraction called). */
	bool bSliderInteraction = false;
	double LastHeaderClickTime = -1.0;
};
