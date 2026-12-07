#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "TAMapLegendWidget.generated.h"

class UVerticalBox;
class UCanvasPanel;

struct TWINARCHITECT_API FTALegendEntry
{
	FString Group;
	FString Label;
	FLinearColor Colour = FLinearColor::White;
};

/**
 * The map legend dropdown at the bottom left (BT-80): water depth ramp, building bands, closed roads, reroutes, sensor colours, and the
 * "Show reroutes" switch; plus the round Insights button at the bottom right that appears while the flood simulation runs.
 * Never blocks the map outside its own controls.
 */
UCLASS()
class TWINARCHITECT_API UTAMapLegendWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	/** The legend rows, grouped (water depth, buildings, roads, sensors). The colours are the ones the map really uses. */
	static TArray<FTALegendEntry> Entries();

	void SetOpen(bool bOpen);
	bool IsOpen() const { return bOpen; }
	void SetShowReroutes(bool bShow);
	bool GetShowReroutes() const { return bShowReroutes; }
	void SetInsightsButtonVisible(bool bVisible);
	bool IsInsightsButtonVisible() const { return bInsightsVisible; }
	int32 GetEntryCountShown() const { return EntriesShown; }

	TFunction<void(bool)> OnShowReroutes;
	TFunction<void()> OnInsights;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();
	void Rebuild();

	bool bOpen = false;
	bool bShowReroutes = true;
	bool bInsightsVisible = false;
	int32 EntriesShown = 0;

	UPROPERTY(Transient) TObjectPtr<UVerticalBox> LegendBox;
	UPROPERTY(Transient) TObjectPtr<UWidget> InsightsButton;
};
