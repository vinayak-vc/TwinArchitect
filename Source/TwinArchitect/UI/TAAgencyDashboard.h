#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Decide/TADashboardModel.h"
#include "TAAgencyDashboard.generated.h"

class UVerticalBox;
class UTextBlock;

/**
 * The agency dashboard modal (BT-86, BT-87): a centred card over a dimmed scene with the agency name, its action and run, four KPI
 * tiles, scrollable sections (rows you can click to fly to), the SIMULATION banner and the disclaimer footer. Esc closes it.
 * Rendered from a FTADashboardModel only.
 */
UCLASS()
class TWINARCHITECT_API UTAAgencyDashboard : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	static constexpr float CardWidth = 400.f;
	static constexpr float CardHeight = 480.f;

	void ShowDashboard(const FTADashboardModel& InModel);
	void HideDashboard();
	bool IsShowing() const { return bShowing; }

	TFunction<void(const FTADashRow&)> OnRowChosen;
	TFunction<void()> OnClosed;

	// What is on screen, for tests.
	FString GetTitleShown() const { return TitleShown; }
	int32 GetTileCountShown() const { return TilesShown; }
	int32 GetSectionCountShown() const { return SectionsShown; }
	int32 GetRowCountShown() const { return RowsShown; }
	bool IsBannerShown() const { return bBannerShown; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();
	void Rebuild();
	UTextBlock* MakeText(const FString& Text, int32 Size, const FLinearColor& Colour, bool bBold = false);

	FTADashboardModel Model;
	bool bShowing = false;
	FString TitleShown;
	int32 TilesShown = 0;
	int32 SectionsShown = 0;
	int32 RowsShown = 0;
	bool bBannerShown = false;

	UPROPERTY(Transient) TObjectPtr<UVerticalBox> CardBox;
};
