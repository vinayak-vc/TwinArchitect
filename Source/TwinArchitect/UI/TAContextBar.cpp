#include "UI/TAContextBar.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TAComponentService.h"
#include "UI/TAGlassTheme.h"
#include "UI/TAScreenUi.h"
#include "UI/TAUITheme.h"

using namespace TADesignerUi;

// ---------------------------------------------------------------------------
// Pure rules
// ---------------------------------------------------------------------------

const FTAContextBar::FEntry& FTAContextBar::EntryFor(ETAContextAction Action)
{
	static const FEntry Table[] = {
		{ ETAContextAction::Move,      TEXT("Move"),     TEXT("M"),      TEXT("Move it: drag, then click to confirm (Esc cancels).") },
		{ ETAContextAction::Rotate,    TEXT("Rotate"),   TEXT("R"),      TEXT("Rotate it: move the mouse sideways, click to confirm (Shift snaps to 15 degrees).") },
		{ ETAContextAction::ScaleDown, TEXT("Smaller"),  TEXT("-"),      TEXT("Make the model 10 percent smaller.") },
		{ ETAContextAction::ScaleUp,   TEXT("Bigger"),   TEXT("+"),      TEXT("Make the model 10 percent bigger.") },
		{ ETAContextAction::Colour,    TEXT("Colour"),   TEXT(""),       TEXT("Change its colour.") },
		{ ETAContextAction::Delete,    TEXT("Delete"),   TEXT("Delete"), TEXT("Delete it (Ctrl+Z brings it back).") },
	};
	return Table[FMath::Clamp(static_cast<int32>(Action), 0, 5)];
}

TArray<ETAContextAction> FTAContextBar::ActionsFor(ETAComponentType Type)
{
	TArray<ETAContextAction> A = { ETAContextAction::Move, ETAContextAction::Rotate };
	if (Type == ETAComponentType::Model)
	{
		A.Add(ETAContextAction::ScaleDown);
		A.Add(ETAContextAction::ScaleUp);
	}
	else
	{
		A.Add(ETAContextAction::Colour);
	}
	A.Add(ETAContextAction::Delete);
	return A;
}

float FTAContextBar::StepScale(float Current, bool bUp)
{
	const float Base = FMath::IsFinite(Current) && Current > 0.f ? Current : 1.f;
	return FMath::Clamp(Base * (bUp ? 1.1f : 1.f / 1.1f), UTAComponentService::MinModelScale, UTAComponentService::MaxModelScale);
}

FVector2D FTAContextBar::ClampPosition(const FVector2D& Anchor, const FVector2D& BarSize, const FVector2D& Viewport)
{
	FVector2D P(Anchor.X - BarSize.X * 0.5, Anchor.Y - BarSize.Y - 16.0);
	const double MinX = LeftReserve;
	const double MaxX = FMath::Max(MinX, Viewport.X - BarSize.X - EdgeMargin);
	const double MinY = TopReserve;
	const double MaxY = FMath::Max(MinY, Viewport.Y - BarSize.Y - BottomReserve);
	P.X = FMath::Clamp(P.X, MinX, MaxX);
	P.Y = FMath::Clamp(P.Y, MinY, MaxY);
	return P;
}

// ---------------------------------------------------------------------------
// Widget
// ---------------------------------------------------------------------------

TSharedRef<SWidget> UTAContextBar::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTAContextBar::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("ContextRoot"));
	WidgetTree->RootWidget = Root;
	Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ContextCard"));
	Card->SetBrush(TAStyledControls::MakeRoundedBrush(FTAGlassTheme::GlassSolid(), FTAGlassTheme::GlassBorder(), 8.f, 1.f));
	Card->SetPadding(FMargin(6.f));
	BarSlot = Root->AddChildToCanvas(Card);
	if (BarSlot)
	{
		BarSlot->SetAnchors(FAnchors(0.f, 0.f, 0.f, 0.f));
		BarSlot->SetAutoSize(true);
	}
	Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ContextRow"));
	Card->SetContent(Row);
	SetVisibility(ESlateVisibility::Collapsed);
}

void UTAContextBar::RebuildButtons(ETAComponentType Type)
{
	if (!Row) { return; }
	Row->ClearChildren();
	ActionsShown = FTAContextBar::ActionsFor(Type);
	for (const ETAContextAction A : ActionsShown)
	{
		const FTAContextBar::FEntry& E = FTAContextBar::EntryFor(A);
		const bool bDanger = A == ETAContextAction::Delete;
		UTAInsightsButton* B = Btn(WidgetTree, E.Label, bDanger ? FLinearColor(0.55f, 0.12f, 0.14f, 1.f) : FTAGlassTheme::ControlFill(), FTAGlassTheme::TextPrimary(), [this, A]() { Press(A); });
		B->SetToolTipText(FText::FromString(E.Shortcut.IsEmpty() ? E.Tooltip : FString::Printf(TEXT("%s  [%s]"), *E.Tooltip, *E.Shortcut)));
		AddH(Row, B, FMargin(0.f, 0.f, 4.f, 0.f));
	}
	TypeShown = Type;
	bHaveButtons = true;
}

void UTAContextBar::Refresh()
{
	const FTAContextSelection Sel = SelectionProvider ? SelectionProvider() : FTAContextSelection();
	const bool bHide = !Sel.bSelected || Sel.bBusy || (ShouldHide && ShouldHide());
	if (bHide)
	{
		bShown = false;
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	if (!bHaveButtons || TypeShown != Sel.Type) { RebuildButtons(Sel.Type); }
	bShown = true;
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	// About 74 px per button plus padding; the exact size is not needed for keeping it on screen.
	const FVector2D BarSize(ActionsShown.Num() * 74.0 + 12.0, 44.0);
	PositionShown = FTAContextBar::ClampPosition(Sel.ScreenAnchor, BarSize, Sel.Viewport);
	if (BarSlot) { BarSlot->SetPosition(PositionShown); }
}

void UTAContextBar::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	SinceRefresh += InDeltaTime;
	if (SinceRefresh >= 0.04f) { SinceRefresh = 0.f; Refresh(); }
}
