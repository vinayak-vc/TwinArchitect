#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "TACineOverlayWidget.generated.h"

class UBorder;
class UCanvasPanel;
class UCanvasPanelSlot;
class UTextBlock;

/**
 * BT-133 (showcase): the cinematic look while the camera director plays: black letterbox bars slide in at the top and bottom
 * and a lower-third caption fades in and out. It never takes clicks.
 */
UCLASS()
class TWINARCHITECT_API UTACineOverlayWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	/** Letterbox bar height as a fraction of the screen height. */
	static constexpr float BarHeightFraction = 0.085f;
	/** Bars slide in or out in about this many seconds. */
	static constexpr float BarSlideSec = 0.6f;
	static constexpr float CaptionFadeSec = 0.35f;

	void SetActive(bool bOn);
	void SetCaption(const FString& Text);

	bool IsActive() const { return bActive; }
	float GetBarFraction() const { return BarFraction; }
	float GetCaptionAlpha() const { return CaptionAlpha; }
	FString GetCaption() const;

	/** Moves the animation forward (NativeTick calls this; tests call it directly). */
	void Advance(float DeltaSeconds, float ViewportHeight);

	/** Pure: the next value of an animated 0..1 value moving toward Target in Seconds. */
	static float StepToward(float Current, float Target, float DeltaSeconds, float Seconds);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildTree();

	bool bActive = false;
	float BarFraction = 0.f;
	float CaptionAlpha = 0.f;
	FString Caption;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> TopBar;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> BottomBar;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> CaptionBox;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CaptionText;
};
