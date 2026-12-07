#pragma once

#include "CoreMinimal.h"
#include "UI/TAAccordionWidget.h"
#include "UI/TAShortcuts.h"
#include "UI/TAWidgetBase.h"
#include "TAGuideBar.generated.h"

class UTextBlock;
class UVerticalBox;

/** BT-132: the five things people do, as big one-click buttons in the bottom bar. */
enum class ETAGuideAction : uint8
{
	Build,
	Add,
	Look,
	TimeWeather,
	Share
};

/** Pure tables for the guided toolbar and the first-run tour (tested without a screen). */
struct TWINARCHITECT_API FTAGuide
{
	struct FEntry
	{
		ETAGuideAction Action = ETAGuideAction::Build;
		FString Label;
		FString Caption;
		FString Tooltip;
	};
	struct FTourStep
	{
		FString Title;
		FString Text;
	};

	static const TArray<FEntry>& Entries();
	/** The left-panel section an action opens; None for Share (it captures the view instead). */
	static ETAAccordionSection SectionFor(ETAGuideAction Action);
	static const TArray<FTourStep>& TourSteps();
};

/** The tour's position and the "seen it" flag (saved in the user's game ini as [TwinArchitect] TourDone). Pure apart from the ini. */
class TWINARCHITECT_API FTATourState
{
public:
	void Start() { Index = 0; bFinished = false; bActive = true; }
	/** Next step; after the last one the tour finishes. */
	void Next();
	void Back() { if (bActive && Index > 0) { --Index; } }
	void Skip() { bActive = false; bFinished = true; }
	bool IsActive() const { return bActive; }
	bool IsFinished() const { return bFinished; }
	int32 GetIndex() const { return Index; }
	static bool IsDone();
	static void SetDone(bool bDone);

private:
	int32 Index = 0;
	bool bActive = false;
	bool bFinished = false;
};

/**
 * BT-132: the bottom guide bar: the status line (what to do next, in plain words) above five big buttons (Build, Add, Look,
 * Time and weather, Share) and a "?" for the tour. The owner of the bar supplies what the buttons do and what state the app is in.
 */
UCLASS()
class TWINARCHITECT_API UTAGuideBar : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	TFunction<void(ETAGuideAction)> OnAction;
	TFunction<FTAHintState()> StateProvider;
	TFunction<void()> OnHelp;
	/** When this returns true the bar hides itself (cinematic / showcase mode). */
	TFunction<bool()> ShouldHide;

	/** The "Names" switch (building names over the 3D buildings): the owner turns the names on or off. */
	TFunction<void(bool /*bOn*/)> OnToggleNames;
	void SetNamesOn(bool bOn);
	/** 0 off, 1 smart (a tiered few + the hovered / selected name), 2 hover only. The button cycles them. */
	TFunction<void(int32 /*Mode*/)> OnNamesModeChanged;
	void SetNamesMode(int32 Mode);
	int32 GetNamesMode() const { return NamesMode; }
	bool AreNamesOn() const { return bNamesOn; }

	/** BT-132: the bar can be hidden (the "v" button) and brought back from a small tab; remembered in the user ini. */
	void SetCollapsed(bool bInCollapsed, bool bSave = true);
	bool IsCollapsed() const { return bCollapsed; }
	void ToggleCollapsed() { SetCollapsed(!bCollapsed); }
	static bool LoadCollapsed();

	/** Same as pressing the button. */
	void Press(ETAGuideAction Action) { if (OnAction) { OnAction(Action); } }
	void RefreshHint();
	const FString& GetHint() const { return HintShown; }
	int32 GetButtonCount() const { return ButtonCount; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildTree();

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HintText;
	UPROPERTY(Transient)
	TObjectPtr<class UWidget> FullCard;
	UPROPERTY(Transient)
	TObjectPtr<class UWidget> TabChip;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NamesLabel;
	bool bNamesOn = true;
	int32 NamesMode = 1;
	bool bCollapsed = false;
	void ApplyCollapsed();
	FString HintShown;
	float SinceRefresh = 1.f;
	int32 ButtonCount = 0;
};

/** BT-132: the first-run tour: a centred card with 4 steps (pick a place, add, change the look, save), Back / Next / Skip. Shown once. */
UCLASS()
class TWINARCHITECT_API UTATourOverlay : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	/** Starts at step 1 and shows the card. */
	void StartTour();
	void NextStep();
	void BackStep();
	void SkipTour();
	bool IsShowing() const { return Tour.IsActive(); }
	int32 GetStepIndex() const { return Tour.GetIndex(); }
	FString GetTitleShown() const { return TitleShown; }
	TFunction<void()> OnClosed;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();
	void Refresh();

	FTATourState Tour;
	FString TitleShown;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> Body;
};
