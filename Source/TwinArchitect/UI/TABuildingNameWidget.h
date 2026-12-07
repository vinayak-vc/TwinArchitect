#pragma once

#include "CoreMinimal.h"
#include "Twin/TABuildingNames.h"
#include "UI/TAWidgetBase.h"
#include "TABuildingNameWidget.generated.h"

class UBorder;
class UCanvasPanel;
class UTextBlock;

/**
 * The building names over the map. A fixed pool of labels, each a roof DOT, a thin LEADER line and a dark glass PILL, created once and moved (nothing
 * is created or destroyed while the camera moves). The labels the service places (a few times a second) are matched by key: a new one fades in, one
 * that is no longer wanted fades out, and every frame the widget re-projects each label's roof point, so the names follow the camera smoothly. Names
 * shrink and fade with distance; the hovered building's name is bigger, cyan, and the selected one's amber. Never takes clicks.
 */
UCLASS()
class TWINARCHITECT_API UTABuildingNameWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	static constexpr int32 PoolSize = FTABuildingNames::MaxLabels + 4; // the focus labels come on top of the tier's count

	/** Shows these labels. Labels with a world point follow it every frame; the rest stay where they were put (Slate units). Extra labels are dropped. */
	void Present(const TArray<FTABuildingNames::FPlaced>& Placed);
	void HideAll() { Present({}); }
	/** How many labels are wanted right now (fading ones are not counted). */
	int32 GetVisibleCount() const;
	int32 GetPoolSize() const { return Slots.Num(); }
	FString GetPillText(int32 Index) const;
	/** The label of this key: its fade level 0..1 and whether it is wanted (tests). */
	float GetAlphaOf(const FString& Key) const;
	/** Moves the fades on by this time (the engine ticks it; tests call it directly). */
	void AdvanceFades(float DeltaSeconds);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	struct FSlot
	{
		UBorder* Pill = nullptr;
		UTextBlock* Text = nullptr;
		UBorder* Dot = nullptr;
		UBorder* Line = nullptr;
		FString Key;
		FTABuildingNames::FPlaced Data;
		bool bWanted = false;
		float Alpha = 0.f;
		bool bUsed = false;
		int32 StyleKind = -1;
		FVector2D LastAnchor = FVector2D(-1e9, -1e9);
		float LastScale = -1.f;
	};

	void BuildTree();
	void ApplyStyle(FSlot& S);
	void Place(FSlot& S, const FVector2D& Anchor);

	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> Pills;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> Texts;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> Dots;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> Lines;
	TArray<FSlot> Slots;
};
