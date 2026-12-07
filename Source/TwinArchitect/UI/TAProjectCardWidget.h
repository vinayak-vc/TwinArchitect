#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Core/TAProjectCatalog.h"
#include "Types/SlateEnums.h"
#include "TAProjectCardWidget.generated.h"

class UEditableTextBox;
class UImage;
class UTextBlock;
class UTAConsoleWidget;

/** One project tile in the Console grid: thumbnail, editable name, location, last edited, summary, actions. */
UCLASS()
class TWINARCHITECT_API UTAProjectCardWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	void Setup(const FTAProjectSummary& InSummary, UTAConsoleWidget* InOwner, bool bIsCurrent);
	const FTAProjectSummary& GetSummary() const { return Summary; }

	/** "Edited 3 Dec 2026, 14:05" in local time. Public for tests. */
	static FString FormatLastEdited(const FDateTime& ModifiedUtc);

protected:
	virtual void NativeOnInitialized() override;

private:
	void BuildWidgetTree();
	void ApplySummary();

	UFUNCTION()
	void OnOpenClicked();
	UFUNCTION()
	void OnDuplicateClicked();
	UFUNCTION()
	void OnDeleteClicked();
	UFUNCTION()
	void OnNameCommitted(const FText& Text, ETextCommit::Type CommitMethod);

	FTAProjectSummary Summary;
	TWeakObjectPtr<UTAConsoleWidget> Owner;
	bool bCurrent = false;

	UPROPERTY(Transient)
	TObjectPtr<UImage> Thumbnail;
	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> NameBox;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> LocationText;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EditedText;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SummaryText;
};
