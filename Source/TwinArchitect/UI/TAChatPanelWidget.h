#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "AI/TAChatService.h"
#include "Core/TAProjectTypes.h"
#include "Types/SlateEnums.h"
#include "TAChatPanelWidget.generated.h"

class UButton;
class UEditableTextBox;
class UHorizontalBox;
class UScrollBox;
class UTextBlock;
class UVerticalBox;
class UTAHudWidget;

/**
 * Bottom-right chat assistant panel (BT-51), about 380x520. Built in C++ via WidgetTree.
 * The conversation lives only in this widget's memory: it is never saved to the project and never logged.
 */
UCLASS()
class TWINARCHITECT_API UTAChatPanelWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	void TogglePanel();
	void OpenPanel();
	void ClosePanel();
	bool IsPanelOpen() const;

	/** Adds a user turn and sends the conversation. Ignored while a reply is in flight. */
	void SendUserMessage(const FString& Text);
	/** Cancels any request and empties the conversation. */
	void ClearChat();

	const TArray<FTAChatTurn>& GetHistory() const { return History; }

	/** BT-51: the instance "Build the default twin" spawns — the static 18-storey spec at the given site. */
	static FTABuildingInstance MakeDefaultTwinInstance(const FTAGeoPoint& Site);
	/** BT-51: spawns the static twin at the project build site; returns the instance, or unset if no building service. */
	TOptional<FTABuildingInstance> BuildDefaultTwin();
	bool IsNoConfigVisible() const;
	/** Last instance requested by the "Build the default twin" button (tests). */
	const TOptional<FTABuildingInstance>& GetLastDefaultTwin() const { return LastDefaultTwin; }

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildWidgetTree();
	void EnsureService();
	void StartRequest();
	void HandleDelta(const FString& Text);
	void HandleDone(bool bOk, const FString& Error);
	void RebuildMessages();
	UTextBlock* AddBubble(const FTAChatTurn& Turn);
	void SetBusy(bool bInBusy);

	UFUNCTION()
	void OnSendClicked();
	UFUNCTION()
	void OnInputCommitted(const FText& Text, ETextCommit::Type CommitMethod);
	UFUNCTION()
	void OnClearClicked();
	UFUNCTION()
	void OnCloseClicked();
	UFUNCTION()
	void OnRetryClicked();
	UFUNCTION()
	void OnOpenSettingsClicked();

	UFUNCTION()
	void OnBuildDefaultTwinClicked();

	TSharedPtr<FTAChatService> Service;
	TArray<FTAChatTurn> History;
	bool bReplyStarted = false;
	TOptional<FTABuildingInstance> LastDefaultTwin;

	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> MessageList;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StreamingText;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TypingText;
	UPROPERTY(Transient)
	TObjectPtr<UHorizontalBox> ErrorRow;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ErrorText;
	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> NoConfigRow;
	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> InputBox;
	UPROPERTY(Transient)
	TObjectPtr<UButton> SendButton;
};
