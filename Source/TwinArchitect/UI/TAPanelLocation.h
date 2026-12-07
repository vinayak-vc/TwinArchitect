#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Core/TAProjectTypes.h"
#include "TAPanelLocation.generated.h"

class UButton;
class UEditableTextBox;
class UTextBlock;

/**
 * Project location section body: LAT/LNG fields (4 decimals), validation,
 * and Set location -> SetOrigin + FlyTo.
 */
UCLASS()
class TWINARCHITECT_API UTAPanelLocation : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Location")
	bool ApplyLocation(double Lat, double Lon);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Location")
	static bool ValidateLatLon(double Lat, double Lon);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Location")
	static FString FormatSiteToast(double Lat, double Lon);

protected:
	virtual void NativeOnInitialized() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildWidgetTree();

	UFUNCTION()
	void OnSetLocationClicked();

	UPROPERTY()
	TObjectPtr<UEditableTextBox> LatInput;

	UPROPERTY()
	TObjectPtr<UEditableTextBox> LonInput;

	UPROPERTY()
	TObjectPtr<UTextBlock> ValidationErrorText;
};
