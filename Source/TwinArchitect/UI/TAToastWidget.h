#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "UI/TAToastSubsystem.h"
#include "TAToastWidget.generated.h"

class UImage;
class UTextBlock;

/**
 * Visual toast notification widget: rounded backing + kind-coloured dot + text.
 */
UCLASS()
class TWINARCHITECT_API UTAToastWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Toast")
	void SetToast(const FTAToastItem& Item);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

private:
	void BuildWidgetTree();
	UFUNCTION()
	void OnFixPressed();

	UPROPERTY()
	TObjectPtr<UImage> DotImage;

	UPROPERTY()
	TObjectPtr<UTextBlock> MessageText;

	UPROPERTY()
	TObjectPtr<class UButton> FixButton;

	UPROPERTY()
	TObjectPtr<UTextBlock> FixLabelText;

	FGuid ToastId;
	float AnimElapsed = 0.f;
	bool bAnimatingIn = false;
	static constexpr float AnimDurationSec = 0.2f;
};
