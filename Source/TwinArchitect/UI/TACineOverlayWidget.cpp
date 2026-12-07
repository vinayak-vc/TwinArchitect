#include "UI/TACineOverlayWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "UI/TAUITheme.h"

float UTACineOverlayWidget::StepToward(float Current, float Target, float DeltaSeconds, float Seconds)
{
	if (Seconds <= 0.f)
	{
		return Target;
	}
	const float Step = DeltaSeconds / Seconds;
	if (Current < Target)
	{
		return FMath::Min(Target, Current + Step);
	}
	return FMath::Max(Target, Current - Step);
}

void UTACineOverlayWidget::SetActive(bool bOn)
{
	bActive = bOn;
}

void UTACineOverlayWidget::SetCaption(const FString& Text)
{
	Caption = Text;
	if (CaptionText)
	{
		// An all-capitals caption is a "title card" of the showcases (the storm story): cyan, like the reference video.
		const bool bTitleCard = !Text.IsEmpty() && Text == Text.ToUpper() && Text != Text.ToLower();
		CaptionText->SetColorAndOpacity(FSlateColor(bTitleCard ? FLinearColor(0.45f, 0.95f, 1.f, 1.f) : FLinearColor::White));
		CaptionText->SetText(FText::FromString(Text));
	}
}

FString UTACineOverlayWidget::GetCaption() const
{
	return Caption;
}

TSharedRef<SWidget> UTACineOverlayWidget::RebuildWidget()
{
	// The tree has to exist before the Slate widget is made (see UTAColorPickerWidget): build it here, not in NativeConstruct.
	BuildTree();
	return Super::RebuildWidget();
}

void UTACineOverlayWidget::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("CineRoot"));
	WidgetTree->RootWidget = Root;
	Root->SetVisibility(ESlateVisibility::HitTestInvisible);

	auto MakeBar = [&](const TCHAR* Name, bool bTop) -> UBorder*
	{
		UBorder* Bar = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), Name);
		Bar->SetBrushColor(FLinearColor::Black);
		if (UCanvasPanelSlot* BarSlot = Root->AddChildToCanvas(Bar))
		{
			BarSlot->SetAnchors(FAnchors(0.f, bTop ? 0.f : 1.f, 1.f, bTop ? 0.f : 1.f));
			BarSlot->SetAlignment(FVector2D(0.f, bTop ? 0.f : 1.f));
			BarSlot->SetOffsets(FMargin(0.f, 0.f, 0.f, 0.f));
		}
		return Bar;
	};
	TopBar = MakeBar(TEXT("CineTopBar"), true);
	BottomBar = MakeBar(TEXT("CineBottomBar"), false);

	CaptionBox = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("CineCaptionBox"));
	CaptionBox->SetBrushColor(FLinearColor(0.02f, 0.04f, 0.09f, 0.62f));
	CaptionBox->SetPadding(FMargin(20.f, 10.f, 28.f, 12.f));
	CaptionText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("CineCaptionText"));
	CaptionText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	CaptionText->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::SemiBold, 24));
	CaptionText->SetText(FText::FromString(Caption));
	CaptionBox->SetContent(CaptionText);
	if (UCanvasPanelSlot* CapSlot = Root->AddChildToCanvas(CaptionBox))
	{
		CapSlot->SetAnchors(FAnchors(0.f, 1.f, 0.f, 1.f));
		CapSlot->SetAlignment(FVector2D(0.f, 1.f));
		CapSlot->SetAutoSize(true);
		CapSlot->SetPosition(FVector2D(64.f, -40.f));
	}
	CaptionBox->SetRenderOpacity(0.f);
}

void UTACineOverlayWidget::Advance(float DeltaSeconds, float ViewportHeight)
{
	BarFraction = StepToward(BarFraction, bActive ? 1.f : 0.f, DeltaSeconds, BarSlideSec);
	const float Eased = BarFraction * BarFraction * (3.f - 2.f * BarFraction); // smoothstep
	const float Height = ViewportHeight * BarHeightFraction * Eased;
	for (UBorder* Bar : { TopBar.Get(), BottomBar.Get() })
	{
		if (Bar)
		{
			if (UCanvasPanelSlot* BarSlot = Cast<UCanvasPanelSlot>(Bar->Slot))
			{
				BarSlot->SetOffsets(FMargin(0.f, 0.f, 0.f, Height));
			}
		}
	}
	const bool bShowCaption = bActive && !Caption.IsEmpty();
	CaptionAlpha = StepToward(CaptionAlpha, bShowCaption ? 1.f : 0.f, DeltaSeconds, CaptionFadeSec);
	if (CaptionBox)
	{
		CaptionBox->SetRenderOpacity(CaptionAlpha);
		if (UCanvasPanelSlot* CapSlot = Cast<UCanvasPanelSlot>(CaptionBox->Slot))
		{
			CapSlot->SetPosition(FVector2D(64.f, -(Height + 28.f))); // sits just above the bottom bar
		}
	}
}

void UTACineOverlayWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	Advance(InDeltaTime, MyGeometry.GetLocalSize().Y);
}
