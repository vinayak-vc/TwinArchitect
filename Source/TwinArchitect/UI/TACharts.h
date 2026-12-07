#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "UI/TAChartMath.h"
#include "TACharts.generated.h"

class UTextBlock;
class UProgressBar;
class UVerticalBox;
class UTAInsightsButton;

struct TWINARCHITECT_API FTAChartSegment
{
	FString Label;
	float Value = 0.f;
	FLinearColor Colour = FLinearColor::White;
};

/** The base of the painted charts: a transparent box of a fixed size that the chart draws on (NativePaint) and takes the mouse on. */
UCLASS(Abstract)
class TWINARCHITECT_API UTAPaintedChart : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	void SetChartSize(float InWidth, float InHeight);
	/** The chart fills the room its parent gives it (never smaller than MinW x MinH); what it draws and picks follows the real size. */
	void SetFillSize(float MinW, float MinH);
	float GetChartWidth() const { return ChartWidth; }
	float GetChartHeight() const { return ChartHeight; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	void BuildTree();
	/** The mouse position in chart-local pixels. */
	static FVector2D LocalMouse(const FGeometry& G, const FPointerEvent& E);

	mutable float ChartWidth = 160.f;   // mutable: a filling chart takes the size it was given while painting
	mutable float ChartHeight = 160.f;
	bool bFillSize = false;
};

/** BT-75: a ring of coloured segments with a big centre number and a small caption; a 0.3 s sweep when the data changes; hover and click give the segment index. */
UCLASS()
class TWINARCHITECT_API UTADonutChart : public UTAPaintedChart
{
	GENERATED_BODY()

public:
	static constexpr float SweepSeconds = 0.3f;
	static constexpr float DefaultThickness = 22.f;

	UTADonutChart();
	void SetSegments(const TArray<FTAChartSegment>& InSegments);
	void SetCentre(const FString& Value, const FString& Caption);
	void SetThickness(float T) { Thickness = FMath::Clamp(T, 4.f, 80.f); }
	void SetSelected(int32 Index);
	int32 GetSelected() const { return Selected; }
	int32 GetHovered() const { return Hovered; }
	/** Moves the sweep animation (NativeTick calls this; tests call it directly). */
	void Advance(float DeltaSeconds);
	float GetSweepAlpha() const { return SweepAlpha; }
	/** Which segment a chart-local point is on (INDEX_NONE for the hole, the outside and the gaps). */
	int32 HitTestLocal(const FVector2D& LocalPos) const;
	const TArray<FTADonutSlice>& GetSlices() const { return Slices; }
	const TArray<FTAChartSegment>& GetSegments() const { return Segments; }
	FString GetCentreValue() const { return CentreValue; }
	FString GetCentreCaption() const { return CentreCaption; }

	TFunction<void(int32)> OnHovered;
	TFunction<void(int32)> OnSelected;

protected:
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FReply NativeOnMouseMove(const FGeometry& G, const FPointerEvent& E) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& E) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& G, const FPointerEvent& E) override;

private:
	TArray<FTAChartSegment> Segments;
	TArray<FTADonutSlice> Slices;
	FString CentreValue;
	FString CentreCaption;
	float Thickness = DefaultThickness;
	float SweepAlpha = 1.f;
	int32 Selected = INDEX_NONE;
	int32 Hovered = INDEX_NONE;
};

/** BT-75: vertical bars with the value above and the label below; a selected bar keeps its colour and the others dim; a click gives the index. */
UCLASS()
class TWINARCHITECT_API UTABarDistribution : public UTAPaintedChart
{
	GENERATED_BODY()

public:
	static constexpr float LabelHeight = 18.f;
	static constexpr float BarGap = 8.f;

	UTABarDistribution();
	void SetBars(const TArray<FTAChartSegment>& InBars);
	void SetSelected(int32 Index);
	int32 GetSelected() const { return Selected; }
	int32 HitTestLocal(const FVector2D& LocalPos) const;
	const TArray<FTABarRect>& GetRects() const { return Rects; }
	const TArray<FTAChartSegment>& GetBars() const { return Bars; }
	TFunction<void(int32)> OnClicked;

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& G, const FPointerEvent& E) override;

private:
	void Relayout();
	TArray<FTAChartSegment> Bars;
	TArray<FTABarRect> Rects;
	int32 Selected = INDEX_NONE;
};

/** A label on the left, the value on the right and a thin bar under them ("Peak depth 2.6 m"). */
UCLASS()
class TWINARCHITECT_API UTAKpiBar : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	void SetData(const FString& Label, const FString& ValueText, float Fraction, const FLinearColor& Colour);
	FString GetLabel() const { return LabelShown; }
	FString GetValueText() const { return ValueShown; }
	float GetFraction() const { return FractionShown; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();
	void Apply();
	FString LabelShown, ValueShown;
	float FractionShown = 0.f;
	FLinearColor ColourShown = FLinearColor::White;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> LabelBlock;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ValueBlock;
	UPROPERTY(Transient) TObjectPtr<UProgressBar> Bar;
};

/** Small caps caption over a big value, with an optional value colour (Corniche "Closed" red, "Open" green). */
UCLASS()
class TWINARCHITECT_API UTAStatTile : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	void SetData(const FString& Caption, const FString& Value, const FLinearColor& ValueColour = FLinearColor::White);
	FString GetCaption() const { return CaptionShown; }
	FString GetValue() const { return ValueShown; }
	FLinearColor GetValueColour() const { return ColourShown; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();
	void Apply();
	FString CaptionShown, ValueShown;
	FLinearColor ColourShown = FLinearColor::White;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> CaptionBlock;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ValueBlock;
};

/** A selectable chip: a coloured dot, a label and a count ("● 0.8–1.5 m  82"). */
UCLASS()
class TWINARCHITECT_API UTAFilterChip : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	void SetData(const FString& Label, int32 Count, const FLinearColor& Dot, bool bSelected);
	void SetSelected(bool bSelected);
	bool IsSelected() const { return bSelectedShown; }
	FString GetText() const { return TextShown; }
	/** What a click does (the button calls this; tests call it directly). */
	void Click();
	TFunction<void()> OnClicked;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();
	void Apply();
	FString LabelShown, TextShown;
	int32 CountShown = 0;
	FLinearColor DotShown = FLinearColor::White;
	bool bSelectedShown = false;
	UPROPERTY(Transient) TObjectPtr<UTAInsightsButton> Button;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TextBlock;
};

/** A row for building intelligence: label, value, a thin coloured bar proportional to the largest, selected state, click event. */
UCLASS()
class TWINARCHITECT_API UTAHorizontalStatRow : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	void SetData(const FString& Label, const FString& ValueText, float Fraction, const FLinearColor& Colour, bool bSelected);
	void SetSelected(bool bSelected);
	bool IsSelected() const { return bSelectedShown; }
	FString GetLabel() const { return LabelShown; }
	FString GetValueText() const { return ValueShown; }
	float GetFraction() const { return FractionShown; }
	void Click();
	TFunction<void()> OnClicked;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();
	void Apply();
	FString LabelShown, ValueShown;
	float FractionShown = 0.f;
	FLinearColor ColourShown = FLinearColor::White;
	bool bSelectedShown = false;
	UPROPERTY(Transient) TObjectPtr<UTAInsightsButton> Button;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> LabelBlock;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ValueBlock;
	UPROPERTY(Transient) TObjectPtr<UProgressBar> Bar;
};

/** Dev-only: every chart with sample data on one screen (ta.ChartGallery). */
UCLASS()
class TWINARCHITECT_API UTAChartGallery : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	int32 GetChartCount() const { return ChartCount; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();
	int32 ChartCount = 0;
};
