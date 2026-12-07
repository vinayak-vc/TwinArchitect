#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "TARainOverlayWidget.generated.h"

/**
 * Rain and snow you can SEE from any camera height. The 3D particles live in a small box around the camera, so from a flying camera
 * hundreds of metres up they are far too thin to show and the scene only gets darker. This overlay paints streaks (and flakes) across the
 * screen: two depth layers (thin faint far ones, thick bright near ones), a wind slant and a fall speed in screen space. It never takes the mouse,
 * sits under the HUD and costs one batched draw of at most MaxStreaks lines.
 */
UCLASS()
class TWINARCHITECT_API UTARainOverlayWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxStreaks = 260;

	/** Rain and snow 0..1 (the weather's own intensities). */
	void SetIntensities(float InRain, float InSnow);
	float GetRain() const { return Rain; }
	float GetSnow() const { return Snow; }
	/** How many streaks / flakes are drawn at an intensity (0 for none; at least 20 for any rain at all). */
	static int32 StreakCount(float Intensity);
	/** The streaks drawn last frame (tests). */
	int32 GetDrawnLastFrame() const { return DrawnLastFrame; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	struct FStreak { float X; float Y; float Speed; float Length; float Thick; float Alpha; };
	void MakeStreaks();

	TArray<FStreak> Streaks;
	float Rain = 0.f;
	float Snow = 0.f;
	mutable int32 DrawnLastFrame = 0;
};
