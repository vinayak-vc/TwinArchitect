#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "TAFpsOverlayWidget.generated.h"

class UTextBlock;

/**
 * The frame-rate counter for recording: frames per second, frame time, the 1% low of the last few seconds and the DLSS state, top right above
 * everything. F10 or `ta.fps` shows and hides it; it is on while a showcase plays. Never takes the mouse.
 */
UCLASS()
class TWINARCHITECT_API UTAFpsOverlayWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	/** Shows / hides the counter of this player (creates it on first use). Returns whether it is now on. */
	static bool Set(APlayerController* PC, bool bOn);
	static bool Toggle(APlayerController* PC);
	static bool IsOn();
	/** "60 FPS   16.7 ms   low 55": pure, tested. */
	static FString FormatLine(double Fps, double FrameMs, double LowFps);
	/** Average fps, the 1% low and the worst frame of a window of frame times (seconds). */
	static void Summarize(const TArray<float>& FrameSeconds, double& OutAvgFps, double& OutLowFps, double& OutWorstMs);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildTree();

	UPROPERTY(Transient) TObjectPtr<UTextBlock> Line;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> Sub;
	TArray<float> Window;
	float SinceUpdate = 0.f;
};
