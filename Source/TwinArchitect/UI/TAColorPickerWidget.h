#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "TAColorPickerWidget.generated.h"

class UButton;
class UEditableTextBox;
class UHorizontalBox;
class UImage;
class UVerticalBox;
class UTAColorPad;

DECLARE_MULTICAST_DELEGATE_OneParam(FTAOnColorPicked, const FLinearColor& /*NewColor*/);

/** BT-44: which pad the colour pad draws — the saturation/value square or the vertical hue strip. */
UENUM()
enum class ETAColorPadMode : uint8
{
	SatVal,
	Hue
};

/**
 * BT-44: a NativePaint-drawn colour surface (no assets). SatVal mode paints a grid of HSV(Hue, x, 1-y) cells
 * and reports a normalised (S, V); Hue mode paints a vertical 0..360 strip and reports Hue/360 in X.
 * Click or drag sets the value through OnPicked.
 */
UCLASS()
class TWINARCHITECT_API UTAColorPad : public UUserWidget
{
	GENERATED_BODY()

public:
	ETAColorPadMode Mode = ETAColorPadMode::SatVal;
	float Hue = 0.f;   // degrees, used by SatVal to paint
	FVector2D Marker = FVector2D::ZeroVector; // normalised marker position (SatVal: (S, 1-V); Hue: (0.5, Hue/360))
	TFunction<void(const FVector2D& /*Normalised*/)> OnPicked;

	/** Pure mapping: local pixel → normalised 0..1 (clamped). SatVal returns (S, V); Hue returns (Hue/360, 0). */
	static FVector2D MapLocalToValue(ETAColorPadMode InMode, const FVector2D& Local, const FVector2D& Size);

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

private:
	void PickAt(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent);
	bool bDragging = false;
};

UCLASS()
class TWINARCHITECT_API UTAColorPickerWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	virtual void NativeConstruct() override;
	/** BT-44: the tree must exist BEFORE the Slate widget is made (a tree built in NativeConstruct arrives after an empty Slate widget). */
	virtual TSharedRef<SWidget> RebuildWidget() override;
	/** Builds the SV square, hue strip and inputs once (idempotent). */
	void BuildPickerTree();

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|UI")
	void SetColor(const FLinearColor& InColor);

	void OpenFor(const FLinearColor& InitialColor, TFunction<void(const FLinearColor&)> OnLiveChanged, TFunction<void(const FLinearColor&)> OnCommit = nullptr);
	void ClosePicker();
	/** BT-44: sets the colour and refreshes the inputs WITHOUT firing OnColorPicked / LiveCallback (used when opening). */
	void SetColorSilently(const FLinearColor& InColor);
	bool IsEyedropperActive() const { return bEyedropperActive; }
	/** BT-44: arms the eyedropper; the next viewport left-click samples (ATAPlayerController::OnLeftMouseReleased). */
	void ArmEyedropper() { bEyedropperActive = true; }
	/** BT-44: Esc while armed — disarms without changing the colour. Returns true if it was armed. */
	bool CancelEyedropper();
	void SampleViewportAtCursor();

	/** BT-44: SV square / hue strip handlers (public for tests). */
	void HandleSatValPicked(const FVector2D& Normalised);
	void HandleHuePicked(const FVector2D& Normalised);

	/** BT-44: RGB 0..255 inputs → colour; out-of-range values clamp to 0..255. */
	static FLinearColor ColorFromRgbInts(int32 R, int32 G, int32 B);

	float GetHue() const { return Hue; }
	float GetSat() const { return Sat; }
	float GetVal() const { return Val; }

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|UI")
	FLinearColor GetColor() const { return CurrentColor; }

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|UI")
	void SetHSV(float InHue, float InSat, float InVal);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|UI")
	const TArray<FLinearColor>& GetRecentColors() const { return RecentColors; }

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|UI")
	void AddRecentColor(const FLinearColor& InColor);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|UI")
	static bool ParseHexColor(const FString& HexStr, FLinearColor& OutColor);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|UI")
	static FString ToHexColor(const FLinearColor& Color);

	FTAOnColorPicked OnColorPicked;

private:
	UFUNCTION()
	void OnRgbCommitted(const FText& Text, ETextCommit::Type CommitMethod);

	UFUNCTION()
	void OnHexCommitted(const FText& Text, ETextCommit::Type CommitMethod);

	UFUNCTION()
	void OnEyedropperClicked();

	void SyncInputsFromColor();
	void ApplyColor(const FLinearColor& InColor, bool bNotify);
	void NotifyChanged();

	UPROPERTY(Transient)
	TObjectPtr<UImage> SwatchPreview;

	UPROPERTY(Transient)
	TObjectPtr<UTAColorPad> SatValPad;

	UPROPERTY(Transient)
	TObjectPtr<UTAColorPad> HueStrip;

	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> RInput;

	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> GInput;

	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> BInput;

	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> HexInput;

	UPROPERTY(Transient)
	TObjectPtr<UButton> EyedropperBtn;

	UPROPERTY(Transient)
	TObjectPtr<UHorizontalBox> RecentBox;

	FLinearColor CurrentColor = FLinearColor::White;
	float Hue = 0.f;
	float Sat = 0.f;
	float Val = 1.f;
	TArray<FLinearColor> RecentColors;
	bool bUpdatingUI = false;
	bool bEyedropperActive = false;
	TFunction<void(const FLinearColor&)> LiveCallback;
	TFunction<void(const FLinearColor&)> CommitCallback;
};
