#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Decide/TADecideModel.h"
#include "TADecideDrawer.generated.h"

class UTextBlock;
class UVerticalBox;
class USizeBox;
class UTAInsightsButton;

/**
 * The Decide step (BT-85): a scrollable right-hand card, "model to decision on one screen". The run label, buildings by flood depth,
 * four KPI bars and, under "CROSS-DEPARTMENT INSIGHTS", one card per agency (severity stripe, action, three KPI tiles, delivery
 * status) with a Disseminate button. Always labelled "SIMULATION - not an official alert". The service feeds it and only while open.
 */
UCLASS()
class TWINARCHITECT_API UTADecideDrawer : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	static constexpr float DrawerWidth = 400.f;
	static constexpr float SlideSeconds = 0.18f;

	void OpenDrawer();
	void CloseDrawer();
	bool IsDrawerOpen() const { return bOpen; }
	float GetSlideAlpha() const { return SlideAlpha; }
	void Advance(float DeltaSeconds);

	/** Shows this model (rebuilds only while open; a closed drawer refreshes when it opens). */
	void SetModel(const FTADecideModel& InModel);

	TFunction<void()> OnDisseminate;
	/** "Open dashboard" on an agency card. */
	TFunction<void(const FString& /*AgencyId*/)> OnOpenDashboard;
	TFunction<void()> OnClosed;

	static const TCHAR* IntroText() { return TEXT("Model to decision on one screen. One run becomes a tailored insight for each authority and is routed to all of them in parallel."); }
	static const TCHAR* SimulationLabel() { return TEXT("SIMULATION - not an official alert"); }
	static FString EmptyText() { return TEXT("Run a flood simulation to see the decision view."); }

	int32 GetCardCountShown() const { return CardsShown; }
	int32 GetBarCountShown() const { return BarsShown; }
	bool IsEmptyShown() const { return bEmptyShown; }
	FString GetCardStatusShown(int32 Index) const { return StatusShown.IsValidIndex(Index) ? StatusShown[Index] : FString(); }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildTree();
	void RebuildContent();
	UTextBlock* MakeText(const FString& Text, int32 Size, const FLinearColor& Colour, bool bBold = false);
	void ApplySlide();

	bool bOpen = false;
	float SlideAlpha = 0.f;
	FTADecideModel Model;
	int32 CardsShown = 0;
	int32 BarsShown = 0;
	bool bEmptyShown = false;
	TArray<FString> StatusShown;

	UPROPERTY(Transient) TObjectPtr<USizeBox> RootSize;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> ContentBox;
};
