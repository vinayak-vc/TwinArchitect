#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "TAStatusPillWidget.generated.h"

class UImage;
class UTextBlock;

/**
 * Reusable status pill (dot colour + text) for the AI Builder status banner.
 * Built in C++ via WidgetTree.
 */
UCLASS()
class TWINARCHITECT_API UTAStatusPillWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|UI")
	void SetStatus(const FLinearColor& DotColour, const FString& Text);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

	UFUNCTION(BlueprintImplementableEvent, Category = "TwinArchitect|UI")
	void OnStatusUpdated(const FLinearColor& DotColour, const FString& Text);

private:
	UPROPERTY(Transient)
	TObjectPtr<UImage> DotImage;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StatusText;
};
