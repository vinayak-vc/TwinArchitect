#include "UI/TACameraPathPanel.h"
#include "Blueprint/WidgetTree.h"
#include "Camera/TACameraPaths.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ScrollBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/TAGlassTheme.h"
#include "UI/TAScreenUi.h"
#include "UI/TAUITheme.h"

using namespace TADesignerUi;

TSharedRef<SWidget> UTACameraPathPanel::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTACameraPathPanel::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("PathRoot"));
	WidgetTree->RootWidget = Root;
	Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("PathCard"));
	Card->SetBrush(TAStyledControls::MakeRoundedBrush(FTAGlassTheme::Glass(), FTAGlassTheme::GlassBorder(), 10.f, 1.f));
	Card->SetPadding(FMargin(14.f));
	if (UCanvasPanelSlot* S = Root->AddChildToCanvas(Card))
	{
		S->SetAnchors(FAnchors(1.f, 0.f, 1.f, 0.f)); // top right, under the top bar
		S->SetAlignment(FVector2D(1.f, 0.f));
		S->SetPosition(FVector2D(-12.0, 104.0));
		S->SetSize(FVector2D(400.0, 460.0));
	}
	Body = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("PathBody"));
	Card->SetContent(Body);
	SetVisibility(ESlateVisibility::Collapsed);
}

void UTACameraPathPanel::Open()
{
	TakeWidget();
	bOpen = true;
	Refresh();
}

void UTACameraPathPanel::Close()
{
	bOpen = false;
	SetVisibility(ESlateVisibility::Collapsed);
}

void UTACameraPathPanel::Refresh()
{
	if (!Body) { return; }
	Body->ClearChildren();
	RowCount = 0;
	if (!bOpen) { SetVisibility(ESlateVisibility::Collapsed); return; }
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	const UTAUITheme* Th = GetDefault<UTAUITheme>();

	UHorizontalBox* Head = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddH(Head, Txt(WidgetTree, TEXT("Camera paths"), UTAUITheme::TextSizeTitle, FTAGlassTheme::TextPrimary(), true, false), FMargin(0.f), true);
	AddH(Head, Btn(WidgetTree, TEXT("x"), FTAGlassTheme::ControlFill(), FTAGlassTheme::TextPrimary(), [this]() { Close(); }), FMargin(0.f));
	AddV(Body, Head, FMargin(0.f, 0.f, 0.f, 4.f));
	GWrapAt = 360.f; // measured at the card width, or the next row is drawn over it
	AddV(Body, Txt(WidgetTree, TEXT("Fly the camera where you want it and press K to drop a keyframe. Play flies through them."), UTAUITheme::TextSizeCaption, FTAGlassTheme::TextMuted(), false, true), FMargin(0.f, 0.f, 0.f, 8.f));
	GWrapAt = 0.f;

	const TArray<FTACameraPath> Paths = PathsProvider ? PathsProvider() : TArray<FTACameraPath>();
	UHorizontalBox* Actions = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddH(Actions, Btn(WidgetTree, TEXT("+ New path"), FTAGlassTheme::ControlFill(), FTAGlassTheme::TextPrimary(), [this]() { if (OnNewPath) { OnNewPath(); } }, Paths.Num() < FTACameraPaths::MaxPaths), FMargin(0.f, 0.f, 6.f, 0.f));
	AddH(Actions, Btn(WidgetTree, TEXT("Keyframe (K)"), Th->Accent, FLinearColor::White, [this]() { if (OnAddKey) { OnAddKey(); } }), FMargin(0.f, 0.f, 6.f, 0.f));
	AddH(Actions, Btn(WidgetTree, TEXT("Stop"), FTAGlassTheme::ControlFill(), FTAGlassTheme::TextPrimary(), [this]() { if (OnStop) { OnStop(); } }), FMargin(0.f));
	AddV(Body, Actions, FMargin(0.f, 0.f, 0.f, 10.f));

	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	if (UVerticalBoxSlot* S = Body->AddChildToVerticalBox(Scroll)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
	UVerticalBox* List = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Scroll->AddChild(List);
	if (Paths.Num() == 0)
	{
		AddV(List, Txt(WidgetTree, TEXT("No paths yet. Press K (or New path) to start one."), UTAUITheme::TextSizeBody, FTAGlassTheme::TextMuted(), false, true), FMargin(0.f));
	}
	for (const FTACameraPath& P : Paths)
	{
		++RowCount;
		const bool bRec = P.Id == RecordingId;
		UVerticalBox* Item = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		AddV(Item, Sized(WidgetTree, Field(WidgetTree, Th, P.Name, TEXT("Path name"), [this, Id = P.Id](const FString& T) { if (OnRename && !T.TrimStartAndEnd().IsEmpty()) { OnRename(Id, T); } }), 0.f, 30.f), FMargin(0.f, 0.f, 0.f, 4.f));
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		AddH(Row, Txt(WidgetTree, FString::Printf(TEXT("%s, %.0f s"), *Plural(P.Keys.Num(), TEXT("keyframe"), TEXT("keyframes")), FTACameraPaths::TotalSec(P)), UTAUITheme::TextSizeCaption, FTAGlassTheme::TextMuted(), false, false), FMargin(0.f), true);
		AddH(Row, Btn(WidgetTree, bRec ? TEXT("Recording") : TEXT("Record"), bRec ? Th->Accent : FTAGlassTheme::ControlFill(), bRec ? FLinearColor::White : FTAGlassTheme::TextPrimary(), [this, Id = P.Id]() { RecordingId = Id; if (OnRecordOn) { OnRecordOn(Id); } Refresh(); }), FMargin(0.f, 0.f, 4.f, 0.f));
		AddH(Row, Btn(WidgetTree, TEXT("Play"), FTAGlassTheme::ControlFill(), FTAGlassTheme::TextPrimary(), [this, Id = P.Id]() { if (OnPlay) { OnPlay(Id); } }, P.Keys.Num() > 0), FMargin(0.f, 0.f, 4.f, 0.f));
		AddH(Row, Btn(WidgetTree, TEXT("x"), FLinearColor(0.55f, 0.12f, 0.14f, 1.f), FTAGlassTheme::TextPrimary(), [this, Id = P.Id]() { if (OnDelete) { OnDelete(Id); } }), FMargin(0.f));
		AddV(Item, Row, FMargin(0.f));
		AddV(List, Card(WidgetTree, Item, Th, FMargin(8.f)), FMargin(0.f, 0.f, 0.f, 6.f));
	}
}
