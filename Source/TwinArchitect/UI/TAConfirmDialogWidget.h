#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "TAConfirmDialogWidget.generated.h"

class UButton;
class UTextBlock;

/**
 * Modal confirm dialog (title, message, 1-3 buttons) built in C++ via WidgetTree.
 * Used for "Save changes to <name>?" and "Recover unsaved changes?" (BT-13).
 * The callback receives the clicked button index (0-based). The dialog hides itself before calling it.
 */
UCLASS()
class TWINARCHITECT_API UTAConfirmDialogWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxButtons = 3;

	/** Shows the dialog. ButtonLabels must have 1..MaxButtons entries; extra entries are ignored. */
	void ShowDialog(const FText& Title, const FText& Message, const TArray<FText>& ButtonLabels, TFunction<void(int32)> OnChoice);

	/** Hides the dialog without calling the callback. */
	void HideDialog();

	bool IsShowingDialog() const { return bShowing; }

protected:
	virtual void NativeOnInitialized() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildWidgetTree();
	void ApplyContent();
	void HandleChoice(int32 Index);

	UFUNCTION()
	void OnButton0Clicked() { HandleChoice(0); }
	UFUNCTION()
	void OnButton1Clicked() { HandleChoice(1); }
	UFUNCTION()
	void OnButton2Clicked() { HandleChoice(2); }

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TitleText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MessageText;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> Buttons;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> ButtonTexts;

	FText PendingTitle;
	FText PendingMessage;
	TArray<FText> PendingLabels;
	TFunction<void(int32)> PendingCallback;
	bool bShowing = false;
};
