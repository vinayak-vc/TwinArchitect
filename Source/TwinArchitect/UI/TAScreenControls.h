#pragma once

#include "CoreMinimal.h"
#include "UI/TACharts.h"
#include "UI/TAStyledControls.h"
#include "Components/EditableTextBox.h"
#include "Semantic/TASemanticTools.h"
#include "TAScreenControls.generated.h"

class UTAUITheme;

/** G2 screens: the light-theme controls with plain C++ callbacks (so the screens do not need a UFUNCTION per field). */

/** A text box that tells its owner the new text when the user commits (Enter or leaving the field). */
UCLASS()
class TWINARCHITECT_API UTAFieldBox : public UEditableTextBox
{
	GENERATED_BODY()

public:
	void Setup(const FString& InText, const FString& Hint, TFunction<void(const FString&)> InOnCommit, const UTAUITheme* Theme);
	/** For tests: what the user would do. */
	void SimulateCommit(const FString& NewText);

private:
	UFUNCTION()
	void HandleCommitted(const FText& NewText, ETextCommit::Type Type);

	TFunction<void(const FString&)> OnCommit;
};

/** A combo box that tells its owner the chosen option (not when the screen sets it). */
UCLASS()
class TWINARCHITECT_API UTAChoiceBox : public UTAStyledComboBox
{
	GENERATED_BODY()

public:
	UTAChoiceBox(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer) {}
	void Setup(const TArray<FString>& InOptions, const FString& Selected, TFunction<void(const FString&)> InOnChosen);
	/** For tests. */
	void SimulateChoose(const FString& Option);

private:
	UFUNCTION()
	void HandleChanged(FString Item, ESelectInfo::Type Type);

	TFunction<void(const FString&)> OnChosen;
	bool bSettingUp = false;
};

/**
 * The IFC viewer area of the Semantic Mapper's 3D Model tab. It draws the model's elements as shaded boxes (their bounds) in their
 * category colour, ghosted / hidden categories as the viewer state says, from the orbit camera of FTAIfcViewerState. Drag = orbit,
 * right / middle drag (or Shift + drag) = pan, wheel = zoom, a click selects the element under the cursor. This is a PREVIEW (boxes, not the real triangles): the mesh actor that draws
 * the true geometry is a separate piece of work.
 */
UCLASS()
class TWINARCHITECT_API UTAIfcPreviewView : public UTAPaintedChart
{
	GENERATED_BODY()

public:
	UTAIfcPreviewView();
	void SetViewer(const TSharedPtr<FTAIfcViewerState>& InViewer) { Viewer = InViewer; }
	void SetSelectedHighlight(int32 ElementIndex) { Highlight = ElementIndex; }
	/** The 2D position of a model-space point (chart-local pixels) and its depth in front of the camera; false behind the camera. */
	bool Project(const FVector& P, FVector2D& OutPixel, double& OutDepth) const;
	/** A ray (model space) through a chart-local pixel. */
	void MakeRay(const FVector2D& Pixel, FVector& OutOrigin, FVector& OutDir) const;
	int32 GetBoxesDrawn() const { return BoxesDrawn; }
	/** Repaints the picture (the camera changed without a mouse event). */
	void RepaintNow() { Invalidate(EInvalidateWidgetReason::Paint); }

	TFunction<void(int32 /*ElementIndex*/)> OnElementClicked;
	TFunction<void()> OnViewChanged;

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& G, const FPointerEvent& E) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& G, const FPointerEvent& E) override;
	virtual FReply NativeOnMouseMove(const FGeometry& G, const FPointerEvent& E) override;
	virtual FReply NativeOnMouseWheel(const FGeometry& G, const FPointerEvent& E) override;

private:
	void Basis(FVector& Pos, FVector& Fwd, FVector& Right, FVector& Up) const;

	TSharedPtr<FTAIfcViewerState> Viewer;
	int32 Highlight = INDEX_NONE;
	bool bDragging = false;
	bool bMoved = false;
	bool bPanning = false; // right / middle button (or Shift + left): move the view instead of orbiting
	FVector2D LastMouse = FVector2D::ZeroVector;
	FVector2D DownMouse = FVector2D::ZeroVector;
	mutable int32 BoxesDrawn = 0;
	static constexpr double VerticalFovDeg = 50.0;
};

/** The Relationships tab's graph: nodes as labelled boxes joined by labelled lines; a click chooses a node (or a line). */
UCLASS()
class TWINARCHITECT_API UTAGraphView : public UTAPaintedChart
{
	GENERATED_BODY()

public:
	UTAGraphView();
	void SetGraph(const TSharedPtr<FTARelationshipGraph>& InGraph, int32 InFocusNode, int32 InSelectedEdge);
	/** Graph coordinates (box of +-Extent) to chart-local pixels. */
	FVector2D ToPixel(const FVector2D& GraphPos) const;
	int32 HitNode(const FVector2D& Pixel) const;
	int32 HitEdge(const FVector2D& Pixel) const;
	/** The box a node is drawn in (label pill), in chart-local pixels, centred on its position. */
	FBox2D GetNodeRect(int32 NodeIndex) const;
	/** The text shown in a node's pill (long names are cut). */
	static FString NodeText(const FString& Label);

	TFunction<void(int32 /*Node*/)> OnNodeClicked;
	TFunction<void(int32 /*Edge*/)> OnEdgeClicked;
	static constexpr double Extent = 400.0;

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& G, const FPointerEvent& E) override;

private:
	TSharedPtr<FTARelationshipGraph> Graph;
	FVector2D GraphMin = FVector2D(-Extent, -Extent); // the layout's bounds: the picture is fitted and centred on them
	FVector2D GraphMax = FVector2D(Extent, Extent);
	int32 FocusNode = INDEX_NONE;
	int32 SelectedEdge = INDEX_NONE;
};
