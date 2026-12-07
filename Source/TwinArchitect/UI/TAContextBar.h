#pragma once

#include "CoreMinimal.h"
#include "Core/TAProjectTypes.h"
#include "UI/TAWidgetBase.h"
#include "TAContextBar.generated.h"

class UCanvasPanelSlot;
class UHorizontalBox;

/** BT-137: what the small bar next to a selected component can do. */
enum class ETAContextAction : uint8
{
	Move,
	Rotate,
	ScaleDown,
	ScaleUp,
	Colour,
	Delete
};

/** Pure rules of the context bar (tested without a screen). */
struct TWINARCHITECT_API FTAContextBar
{
	struct FEntry
	{
		ETAContextAction Action = ETAContextAction::Move;
		FString Label;
		FString Shortcut;
		FString Tooltip;
	};

	/** One of the six entries. */
	static const FEntry& EntryFor(ETAContextAction Action);
	/** The actions that apply to a component type, in display order: every type can Move, Rotate and Delete; only a model can scale (it has a uniform scale); a model has no colour. */
	static TArray<ETAContextAction> ActionsFor(ETAComponentType Type);
	/** A model's scale one step up (+10 percent) or down (-10 percent), clamped to the service limits. */
	static float StepScale(float Current, bool bUp);
	/** Top-left of the bar: centred over the anchor, 16 px above it, kept inside the viewport and out of the left panel, the top bar and the guide bar. */
	static FVector2D ClampPosition(const FVector2D& Anchor, const FVector2D& BarSize, const FVector2D& Viewport);
	static constexpr float LeftReserve = 360.f;   // the left accordion panel
	static constexpr float TopReserve = 64.f;     // the top bar
	static constexpr float BottomReserve = 170.f; // the guide bar and its toasts
	static constexpr float EdgeMargin = 12.f;
};

/** What the owner tells the bar about the selection each tick. */
struct FTAContextSelection
{
	bool bSelected = false;
	ETAComponentType Type = ETAComponentType::Building;
	FVector2D ScreenAnchor = FVector2D::ZeroVector; // above the selected thing, in viewport pixels
	FVector2D Viewport = FVector2D(1920.0, 1080.0);
	bool bBusy = false; // a Move / Rotate preview is running: the bar steps aside
};

/** BT-137: the small bar that follows the selected component with Move / Rotate / Scale / Colour / Delete. */
UCLASS()
class TWINARCHITECT_API UTAContextBar : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	TFunction<FTAContextSelection()> SelectionProvider;
	TFunction<void(ETAContextAction)> OnAction;
	/** When this returns true the bar hides itself (showcase mode). */
	TFunction<bool()> ShouldHide;

	void Press(ETAContextAction Action) { if (OnAction) { OnAction(Action); } }
	/** Re-reads the selection: shows, hides, rebuilds the buttons when the type changed, and moves the bar. */
	void Refresh();
	bool IsBarShown() const { return bShown; }
	TArray<ETAContextAction> GetActionsShown() const { return ActionsShown; }
	FVector2D GetPosition() const { return PositionShown; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildTree();
	void RebuildButtons(ETAComponentType Type);

	UPROPERTY(Transient)
	TObjectPtr<UHorizontalBox> Row;
	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanelSlot> BarSlot;

	TArray<ETAContextAction> ActionsShown;
	FVector2D PositionShown = FVector2D::ZeroVector;
	ETAComponentType TypeShown = ETAComponentType::Building;
	bool bHaveButtons = false;
	bool bShown = false;
	float SinceRefresh = 1.f;
};
