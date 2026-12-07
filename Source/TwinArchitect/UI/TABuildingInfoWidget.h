#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "TABuildingInfoWidget.generated.h"

class UBorder;
class UButton;
class UTextBlock;
class UVerticalBox;

/** The card a click on a building opens: its name and facts (see FTABuildingInfo), top right under the Dashboard button, closed with X or Esc. */
UCLASS()
class TWINARCHITECT_API UTABuildingInfoWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	/** Fills and shows the card. Rows are label / value pairs. */
	void ShowInfo(const FString& Title, const TArray<TPair<FString, FString>>& Rows);
	void HideInfo();
	bool IsShowing() const { return bShowing; }
	/** Called when the card is closed with the X button (the building colour is cleared then). */
	TFunction<void()> OnClosed;
	const FString& GetTitle() const { return TitleText; }
	int32 GetRowCount() const { return RowCount; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();

	UFUNCTION()
	void OnCloseClicked();

	UPROPERTY() TObjectPtr<UBorder> Card;
	UPROPERTY() TObjectPtr<UTextBlock> TitleBlock;
	UPROPERTY() TObjectPtr<UVerticalBox> RowsBox;
	bool bShowing = false;
	FString TitleText;
	int32 RowCount = 0;
};
