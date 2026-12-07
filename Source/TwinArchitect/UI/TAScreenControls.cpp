#include "UI/TAScreenControls.h"

#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "UI/TAUITheme.h"

// ---------------------------------------------------------------------------------------------------------------------
// Field and choice boxes
// ---------------------------------------------------------------------------------------------------------------------

void UTAFieldBox::Setup(const FString& InText, const FString& Hint, TFunction<void(const FString&)> InOnCommit, const UTAUITheme* Theme)
{
	OnCommit = MoveTemp(InOnCommit);
	TAStyledControls::StyleTextBox(this, Theme);
	SetText(FText::FromString(InText));
	SetHintText(FText::FromString(Hint));
	OnTextCommitted.RemoveAll(this);
	OnTextCommitted.AddDynamic(this, &UTAFieldBox::HandleCommitted);
}

void UTAFieldBox::HandleCommitted(const FText& NewText, ETextCommit::Type Type)
{
	if ((Type == ETextCommit::OnEnter || Type == ETextCommit::OnUserMovedFocus) && OnCommit)
	{
		OnCommit(NewText.ToString());
	}
}

void UTAFieldBox::SimulateCommit(const FString& NewText)
{
	SetText(FText::FromString(NewText));
	if (OnCommit) { OnCommit(NewText); }
}

void UTAChoiceBox::Setup(const TArray<FString>& InOptions, const FString& Selected, TFunction<void(const FString&)> InOnChosen)
{
	bSettingUp = true;
	OnChosen = MoveTemp(InOnChosen);
	ClearOptions();
	for (const FString& O : InOptions) { AddOption(O); }
	if (!Selected.IsEmpty() && InOptions.Contains(Selected)) { SetSelectedOption(Selected); }
	OnSelectionChanged.RemoveAll(this);
	OnSelectionChanged.AddDynamic(this, &UTAChoiceBox::HandleChanged);
	bSettingUp = false;
}

void UTAChoiceBox::HandleChanged(FString Item, ESelectInfo::Type Type)
{
	if (!bSettingUp && Type != ESelectInfo::Direct && OnChosen) { OnChosen(Item); }
}

void UTAChoiceBox::SimulateChoose(const FString& Option)
{
	SetSelectedOption(Option);
	if (OnChosen) { OnChosen(Option); }
}

// ---------------------------------------------------------------------------------------------------------------------
// IFC preview
// ---------------------------------------------------------------------------------------------------------------------

UTAIfcPreviewView::UTAIfcPreviewView()
{
	ChartWidth = 560.f;
	ChartHeight = 380.f;
	SetVisibility(ESlateVisibility::Visible); // receives the drag, wheel and click
}

void UTAIfcPreviewView::Basis(FVector& Pos, FVector& Fwd, FVector& Right, FVector& Up) const
{
	Pos = Viewer->GetCameraPosition();
	const FTAIfcViewerState::FTransformPanel P = Viewer->GetTransformPanel();
	const FTAIfcModel* M = Viewer->GetModel();
	const FVector Target = Viewer->GetTarget();
	(void)M; (void)P;
	Fwd = (Target - Pos).GetSafeNormal();
	Right = FVector::CrossProduct(Fwd, FVector(0, 0, 1)).GetSafeNormal();
	if (Right.IsNearlyZero()) { Right = FVector(1, 0, 0); }
	Up = FVector::CrossProduct(Right, Fwd).GetSafeNormal();
}

bool UTAIfcPreviewView::Project(const FVector& PModel, FVector2D& OutPixel, double& OutDepth) const
{
	if (!Viewer.IsValid()) { return false; }
	FVector Pos, Fwd, Right, Up;
	Basis(Pos, Fwd, Right, Up);
	const FTAIfcViewerState::FTransformPanel T = Viewer->GetTransformPanel();
	const FVector World = PModel * T.Scale + T.Location;
	const FVector Rel = World - Pos;
	const double Depth = FVector::DotProduct(Rel, Fwd);
	if (Depth < 0.05) { return false; }
	const double F = ChartHeight * 0.5 / FMath::Tan(FMath::DegreesToRadians(VerticalFovDeg * 0.5));
	OutPixel = FVector2D(ChartWidth * 0.5 + FVector::DotProduct(Rel, Right) / Depth * F, ChartHeight * 0.5 - FVector::DotProduct(Rel, Up) / Depth * F);
	OutDepth = Depth;
	return true;
}

void UTAIfcPreviewView::MakeRay(const FVector2D& Pixel, FVector& OutOrigin, FVector& OutDir) const
{
	FVector Pos, Fwd, Right, Up;
	Basis(Pos, Fwd, Right, Up);
	const double F = ChartHeight * 0.5 / FMath::Tan(FMath::DegreesToRadians(VerticalFovDeg * 0.5));
	const double X = (Pixel.X - ChartWidth * 0.5) / F, Y = -(Pixel.Y - ChartHeight * 0.5) / F;
	const FTAIfcViewerState::FTransformPanel T = Viewer->GetTransformPanel();
	// back to model space (the panel's scale and location; rotation is not applied in this preview)
	OutOrigin = (Pos - T.Location) / T.Scale;
	OutDir = ((Fwd + Right * X + Up * Y).GetSafeNormal()) / T.Scale;
	OutDir = OutDir.GetSafeNormal();
}

int32 UTAIfcPreviewView::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled) + 1;
	if (bFillSize) { const FVector2f S = AllottedGeometry.GetLocalSize(); if (S.X > 40.f && S.Y > 40.f) { ChartWidth = S.X; ChartHeight = S.Y; } }
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("GenericWhiteBox");
	FSlateDrawElement::MakeBox(OutDrawElements, Layer, AllottedGeometry.ToPaintGeometry(FVector2f(ChartWidth, ChartHeight), FSlateLayoutTransform()), White, ESlateDrawEffect::None, FLinearColor(0.07f, 0.09f, 0.14f, 1.f));
	++Layer;
	BoxesDrawn = 0;
	if (!Viewer.IsValid() || !Viewer->GetModel()) { return Layer; }
	const FTAIfcModel& M = *Viewer->GetModel();
	struct FItem { double Depth; FBox2D Rect; FLinearColor Colour; bool bHot; };
	TArray<FItem> Items;
	Items.Reserve(FMath::Min(M.Elements.Num(), 20000));
	const TArray<FTAIfcCategoryDef>& Cats = FTAIfcCategories::GetAll();
	// The camera is worked out ONCE per paint (it used to be recomputed for every one of the 8 corners of every element: 100,000 times a frame for the hospital).
	FVector CamPos, CamFwd, CamRight, CamUp;
	Basis(CamPos, CamFwd, CamRight, CamUp);
	const FTAIfcViewerState::FTransformPanel Panel = Viewer->GetTransformPanel();
	const double Focal = ChartHeight * 0.5 / FMath::Tan(FMath::DegreesToRadians(VerticalFovDeg * 0.5));
	auto ProjectFast = [&](const FVector& PModel, FVector2D& OutPx, double& OutD) -> bool
	{
		const FVector Rel = PModel * Panel.Scale + Panel.Location - CamPos;
		OutD = FVector::DotProduct(Rel, CamFwd);
		if (OutD < 0.05) { return false; }
		OutPx = FVector2D(ChartWidth * 0.5 + FVector::DotProduct(Rel, CamRight) / OutD * Focal, ChartHeight * 0.5 - FVector::DotProduct(Rel, CamUp) / OutD * Focal);
		return true;
	};
	for (int32 E = 0; E < M.Elements.Num() && Items.Num() < 20000; ++E)
	{
		const FTAIfcElement& El = M.Elements[E];
		if (El.IndexCount <= 0) { continue; }
		const ETACategoryView View = Viewer->GetCategoryView(El.Category);
		if (View == ETACategoryView::Hidden) { continue; }
		FBox2D Rect(ForceInit);
		double DepthSum = 0.0;
		int32 Behind = 0;
		const FVector Min = El.Bounds.Min, Max = El.Bounds.Max;
		for (int32 C = 0; C < 8; ++C)
		{
			FVector2D Px; double D = 0.0;
			if (!ProjectFast(FVector((C & 1) ? Max.X : Min.X, (C & 2) ? Max.Y : Min.Y, (C & 4) ? Max.Z : Min.Z), Px, D)) { ++Behind; continue; }
			Rect += Px; DepthSum += D;
		}
		if (Behind > 0 || !Rect.bIsValid) { continue; }
		FLinearColor Col = Cats.IsValidIndex(El.Category) ? Cats[El.Category].Colour : FLinearColor::Gray;
		Col.A = View == ETACategoryView::Ghost ? FTAIfcViewerState::GhostOpacity : 0.85f;
		// Sub-pixel and off-screen boxes are never drawn: leave them out before the sort (a hospital has 14,000 elements).
		if (Rect.GetSize().X < 0.8 || Rect.GetSize().Y < 0.8 || Rect.Max.X < 0 || Rect.Max.Y < 0 || Rect.Min.X > ChartWidth || Rect.Min.Y > ChartHeight) { continue; }
		Items.Add({ DepthSum / 8.0, Rect, Col, E == Highlight });
	}
	// At most 5000 boxes are drawn: the biggest on screen (the rest are a few pixels each and only cost a frame their time).
	if (Items.Num() > 5000)
	{
		Items.Sort([](const FItem& A, const FItem& B) { return A.Rect.GetSize().X * A.Rect.GetSize().Y > B.Rect.GetSize().X * B.Rect.GetSize().Y; });
		Items.SetNum(5000);
	}
	Items.Sort([](const FItem& A, const FItem& B) { return A.Depth > B.Depth; }); // far to near
	for (const FItem& It : Items)
	{
		const FVector2D Size = It.Rect.GetSize();
		if (Size.X < 0.5 || Size.Y < 0.5 || It.Rect.Max.X < 0 || It.Rect.Max.Y < 0 || It.Rect.Min.X > ChartWidth || It.Rect.Min.Y > ChartHeight) { continue; }
		FSlateDrawElement::MakeBox(OutDrawElements, Layer, AllottedGeometry.ToPaintGeometry(FVector2f(Size.X, Size.Y), FSlateLayoutTransform(FVector2f(It.Rect.Min))), White, ESlateDrawEffect::None, It.bHot ? FLinearColor(1.f, 0.85f, 0.1f, 1.f) : It.Colour);
		++BoxesDrawn;
	}
	return Layer + 1;
}

FReply UTAIfcPreviewView::NativeOnMouseButtonDown(const FGeometry& G, const FPointerEvent& E)
{
	const FKey Button = E.GetEffectingButton();
	if ((Button == EKeys::LeftMouseButton || Button == EKeys::RightMouseButton || Button == EKeys::MiddleMouseButton) && Viewer.IsValid())
	{
		bDragging = true; bMoved = false;
		bPanning = Button != EKeys::LeftMouseButton || E.IsShiftDown();
		DownMouse = LastMouse = LocalMouse(G, E);
		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	return Super::NativeOnMouseButtonDown(G, E);
}

FReply UTAIfcPreviewView::NativeOnMouseMove(const FGeometry& G, const FPointerEvent& E)
{
	if (bDragging && Viewer.IsValid())
	{
		const FVector2D Now = LocalMouse(G, E);
		const FVector2D D = Now - LastMouse;
		if ((Now - DownMouse).Size() > 3.0) { bMoved = true; }
		if (bMoved)
		{
			if (bPanning)
			{
				const double F = ChartHeight * 0.5 / FMath::Tan(FMath::DegreesToRadians(VerticalFovDeg * 0.5));
				Viewer->Pan(-D.X / F, D.Y / F);
			}
			else
			{
				Viewer->Orbit(-D.X * 0.4, D.Y * 0.4);
			}
			if (OnViewChanged) { OnViewChanged(); }
		}
		LastMouse = Now;
		return FReply::Handled();
	}
	return Super::NativeOnMouseMove(G, E);
}

FReply UTAIfcPreviewView::NativeOnMouseButtonUp(const FGeometry& G, const FPointerEvent& E)
{
	const FKey Button = E.GetEffectingButton();
	if (bDragging && (Button == EKeys::LeftMouseButton || Button == EKeys::RightMouseButton || Button == EKeys::MiddleMouseButton))
	{
		bDragging = false;
		if (!bMoved && !bPanning && Viewer.IsValid())
		{
			FVector O, D;
			MakeRay(LocalMouse(G, E), O, D);
			const int32 Hit = Viewer->PickElement(O, D);
			Viewer->SelectElement(Hit);
			if (OnElementClicked) { OnElementClicked(Hit); }
		}
		return FReply::Handled().ReleaseMouseCapture();
	}
	return Super::NativeOnMouseButtonUp(G, E);
}

FReply UTAIfcPreviewView::NativeOnMouseWheel(const FGeometry& G, const FPointerEvent& E)
{
	if (Viewer.IsValid())
	{
		Viewer->Zoom(E.GetWheelDelta() > 0.f ? 0.9 : 1.1);
		if (OnViewChanged) { OnViewChanged(); }
		return FReply::Handled();
	}
	return Super::NativeOnMouseWheel(G, E);
}

// ---------------------------------------------------------------------------------------------------------------------
// Graph view
// ---------------------------------------------------------------------------------------------------------------------

UTAGraphView::UTAGraphView()
{
	// A UserWidget is SelfHitTestInvisible by default, so it would never receive the click on a node.
	SetVisibility(ESlateVisibility::Visible);
}

void UTAGraphView::SetGraph(const TSharedPtr<FTARelationshipGraph>& InGraph, int32 InFocusNode, int32 InSelectedEdge)
{
	Graph = InGraph;
	FocusNode = InFocusNode;
	SelectedEdge = InSelectedEdge;
	// Fit and centre: the picture is scaled to the layout's real bounds, not the fixed +-Extent box.
	GraphMin = FVector2D(-Extent, -Extent); GraphMax = FVector2D(Extent, Extent);
	if (Graph.IsValid() && Graph->GetNodes().Num() > 0)
	{
		GraphMin = GraphMax = Graph->GetNodes()[0].Pos;
		for (const FTAGraphNode& N : Graph->GetNodes()) { GraphMin.X = FMath::Min(GraphMin.X, N.Pos.X); GraphMin.Y = FMath::Min(GraphMin.Y, N.Pos.Y); GraphMax.X = FMath::Max(GraphMax.X, N.Pos.X); GraphMax.Y = FMath::Max(GraphMax.Y, N.Pos.Y); }
	}
}

FString UTAGraphView::NodeText(const FString& Label)
{
	return Label.Len() > 26 ? Label.Left(25) + TEXT("...") : Label;
}

FVector2D UTAGraphView::ToPixel(const FVector2D& P) const
{
	const double PadX = 110.0, PadY = 36.0; // room for the label pills at the edges
	const double W = FMath::Max(1.0, GraphMax.X - GraphMin.X), H = FMath::Max(1.0, GraphMax.Y - GraphMin.Y);
	// one scale for both axes keeps the shape; the picture is centred in the canvas
	const double S = FMath::Min((ChartWidth - 2 * PadX) / W, (ChartHeight - 2 * PadY) / H);
	const FVector2D Centre = (GraphMin + GraphMax) * 0.5;
	return FVector2D(ChartWidth * 0.5 + (P.X - Centre.X) * S, ChartHeight * 0.5 + (P.Y - Centre.Y) * S);
}

FBox2D UTAGraphView::GetNodeRect(int32 NodeIndex) const
{
	if (!Graph.IsValid() || !Graph->GetNodes().IsValidIndex(NodeIndex)) { return FBox2D(ForceInit); }
	const FTAGraphNode& N = Graph->GetNodes()[NodeIndex];
	const FVector2D P = ToPixel(N.Pos);
	const double W = NodeText(N.Label).Len() * 6.8 + 18.0, H = 24.0;
	return FBox2D(P - FVector2D(W * 0.5, H * 0.5), P + FVector2D(W * 0.5, H * 0.5));
}

int32 UTAGraphView::HitNode(const FVector2D& Pixel) const
{
	if (!Graph.IsValid()) { return INDEX_NONE; }
	// the whole pill is the target (a little larger), the nearest centre wins where pills overlap
	int32 Best = INDEX_NONE;
	double BestD = TNumericLimits<double>::Max();
	for (int32 I = 0; I < Graph->GetNodes().Num(); ++I)
	{
		const FBox2D R = GetNodeRect(I).ExpandBy(4.0);
		if (!R.IsInside(Pixel)) { continue; }
		const double D = FVector2D::Distance(R.GetCenter(), Pixel);
		if (D < BestD) { BestD = D; Best = I; }
	}
	return Best;
}

int32 UTAGraphView::HitEdge(const FVector2D& Pixel) const
{
	if (!Graph.IsValid()) { return INDEX_NONE; }
	int32 Best = INDEX_NONE;
	double BestD = 6.0;
	for (int32 I = 0; I < Graph->GetEdges().Num(); ++I)
	{
		const FTAGraphEdge& E = Graph->GetEdges()[I];
		const FVector2D A = ToPixel(Graph->GetNodes()[E.From].Pos), B = ToPixel(Graph->GetNodes()[E.To].Pos);
		const FVector2D AB = B - A;
		const double L2 = AB.SizeSquared();
		const double T = L2 > 0.0 ? FMath::Clamp(FVector2D::DotProduct(Pixel - A, AB) / L2, 0.0, 1.0) : 0.0;
		const double D = FVector2D::Distance(Pixel, A + AB * T);
		if (D < BestD) { BestD = D; Best = I; }
	}
	return Best;
}

FReply UTAGraphView::NativeOnMouseButtonDown(const FGeometry& G, const FPointerEvent& E)
{
	if (E.GetEffectingButton() == EKeys::LeftMouseButton && Graph.IsValid())
	{
		const FVector2D P = LocalMouse(G, E);
		const int32 N = HitNode(P);
		if (N != INDEX_NONE) { if (OnNodeClicked) { OnNodeClicked(N); } return FReply::Handled(); }
		const int32 Ed = HitEdge(P);
		if (Ed != INDEX_NONE) { if (OnEdgeClicked) { OnEdgeClicked(Ed); } return FReply::Handled(); }
	}
	return Super::NativeOnMouseButtonDown(G, E);
}

int32 UTAGraphView::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled) + 1;
	if (bFillSize) { const FVector2f S = AllottedGeometry.GetLocalSize(); if (S.X > 40.f && S.Y > 40.f) { ChartWidth = S.X; ChartHeight = S.Y; } }
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("GenericWhiteBox");
	FSlateDrawElement::MakeBox(OutDrawElements, Layer, AllottedGeometry.ToPaintGeometry(FVector2f(ChartWidth, ChartHeight), FSlateLayoutTransform()), White, ESlateDrawEffect::None, FLinearColor(0.07f, 0.09f, 0.14f, 1.f));
	++Layer;
	if (!Graph.IsValid()) { return Layer; }
	TSet<int32> Focus;
	if (FocusNode != INDEX_NONE) { Focus = Graph->GetFocusSet(FocusNode); }
	const FSlateFontInfo Font = UTAUITheme::GetPoppinsFont(ETAFontWeight::Regular, UTAUITheme::TextSizeCaption);
	for (int32 I = 0; I < Graph->GetEdges().Num(); ++I)
	{
		const FTAGraphEdge& E = Graph->GetEdges()[I];
		const bool bDim = FocusNode != INDEX_NONE && !(Focus.Contains(E.From) && Focus.Contains(E.To) && (E.From == FocusNode || E.To == FocusNode));
		const FVector2D A = ToPixel(Graph->GetNodes()[E.From].Pos), B = ToPixel(Graph->GetNodes()[E.To].Pos);
		const FLinearColor C = I == SelectedEdge ? FLinearColor(0.93f, 0.55f, 0.1f, 1.f) : (E.bUserCreated ? FLinearColor(0.36f, 0.37f, 0.94f, bDim ? 0.15f : 0.9f) : FLinearColor(0.45f, 0.5f, 0.58f, bDim ? 0.12f : 0.7f));
		FSlateDrawElement::MakeLines(OutDrawElements, Layer, AllottedGeometry.ToPaintGeometry(), TArray<FVector2f>{ FVector2f(A), FVector2f(B) }, ESlateDrawEffect::None, C, true, I == SelectedEdge ? 3.f : 1.5f);
		if (!bDim)
		{
			const FVector2D Mid = (A + B) * 0.5;
			FSlateDrawElement::MakeText(OutDrawElements, Layer + 1, AllottedGeometry.ToPaintGeometry(FVector2f(1.f, 1.f), FSlateLayoutTransform(FVector2f(Mid))), E.Type.ToString().Replace(TEXT("_"), TEXT(" ")), Font, ESlateDrawEffect::None, FLinearColor(0.68f, 0.74f, 0.84f, 1.f));
		}
	}
	for (int32 I = 0; I < Graph->GetNodes().Num(); ++I)
	{
		const FTAGraphNode& N = Graph->GetNodes()[I];
		const bool bDim = FocusNode != INDEX_NONE && !Focus.Contains(I);
		const FVector2D P = ToPixel(N.Pos);
		FLinearColor C = N.Kind == ETASemanticKind::Building ? FLinearColor(0.36f, 0.37f, 0.94f) : N.Kind == ETASemanticKind::District ? FLinearColor(0.1f, 0.65f, 0.4f)
			: N.Kind == ETASemanticKind::Agency ? FLinearColor(0.9f, 0.55f, 0.15f) : FLinearColor(0.4f, 0.47f, 0.58f);
		if (I == FocusNode) { C = FLinearColor(0.1f, 0.12f, 0.2f); }
		C.A = bDim ? 0.2f : 1.f;
		const FBox2D Pill = GetNodeRect(I);
		FSlateDrawElement::MakeBox(OutDrawElements, Layer + 2, AllottedGeometry.ToPaintGeometry(FVector2f(Pill.GetSize()), FSlateLayoutTransform(FVector2f(Pill.Min))), White, ESlateDrawEffect::None, C);
		FSlateDrawElement::MakeText(OutDrawElements, Layer + 3, AllottedGeometry.ToPaintGeometry(FVector2f(1.f, 1.f), FSlateLayoutTransform(FVector2f(Pill.Min + FVector2D(9, 4)))), NodeText(N.Label), Font, ESlateDrawEffect::None, FLinearColor(1.f, 1.f, 1.f, bDim ? 0.3f : 1.f));
		(void)P;
	}
	return Layer + 4;
}
