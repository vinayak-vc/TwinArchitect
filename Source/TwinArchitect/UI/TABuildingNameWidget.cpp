#include "UI/TABuildingNameWidget.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "GameFramework/PlayerController.h"
#include "UI/TAGlassTheme.h"
#include "UI/TAStyledControls.h"
#include "UI/TAUITheme.h"

namespace TANameWidgetPrivate
{
	static const FLinearColor HoverColour(0.20f, 0.85f, 1.0f, 1.f);
	static const FLinearColor SelectedColour(1.0f, 0.62f, 0.12f, 1.f);
	static constexpr float FadeInPerSecond = 4.5f;
	static constexpr float FadeOutPerSecond = 6.0f;
	static constexpr float DotSize = 8.f;
	static constexpr float LineWidth = 2.f;
}

TSharedRef<SWidget> UTABuildingNameWidget::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTABuildingNameWidget::BuildTree()
{
	using namespace TANameWidgetPrivate;
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("NamesRoot"));
	WidgetTree->RootWidget = Root;
	Root->SetVisibility(ESlateVisibility::HitTestInvisible); // names never take a click
	Pills.Reset(); Texts.Reset(); Dots.Reset(); Lines.Reset();
	Slots.Reset();
	Slots.SetNum(PoolSize);
	auto AddToCanvas = [Root](UWidget* W, const FVector2D& Alignment, bool bAutoSize, const FVector2D& Size)
	{
		if (UCanvasPanelSlot* S = Root->AddChildToCanvas(W))
		{
			S->SetAnchors(FAnchors(0.f, 0.f, 0.f, 0.f));
			S->SetAutoSize(bAutoSize);
			if (!bAutoSize) { S->SetSize(Size); }
			S->SetAlignment(Alignment);
		}
	};
	for (int32 I = 0; I < PoolSize; ++I)
	{
		// Draw order within a label: leader line, roof dot, then the pill on top.
		UBorder* Line = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Line->SetBrush(TAStyledControls::MakeRoundedBrush(FLinearColor::White, FLinearColor::Transparent, 0.f, 0.f));
		Line->SetVisibility(ESlateVisibility::Collapsed);
		AddToCanvas(Line, FVector2D(0.5, 1.0), false, FVector2D(LineWidth, FTABuildingNames::PinPx));
		UBorder* Dot = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Dot->SetBrush(TAStyledControls::MakeRoundedBrush(FLinearColor::White, FLinearColor(0.f, 0.f, 0.f, 0.55f), DotSize * 0.5f, 1.f));
		Dot->SetVisibility(ESlateVisibility::Collapsed);
		AddToCanvas(Dot, FVector2D(0.5, 0.5), false, FVector2D(DotSize, DotSize));
		UBorder* Pill = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Pill->SetBrush(TAStyledControls::MakeRoundedBrush(FLinearColor(0.03f, 0.05f, 0.10f, 0.80f), FTAGlassTheme::GlassBorder(), 5.f, 1.f));
		Pill->SetPadding(FMargin(7.f, 2.f));
		Pill->SetVisibility(ESlateVisibility::Collapsed);
		UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Text->SetColorAndOpacity(FSlateColor(FTAGlassTheme::TextPrimary()));
		Text->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::Regular, UTAUITheme::TextSizeCaption));
		Pill->SetContent(Text);
		Pill->SetRenderTransformPivot(FVector2D(0.5, 1.0)); // grows upward from the leader line
		AddToCanvas(Pill, FVector2D(0.5, 1.0), true, FVector2D::ZeroVector);
		Pills.Add(Pill); Texts.Add(Text); Dots.Add(Dot); Lines.Add(Line);
		Slots[I].Pill = Pill; Slots[I].Text = Text; Slots[I].Dot = Dot; Slots[I].Line = Line;
	}
}

int32 UTABuildingNameWidget::GetVisibleCount() const
{
	int32 N = 0;
	for (const FSlot& S : Slots) { if (S.bUsed && S.bWanted) { ++N; } }
	return N;
}

FString UTABuildingNameWidget::GetPillText(int32 Index) const
{
	return Slots.IsValidIndex(Index) && Slots[Index].Text ? Slots[Index].Text->GetText().ToString() : FString();
}

float UTABuildingNameWidget::GetAlphaOf(const FString& Key) const
{
	for (const FSlot& S : Slots) { if (S.bUsed && S.Key == Key) { return S.Alpha; } }
	return 0.f;
}

void UTABuildingNameWidget::ApplyStyle(FSlot& S)
{
	using namespace TANameWidgetPrivate;
	const int32 Kind = S.Data.FocusKind;
	if (S.StyleKind == Kind) { return; }
	S.StyleKind = Kind;
	const FLinearColor Accent = Kind == 2 ? SelectedColour : Kind == 1 ? HoverColour : FLinearColor(0.82f, 0.88f, 0.98f, 1.f);
	S.Pill->SetBrush(TAStyledControls::MakeRoundedBrush(Kind != 0 ? FLinearColor(0.03f, 0.05f, 0.10f, 0.92f) : FLinearColor(0.03f, 0.05f, 0.10f, 0.80f), Kind != 0 ? Accent : FTAGlassTheme::GlassBorder(), 5.f, Kind != 0 ? 2.f : 1.f));
	S.Text->SetColorAndOpacity(FSlateColor(Kind != 0 ? FLinearColor::White : FTAGlassTheme::TextPrimary()));
	S.Line->SetBrushColor(Kind != 0 ? Accent : FLinearColor(1.f, 1.f, 1.f, 0.55f));
	S.Dot->SetBrushColor(Kind != 0 ? Accent : FLinearColor(1.f, 1.f, 1.f, 0.9f));
}

void UTABuildingNameWidget::Place(FSlot& S, const FVector2D& Anchor)
{
	using namespace TANameWidgetPrivate;
	const float Scale = S.Data.Scale;
	if ((Anchor - S.LastAnchor).SizeSquared() < 0.04 && FMath::IsNearlyEqual(Scale, S.LastScale, 0.002f)) { return; }
	S.LastAnchor = Anchor;
	S.LastScale = Scale;
	if (UCanvasPanelSlot* L = Cast<UCanvasPanelSlot>(S.Line->Slot)) { L->SetPosition(Anchor); L->SetSize(FVector2D(LineWidth, FTABuildingNames::PinPx * Scale)); }
	if (UCanvasPanelSlot* D = Cast<UCanvasPanelSlot>(S.Dot->Slot)) { D->SetPosition(Anchor); }
	if (UCanvasPanelSlot* P = Cast<UCanvasPanelSlot>(S.Pill->Slot)) { P->SetPosition(Anchor - FVector2D(0.0, FTABuildingNames::PinPx * Scale)); }
	S.Pill->SetRenderScale(FVector2D(Scale, Scale));
}

void UTABuildingNameWidget::Present(const TArray<FTABuildingNames::FPlaced>& Placed)
{
	TakeWidget();
	if (Slots.Num() == 0) { return; }
	for (FSlot& S : Slots)
	{
		S.bWanted = false;
		// A fixed label (no world point) that is not wanted any more goes at once, so its slot is free for this pass.
		if (S.bUsed && !S.Data.bHasWorld)
		{
			S.Alpha = 0.f; S.bUsed = false;
			S.Pill->SetVisibility(ESlateVisibility::Collapsed); S.Dot->SetVisibility(ESlateVisibility::Collapsed); S.Line->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	int32 Index = 0;
	for (const FTABuildingNames::FPlaced& P : Placed)
	{
		// A label without a key (the plain placements of older callers and tests) gets one from its text and position in the list.
		const FString Key = P.Key.IsEmpty() ? FString::Printf(TEXT("%s#%d"), *P.Text, Index) : P.Key;
		++Index;
		FSlot* Found = nullptr;
		for (FSlot& S : Slots) { if (S.bUsed && S.Key == Key) { Found = &S; break; } }
		if (!Found)
		{
			for (FSlot& S : Slots) { if (!S.bUsed || (!S.bWanted && S.Alpha <= 0.f)) { Found = &S; break; } }
			if (!Found) { continue; } // the pool is full: never crashes, the extra label is dropped
			Found->Key = Key;
			Found->bUsed = true;
			Found->Alpha = 0.f;
			Found->StyleKind = -1;
			Found->LastAnchor = FVector2D(-1e9, -1e9);
		}
		Found->Data = P;
		Found->bWanted = true;
		Found->Text->SetText(FText::FromString(P.Text));
		ApplyStyle(*Found);
		if (!P.bHasWorld)
		{
			// A fixed label (no world point): the pill sits where it was put, centred, without dot or line.
			Found->Line->SetVisibility(ESlateVisibility::Collapsed);
			Found->Dot->SetVisibility(ESlateVisibility::Collapsed);
			if (UCanvasPanelSlot* PS = Cast<UCanvasPanelSlot>(Found->Pill->Slot)) { PS->SetAlignment(FVector2D(0.5, 0.5)); PS->SetPosition(P.Screen); }
			Found->Pill->SetVisibility(ESlateVisibility::HitTestInvisible);
			Found->Alpha = FMath::Max(Found->Alpha, 1.f); // fixed labels appear at once (a caption, a test)
			Found->Pill->SetRenderOpacity(1.f);
		}
		else
		{
			if (UCanvasPanelSlot* PS = Cast<UCanvasPanelSlot>(Found->Pill->Slot)) { PS->SetAlignment(FVector2D(0.5, 1.0)); }
			Found->Line->SetVisibility(ESlateVisibility::HitTestInvisible);
			Found->Dot->SetVisibility(ESlateVisibility::HitTestInvisible);
			Found->Pill->SetVisibility(ESlateVisibility::HitTestInvisible);
			Place(*Found, P.Anchor);
		}
	}
	// the ones no longer wanted: a fixed label goes at once, a followed one fades out in the tick
	for (FSlot& S : Slots)
	{
		if (S.bUsed && !S.bWanted && !S.Data.bHasWorld)
		{
			S.Alpha = 0.f; S.bUsed = false;
			S.Pill->SetVisibility(ESlateVisibility::Collapsed); S.Dot->SetVisibility(ESlateVisibility::Collapsed); S.Line->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

void UTABuildingNameWidget::AdvanceFades(float Dt)
{
	using namespace TANameWidgetPrivate;
	for (FSlot& S : Slots)
	{
		if (!S.bUsed || !S.Data.bHasWorld) { continue; }
		S.Alpha = S.bWanted ? FMath::Min(1.f, S.Alpha + Dt * FadeInPerSecond) : FMath::Max(0.f, S.Alpha - Dt * FadeOutPerSecond);
		if (!S.bWanted && S.Alpha <= 0.f)
		{
			S.bUsed = false;
			S.Pill->SetVisibility(ESlateVisibility::Collapsed); S.Dot->SetVisibility(ESlateVisibility::Collapsed); S.Line->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}
		const float Opacity = S.Alpha * (S.bWanted ? S.Data.DistanceAlpha : S.Data.DistanceAlpha);
		S.Pill->SetRenderOpacity(Opacity); S.Dot->SetRenderOpacity(Opacity); S.Line->SetRenderOpacity(Opacity);
	}
}

void UTABuildingNameWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	bool bAny = false;
	for (const FSlot& S : Slots) { if (S.bUsed && S.Data.bHasWorld) { bAny = true; break; } }
	if (!bAny) { return; }
	AdvanceFades(InDeltaTime);
	// Follow the camera: re-project every label's roof point every frame (a few dozen points: cheap).
	APlayerController* PC = GetOwningPlayer();
	if (!PC) { return; }
	const float ViewScale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(PC), 0.1f);
	for (FSlot& S : Slots)
	{
		if (!S.bUsed || !S.Data.bHasWorld) { continue; }
		FVector2D Px;
		if (!PC->ProjectWorldLocationToScreen(S.Data.WorldCm, Px, /*bPlayerViewportRelative=*/false))
		{
			S.Pill->SetRenderOpacity(0.f); S.Dot->SetRenderOpacity(0.f); S.Line->SetRenderOpacity(0.f); // behind the camera
			continue;
		}
		Place(S, Px / ViewScale);
	}
}
