#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Twin/TADepthLabels.h"
#include "TADepthLabelWidget.generated.h"

class UBorder;
class UCanvasPanel;
class UTextBlock;

/**
 * Screen labels over the map (BT-81 depth pills, BT-88 focus name). A fixed pool of pills is created once and moved, shown
 * and hidden: nothing is created or destroyed while the camera moves. Never takes clicks.
 */
/** A coloured label over a sensor pin (BT-70): the sensor name and its live value. */
struct TWINARCHITECT_API FTASensorLabel
{
	FString Text;
	FVector2D Screen = FVector2D::ZeroVector;
	FLinearColor Colour = FLinearColor::White;
};

UCLASS()
class TWINARCHITECT_API UTADepthLabelWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	/** Shows these labels (positions in Slate units, i.e. pixels / viewport scale). Extra pills are hidden. */
	void Present(const TArray<FTADepthLabelPlaced>& Placed);
	void HideAll();
	static constexpr int32 MaxSensorLabels = 8;
	/** Sensor pin labels (a separate small pool). Extra pills are hidden. */
	void PresentSensorLabels(const TArray<FTASensorLabel>& Labels);
	int32 GetSensorLabelCount() const { return SensorShown; }
	/** The focus name label (a wider pill with the accent colour); empty text hides it. */
	void SetFocusLabel(const FString& Text, const FVector2D& Screen, bool bVisible);

	int32 GetVisibleCount() const { return VisibleCount; }
	int32 GetPoolSize() const { return Pills.Num(); }
	bool IsFocusLabelVisible() const { return bFocusVisible; }
	FString GetFocusText() const { return FocusText; }
	FString GetPillText(int32 Index) const;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();

	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> PillBoxes;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> PillTexts;
	TArray<int32> Pills;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> SensorBoxes;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> SensorTexts;
	int32 SensorShown = 0;
	UPROPERTY(Transient) TObjectPtr<UBorder> FocusBox;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> FocusTextBlock;
	int32 VisibleCount = 0;
	bool bFocusVisible = false;
	FString FocusText;
};
