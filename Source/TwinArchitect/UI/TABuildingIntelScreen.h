#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Twin/TABuildingIntel.h"
#include "TABuildingIntelScreen.generated.h"

class UVerticalBox;
class UHorizontalBox;
class UTextBlock;
class UTAInsightsButton;

/**
 * The building intelligence screen (BT-90): full-screen twin layout over the map. Top bar (back, title, Color by, Reset), a left panel
 * (cadastral overview: buildings, facilities, land use, footprint, height source), a right panel (building data: heights, floors,
 * critical facilities) and a bottom legend that follows Color by. Rows isolate buildings on the map; Ctrl adds to the selection.
 * Real attributes only: approval status, master-plan zone and BIM do not exist in the data, so they are not shown.
 */
UCLASS()
class TWINARCHITECT_API UTABuildingIntelScreen : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	static constexpr float PanelWidth = 310.f;

	void ShowScreen();
	void HideScreen();
	bool IsShowing() const { return bShowing; }

	/** Feeds the screen. Rebuilds the content only while showing. MatchingCount is the isolated building count (0 with no selection). */
	void SetModel(const FTAIntelModel& InModel, ETAIntelGroup InColorBy, const TArray<FTAIntelSelection>& InSelections, int32 InMatchingCount);

	TFunction<void(ETAIntelGroup /*Group*/, int32 /*Bucket*/, bool /*bCtrl*/)> OnRowChosen;
	TFunction<void(const FTAIntelFacilityRow&)> OnFacilityChosen;
	TFunction<void()> OnColorByClicked;
	TFunction<void()> OnReset;
	TFunction<void()> OnClose;

	static const TCHAR* SimulationFreeNote() { return TEXT("Real data: OpenStreetMap buildings; heights and floors are estimates where marked EST. SYN = SYNTHETIC demo values (approval status, master-plan zone, BIM): they are made up from the building id, not real records."); }
	static FString ColorByLabel(ETAIntelGroup G);

	// What is on screen, for tests.
	bool IsLoadingShown() const { return bLoadingShown; }
	int32 GetRowCountShown() const { return RowsShown; }
	int32 GetFacilityRowsShown() const { return FacilitiesShown; }
	int32 GetLegendCountShown() const { return LegendShown; }
	bool IsSynChipShown() const { return bSynChip; }
	int32 GetSynGroupsShown() const { return SynGroupsShown; }
	FString GetTitleShown() const { return TitleShown; }
	FString GetHintShown() const { return HintShown; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();
	void Rebuild();
	UTextBlock* MakeText(const FString& Text, int32 Size, const FLinearColor& Colour, bool bBold = false);
	void AddGroup(UVerticalBox* Into, const FTAIntelGroupModel& G);

	bool bShowing = false;
	FTAIntelModel Model;
	ETAIntelGroup ColorBy = ETAIntelGroup::LandUse;
	TArray<FTAIntelSelection> Selections;
	int32 MatchingCount = 0;
	bool bLoadingShown = true;
	int32 RowsShown = 0;
	int32 FacilitiesShown = 0;
	int32 LegendShown = 0;
	bool bSynChip = false;
	int32 SynGroupsShown = 0;
	FString TitleShown;
	FString HintShown;

	UPROPERTY(Transient) TObjectPtr<UVerticalBox> Root;
};
