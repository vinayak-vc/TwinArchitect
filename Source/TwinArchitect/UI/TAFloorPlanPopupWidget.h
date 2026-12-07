#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Core/TAProjectTypes.h"
#include "TAFloorPlanPopupWidget.generated.h"

class UButton;
class UTextBlock;
class UWrapBox;

/** BT-37: the drawing area of the 2D plan. Paints the rooms scaled to fit, with a room label + area in each. */
UCLASS()
class TWINARCHITECT_API UTAFloorPlanCanvas : public UUserWidget
{
	GENERATED_BODY()

public:
	FTAFloorPlan Plan;
	/** Plate size in metres (fit to the canvas). */
	FVector2D PlateM = FVector2D(36.0, 36.0);

	/** Plan metres -> canvas pixels, keeping aspect and a 12 px margin; +Y in the plan is up on screen. */
	static FVector2D PlanToCanvas(const FVector2D& PlanM, const FVector2D& PlateM, const FVector2D& CanvasSize);

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
};

/**
 * 2D floor-plan modal (BT-37): title, prev / next floor, Export PNG, close (✕ and Esc via the HUD),
 * a NativePaint plan canvas, a colour legend, and a footer with gross / core area.
 * Opened only by UTAHudWidget::OpenFloorPlan ("View 2D plan" or a click on the 3D overlay).
 */
UCLASS()
class TWINARCHITECT_API UTAFloorPlanPopupWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	/** Shows Floor of Tower for the building (generates the plan; does not change the 3D selection). */
	void ShowBuildingFloor(const FTABuildingSpec& Spec, const FGuid& BuildingId, int32 TowerIndex, int32 FloorNumber);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|FloorPlan")
	void SetPlan(const FTAFloorPlan& InPlan, ETABuildingForm InForm, int32 InMaxFloors);

	/** Writes the plan as a PNG to GetExportPath(<project name>, floor). Returns the path, or empty on failure. */
	FString ExportPng(const FString& ProjectName) const;
	/** Pure rasteriser used by ExportPng: room fills on white, 1 px gaps between rooms. */
	static TArray<FColor> RasterizePlan(const FTAFloorPlan& Plan, const FVector2D& PlateM, int32 SizePx);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|FloorPlan")
	static FString FormatTitle(int32 FloorNumber, ETABuildingForm Form);
	static FString FormatTitle(int32 TowerIndex, int32 FloorNumber, ETABuildingForm Form, int32 TowerCount);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|FloorPlan")
	static FString FormatFooter(float GrossAreaM2, float CoreAreaM2);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|FloorPlan")
	static FString GetExportPath(const FString& ProjectName, int32 FloorNumber);

	int32 GetFloor() const { return CurrentPlan.Floor; }
	int32 GetTower() const { return CurrentTower; }
	const FTAFloorPlan& GetPlan() const { return CurrentPlan; }
	FString GetTitleString() const;
	FString GetFooterString() const;
	int32 GetLegendCount() const;
	UButton* GetPrevButton() const { return PrevBtn; }
	UButton* GetNextButton() const { return NextBtn; }
	UButton* GetCloseButton() const { return CloseBtn; }
	UButton* GetExportButton() const { return ExportBtn; }
	UTAFloorPlanCanvas* GetCanvas() const { return PlanCanvas; }

	static constexpr int32 ExportSizePx = 1024;

protected:
	virtual void NativeOnInitialized() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildWidgetTree();
	void RefreshTexts();
	void StepFloor(int32 Delta);

	UFUNCTION()
	void OnCloseClicked();
	UFUNCTION()
	void OnPrevClicked();
	UFUNCTION()
	void OnNextClicked();
	UFUNCTION()
	void OnExportClicked();

	FTAFloorPlan CurrentPlan;
	FTABuildingSpec CurrentSpec;
	FGuid CurrentBuildingId;
	bool bHasBuilding = false;
	int32 CurrentTower = 0;
	ETABuildingForm CurrentForm = ETABuildingForm::Twin;
	int32 MaxFloors = 18;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TitleText;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> FooterText;
	UPROPERTY(Transient)
	TObjectPtr<UWrapBox> LegendBox;
	UPROPERTY(Transient)
	TObjectPtr<UTAFloorPlanCanvas> PlanCanvas;
	UPROPERTY(Transient)
	TObjectPtr<UButton> PrevBtn;
	UPROPERTY(Transient)
	TObjectPtr<UButton> NextBtn;
	UPROPERTY(Transient)
	TObjectPtr<UButton> CloseBtn;
	UPROPERTY(Transient)
	TObjectPtr<UButton> ExportBtn;
};
