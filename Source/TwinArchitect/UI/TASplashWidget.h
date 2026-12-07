#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "TASplashWidget.generated.h"

class UTextBlock;

/**
 * Unbranded splash screen. Shows for at least MinShowSeconds, then fades out over FadeSeconds once the map is
 * ready (or the user clicks, or MaxWaitSeconds pass). BT-4: a click only requests the fade - never removes instantly.
 * Built in C++ via WidgetTree.
 */
UCLASS()
class TWINARCHITECT_API UTASplashWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|UI")
	void SetMapReady();

	static constexpr float MinShowSeconds = 1.5f;
	static constexpr float FadeSeconds = 0.4f;
	static constexpr float MaxWaitSeconds = 15.f;
	/** First-frame hitches can report a huge delta; clamp so the splash is never skipped before it is seen. */
	static constexpr float MaxStepSeconds = 0.1f;

	/** Opacity for a given time; FadeStart < 0 means not fading yet. */
	static float ComputeOpacity(float Elapsed, float FadeStart);

	/** Advances the timeline (NativeTick calls this). Returns the opacity after the step. */
	float Step(float DeltaSeconds);
	void RequestFade() { bFadeRequested = true; }
	bool IsFading() const { return FadeStartSec >= 0.f; }
	bool IsFinished() const { return bFinished; }
	float GetElapsed() const { return ElapsedSec; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> DotsText;

	float ElapsedSec = 0.f;
	float FadeStartSec = -1.f;
	bool bMapReady = false;
	bool bFadeRequested = false;
	bool bFinished = false;
};
