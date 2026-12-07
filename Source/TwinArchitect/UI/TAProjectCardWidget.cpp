#include "UI/TAProjectCardWidget.h"
#include "UI/TAConsoleWidget.h"
#include "UI/TAUITheme.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "Misc/Paths.h"

void UTAProjectCardWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildWidgetTree();
	ApplySummary();
}

void UTAProjectCardWidget::BuildWidgetTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	const UTAUITheme* Th = GetDefault<UTAUITheme>();

	USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("CardSize"));
	Size->SetWidthOverride(272.f);
	WidgetTree->RootWidget = Size;

	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Card"));
	Card->SetBrushColor(Th->PanelBg);
	Card->SetPadding(FMargin(8.f));
	Size->SetContent(Card);

	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("CardCol"));
	Card->SetContent(Col);

	USizeBox* ThumbSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ThumbSize"));
	ThumbSize->SetWidthOverride(256.f);
	ThumbSize->SetHeightOverride(144.f);
	Col->AddChildToVerticalBox(ThumbSize);
	Thumbnail = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Thumbnail"));
	Thumbnail->SetColorAndOpacity(Th->Neutral); // placeholder tint until a thumbnail loads
	ThumbSize->SetContent(Thumbnail);

	NameBox = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("NameBox"));
	NameBox->SetToolTipText(FText::FromString(TEXT("Click to rename, Enter to save")));
	NameBox->OnTextCommitted.AddDynamic(this, &UTAProjectCardWidget::OnNameCommitted);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(NameBox))
	{
		S->SetPadding(FMargin(0.f, 6.f, 0.f, 2.f));
	}

	auto AddLine = [&](const TCHAR* Name) -> UTextBlock*
	{
		UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
		T->SetColorAndOpacity(FSlateColor(Th->TextMuted));
		T->SetAutoWrapText(true);
		Col->AddChildToVerticalBox(T);
		return T;
	};
	LocationText = AddLine(TEXT("LocationText"));
	EditedText = AddLine(TEXT("EditedText"));
	SummaryText = AddLine(TEXT("SummaryText"));

	UHorizontalBox* Actions = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("Actions"));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Actions))
	{
		S->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	}
	auto AddButton = [&](const TCHAR* Name, const TCHAR* Label, bool bPrimary) -> UButton*
	{
		UButton* B = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		B->SetBackgroundColor(bPrimary ? Th->Accent : Th->Neutral);
		UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		T->SetText(FText::FromString(Label));
		T->SetColorAndOpacity(FSlateColor(bPrimary ? FLinearColor::White : Th->TextPrimary));
		T->SetJustification(ETextJustify::Center);
		T->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		B->SetContent(T);
		if (UHorizontalBoxSlot* S = Actions->AddChildToHorizontalBox(B))
		{
			// Equal shares of the card width: three auto-sized buttons ran past the card edge.
			S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			S->SetHorizontalAlignment(HAlign_Fill);
			S->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
		}
		return B;
	};
	AddButton(TEXT("OpenButton"), TEXT("Open"), true)->OnClicked.AddDynamic(this, &UTAProjectCardWidget::OnOpenClicked);
	AddButton(TEXT("DuplicateButton"), TEXT("Duplicate"), false)->OnClicked.AddDynamic(this, &UTAProjectCardWidget::OnDuplicateClicked);
	AddButton(TEXT("DeleteButton"), TEXT("Delete"), false)->OnClicked.AddDynamic(this, &UTAProjectCardWidget::OnDeleteClicked);

	UTAUITheme::ApplyPoppinsToWidgetTree(WidgetTree, 11);
}

void UTAProjectCardWidget::Setup(const FTAProjectSummary& InSummary, UTAConsoleWidget* InOwner, bool bIsCurrent)
{
	Summary = InSummary;
	Owner = InOwner;
	bCurrent = bIsCurrent;
	ApplySummary();
}

FString UTAProjectCardWidget::FormatLastEdited(const FDateTime& ModifiedUtc)
{
	const FDateTime Local = ModifiedUtc + (FDateTime::Now() - FDateTime::UtcNow());
	return FString::Printf(TEXT("Edited %s"), *Local.ToString(TEXT("%d %b %Y, %H:%M")));
}

void UTAProjectCardWidget::ApplySummary()
{
	if (!NameBox)
	{
		return; // tree not built yet; NativeOnInitialized calls this again
	}
	NameBox->SetText(FText::FromString(Summary.Name));
	LocationText->SetText(FText::FromString(Summary.GetLocationLabel()));
	EditedText->SetText(FText::FromString(FormatLastEdited(Summary.ModifiedUtc) + (bCurrent ? TEXT("  · open now") : TEXT(""))));
	SummaryText->SetText(FText::FromString(FString::Printf(TEXT("%s · %d components"), *Summary.BuildingSummary, Summary.ComponentCount)));

	if (!Summary.ThumbnailPath.IsEmpty() && FPaths::FileExists(Summary.ThumbnailPath))
	{
		if (UTexture2D* Tex = FImageUtils::ImportFileAsTexture2D(Summary.ThumbnailPath))
		{
			Thumbnail->SetBrushFromTexture(Tex, /*bMatchSize=*/false);
			Thumbnail->SetColorAndOpacity(FLinearColor::White);
		}
	}
}

void UTAProjectCardWidget::OnOpenClicked()
{
	if (UTAConsoleWidget* O = Owner.Get())
	{
		O->RequestOpen(Summary);
	}
}

void UTAProjectCardWidget::OnDuplicateClicked()
{
	if (UTAConsoleWidget* O = Owner.Get())
	{
		O->RequestDuplicate(Summary);
	}
}

void UTAProjectCardWidget::OnDeleteClicked()
{
	if (UTAConsoleWidget* O = Owner.Get())
	{
		O->RequestDelete(Summary);
	}
}

void UTAProjectCardWidget::OnNameCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	const FString NewName = Text.ToString().TrimStartAndEnd();
	if (CommitMethod == ETextCommit::OnCleared || NewName.IsEmpty() || NewName == Summary.Name)
	{
		NameBox->SetText(FText::FromString(Summary.Name)); // revert
		return;
	}
	if (UTAConsoleWidget* O = Owner.Get())
	{
		O->RequestRename(Summary, NewName);
	}
}
