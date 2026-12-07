#include "UI/TAFpsOverlayWidget.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "DLSSLibrary.h"
#include "GameFramework/PlayerController.h"
#include "UI/TAUITheme.h"

namespace TAFpsPrivate
{
	static TWeakObjectPtr<UTAFpsOverlayWidget> Instance;
	static bool bOn = false;
}

bool UTAFpsOverlayWidget::IsOn() { return TAFpsPrivate::bOn && TAFpsPrivate::Instance.IsValid(); }

bool UTAFpsOverlayWidget::Set(APlayerController* PC, bool bOn)
{
	using namespace TAFpsPrivate;
	if (bOn && !Instance.IsValid() && PC)
	{
		if (UTAFpsOverlayWidget* W = CreateWidget<UTAFpsOverlayWidget>(PC, UTAFpsOverlayWidget::StaticClass()))
		{
			W->AddToViewport(1000); // above everything, so it is in every recording
			Instance = W;
		}
	}
	if (UTAFpsOverlayWidget* W = Instance.Get()) { W->SetVisibility(bOn ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	TAFpsPrivate::bOn = bOn && Instance.IsValid();
	return TAFpsPrivate::bOn;
}

bool UTAFpsOverlayWidget::Toggle(APlayerController* PC) { return Set(PC, !TAFpsPrivate::bOn); }

FString UTAFpsOverlayWidget::FormatLine(double Fps, double FrameMs, double LowFps)
{
	return FString::Printf(TEXT("%.0f FPS   %.1f ms   low %.0f"), Fps, FrameMs, LowFps);
}

void UTAFpsOverlayWidget::Summarize(const TArray<float>& Frames, double& OutAvgFps, double& OutLowFps, double& OutWorstMs)
{
	OutAvgFps = OutLowFps = OutWorstMs = 0.0;
	if (Frames.Num() == 0) { return; }
	double Sum = 0.0;
	TArray<float> Sorted = Frames;
	for (const float F : Frames) { Sum += F; OutWorstMs = FMath::Max(OutWorstMs, F * 1000.0); }
	OutAvgFps = Sum > 0.0 ? Frames.Num() / Sum : 0.0;
	Sorted.Sort();
	const int32 N = FMath::Max(1, FMath::CeilToInt(Frames.Num() * 0.01));
	double Slow = 0.0;
	for (int32 i = Sorted.Num() - N; i < Sorted.Num(); ++i) { Slow += Sorted[i]; }
	OutLowFps = Slow > 0.0 ? N / Slow : 0.0;
}

TSharedRef<SWidget> UTAFpsOverlayWidget::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTAFpsOverlayWidget::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("FpsRoot"));
	WidgetTree->RootWidget = Root;
	Root->SetVisibility(ESlateVisibility::HitTestInvisible);
	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("FpsCard"));
	Card->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.72f));
	Card->SetPadding(FMargin(12.f, 6.f));
	if (UCanvasPanelSlot* S = Root->AddChildToCanvas(Card))
	{
		S->SetAnchors(FAnchors(1.f, 0.f, 1.f, 0.f));
		S->SetAlignment(FVector2D(1.f, 0.f));
		S->SetAutoSize(true);
		S->SetPosition(FVector2D(-14.f, 44.f));
	}
	UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Card->SetContent(V);
	Line = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("FpsLine"));
	Line->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::SemiBold, 20));
	Line->SetColorAndOpacity(FSlateColor(FLinearColor(0.45f, 1.f, 0.55f, 1.f)));
	Line->SetText(FText::FromString(TEXT("-- FPS")));
	V->AddChildToVerticalBox(Line);
	Sub = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("FpsSub"));
	Sub->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::Regular, 12));
	Sub->SetColorAndOpacity(FSlateColor(FLinearColor(0.8f, 0.86f, 0.95f, 1.f)));
	V->AddChildToVerticalBox(Sub);
}

void UTAFpsOverlayWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (GetVisibility() == ESlateVisibility::Collapsed) { return; }
	Window.Add(InDeltaTime);
	while (Window.Num() > 240) { Window.RemoveAt(0); }
	SinceUpdate += InDeltaTime;
	if (SinceUpdate < 0.4f || !Line) { return; }
	SinceUpdate = 0.f;
	double Avg, Low, Worst;
	Summarize(Window, Avg, Low, Worst);
	Line->SetText(FText::FromString(FormatLine(Avg, Avg > 0.0 ? 1000.0 / Avg : 0.0, Low)));
	// green at 55+, amber at 40+, red below
	Line->SetColorAndOpacity(FSlateColor(Avg >= 55.0 ? FLinearColor(0.45f, 1.f, 0.55f, 1.f) : Avg >= 40.0 ? FLinearColor(1.f, 0.8f, 0.25f, 1.f) : FLinearColor(1.f, 0.4f, 0.4f, 1.f)));
	if (Sub)
	{
		FString Dlss = TEXT("DLSS off / not available");
		if (UDLSSLibrary::IsDLSSSupported() && UDLSSLibrary::IsDLSSEnabled())
		{
			const UEnum* E = StaticEnum<UDLSSMode>();
			Dlss = FString::Printf(TEXT("DLSS %s"), E ? *E->GetDisplayNameTextByValue(static_cast<int64>(UDLSSLibrary::GetDLSSMode())).ToString() : TEXT("on"));
		}
		Sub->SetText(FText::FromString(FString::Printf(TEXT("worst %.0f ms   %s"), Worst, *Dlss)));
	}
}
