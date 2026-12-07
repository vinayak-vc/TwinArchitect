#include "UI/TARainOverlayWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/SizeBox.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

namespace TARainOverlayPrivate
{
	static const FVector2f Slant(0.16f, 1.f); // rain leans with the wind: x per unit y
}

TSharedRef<SWidget> UTARainOverlayWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		// The tree needs a root; the painting happens on this widget itself. It never takes the mouse.
		USizeBox* Root = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("RainRoot"));
		WidgetTree->RootWidget = Root;
	}
	SetVisibility(ESlateVisibility::HitTestInvisible);
	MakeStreaks();
	return Super::RebuildWidget();
}

void UTARainOverlayWidget::MakeStreaks()
{
	Streaks.Reset();
	FRandomStream R(20261207);
	for (int32 i = 0; i < MaxStreaks; ++i)
	{
		const bool bNear = (i % 3) == 0; // a third are near: longer, thicker, brighter and faster
		FStreak S;
		S.X = R.FRand();
		S.Y = R.FRand();
		S.Speed = bNear ? R.FRandRange(1.5f, 2.0f) : R.FRandRange(0.9f, 1.3f); // screen heights per second
		S.Length = bNear ? R.FRandRange(60.f, 110.f) : R.FRandRange(26.f, 52.f);
		S.Thick = bNear ? R.FRandRange(1.8f, 2.6f) : R.FRandRange(0.9f, 1.4f);
		S.Alpha = bNear ? R.FRandRange(0.38f, 0.55f) : R.FRandRange(0.16f, 0.28f);
		Streaks.Add(S);
	}
}

void UTARainOverlayWidget::SetIntensities(float InRain, float InSnow)
{
	Rain = FMath::Clamp(InRain, 0.f, 1.f);
	Snow = FMath::Clamp(InSnow, 0.f, 1.f);
	SetVisibility((Rain > 0.f || Snow > 0.f) ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

int32 UTARainOverlayWidget::StreakCount(float Intensity)
{
	if (Intensity <= 0.f) { return 0; }
	return FMath::Clamp(FMath::RoundToInt(Intensity * MaxStreaks), 20, MaxStreaks);
}

void UTARainOverlayWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (Rain > 0.f || Snow > 0.f) { Invalidate(EInvalidateWidgetReason::Paint); } // repaint every frame while it moves
}

int32 UTARainOverlayWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	DrawnLastFrame = 0;
	if ((Rain <= 0.f && Snow <= 0.f) || !FSlateApplication::IsInitialized()) { return Layer; }
	const FVector2f Size = AllottedGeometry.GetLocalSize();
	if (Size.X < 8.f || Size.Y < 8.f) { return Layer; }
	const double Time = FSlateApplication::Get().GetCurrentTime();
	++Layer;

	const int32 RainCount = StreakCount(Rain);
	for (int32 i = 0; i < RainCount && i < Streaks.Num(); ++i)
	{
		const FStreak& S = Streaks[i];
		const float Fall = FMath::Frac(S.Y + static_cast<float>(Time) * S.Speed); // 0..1 down the screen, then wraps
		const float Y = Fall * (Size.Y + 2.f * S.Length) - S.Length;
		const float X = S.X * (Size.X + 0.16f * Size.Y) - 0.16f * Y;
		const FVector2f Head(X, Y);
		const FVector2f Tail = Head - FVector2f(TARainOverlayPrivate::Slant.X, TARainOverlayPrivate::Slant.Y) * S.Length;
		FSlateDrawElement::MakeLines(OutDrawElements, Layer, AllottedGeometry.ToPaintGeometry(), TArray<FVector2f>{ Tail, Head }, ESlateDrawEffect::None,
			FLinearColor(0.82f, 0.9f, 1.f, S.Alpha * FMath::Clamp(0.4f + Rain, 0.f, 1.f)), true, S.Thick);
		++DrawnLastFrame;
	}

	const int32 SnowCount = StreakCount(Snow);
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("GenericWhiteBox");
	for (int32 i = 0; i < SnowCount && i < Streaks.Num(); ++i)
	{
		const FStreak& S = Streaks[i];
		const float Fall = FMath::Frac(S.Y + static_cast<float>(Time) * S.Speed * 0.12f);
		const float Y = Fall * (Size.Y + 20.f) - 10.f;
		const float X = S.X * Size.X + FMath::Sin(static_cast<float>(Time) * 0.9f + S.Y * 20.f) * 14.f;
		const float D = S.Thick * 1.6f + 1.f;
		FSlateDrawElement::MakeBox(OutDrawElements, Layer, AllottedGeometry.ToPaintGeometry(FVector2f(D, D), FSlateLayoutTransform(FVector2f(X, Y))), White, ESlateDrawEffect::None,
			FLinearColor(0.95f, 0.97f, 1.f, FMath::Clamp(S.Alpha * 2.f * Snow, 0.f, 0.9f)));
		++DrawnLastFrame;
	}
	return Layer + 1;
}
