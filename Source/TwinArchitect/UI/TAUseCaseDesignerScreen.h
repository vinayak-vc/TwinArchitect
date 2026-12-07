#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "UI/TAWidgetBase.h"
#include "Rules/TAUseCaseDesigner.h"
#include "TAUseCaseDesignerScreen.generated.h"

class UTARuleSubsystem;
class UVerticalBox;
class UHorizontalBox;
class UTextBlock;
class UWidget;

/**
 * G2-02..G2-09 (BT-97..BT-104): the Use Case Designer screen. A full-screen light-theme page over the map: header, a sub-header with the
 * Build / Deploy & Monitor tabs, the use-case dropdown, the Draft / Deployed chip and + New / Test run / Deploy; the Build tab has the
 * blueprints and the details form (left), the WHEN / IF / THEN flow (centre), the building blocks, target KPIs, connected data and
 * test & activity (right); the Deploy & Monitor tab lists deployed use cases with live state, the fired-trigger timeline, work orders and
 * the action log. All logic is in FTAUseCaseDesigner / FTAMonitorModel / FTARuleEngine; this widget only shows it and forwards clicks.
 * Event-driven: the content is rebuilt after each action, never per tick (a light timer refreshes the live panels once a second while open).
 * Everything the screen does is simulated (no real system is contacted): the actions say "Simulated in this version".
 */
UCLASS()
class TWINARCHITECT_API UTAUseCaseDesignerScreen : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	static constexpr float LeftWidth = 280.f;
	static constexpr float RightWidth = 300.f;

	void SetRules(UTARuleSubsystem* InRules);
	/** Opens the screen; OpenUseCase (optional) selects that use case. */
	void ShowScreen(const FGuid& OpenUseCase = FGuid());
	void HideScreen();
	bool IsShowing() const { return bShowing; }
	/** 0 = Build, 1 = Deploy & Monitor. */
	void SelectTab(int32 Tab);
	int32 GetTab() const { return Tab; }

	FTAUseCaseDesigner* GetDesigner() const;

	// The actions the buttons run (public so tests can drive the screen exactly like a click).
	void ActionNewBlank();
	void ActionNewFromBlueprint(const FName& BlueprintId);
	void ActionOpen(const FGuid& UseCaseId);
	void ActionTestRun();
	void ActionDeployToggle();
	void ActionRedeploy();
	void ActionRevert();
	void ActionAddAction(ETARuleActionKind Kind);
	void ActionAddTrigger(ETARuleTriggerKind Kind);
	void ActionRemoveAction(int32 Index);
	void ActionMoveAction(int32 Index, int32 Delta);
	void ActionAddCondition();
	void ActionRemoveCondition(int32 Index);
	void ActionToggleLogic();
	void ActionPauseResume(const FGuid& UseCaseId);
	void ActionRunNow(const FGuid& UseCaseId);
	void ActionAdvanceWorkOrder(const FGuid& WorkOrderId);
	void ActionSelectMonitor(const FGuid& UseCaseId);
	/** Rebuilds the content from the current state. */
	void Refresh();

	TFunction<void()> OnClose;
	/** What the last Deploy / Test did, for the toast (also shown through UTAToastSubsystem). */
	FString GetLastMessage() const { return LastMessage; }

	// What is on screen (for tests).
	int32 GetBlocksShown() const { return BlocksShown; }
	int32 GetBlueprintRowsShown() const { return BlueprintRowsShown; }
	int32 GetLiveBadgesShown() const { return LiveBadgesShown; }
	int32 GetPaletteTilesShown() const { return PaletteTilesShown; }
	int32 GetLogLinesShown() const { return LogLinesShown; }
	int32 GetMonitorCardsShown() const { return MonitorCardsShown; }
	int32 GetKpiTilesShown() const { return KpiTilesShown; }
	int32 GetConnectedShown() const { return ConnectedShown; }
	int32 GetWorkOrdersShown() const { return WorkOrdersShown; }
	bool IsRedeployBarShown() const { return bRedeployBar; }
	FString GetStatusChipShown() const { return StatusChipShown; }
	FString GetDeployButtonShown() const { return DeployButtonShown; }
	FString GetTitleShown() const { return TitleShown; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void BuildTree();
	void BuildTopBar(UVerticalBox* Into);
	void BuildSubBar(UVerticalBox* Into);
	UWidget* BuildLeft();
	UWidget* BuildCentre();
	UWidget* BuildRight();
	UWidget* BuildMonitor();
	bool Tick1s(float);
	void Done(const FString& Message, bool bError = false);
	void Sync();

	bool bShowing = false;
	int32 Tab = 0;
	FGuid SelectedMonitor;
	FString LastMessage;
	bool bHintShown = false;
	FTSTicker::FDelegateHandle TickerHandle;
	TWeakObjectPtr<UTARuleSubsystem> Rules;
	bool bRefreshing = false;
	bool bTestPass = true;
	bool bTestSim = false;
	int32 LastActivityCount = 0;

	int32 BlocksShown = 0, BlueprintRowsShown = 0, LiveBadgesShown = 0, PaletteTilesShown = 0, LogLinesShown = 0, MonitorCardsShown = 0;
	int32 KpiTilesShown = 0, ConnectedShown = 0, WorkOrdersShown = 0;
	bool bRedeployBar = false;
	FString StatusChipShown, DeployButtonShown, TitleShown;

	UPROPERTY(Transient) TObjectPtr<UVerticalBox> Root;
};
