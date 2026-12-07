#include "UI/TAChatPanelWidget.h"
#include "AI/TAStaticTwinProvider.h"
#include "Building/TABuildingService.h"
#include "Core/TAProjectSubsystem.h"
#include "Core/TALog.h"
#include "UI/TAHudWidget.h"
#include "UI/TASettingsDialogWidget.h"
#include "UI/TAUITheme.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

namespace TAChatPanel
{
	static UButton* MakeButton(UWidgetTree* Tree, const TCHAR* Name, const TCHAR* Label, bool bPrimary, const UTAUITheme* Th)
	{
		UButton* B = Tree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		B->SetBackgroundColor(bPrimary ? Th->Accent : Th->Neutral);
		UTextBlock* T = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		T->SetText(FText::FromString(Label));
		T->SetColorAndOpacity(FSlateColor(bPrimary ? FLinearColor::White : Th->TextPrimary));
		B->SetContent(T);
		return B;
	}
}

void UTAChatPanelWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildWidgetTree();
	EnsureService();
	SetVisibility(ESlateVisibility::Collapsed);
}

TSharedRef<SWidget> UTAChatPanelWidget::RebuildWidget()
{
	// NativeOnInitialized only runs with a player context; build here too so the tree always exists (idempotent).
	BuildWidgetTree();
	return Super::RebuildWidget();
}

void UTAChatPanelWidget::EnsureService()
{
	if (!Service.IsValid())
	{
		Service = MakeShared<FTAChatService>(GetGameInstance());
	}
}

void UTAChatPanelWidget::NativeDestruct()
{
	if (Service.IsValid())
	{
		Service->Cancel();
	}
	Super::NativeDestruct();
}

void UTAChatPanelWidget::BuildWidgetTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	const UTAUITheme* Th = GetDefault<UTAUITheme>();

	USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ChatSize"));
	Size->SetWidthOverride(380.f);
	Size->SetHeightOverride(520.f);
	WidgetTree->RootWidget = Size;

	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ChatCard"));
	Card->SetBrushColor(Th->PanelBg);
	Card->SetPadding(FMargin(12.f));
	Size->SetContent(Card);

	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ChatCol"));
	Card->SetContent(Col);

	// Header: title, Clear, close
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ChatHeader"));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Header))
	{
		S->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
	}
	UTextBlock* Title = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ChatTitle"));
	Title->SetText(FText::FromString(TEXT("Assistant")));
	Title->SetColorAndOpacity(FSlateColor(Th->TextPrimary));
	Title->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::SemiBold, 14));
	if (UHorizontalBoxSlot* S = Header->AddChildToHorizontalBox(Title))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetVerticalAlignment(VAlign_Center);
	}
	UButton* ClearBtn = TAChatPanel::MakeButton(WidgetTree, TEXT("ChatClear"), TEXT("Clear"), false, Th);
	ClearBtn->OnClicked.AddDynamic(this, &UTAChatPanelWidget::OnClearClicked);
	if (UHorizontalBoxSlot* S = Header->AddChildToHorizontalBox(ClearBtn))
	{
		S->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
	}
	UButton* CloseBtn = TAChatPanel::MakeButton(WidgetTree, TEXT("ChatClose"), TEXT("×"), false, Th);
	CloseBtn->SetToolTipText(FText::FromString(TEXT("Close")));
	CloseBtn->OnClicked.AddDynamic(this, &UTAChatPanelWidget::OnCloseClicked);
	Header->AddChildToHorizontalBox(CloseBtn);

	// Message list
	MessageList = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("ChatMessages"));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(MessageList))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}

	TypingText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ChatTyping"));
	TypingText->SetText(FText::FromString(TEXT("Assistant is typing…")));
	TypingText->SetColorAndOpacity(FSlateColor(Th->TextMuted));
	TypingText->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(TypingText))
	{
		S->SetPadding(FMargin(0.f, 4.f));
	}

	// "Needs config" row
	NoConfigRow = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ChatNoConfig"));
	NoConfigRow->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(NoConfigRow))
	{
		S->SetPadding(FMargin(0.f, 4.f));
	}
	UTextBlock* NoConfigText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ChatNoConfigText"));
	NoConfigText->SetText(FText::FromString(FTAChatService::NoConfigMessage));
	NoConfigText->SetColorAndOpacity(FSlateColor(Th->TextPrimary));
	NoConfigText->SetAutoWrapText(true);
	NoConfigRow->AddChildToVerticalBox(NoConfigText);
	// BT-51: each button is added exactly once (Settings used to be added twice).
	UButton* SettingsBtn = TAChatPanel::MakeButton(WidgetTree, TEXT("ChatOpenSettings"), TEXT("Settings"), true, Th);
	SettingsBtn->OnClicked.AddDynamic(this, &UTAChatPanelWidget::OnOpenSettingsClicked);
	if (UVerticalBoxSlot* S = NoConfigRow->AddChildToVerticalBox(SettingsBtn))
	{
		S->SetHorizontalAlignment(HAlign_Left);
		S->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
	}
	UButton* BuildDefaultBtn = TAChatPanel::MakeButton(WidgetTree, TEXT("ChatBuildDefaultTwin"), TEXT("Build the default twin"), false, Th);
	BuildDefaultBtn->OnClicked.AddDynamic(this, &UTAChatPanelWidget::OnBuildDefaultTwinClicked);
	if (UVerticalBoxSlot* S = NoConfigRow->AddChildToVerticalBox(BuildDefaultBtn))
	{
		S->SetHorizontalAlignment(HAlign_Left);
		S->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
	}
	// TODO(BT-58): restyle the no-config row (icons, spacing) with the BT-58 chat polish pass.

	// Inline error with Retry
	ErrorRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ChatError"));
	ErrorRow->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(ErrorRow))
	{
		S->SetPadding(FMargin(0.f, 4.f));
	}
	ErrorText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ChatErrorText"));
	ErrorText->SetColorAndOpacity(FSlateColor(Th->Danger));
	ErrorText->SetAutoWrapText(true);
	if (UHorizontalBoxSlot* S = ErrorRow->AddChildToHorizontalBox(ErrorText))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetVerticalAlignment(VAlign_Center);
	}
	UButton* RetryBtn = TAChatPanel::MakeButton(WidgetTree, TEXT("ChatRetry"), TEXT("Retry"), false, Th);
	RetryBtn->OnClicked.AddDynamic(this, &UTAChatPanelWidget::OnRetryClicked);
	if (UHorizontalBoxSlot* S = ErrorRow->AddChildToHorizontalBox(RetryBtn))
	{
		S->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
		S->SetVerticalAlignment(VAlign_Center);
	}

	// Input row
	UHorizontalBox* InputRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ChatInputRow"));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(InputRow))
	{
		S->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	}
	InputBox = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("ChatInput"));
	InputBox->SetHintText(FText::FromString(TEXT("Ask about this project…")));
	InputBox->OnTextCommitted.AddDynamic(this, &UTAChatPanelWidget::OnInputCommitted);
	if (UHorizontalBoxSlot* S = InputRow->AddChildToHorizontalBox(InputBox))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetVerticalAlignment(VAlign_Center);
	}
	SendButton = TAChatPanel::MakeButton(WidgetTree, TEXT("ChatSend"), TEXT("Send"), true, Th);
	SendButton->OnClicked.AddDynamic(this, &UTAChatPanelWidget::OnSendClicked);
	if (UHorizontalBoxSlot* S = InputRow->AddChildToHorizontalBox(SendButton))
	{
		S->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
	}

	UTAUITheme::ApplyPoppinsToWidgetTree(WidgetTree, 11);
	Title->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::SemiBold, 14));
}

void UTAChatPanelWidget::TogglePanel()
{
	IsPanelOpen() ? ClosePanel() : OpenPanel();
}

void UTAChatPanelWidget::OpenPanel()
{
	SetVisibility(ESlateVisibility::Visible);
	if (InputBox)
	{
		InputBox->SetKeyboardFocus();
	}
}

void UTAChatPanelWidget::ClosePanel()
{
	// Closing keeps the conversation and lets an in-flight reply finish in the background.
	SetVisibility(ESlateVisibility::Collapsed);
}

bool UTAChatPanelWidget::IsPanelOpen() const
{
	return GetVisibility() == ESlateVisibility::Visible;
}

void UTAChatPanelWidget::SendUserMessage(const FString& InText)
{
	const FString Text = InText.TrimStartAndEnd();
	if (Text.IsEmpty() || (Service.IsValid() && Service->IsBusy()))
	{
		return;
	}
	FTAChatTurn Turn;
	Turn.bUser = true;
	Turn.Text = Text;
	History.Add(Turn);
	AddBubble(Turn);
	if (InputBox)
	{
		InputBox->SetText(FText::GetEmpty());
	}
	StartRequest();
}

void UTAChatPanelWidget::StartRequest()
{
	EnsureService();
	if (!Service.IsValid() || Service->IsBusy() || History.Num() == 0 || !History.Last().bUser)
	{
		return;
	}
	if (ErrorRow) { ErrorRow->SetVisibility(ESlateVisibility::Collapsed); }
	if (NoConfigRow) { NoConfigRow->SetVisibility(ESlateVisibility::Collapsed); }

	if (Service->ResolveBackend() == ETAChatBackend::None)
	{
		if (NoConfigRow) { NoConfigRow->SetVisibility(ESlateVisibility::Visible); }
		return;
	}

	bReplyStarted = false;
	StreamingText = nullptr;
	SetBusy(true);

	TWeakObjectPtr<UTAChatPanelWidget> WeakThis(this);
	Service->Send(History,
		[WeakThis](const FString& Delta)
		{
			if (UTAChatPanelWidget* Self = WeakThis.Get()) { Self->HandleDelta(Delta); }
		},
		[WeakThis](bool bOk, const FString& Error)
		{
			if (UTAChatPanelWidget* Self = WeakThis.Get()) { Self->HandleDone(bOk, Error); }
		});
}

void UTAChatPanelWidget::HandleDelta(const FString& Text)
{
	if (!bReplyStarted)
	{
		bReplyStarted = true;
		FTAChatTurn Reply;
		Reply.bUser = false;
		History.Add(Reply);
		StreamingText = AddBubble(Reply);
		if (TypingText) { TypingText->SetVisibility(ESlateVisibility::Collapsed); }
	}
	History.Last().Text += Text;
	if (StreamingText)
	{
		StreamingText->SetText(FText::FromString(History.Last().Text));
	}
	if (MessageList)
	{
		MessageList->ScrollToEnd();
	}
}

void UTAChatPanelWidget::HandleDone(bool bOk, const FString& Error)
{
	SetBusy(false);
	StreamingText = nullptr;
	if (bOk)
	{
		if (!bReplyStarted)
		{
			HandleDelta(TEXT("(empty reply)"));
		}
		return;
	}

	// Drop a partial reply so Retry re-sends the same conversation.
	if (bReplyStarted && History.Num() > 0 && !History.Last().bUser)
	{
		History.Pop();
		RebuildMessages();
	}
	bReplyStarted = false;

	if (Error == FTAChatService::NoConfigMessage)
	{
		if (NoConfigRow) { NoConfigRow->SetVisibility(ESlateVisibility::Visible); }
	}
	else if (ErrorRow && ErrorText)
	{
		ErrorText->SetText(FText::FromString(Error.IsEmpty() ? TEXT("Something went wrong.") : Error));
		ErrorRow->SetVisibility(ESlateVisibility::Visible);
	}
}

void UTAChatPanelWidget::SetBusy(bool bInBusy)
{
	if (TypingText) { TypingText->SetVisibility(bInBusy ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	if (SendButton) { SendButton->SetIsEnabled(!bInBusy); }
}

void UTAChatPanelWidget::RebuildMessages()
{
	if (!MessageList)
	{
		return;
	}
	MessageList->ClearChildren();
	for (const FTAChatTurn& Turn : History)
	{
		AddBubble(Turn);
	}
}

UTextBlock* UTAChatPanelWidget::AddBubble(const FTAChatTurn& Turn)
{
	if (!MessageList || !WidgetTree)
	{
		return nullptr;
	}
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	UBorder* Bubble = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Bubble->SetBrushColor(Turn.bUser ? Th->Accent : Th->Neutral);
	Bubble->SetPadding(FMargin(10.f, 6.f));
	UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	T->SetText(FText::FromString(Turn.Text));
	T->SetColorAndOpacity(FSlateColor(Turn.bUser ? FLinearColor::White : Th->TextPrimary));
	T->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::Regular, 11));
	T->SetAutoWrapText(false);
	T->SetWrapTextAt(270.f);
	Bubble->SetContent(T);
	if (UScrollBoxSlot* S = Cast<UScrollBoxSlot>(MessageList->AddChild(Bubble)))
	{
		S->SetHorizontalAlignment(Turn.bUser ? HAlign_Right : HAlign_Left);
		S->SetPadding(Turn.bUser ? FMargin(40.f, 4.f, 0.f, 4.f) : FMargin(0.f, 4.f, 40.f, 4.f));
	}
	MessageList->ScrollToEnd();
	return T;
}

void UTAChatPanelWidget::ClearChat()
{
	if (Service.IsValid())
	{
		Service->Cancel();
	}
	History.Reset();
	bReplyStarted = false;
	StreamingText = nullptr;
	if (MessageList) { MessageList->ClearChildren(); }
	if (ErrorRow) { ErrorRow->SetVisibility(ESlateVisibility::Collapsed); }
	if (NoConfigRow) { NoConfigRow->SetVisibility(ESlateVisibility::Collapsed); }
	SetBusy(false);
}

void UTAChatPanelWidget::OnSendClicked()
{
	if (InputBox)
	{
		SendUserMessage(InputBox->GetText().ToString());
	}
}

void UTAChatPanelWidget::OnInputCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (CommitMethod == ETextCommit::OnEnter)
	{
		SendUserMessage(Text.ToString());
	}
}

void UTAChatPanelWidget::OnClearClicked()
{
	ClearChat();
}

void UTAChatPanelWidget::OnCloseClicked()
{
	ClosePanel();
}

void UTAChatPanelWidget::OnRetryClicked()
{
	StartRequest();
}

void UTAChatPanelWidget::OnOpenSettingsClicked()
{
	if (UTAHudWidget* Hud = GetTypedOuter<UTAHudWidget>())
	{
		if (UTASettingsDialogWidget* Settings = Hud->GetSettingsDialog())
		{
			Settings->SetVisibility(ESlateVisibility::Visible);
		}
	}
}

FTABuildingInstance UTAChatPanelWidget::MakeDefaultTwinInstance(const FTAGeoPoint& Site)
{
	FTABuildingInstance Instance;
	Instance.Id = FGuid::NewGuid();
	Instance.Site = Site;
	Instance.Spec = UTAStaticTwinProvider::GetFixedSpec();
	return Instance;
}

TOptional<FTABuildingInstance> UTAChatPanelWidget::BuildDefaultTwin()
{
	UWorld* World = GetWorld();
	UTABuildingService* BldgSvc = World ? World->GetSubsystem<UTABuildingService>() : nullptr;
	if (!BldgSvc)
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Chat: Build the default twin ignored - no building service"));
		return {};
	}
	FTAGeoPoint Site;
	if (UGameInstance* GI = World->GetGameInstance())
	{
		if (UTAProjectSubsystem* ProjSub = GI->GetSubsystem<UTAProjectSubsystem>())
		{
			Site = ProjSub->GetBuildSite();
		}
	}
	const FTABuildingInstance Instance = MakeDefaultTwinInstance(Site);
	BldgSvc->SpawnFromInstanceAsync(Instance, true);
	UE_LOG(LogTwinArchitect, Log, TEXT("Chat: building the default twin (static spec, %d floors)"), Instance.Spec.Floors);

	// Tell the user what happened in the conversation, and hide the no-config row.
	if (NoConfigRow) { NoConfigRow->SetVisibility(ESlateVisibility::Collapsed); }
	FTAChatTurn Note;
	Note.bUser = false;
	Note.Text = FString::Printf(TEXT("Building the default %d-storey twin tower at the build site."), Instance.Spec.Floors);
	History.Add(Note);
	AddBubble(Note);
	return Instance;
}

bool UTAChatPanelWidget::IsNoConfigVisible() const
{
	return NoConfigRow && NoConfigRow->GetVisibility() == ESlateVisibility::Visible;
}

void UTAChatPanelWidget::OnBuildDefaultTwinClicked()
{
	LastDefaultTwin = BuildDefaultTwin();
}
