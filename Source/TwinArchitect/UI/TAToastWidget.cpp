#include "UI/TAToastWidget.h"
#include "UI/TAUITheme.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBoxSlot.h"
#include "UI/TAGlassTheme.h"
#include "Components/HorizontalBox.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"

void UTAToastWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildWidgetTree();
}

void UTAToastWidget::BuildWidgetTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}

	UBorder* Backing = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ToastBacking"));
	Backing->SetBrushColor(FTAGlassTheme::GlassSolid()); // BT-134: dark glass
	Backing->SetPadding(FMargin(12.f, 8.f));
	WidgetTree->RootWidget = Backing;

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ToastRow"));
	Backing->SetContent(Row);

	DotImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ToastDot"));
	DotImage->SetDesiredSizeOverride(FVector2D(10.f, 10.f));
	if (UHorizontalBoxSlot* DotSlot = Row->AddChildToHorizontalBox(DotImage)) { DotSlot->SetVerticalAlignment(VAlign_Center); } // a 10 px dot, not a bar as tall as a two-line toast

	MessageText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ToastText"));
	MessageText->SetColorAndOpacity(FSlateColor(FTAGlassTheme::TextPrimary()));
	MessageText->SetAutoWrapText(true);
	MessageText->SetWrapTextAt(520.f);
	if (UHorizontalBoxSlot* TS = Row->AddChildToHorizontalBox(MessageText)) { TS->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f)); TS->SetVerticalAlignment(VAlign_Center); }
	// BT-139: the one fix button (hidden unless the toast has a fix).
	FixButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ToastFixButton"));
	FixButton->SetBackgroundColor(FTAGlassTheme::ControlFill());
	FixLabelText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ToastFixText"));
	FixLabelText->SetColorAndOpacity(FSlateColor(FTAGlassTheme::TextPrimary()));
	FixButton->SetContent(FixLabelText);
	FixButton->OnClicked.AddDynamic(this, &UTAToastWidget::OnFixPressed);
	FixButton->SetVisibility(ESlateVisibility::Collapsed);
	if (UHorizontalBoxSlot* BS = Row->AddChildToHorizontalBox(FixButton)) { BS->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f)); BS->SetVerticalAlignment(VAlign_Center); }
	UTAUITheme::ApplyPoppinsToWidgetTree(WidgetTree, 12);
}

void UTAToastWidget::SetToast(const FTAToastItem& Item)
{
	ToastId = Item.Id;
	if (!WidgetTree || !WidgetTree->RootWidget)
	{
		BuildWidgetTree();
	}
	if (MessageText)
	{
		MessageText->SetText(FText::FromString(Item.Text));
	}
	if (FixButton && FixLabelText)
	{
		const bool bHasFix = Item.Fix != ETAToastFix::None && !Item.FixLabel.IsEmpty();
		FixLabelText->SetText(FText::FromString(Item.FixLabel));
		FixButton->SetVisibility(bHasFix ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (DotImage)
	{
		FLinearColor Color(0.36f, 0.37f, 0.94f, 1.f);
		if (Item.Kind == ETAToastKind::Success) { Color = FLinearColor(0.12f, 0.72f, 0.42f, 1.f); }
		else if (Item.Kind == ETAToastKind::Warning) { Color = FLinearColor(0.92f, 0.62f, 0.12f, 1.f); }
		else if (Item.Kind == ETAToastKind::Error) { Color = FLinearColor(0.88f, 0.22f, 0.22f, 1.f); }
		DotImage->SetColorAndOpacity(Color);
	}
	AnimElapsed = 0.f;
	bAnimatingIn = true;
	SetRenderOpacity(0.f);
	SetRenderTranslation(FVector2D(0.f, 12.f));
}

void UTAToastWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (bAnimatingIn)
	{
		AnimElapsed += InDeltaTime;
		const float Alpha = FMath::Clamp(AnimElapsed / AnimDurationSec, 0.f, 1.f);
		SetRenderOpacity(Alpha);
		SetRenderTranslation(FVector2D(0.f, FMath::Lerp(12.f, 0.f, Alpha)));
		if (Alpha >= 1.f)
		{
			bAnimatingIn = false;
		}
	}
}

void UTAToastWidget::OnFixPressed()
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTAToastSubsystem* Sub = GI->GetSubsystem<UTAToastSubsystem>()) { Sub->RequestFix(ToastId); }
	}
	RemoveFromParent();
}

FReply UTAToastWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTAToastSubsystem* Sub = GI->GetSubsystem<UTAToastSubsystem>())
		{
			Sub->Dismiss(ToastId);
		}
	}
	RemoveFromParent();
	return FReply::Handled();
}
