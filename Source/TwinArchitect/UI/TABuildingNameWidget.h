#pragma once

#include "CoreMinimal.h"
#include "Twin/TABuildingNames.h"
#include "UI/TAWidgetBase.h"
#include "TABuildingNameWidget.generated.h"

class UBorder;
class UCanvasPanel;
class UTextBlock;

/**
 * The building name pills over the map: a fixed pool created once and moved, shown and hidden (nothing is created or destroyed
 * while the camera moves). Dark glass pill, light text, never takes clicks.
 */
UCLASS()
class TWINARCHITECT_API UTABuildingNameWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	static constexpr int32 PoolSize = FTABuildingNames::MaxLabels;

	/** Shows these labels (Slate units). Extra pills are hidden. */
	void Present(const TArray<FTABuildingNames::FPlaced>& Placed);
	void HideAll() { Present({}); }
	int32 GetVisibleCount() const { return VisibleCount; }
	int32 GetPoolSize() const { return PillBoxes.Num(); }
	FString GetPillText(int32 Index) const;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();

	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> PillBoxes;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> PillTexts;
	int32 VisibleCount = 0;
};
