#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "TAShowcaseHud.generated.h"

class UBorder;
class UCanvasPanel;
class UHorizontalBox;
class UTextBlock;
class UVerticalBox;

/**
 * The cinematic HUD of the showcases (the glass cards of the reference video): the place at the top, a layers card on the left, a weather
 * card on the right, a risk legend and a row of callout cards at the bottom. It only shows what the showcase service tells it; it never
 * takes a click. The weather card is labelled SIMULATED: its temperature is a stand-in, not a measurement.
 */
UCLASS()
class TWINARCHITECT_API UTAShowcaseHud : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	struct FCallout
	{
		FString Title;
		TArray<FString> Lines;
	};

	void SetPlace(const FString& Text);
	/** The layers card: three rows with a tick each. */
	void SetLayers(bool bWater, bool bDrain, bool bRisk);
	/** Time "HH:MM", date, temperature in C, a word for the weather. */
	void SetWeatherCard(const FString& Time, const FString& Date, int32 TempC, const FString& Condition);
	void SetAffectedAreas(const TArray<FString>& Names);
	void SetRiskLegend(bool bShow);
	void SetCallouts(const TArray<FCallout>& Cards);
	void SetShown(bool bOn);

	bool IsShown() const { return bShown; }
	FString GetPlace() const { return Place; }
	int32 GetCalloutCount() const { return CalloutCount; }
	bool IsLegendShown() const { return bLegend; }
	FString GetWeatherLine() const { return WeatherLine; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();
	UBorder* MakeCard(UCanvasPanel* Root, const TCHAR* Name, const FAnchors& Anchors, const FVector2D& Alignment, const FVector2D& Position);
	UTextBlock* AddText(UVerticalBox* Into, const FString& Text, int32 Size, bool bBold, const FLinearColor& Colour, float PadTop = 0.f);
	void Show(UWidget* W, bool bOn);

	bool bShown = false;
	bool bLegend = false;
	int32 CalloutCount = 0;
	FString Place = TEXT("DOHA, QA");
	FString WeatherLine;

	UPROPERTY(Transient) TObjectPtr<UBorder> PlaceCard;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PlaceText;
	UPROPERTY(Transient) TObjectPtr<UBorder> LayersCard;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> LayerTexts;
	UPROPERTY(Transient) TObjectPtr<UBorder> WeatherCard;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TimeText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TempText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> CondText;
	UPROPERTY(Transient) TObjectPtr<UBorder> AffectedCard;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> AffectedBox;
	UPROPERTY(Transient) TObjectPtr<UBorder> LegendCard;
	UPROPERTY(Transient) TObjectPtr<UHorizontalBox> CalloutRow;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanel> RootCanvas;
};
