#include "UI/TAUseCaseDesignerScreen.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rules/TARuleSubsystem.h"
#include "Twin/TADesignerLink.h"
#include "UI/TAFloodInsightsDrawer.h"
#include "UI/TAScreenControls.h"
#include "UI/TAStyledControls.h"
#include "UI/TAToastSubsystem.h"
#include "UI/TAUITheme.h"
#include "UI/TAScreenUi.h"


void UTAUseCaseDesignerScreen::SetRules(UTARuleSubsystem* InRules) { Rules = InRules; }

FTAUseCaseDesigner* UTAUseCaseDesignerScreen::GetDesigner() const
{
	return Rules.IsValid() ? &Rules->GetDesigner() : nullptr;
}

TSharedRef<SWidget> UTAUseCaseDesignerScreen::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTAUseCaseDesignerScreen::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	UBorder* Back = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("DesignerBackdrop"));
	Back->SetBrush(TAStyledControls::MakeRoundedBrush(UTAUITheme::PageColour(), UTAUITheme::PageColour(), 0.f, 0.f));
	WidgetTree->RootWidget = Back;
	Root = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("DesignerRoot"));
	Back->SetContent(Root);
	SetVisibility(ESlateVisibility::Collapsed);
}

void UTAUseCaseDesignerScreen::NativeConstruct()
{
	Super::NativeConstruct();
	if (!TickerHandle.IsValid())
	{
		TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UTAUseCaseDesignerScreen::Tick1s), 1.0f);
	}
}

void UTAUseCaseDesignerScreen::NativeDestruct()
{
	if (TickerHandle.IsValid()) { FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle); TickerHandle.Reset(); }
	Super::NativeDestruct();
}

bool UTAUseCaseDesignerScreen::Tick1s(float)
{
	if (!bShowing || !Rules.IsValid()) { return true; }
	const int32 Count = Rules->GetEngine().GetActivity().Num();
	if (Tab == 1 || Count != LastActivityCount) { Refresh(); }
	return true;
}

void UTAUseCaseDesignerScreen::ShowScreen(const FGuid& OpenUseCase)
{
	if (!Rules.IsValid()) { return; }
	if (!Root) { TakeWidget(); } // builds the widget tree
	FTAUseCaseDesigner& D = Rules->GetDesigner();
	if (OpenUseCase.IsValid()) { D.Open(OpenUseCase); }
	else if (!D.HasUseCase() && Rules->GetEngine().GetUseCases().Num() > 0) { D.Open(Rules->GetEngine().GetUseCases()[0].Id); }
	bShowing = true;
	SetVisibility(ESlateVisibility::Visible);
	Refresh();
	if (!bHintShown)
	{
		bHintShown = true;
		if (UGameInstance* GI = (GetWorld() ? GetWorld()->GetGameInstance() : nullptr)) { if (UTAToastSubsystem* T = GI->GetSubsystem<UTAToastSubsystem>()) { T->Show(TEXT("Build a rule, press Deploy, then open Deploy & Monitor to see it on the map"), ETAToastKind::Info, 6.f); } }
	}
}

void UTAUseCaseDesignerScreen::HideScreen()
{
	if (!bShowing) { return; }
	bShowing = false;
	SetVisibility(ESlateVisibility::Collapsed);
	if (UWorld* W = GetWorld()) { FTADesignerLink::NotifyDesignerClosed(W); }
	if (OnClose) { OnClose(); }
}

void UTAUseCaseDesignerScreen::SelectTab(int32 InTab)
{
	Tab = FMath::Clamp(InTab, 0, 1);
	Refresh();
}

void UTAUseCaseDesignerScreen::Sync()
{
	if (Rules.IsValid() && Rules->GetDesigner().HasUseCase()) { Rules->SaveToProject(Rules->GetDesigner().Get()); }
}

void UTAUseCaseDesignerScreen::Done(const FString& Message, bool bError)
{
	LastMessage = Message;
	if (UGameInstance* GI = (GetWorld() ? GetWorld()->GetGameInstance() : nullptr)) { if (UTAToastSubsystem* T = GI->GetSubsystem<UTAToastSubsystem>()) { T->Show(Message, bError ? ETAToastKind::Error : ETAToastKind::Success, 4.f); } }
}

// ---------------------------------------------------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------------------------------------------------

#define TA_DESIGNER_OR_RETURN FTAUseCaseDesigner* D = GetDesigner(); if (!D) { return; }

void UTAUseCaseDesignerScreen::ActionNewBlank() { TA_DESIGNER_OR_RETURN D->NewBlank(); Sync(); Refresh(); }
void UTAUseCaseDesignerScreen::ActionNewFromBlueprint(const FName& Id)
{
	TA_DESIGNER_OR_RETURN
	// A blueprint with an instance opens that instance; otherwise a new draft is created from it.
	if (const FTAUseCaseDef* Existing = FTABlueprintLibrary::FindInstance(Id, D->ListUseCases())) { D->Open(Existing->Id); }
	else { D->NewFromBlueprint(Id, Rules->GetEngine().GetUseCases().Num() > 0 ? FString() : FString(TEXT("district:west-bay"))); Sync(); }
	Refresh();
}
void UTAUseCaseDesignerScreen::ActionOpen(const FGuid& Id) { TA_DESIGNER_OR_RETURN D->Open(Id); Refresh(); }
void UTAUseCaseDesignerScreen::ActionTestRun() { TA_DESIGNER_OR_RETURN D->TestRun(bTestPass, bTestSim); Sync(); Refresh(); }

void UTAUseCaseDesignerScreen::ActionDeployToggle()
{
	TA_DESIGNER_OR_RETURN
	if (D->Get().Status == ETAUseCaseStatus::Draft)
	{
		TArray<FString> Problems;
		if (D->Deploy(Problems)) { Done(D->GetDeployToast(UTARuleSubsystem::DistrictDisplayName(D->Get().DeployToDistrictId))); }
		else { Done(FString::Join(Problems, TEXT("; ")), true); }
	}
	else { D->Undeploy(); Done(FString::Printf(TEXT("\"%s\" undeployed"), *D->Get().Name)); }
	Sync();
	Refresh();
}

void UTAUseCaseDesignerScreen::ActionRedeploy()
{
	TA_DESIGNER_OR_RETURN
	TArray<FString> Problems;
	if (D->Deploy(Problems)) { Done(D->GetDeployToast(UTARuleSubsystem::DistrictDisplayName(D->Get().DeployToDistrictId))); } else { Done(FString::Join(Problems, TEXT("; ")), true); }
	Sync();
	Refresh();
}

void UTAUseCaseDesignerScreen::ActionRevert() { TA_DESIGNER_OR_RETURN D->RevertToDeployed(); Sync(); Refresh(); }
void UTAUseCaseDesignerScreen::ActionAddAction(ETARuleActionKind Kind) { TA_DESIGNER_OR_RETURN D->ApplyPaletteAction(Kind); Sync(); Refresh(); }
void UTAUseCaseDesignerScreen::ActionAddTrigger(ETARuleTriggerKind Kind) { TA_DESIGNER_OR_RETURN D->ApplyPaletteTrigger(Kind, true); Sync(); Refresh(); }
void UTAUseCaseDesignerScreen::ActionRemoveAction(int32 I) { TA_DESIGNER_OR_RETURN D->RemoveAction(I); Sync(); Refresh(); }
void UTAUseCaseDesignerScreen::ActionMoveAction(int32 I, int32 Delta) { TA_DESIGNER_OR_RETURN D->MoveAction(I, I + Delta); Sync(); Refresh(); }
void UTAUseCaseDesignerScreen::ActionAddCondition() { TA_DESIGNER_OR_RETURN D->AddCondition(); Sync(); Refresh(); }
void UTAUseCaseDesignerScreen::ActionRemoveCondition(int32 I) { TA_DESIGNER_OR_RETURN D->RemoveCondition(I); Sync(); Refresh(); }
void UTAUseCaseDesignerScreen::ActionToggleLogic() { TA_DESIGNER_OR_RETURN D->ToggleConditionLogic(); Sync(); Refresh(); }

void UTAUseCaseDesignerScreen::ActionPauseResume(const FGuid& Id)
{
	if (!Rules.IsValid()) { return; }
	const FTAUseCaseDef* UC = Rules->GetEngine().Find(Id);
	if (!UC) { return; }
	if (UC->Status == ETAUseCaseStatus::Paused) { Rules->GetEngine().Resume(Id); } else { Rules->GetEngine().Pause(Id); }
	if (FTAUseCaseDesigner* D = GetDesigner()) { if (D->Get().Id == Id) { D->Open(Id); } }
	Refresh();
}

void UTAUseCaseDesignerScreen::ActionRunNow(const FGuid& Id)
{
	if (!Rules.IsValid()) { return; }
	Rules->GetEngine().FireManual(Id);
	Refresh();
}

void UTAUseCaseDesignerScreen::ActionAdvanceWorkOrder(const FGuid& Id)
{
	if (!Rules.IsValid()) { return; }
	for (FTAWorkOrder O : Rules->GetWorkOrders())
	{
		if (O.Id != Id) { continue; }
		const ETAWorkOrderStatus To = O.Status == ETAWorkOrderStatus::Open ? ETAWorkOrderStatus::InProgress : ETAWorkOrderStatus::Done;
		if (FTAMonitorModel::Advance(O, To))
		{
			if (UGameInstance* GI = (GetWorld() ? GetWorld()->GetGameInstance() : nullptr)) { if (UTAProjectSubsystem* P = GI->GetSubsystem<UTAProjectSubsystem>()) { P->UpsertWorkOrder(O); } }
		}
		break;
	}
	Refresh();
}

void UTAUseCaseDesignerScreen::ActionSelectMonitor(const FGuid& Id) { SelectedMonitor = Id; Refresh(); }

// ---------------------------------------------------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------------------------------------------------

void UTAUseCaseDesignerScreen::Refresh()
{
	using namespace TADesignerUi;
	if (!bShowing || !WidgetTree || !Root || !Rules.IsValid() || bRefreshing) { return; }
	bRefreshing = true;
	BlocksShown = BlueprintRowsShown = LiveBadgesShown = PaletteTilesShown = LogLinesShown = MonitorCardsShown = KpiTilesShown = ConnectedShown = WorkOrdersShown = 0;
	bRedeployBar = false;
	LastActivityCount = Rules->GetEngine().GetActivity().Num();
	Root->ClearChildren();
	BuildTopBar(Root);
	BuildSubBar(Root);
	UHorizontalBox* Body = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	auto Fill = [](UHorizontalBoxSlot* S) { if (S) { S->SetVerticalAlignment(VAlign_Fill); } };
	if (Tab == 0)
	{
		GWrapAt = LeftWidth - 56.f;
		UWidget* Left = BuildLeft();
		GWrapAt = 0.f;
		Fill(AddH(Body, Sized(WidgetTree, Left, LeftWidth), FMargin(10.f, 10.f, 5.f, 10.f)));
		Fill(AddH(Body, BuildCentre(), FMargin(5.f, 10.f, 5.f, 10.f), true));
		GWrapAt = RightWidth - 56.f;
		UWidget* Right = BuildRight();
		GWrapAt = 0.f;
		Fill(AddH(Body, Sized(WidgetTree, Right, RightWidth), FMargin(5.f, 10.f, 10.f, 10.f)));
	}
	else
	{
		Fill(AddH(Body, BuildMonitor(), FMargin(10.f), true));
	}
	if (UVerticalBoxSlot* S = Root->AddChildToVerticalBox(Body)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
	bRefreshing = false;
}

void UTAUseCaseDesignerScreen::BuildTopBar(UVerticalBox* Into)
{
	using namespace TADesignerUi;
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	UHorizontalBox* H = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	const FString BackLabel = FTADesignerLink::BackLabel(FTADesignerLink::GetPendingReturn());
	AddH(H, Btn(WidgetTree, BackLabel.IsEmpty() ? TEXT("< Back to console") : BackLabel, Th->Neutral, Th->TextPrimary, [this]() { HideScreen(); }), FMargin(12.f, 8.f, 16.f, 8.f));
	UVerticalBox* T = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	AddV(T, Txt(WidgetTree, TEXT("Use Case Designer"), UTAUITheme::TextSizeTitle, Th->TextPrimary, true, false), FMargin(0.f));
	AddV(T, Txt(WidgetTree, TEXT("No-code scenario & rule builder"), UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), FMargin(0.f));
	AddH(H, T, FMargin(0.f), true);
	FTAUseCaseDesigner* D = GetDesigner();
	const FString District = UTARuleSubsystem::DistrictDisplayName(D && D->HasUseCase() ? D->Get().DeployToDistrictId : FString(TEXT("district:west-bay")));
	AddH(H, Txt(WidgetTree, FString::Printf(TEXT("Use Case Designer - %s"), *District), UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), FMargin(0.f, 0.f, 14.f, 0.f));
	AddV(Into, H, FMargin(0.f));
}

void UTAUseCaseDesignerScreen::BuildSubBar(UVerticalBox* Into)
{
	using namespace TADesignerUi;
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	FTAUseCaseDesigner* D = GetDesigner();
	UHorizontalBox* H = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddH(H, Pill(WidgetTree, TEXT("UC"), Th->Accent), FMargin(12.f, 0.f, 8.f, 0.f));
	TitleShown = D && D->HasUseCase() ? D->Get().Name : FString(TEXT("No use case"));
	UVerticalBox* T = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	AddV(T, Txt(WidgetTree, TitleShown, UTAUITheme::TextSizeBody, Th->TextPrimary, true, false), FMargin(0.f));
	AddV(T, Txt(WidgetTree, D && D->HasUseCase() ? D->Get().Sector : FString(TEXT("Press + New or choose a blueprint")), UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), FMargin(0.f));
	AddH(H, T, FMargin(0.f, 0.f, 16.f, 0.f));
	AddH(H, Btn(WidgetTree, TEXT("Build"), Tab == 0 ? Th->Accent : Th->Neutral, Tab == 0 ? FLinearColor::White : Th->TextPrimary, [this]() { SelectTab(0); }), FMargin(0.f, 0.f, 4.f, 0.f));
	AddH(H, Btn(WidgetTree, TEXT("Deploy & Monitor"), Tab == 1 ? Th->Accent : Th->Neutral, Tab == 1 ? FLinearColor::White : Th->TextPrimary, [this]() { SelectTab(1); }), FMargin(0.f, 0.f, 16.f, 0.f));
	// The use-case dropdown.
	TArray<FString> Names;
	FString Selected;
	TArray<FTAUseCaseDef> All = D ? D->ListUseCases() : TArray<FTAUseCaseDef>();
	for (const FTAUseCaseDef& UC : All)
	{
		Names.Add(UC.Name);
		if (D && UC.Id == D->Get().Id) { Selected = UC.Name; }
	}
	if (Names.Num() > 0)
	{
		AddH(H, Sized(WidgetTree, Choice(WidgetTree, Names, Selected, [this, All](const FString& Name)
		{
			for (const FTAUseCaseDef& UC : All) { if (UC.Name == Name) { ActionOpen(UC.Id); return; } }
		}), 260.f), FMargin(0.f, 0.f, 10.f, 0.f));
	}
	const bool bDeployed = D && D->HasUseCase() && D->Get().Status != ETAUseCaseStatus::Draft;
	StatusChipShown = D ? D->GetStatusChipText() : FString(TEXT("Draft"));
	AddH(H, Pill(WidgetTree, FString::Printf(TEXT("%s %s"), TEXT("*"), *StatusChipShown), bDeployed ? Green : Grey), FMargin(0.f, 0.f, 12.f, 0.f));
	AddH(H, WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass()), FMargin(0.f), true);
	AddH(H, Btn(WidgetTree, TEXT("+ New"), Th->Neutral, Th->TextPrimary, [this]() { ActionNewBlank(); }), FMargin(0.f, 0.f, 6.f, 0.f));
	AddH(H, Btn(WidgetTree, bTestPass ? TEXT("test: conditions pass") : TEXT("test: conditions fail"), Th->Neutral, Th->TextMuted, [this]() { bTestPass = !bTestPass; Refresh(); }), FMargin(0.f, 0.f, 4.f, 0.f));
	AddH(H, Btn(WidgetTree, bTestSim ? TEXT("with simulation") : TEXT("dry run only"), Th->Neutral, Th->TextMuted, [this]() { bTestSim = !bTestSim; Refresh(); }), FMargin(0.f, 0.f, 6.f, 0.f));
	AddH(H, Btn(WidgetTree, TEXT("> Test run"), Th->Neutral, Th->TextPrimary, [this]() { ActionTestRun(); }, D && D->HasUseCase()), FMargin(0.f, 0.f, 6.f, 0.f));
	TArray<FString> Problems;
	const bool bCanDeploy = D && D->HasUseCase() && (bDeployed || D->CanDeploy(Problems));
	DeployButtonShown = bDeployed ? TEXT("Undeploy") : TEXT("Deploy");
	UTAInsightsButton* DeployBtn = Btn(WidgetTree, FString(bDeployed ? TEXT("Undeploy") : TEXT("Deploy")), bDeployed ? Red : Green, FLinearColor::White, [this]() { ActionDeployToggle(); }, bCanDeploy);
	if (D && !bCanDeploy) { DeployBtn->SetToolTipText(FText::FromString(D->GetDeployTooltip())); }
	AddH(H, DeployBtn, FMargin(0.f, 0.f, 12.f, 0.f));
	UBorder* Bar = Card(WidgetTree, H, Th, FMargin(0.f, 8.f));
	AddV(Into, Bar, FMargin(0.f));
}

UWidget* UTAUseCaseDesignerScreen::BuildLeft()
{
	using namespace TADesignerUi;
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	FTAUseCaseDesigner* D = GetDesigner();
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	AddV(V, Txt(WidgetTree, TEXT("URBAN BLUEPRINTS"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 0.f, 0.f, 4.f));
	const TArray<FTAUseCaseDesigner::FBlueprintRow> Rows = D ? D->GetBlueprintRows() : TArray<FTAUseCaseDesigner::FBlueprintRow>();
	for (const FTAUseCaseDesigner::FBlueprintRow& R : Rows)
	{
		++BlueprintRowsShown;
		const bool bSel = D && D->HasUseCase() && D->Get().BlueprintId == R.Id;
		UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UVerticalBox* Txts = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		AddV(Txts, Txt(WidgetTree, R.Title, UTAUITheme::TextSizeBody, bSel ? FLinearColor::White : Th->TextPrimary, true, true), FMargin(0.f));
		AddV(Txts, Txt(WidgetTree, R.Sector, UTAUITheme::TextSizeCaption, bSel ? FLinearColor(0.9f, 0.92f, 1.f) : Th->TextMuted, false, true), FMargin(0.f));
		AddH(Line, Txts, FMargin(0.f), true);
		if (R.bLive) { ++LiveBadgesShown; AddH(Line, Pill(WidgetTree, TEXT("LIVE"), Green), FMargin(6.f, 0.f, 0.f, 0.f)); }
		const FName Id = R.Id;
		UTAInsightsButton* B = RowButton(WidgetTree, Line, bSel ? Th->Accent : Th->Neutral, [this, Id]() { ActionNewFromBlueprint(Id); });
		B->SetToolTipText(FText::FromString(R.bHasInstance ? TEXT("Open this use case") : TEXT("Create from blueprint")));
		AddV(V, B, FMargin(0.f, 0.f, 0.f, 3.f));
	}
	AddV(V, Txt(WidgetTree, TEXT("USE CASE DETAILS"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 12.f, 0.f, 4.f));
	if (D && D->HasUseCase())
	{
		AddV(V, Txt(WidgetTree, TEXT("NAME"), UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), FMargin(0.f, 0.f, 0.f, 2.f));
		AddV(V, Sized(WidgetTree, Field(WidgetTree, Th, D->Get().Name, TEXT("Name (required)"), [this](const FString& T) { if (FTAUseCaseDesigner* X = GetDesigner()) { X->SetName(T); Sync(); Refresh(); } }), 0.f, 32.f));
		AddV(V, Txt(WidgetTree, TEXT("SECTOR"), UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), FMargin(0.f, 0.f, 0.f, 2.f));
		AddV(V, Choice(WidgetTree, FTAUseCaseDesigner::GetSectors(), D->Get().Sector, [this](const FString& S) { if (FTAUseCaseDesigner* X = GetDesigner()) { X->SetSector(S); Sync(); } }));
		AddV(V, Txt(WidgetTree, TEXT("DEPLOY TO"), UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), FMargin(0.f, 0.f, 0.f, 2.f));
		const FString DistrictName = UTARuleSubsystem::DistrictDisplayName(D->Get().DeployToDistrictId.IsEmpty() ? FString(TEXT("district:west-bay")) : D->Get().DeployToDistrictId);
		AddV(V, Choice(WidgetTree, { UTARuleSubsystem::DistrictDisplayName(TEXT("district:west-bay")) }, DistrictName, [this](const FString&) { if (FTAUseCaseDesigner* X = GetDesigner()) { X->SetDeployTo(TEXT("district:west-bay")); Sync(); } }));
		AddV(V, Txt(WidgetTree, TEXT("BUSINESS OBJECTIVE"), UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), FMargin(0.f, 0.f, 0.f, 2.f));
		AddV(V, Sized(WidgetTree, Field(WidgetTree, Th, D->Get().Objective, TEXT("What should this achieve?"), [this](const FString& T) { if (FTAUseCaseDesigner* X = GetDesigner()) { X->SetObjective(T); Sync(); } }), 0.f, 32.f));
	}
	else { AddV(V, Txt(WidgetTree, TEXT("Choose a blueprint above or press + New."), UTAUITheme::TextSizeBody, Th->TextMuted)); }
	Scroll->AddChild(V);
	return Card(WidgetTree, Scroll, Th);
}

UWidget* UTAUseCaseDesignerScreen::BuildCentre()
{
	using namespace TADesignerUi;
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	FTAUseCaseDesigner* D = GetDesigner();
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	if (!D || !D->HasUseCase())
	{
		AddV(V, Txt(WidgetTree, TEXT("BEHAVIOUR & LOGIC FLOW"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false));
		AddV(V, Txt(WidgetTree, TEXT("No use case is open."), UTAUITheme::TextSizeBody, Th->TextMuted));
		Scroll->AddChild(V);
		return Card(WidgetTree, Scroll, Th);
	}
	const FTAUseCaseDef& UC = D->Get();
	BlocksShown = D->GetBlockCount();
	UHorizontalBox* Head = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddH(Head, Txt(WidgetTree, TEXT("BEHAVIOUR & LOGIC FLOW"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f), true);
	AddH(Head, Txt(WidgetTree, Plural(BlocksShown, TEXT("block"), TEXT("blocks")), UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), FMargin(0.f));
	AddV(V, Head);

	// "Changes not deployed" bar.
	if (D->NeedsRedeploy())
	{
		bRedeployBar = true;
		UHorizontalBox* Bar = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		AddH(Bar, Txt(WidgetTree, TEXT("Changes not deployed - Redeploy"), UTAUITheme::TextSizeBody, Th->TextPrimary, true, false), FMargin(0.f, 0.f, 10.f, 0.f), true);
		AddH(Bar, Btn(WidgetTree, TEXT("Redeploy"), Amber, FLinearColor::White, [this]() { ActionRedeploy(); }), FMargin(0.f, 0.f, 6.f, 0.f));
		AddH(Bar, Btn(WidgetTree, TEXT("Revert to deployed"), Th->Neutral, Th->TextPrimary, [this]() { ActionRevert(); }), FMargin(0.f));
		AddV(V, Card(WidgetTree, Bar, Th, FMargin(8.f)));
	}

	// ---- WHEN ----
	AddV(V, Txt(WidgetTree, FTAUseCaseDesigner::GetBlockCaption(0), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 4.f, 0.f, 4.f));
	{
		UVerticalBox* C = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		UHorizontalBox* Top = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		AddH(Top, Pill(WidgetTree, TEXT("WHEN"), Blue), FMargin(0.f, 0.f, 8.f, 0.f));
		TArray<FString> KindNames;
		for (const FTABlockDescriptor& T : FTAUseCaseDesigner::GetPaletteTriggers()) { KindNames.Add(T.Title); }
		const FTABlockDescriptor* Cur = FTARuleCatalogue::FindTrigger(UC.Trigger.Kind);
		AddH(Top, Choice(WidgetTree, KindNames, Cur ? Cur->Title : FString(), [this](const FString& Title)
		{
			for (const FTABlockDescriptor& T : FTAUseCaseDesigner::GetPaletteTriggers()) { if (T.Title == Title) { ActionAddTrigger(T.TriggerKind); return; } }
		}), FMargin(0.f), true);
		AddV(C, Top, FMargin(0.f, 0.f, 0.f, 6.f));
		UHorizontalBox* Params = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		switch (UC.Trigger.Kind)
		{
		case ETARuleTriggerKind::SensorThreshold:
			AddH(Params, Choice(WidgetTree, SourceOptions(*Rules->GetFeeds()), SourceLabel(*Rules->GetFeeds(), UC.Trigger.SourceId), [this](const FString& L) { if (FTAUseCaseDesigner* X = GetDesigner()) { X->SetTriggerSource(SourceIdOf(L)); Sync(); Refresh(); } }), FMargin(0.f, 0.f, 6.f, 0.f), true);
			AddH(Params, Choice(WidgetTree, OperatorOptions(), OperatorName(UC.Trigger.Operator), [this](const FString& N) { if (FTAUseCaseDesigner* X = GetDesigner()) { X->SetTriggerOperator(OperatorFromName(N)); Sync(); Refresh(); } }), FMargin(0.f, 0.f, 6.f, 0.f));
			AddH(Params, Sized(WidgetTree, Field(WidgetTree, Th, Num(UC.Trigger.Value), TEXT("value"), [this](const FString& T) { if (FTAUseCaseDesigner* X = GetDesigner()) { X->SetTriggerValue(T.IsNumeric() ? FCString::Atod(*T) : NAN); Sync(); Refresh(); } }), 80.f, 32.f), FMargin(0.f, 0.f, 6.f, 0.f));
			AddH(Params, Txt(WidgetTree, UC.Trigger.Unit, UTAUITheme::TextSizeBody, Th->TextMuted, false, false), FMargin(0.f));
			break;
		case ETARuleTriggerKind::Schedule:
			AddH(Params, Choice(WidgetTree, { TEXT("every N minutes"), TEXT("daily at") }, UC.Trigger.ScheduleKind == ETAScheduleKind::DailyAt ? TEXT("daily at") : TEXT("every N minutes"), [this](const FString& N)
			{
				if (FTAUseCaseDesigner* X = GetDesigner()) { const FTARuleTrigger& T = X->Get().Trigger; X->SetSchedule(N == TEXT("daily at") ? ETAScheduleKind::DailyAt : ETAScheduleKind::EveryNMinutes, T.EveryMin, T.DailyAt); Sync(); Refresh(); }
			}), FMargin(0.f, 0.f, 6.f, 0.f));
			AddH(Params, Sized(WidgetTree, Field(WidgetTree, Th, UC.Trigger.ScheduleKind == ETAScheduleKind::DailyAt ? UC.Trigger.DailyAt : FString::FromInt(UC.Trigger.EveryMin), TEXT("N min / HH:MM"), [this](const FString& T)
			{
				if (FTAUseCaseDesigner* X = GetDesigner())
				{
					const FTARuleTrigger& Tr = X->Get().Trigger;
					if (Tr.ScheduleKind == ETAScheduleKind::DailyAt) { X->SetSchedule(Tr.ScheduleKind, Tr.EveryMin, T); } else { X->SetSchedule(Tr.ScheduleKind, FCString::Atoi(*T), Tr.DailyAt); }
					Sync(); Refresh();
				}
			}), 110.f, 32.f), FMargin(0.f));
			break;
		case ETARuleTriggerKind::SystemEvent:
			AddH(Params, Sized(WidgetTree, Field(WidgetTree, Th, UC.Trigger.EventName.IsNone() ? FString() : UC.Trigger.EventName.ToString(), TEXT("event name, e.g. flood.sim.complete"), [this](const FString& T) { if (FTAUseCaseDesigner* X = GetDesigner()) { X->SetSystemEvent(FName(*T.TrimStartAndEnd())); Sync(); Refresh(); } }), 0.f, 32.f), FMargin(0.f), true);
			break;
		case ETARuleTriggerKind::Manual:
			AddH(Params, Btn(WidgetTree, TEXT("Run now"), Blue, FLinearColor::White, [this, Id = UC.Id]() { ActionRunNow(Id); }, UC.Status == ETAUseCaseStatus::Deployed), FMargin(0.f));
			break;
		}
		AddV(C, Params, FMargin(0.f));
		if (UC.Trigger.Kind == ETARuleTriggerKind::SensorThreshold && UC.Trigger.Operator == ETARuleOperator::RiseInWindow)
		{
			AddV(C, Sized(WidgetTree, Field(WidgetTree, Th, FString::FromInt(UC.Trigger.WindowMin), TEXT("window (min)"), [this](const FString& T) { if (FTAUseCaseDesigner* X = GetDesigner()) { X->SetTriggerWindow(FCString::Atoi(*T)); Sync(); Refresh(); } }), 110.f, 32.f), FMargin(0.f, 6.f, 0.f, 0.f));
		}
		if (D->GetInvalidFields().Contains(TEXT("trigger.source"))) { AddV(C, Txt(WidgetTree, TEXT("Choose a trigger source"), UTAUITheme::TextSizeCaption, Red, false, false), FMargin(0.f, 4.f, 0.f, 0.f)); }
		AddV(V, Card(WidgetTree, C, Th), FMargin(0.f));
	}
	AddVLeft(V, Connector(WidgetTree, Th->Accent), FMargin(18.f, 2.f, 0.f, 2.f));

	// ---- IF ----
	AddV(V, Txt(WidgetTree, FTAUseCaseDesigner::GetBlockCaption(1), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 4.f, 0.f, 4.f));
	{
		UVerticalBox* C = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		UHorizontalBox* Top = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		AddH(Top, Pill(WidgetTree, TEXT("IF"), Amber), FMargin(0.f, 0.f, 8.f, 0.f));
		AddH(Top, Txt(WidgetTree, Plural(UC.Conditions.Conditions.Num(), TEXT("condition"), TEXT("conditions")), UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), FMargin(0.f), true);
		AddV(C, Top);
		for (int32 I = 0; I < UC.Conditions.Conditions.Num(); ++I)
		{
			const FTARuleCondition Cond = UC.Conditions.Conditions[I];
			if (I > 0)
			{
				AddV(C, Btn(WidgetTree, UC.Conditions.Logic == ETAConditionLogic::Any ? TEXT("OR") : TEXT("AND"), Th->AccentTint, Th->Accent, [this]() { ActionToggleLogic(); }), FMargin(0.f, 0.f, 0.f, 4.f));
			}
			UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			AddH(Row, Choice(WidgetTree, SourceOptions(*Rules->GetFeeds()), SourceLabel(*Rules->GetFeeds(), Cond.SourceId), [this, I](const FString& L)
			{
				if (FTAUseCaseDesigner* X = GetDesigner()) { FTARuleCondition N = X->Get().Conditions.Conditions[I]; N.SourceId = SourceIdOf(L); X->SetCondition(I, N); Sync(); Refresh(); }
			}), FMargin(0.f, 0.f, 4.f, 0.f), true);
			AddH(Row, Choice(WidgetTree, OperatorOptions(), OperatorName(Cond.Operator), [this, I](const FString& Name)
			{
				if (FTAUseCaseDesigner* X = GetDesigner()) { FTARuleCondition N = X->Get().Conditions.Conditions[I]; N.Operator = OperatorFromName(Name); X->SetCondition(I, N); Sync(); Refresh(); }
			}), FMargin(0.f, 0.f, 4.f, 0.f));
			AddH(Row, Sized(WidgetTree, Field(WidgetTree, Th, Num(Cond.Value), TEXT("value"), [this, I](const FString& T)
			{
				if (FTAUseCaseDesigner* X = GetDesigner()) { FTARuleCondition N = X->Get().Conditions.Conditions[I]; N.Value = T.IsNumeric() ? FCString::Atod(*T) : NAN; X->SetCondition(I, N); Sync(); Refresh(); }
			}), 70.f, 32.f), FMargin(0.f, 0.f, 4.f, 0.f));
			AddH(Row, Txt(WidgetTree, Cond.Unit, UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), FMargin(0.f, 0.f, 4.f, 0.f));
			AddH(Row, Btn(WidgetTree, TEXT("x"), Th->Neutral, Th->TextPrimary, [this, I]() { ActionRemoveCondition(I); }), FMargin(0.f));
			AddV(C, Row, FMargin(0.f, 0.f, 0.f, 4.f));
		}
		if (UC.Conditions.Conditions.Num() == 0) { AddV(C, Txt(WidgetTree, D->GetConditionsEmptyState(), UTAUITheme::TextSizeCaption, Th->TextMuted)); }
		AddV(C, Btn(WidgetTree, TEXT("+ Add condition"), Th->Neutral, Th->TextPrimary, [this]() { ActionAddCondition(); }), FMargin(0.f));
		AddV(V, Card(WidgetTree, C, Th), FMargin(0.f));
	}
	AddVLeft(V, Connector(WidgetTree, Th->Accent), FMargin(18.f, 2.f, 0.f, 2.f));

	// ---- THEN ----
	AddV(V, Txt(WidgetTree, FTAUseCaseDesigner::GetBlockCaption(2), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 4.f, 0.f, 4.f));
	{
		UVerticalBox* C = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		UHorizontalBox* Top = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		AddH(Top, Pill(WidgetTree, TEXT("THEN"), Green), FMargin(0.f, 0.f, 8.f, 0.f));
		AddH(Top, Txt(WidgetTree, Plural(UC.Actions.Num(), TEXT("action"), TEXT("actions")), UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), FMargin(0.f), true);
		AddV(C, Top);
		for (int32 I = 0; I < UC.Actions.Num(); ++I)
		{
			const FTARuleAction& A = UC.Actions[I];
			const FTABlockDescriptor* Desc = FTARuleCatalogue::FindAction(A.Kind);
			UVerticalBox* Item = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
			UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			UVerticalBox* Names = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
			AddV(Names, Txt(WidgetTree, FString::Printf(TEXT("%d. %s"), I + 1, Desc ? *Desc->Title : TEXT("Action")), UTAUITheme::TextSizeBody, Th->TextPrimary, true, false), FMargin(0.f));
			AddV(Names, Txt(WidgetTree, Desc ? Desc->Caption + TEXT("  (simulated)") : FString(), UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), FMargin(0.f));
			AddH(Row, Names, FMargin(0.f), true);
			AddH(Row, Btn(WidgetTree, TEXT("up"), Th->Neutral, Th->TextPrimary, [this, I]() { ActionMoveAction(I, -1); }, I > 0), FMargin(0.f, 0.f, 3.f, 0.f));
			AddH(Row, Btn(WidgetTree, TEXT("down"), Th->Neutral, Th->TextPrimary, [this, I]() { ActionMoveAction(I, 1); }, I + 1 < UC.Actions.Num()), FMargin(0.f, 0.f, 3.f, 0.f));
			AddH(Row, Btn(WidgetTree, TEXT("x"), Th->Neutral, Th->TextPrimary, [this, I]() { ActionRemoveAction(I); }), FMargin(0.f));
			AddV(Item, Row, FMargin(0.f, 0.f, 0.f, 3.f));
			if (Desc)
			{
				for (const FTAActionParam& P : Desc->Params)
				{
					UHorizontalBox* PR = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
					AddH(PR, Sized(WidgetTree, Txt(WidgetTree, P.Label, UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), 100.f), FMargin(10.f, 0.f, 4.f, 0.f));
					const FString Key = P.Key;
					AddH(PR, Sized(WidgetTree, Field(WidgetTree, Th, A.Params.FindRef(P.Key), P.Default, [this, I, Key](const FString& T)
					{
						FTAUseCaseDesigner* X = GetDesigner();
						if (X && !X->SetActionParam(I, Key, T)) { Done(TEXT("That value is not allowed (a team or crew must be a name, not contact details)."), true); }
						Sync(); Refresh();
					}), 0.f, 28.f), FMargin(0.f), true);
					AddV(Item, PR, FMargin(0.f, 0.f, 0.f, 2.f));
				}
			}
			AddV(C, Card(WidgetTree, Item, Th, FMargin(8.f)), FMargin(0.f, 0.f, 0.f, 4.f));
		}
		if (UC.Actions.Num() == 0) { AddV(C, Txt(WidgetTree, TEXT("Add at least one action from the building blocks."), UTAUITheme::TextSizeCaption, Red)); }
		AddV(V, Card(WidgetTree, C, Th), FMargin(0.f));
	}
	Scroll->AddChild(V);
	return Scroll;
}

UWidget* UTAUseCaseDesignerScreen::BuildRight()
{
	using namespace TADesignerUi;
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	FTAUseCaseDesigner* D = GetDesigner();
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());

	// ---- building blocks ----
	AddV(V, Txt(WidgetTree, TEXT("ADD BUILDING BLOCKS"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 0.f, 0.f, 4.f));
	AddV(V, Txt(WidgetTree, TEXT("TRIGGERS"), UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), FMargin(0.f, 0.f, 0.f, 2.f));
	for (const FTABlockDescriptor& T : FTAUseCaseDesigner::GetPaletteTriggers())
	{
		++PaletteTilesShown;
		UTAInsightsButton* B = TileButton(WidgetTree, T.Title, T.Caption, Th->Neutral, Th->TextPrimary, Th->TextMuted, [this, K = T.TriggerKind]() { ActionAddTrigger(K); }, D && D->HasUseCase());
		B->SetToolTipText(FText::FromString(T.Tooltip));
		AddV(V, B, FMargin(0.f, 0.f, 0.f, 2.f));
	}
	AddV(V, Txt(WidgetTree, TEXT("ACTIONS"), UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), FMargin(0.f, 6.f, 0.f, 2.f));
	for (const FTABlockDescriptor& A : FTAUseCaseDesigner::GetPaletteActions())
	{
		++PaletteTilesShown;
		UTAInsightsButton* B = TileButton(WidgetTree, A.Title, A.Caption + TEXT("  (simulated)"), Th->Neutral, Th->TextPrimary, Th->TextMuted, [this, K = A.ActionKind]() { ActionAddAction(K); }, D && D->HasUseCase());
		B->SetToolTipText(FText::FromString(A.Tooltip + TEXT("\nSimulated in this version.")));
		AddV(V, B, FMargin(0.f, 0.f, 0.f, 2.f));
	}

	if (D && D->HasUseCase())
	{
		// ---- target KPIs ----
		AddV(V, Txt(WidgetTree, TEXT("TARGET KPIS (declared goals, not measurements)"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 12.f, 0.f, 4.f));
		const TArray<FTAKpiTile> Tiles = D->GetKpiTiles();
		for (int32 I = 0; I < Tiles.Num(); ++I)
		{
			++KpiTilesShown;
			const FTAKpiTile& K = Tiles[I];
			UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			AddH(Row, Txt(WidgetTree, K.Label, UTAUITheme::TextSizeCaption, Th->TextPrimary, false, false), FMargin(0.f, 0.f, 4.f, 0.f), true);
			AddH(Row, Sized(WidgetTree, Field(WidgetTree, Th, K.Target, TEXT("target"), [this, I](const FString& T)
			{
				if (FTAUseCaseDesigner* X = GetDesigner()) { FTATargetKpi N = X->Get().TargetKpis[I]; N.Target = T; X->SetKpi(I, N); Sync(); Refresh(); }
			}), 64.f, 28.f), FMargin(0.f, 0.f, 4.f, 0.f));
			AddH(Row, Txt(WidgetTree, K.Unit, UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), FMargin(0.f));
			UVerticalBox* Cell = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
			AddV(Cell, Row, FMargin(0.f));
			if (K.bHasActual) { AddV(Cell, Txt(WidgetTree, FString::Printf(TEXT("measured: %s"), *K.Actual), UTAUITheme::TextSizeCaption, Green, false, false), FMargin(0.f)); }
			AddV(V, Card(WidgetTree, Cell, Th, FMargin(6.f)), FMargin(0.f, 0.f, 0.f, 3.f));
		}
		// ---- connected data ----
		AddV(V, Txt(WidgetTree, TEXT("CONNECTED DATA"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 10.f, 0.f, 4.f));
		for (const FTAConnectedSource& S : D->GetConnectedData())
		{
			++ConnectedShown;
			UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			AddH(Row, Pill(WidgetTree, S.State == ETASourceState::Live ? TEXT("live") : S.State == ETASourceState::Stale ? TEXT("stale") : TEXT("off"),
				S.State == ETASourceState::Live ? Green : S.State == ETASourceState::Stale ? Amber : Grey), FMargin(0.f, 0.f, 6.f, 0.f));
			AddH(Row, Txt(WidgetTree, S.Name, UTAUITheme::TextSizeCaption, Th->TextPrimary, false, false), FMargin(0.f, 0.f, 4.f, 0.f), true);
			AddH(Row, Txt(WidgetTree, S.Tag, UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f));
			AddV(V, Row, FMargin(0.f, 0.f, 0.f, 3.f));
		}
		// ---- test & activity ----
		AddV(V, Txt(WidgetTree, TEXT("TEST & ACTIVITY"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 10.f, 0.f, 4.f));
		AddV(V, Txt(WidgetTree, FString::Printf(TEXT("TRIGGERS FIRED %d    ACTIONS RUN %d"), D->GetTriggersFired(), D->GetActionsRun()), UTAUITheme::TextSizeCaption, Th->TextPrimary, true, false), FMargin(0.f, 0.f, 0.f, 4.f));
		const double Offset = Rules->GetLocalOffsetHours();
		const TArray<FString> Lines = D->GetLogLines(Offset);
		for (int32 I = FMath::Max(0, Lines.Num() - 40); I < Lines.Num(); ++I)
		{
			++LogLinesShown;
			const FString& L = Lines[I];
			const FLinearColor C = L.Contains(TEXT("failed")) ? Red : L.Contains(TEXT("Trigger fired")) ? Amber : L.Contains(TEXT("Action ok")) ? Green : Th->TextMuted;
			AddV(V, Txt(WidgetTree, L, UTAUITheme::TextSizeCaption, C), FMargin(0.f, 0.f, 0.f, 1.f));
		}
		UHorizontalBox* Btns = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		AddH(Btns, Btn(WidgetTree, TEXT("Clear"), Th->Neutral, Th->TextPrimary, [this]() { if (Rules.IsValid()) { Rules->GetEngine().ClearActivity(); Refresh(); } }), FMargin(0.f, 0.f, 6.f, 0.f));
		AddH(Btns, Btn(WidgetTree, TEXT("Export log"), Th->Neutral, Th->TextPrimary, [this]()
		{
			FTAUseCaseDesigner* X = GetDesigner();
			if (!X || !Rules.IsValid()) { return; }
			FString Name = X->Get().Name;
			for (TCHAR& C : Name) { if (!FChar::IsAlnum(C)) { C = TEXT('_'); } }
			const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Exports") / FString::Printf(TEXT("%s_activity.txt"), *Name));
			const bool bOk = FFileHelper::SaveStringToFile(Rules->GetEngine().ExportActivityText(X->Get().Id), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			Done(bOk ? FString::Printf(TEXT("Log exported to %s"), *Path) : FString(TEXT("Could not write the log")), !bOk);
		}), FMargin(0.f));
		AddV(V, Btns, FMargin(0.f, 6.f, 0.f, 0.f));
	}
	Scroll->AddChild(V);
	return Card(WidgetTree, Scroll, Th);
}

UWidget* UTAUseCaseDesignerScreen::BuildMonitor()
{
	using namespace TADesignerUi;
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	FTARuleEngine& E = Rules->GetEngine();
	const TArray<FTAWorkOrder> Orders = Rules->GetWorkOrders();
	UVerticalBox* Outer = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	AddV(Outer, Txt(WidgetTree, FTAMonitorModel::BuildHeader(E, Orders, Rules->GetSimNowUtc()), UTAUITheme::TextSizeBody, Th->TextPrimary, true, false), FMargin(0.f, 0.f, 0.f, 8.f));
	UHorizontalBox* Cols = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());

	// Left: deployed use cases.
	UVerticalBox* Left = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	AddV(Left, Txt(WidgetTree, TEXT("DEPLOYED USE CASES"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 0.f, 0.f, 4.f));
	const TArray<FTAMonitorCard> Cards = FTAMonitorModel::BuildCards(E);
	if (!SelectedMonitor.IsValid() && Cards.Num() > 0) { SelectedMonitor = Cards[0].UseCaseId; }
	for (const FTAMonitorCard& C : Cards)
	{
		++MonitorCardsShown;
		UVerticalBox* Item = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		UHorizontalBox* Top = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		AddH(Top, Txt(WidgetTree, C.Name, UTAUITheme::TextSizeBody, C.UseCaseId == SelectedMonitor ? FLinearColor::White : Th->TextPrimary, true, false), FMargin(0.f, 0.f, 6.f, 0.f), true);
		AddH(Top, Pill(WidgetTree, C.StateText, C.State == ETAUseCaseLiveState::Triggered ? Red : C.State == ETAUseCaseLiveState::CoolingDown ? Amber : C.State == ETAUseCaseLiveState::Paused ? Grey : Green), FMargin(0.f));
		AddV(Item, Top, FMargin(0.f, 0.f, 0.f, 2.f));
		GWrapAt = 240.f;
		AddV(Item, Txt(WidgetTree, FString::Printf(TEXT("%s  -  last fired %s"), *UTARuleSubsystem::DistrictDisplayName(C.DistrictId), C.LastFiredUtc.GetTicks() == 0 ? TEXT("never") : *(C.LastFiredUtc + FTimespan::FromHours(Rules->GetLocalOffsetHours())).ToString(TEXT("%H:%M:%S"))),
			UTAUITheme::TextSizeCaption, C.UseCaseId == SelectedMonitor ? FLinearColor(0.9f, 0.92f, 1.f) : Th->TextMuted, false, true), FMargin(0.f));
		GWrapAt = 0.f;
		UTAInsightsButton* B = RowButton(WidgetTree, Item, C.UseCaseId == SelectedMonitor ? Th->Accent : Th->Neutral, [this, Id = C.UseCaseId]() { ActionSelectMonitor(Id); });
		AddV(Left, B, FMargin(0.f, 0.f, 0.f, 3.f));
		AddV(Left, Btn(WidgetTree, C.State == ETAUseCaseLiveState::Paused ? TEXT("Resume") : TEXT("Pause"), Th->Neutral, Th->TextPrimary, [this, Id = C.UseCaseId]() { ActionPauseResume(Id); }), FMargin(0.f, 0.f, 0.f, 6.f));
	}
	if (Cards.Num() == 0) { AddV(Left, Txt(WidgetTree, TEXT("Nothing is deployed yet. Build a rule, press Deploy, then come back here."), UTAUITheme::TextSizeBody, Th->TextMuted)); }
	AddV(Left, Btn(WidgetTree, TEXT("Demo: force a flood surge"), Amber, FLinearColor::White, [this]() { if (Rules.IsValid()) { Rules->SetDemoSpeed(30.0); Rules->ForceSurge(3.0); Done(TEXT("Surge started: the flood feeds are over their thresholds (demo speed x30).")); } }), FMargin(0.f, 10.f, 0.f, 0.f));
	if (UHorizontalBoxSlot* LS = AddH(Cols, Sized(WidgetTree, Card(WidgetTree, Left, Th), 320.f), FMargin(0.f, 0.f, 10.f, 0.f))) { LS->SetVerticalAlignment(VAlign_Top); }

	// Right: the selected use case.
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	UVerticalBox* R = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	const FTAUseCaseDef* UC = SelectedMonitor.IsValid() ? E.Find(SelectedMonitor) : nullptr;
	if (UC && UC->Status != ETAUseCaseStatus::Draft)
	{
		AddV(R, Txt(WidgetTree, UC->Name, UTAUITheme::TextSizeTitle, Th->TextPrimary, true, false), FMargin(0.f, 0.f, 0.f, 4.f));
		const FTATriggerProgress P = E.GetProgress(UC->Id);
		AddV(R, Txt(WidgetTree, P.Text.IsEmpty() ? FString(TEXT("Trigger: no live reading")) : FString::Printf(TEXT("%s  %s"), P.bBreached ? TEXT("BREACHED") : TEXT("Watching"), *P.Text), UTAUITheme::TextSizeBody, P.bBreached ? Red : Th->TextPrimary, true, false), FMargin(0.f, 0.f, 0.f, 6.f));
		for (const FTARuleCondition& C : UC->Conditions.Conditions)
		{
			FTARuleSourceSample S;
			const bool bHave = Rules->GetFeeds()->GetLatest(C.SourceId, S) && S.bValid;
			const bool bPass = bHave && FTARuleEvaluator::Compare(C.Operator, S.Value, C.Value, C.Value2);
			AddV(R, Txt(WidgetTree, bHave ? FString::Printf(TEXT("%s %s %s %s: %s"), *Rules->GetFeeds()->GetDisplayName(C.SourceId), *Num(S.Value), *OperatorName(C.Operator), *Num(C.Value), bPass ? TEXT("holds") : TEXT("does not hold"))
				: FString::Printf(TEXT("%s: no reading"), *Rules->GetFeeds()->GetDisplayName(C.SourceId)), UTAUITheme::TextSizeCaption, bPass ? Green : Th->TextMuted, false, false), FMargin(0.f, 0.f, 0.f, 2.f));
		}
		AddV(R, Txt(WidgetTree, TEXT("FIRED TRIGGERS"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 10.f, 0.f, 4.f));
		for (const FTAMonitorModel::FFiredEntry& F : FTAMonitorModel::BuildTimeline(E, UC->Id))
		{
			AddV(R, Txt(WidgetTree, FString::Printf(TEXT("%s  %s  -> %s"), *(F.Utc + FTimespan::FromHours(Rules->GetLocalOffsetHours())).ToString(TEXT("%H:%M:%S")), *F.Text, *F.Outcome), UTAUITheme::TextSizeCaption, Th->TextPrimary), FMargin(0.f, 0.f, 0.f, 2.f));
		}
		AddV(R, Txt(WidgetTree, TEXT("WORK ORDERS"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 10.f, 0.f, 4.f));
		for (const FTAWorkOrder& O : Orders)
		{
			if (O.UseCaseId != UC->Id) { continue; }
			++WorkOrdersShown;
			UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			AddH(Row, Txt(WidgetTree, FString::Printf(TEXT("%s  -  %s  -  %s"), *O.Title, *O.Crew, O.Status == ETAWorkOrderStatus::Open ? TEXT("Open") : O.Status == ETAWorkOrderStatus::InProgress ? TEXT("In progress") : TEXT("Done")), UTAUITheme::TextSizeCaption, Th->TextPrimary, false, true), FMargin(0.f, 0.f, 6.f, 0.f), true);
			if (O.Status != ETAWorkOrderStatus::Done) { AddH(Row, Btn(WidgetTree, O.Status == ETAWorkOrderStatus::Open ? TEXT("Start") : TEXT("Done"), Th->Neutral, Th->TextPrimary, [this, Id = O.Id]() { ActionAdvanceWorkOrder(Id); }), FMargin(0.f)); }
			AddV(R, Row, FMargin(0.f, 0.f, 0.f, 3.f));
		}
		AddV(R, Txt(WidgetTree, TEXT("ACTION LOG"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 10.f, 0.f, 4.f));
		const TArray<FTARuleActivity> Log = E.GetActivityFor(UC->Id, false);
		for (int32 I = FMath::Max(0, Log.Num() - 30); I < Log.Num(); ++I)
		{
			++LogLinesShown;
			AddV(R, Txt(WidgetTree, FString::Printf(TEXT("%s %s"), *(Log[I].Utc + FTimespan::FromHours(Rules->GetLocalOffsetHours())).ToString(TEXT("%H:%M:%S")), *Log[I].Detail), UTAUITheme::TextSizeCaption, Th->TextMuted), FMargin(0.f, 0.f, 0.f, 1.f));
		}
		AddV(R, Txt(WidgetTree, TEXT("All actions are simulated (SIMULATION - not an official alert). The map pins of the sources are not built yet."), UTAUITheme::TextSizeCaption, Th->TextMuted), FMargin(0.f, 10.f, 0.f, 0.f));
	}
	else { AddV(R, Txt(WidgetTree, TEXT("Select a deployed use case."), UTAUITheme::TextSizeBody, Th->TextMuted)); }
	Scroll->AddChild(R);
	if (UHorizontalBoxSlot* RS = AddH(Cols, Card(WidgetTree, Scroll, Th), FMargin(0.f), true)) { RS->SetVerticalAlignment(VAlign_Fill); }
	if (UVerticalBoxSlot* S = Outer->AddChildToVerticalBox(Cols)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
	return Outer;
}
