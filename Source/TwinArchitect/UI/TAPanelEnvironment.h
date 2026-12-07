#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Core/TAProjectTypes.h"
#include "Environment/TAEnvironmentService.h"
#include "TAPanelEnvironment.generated.h"

class UButton;
class UImage;
class USlider;
class UTextBlock;
class UTexture2D;

/** Shared look for the preset / weather tiles: icon + label, accent fill when active. */
USTRUCT()
struct FTAEnvTile
{
	GENERATED_BODY()

	UPROPERTY() TObjectPtr<UButton> Button;
	UPROPERTY() TObjectPtr<UTextBlock> Label;
	UPROPERTY() TObjectPtr<UImage> Icon;
};

/**
 * "Time of day" accordion section (BT-46 / card 43, VIDEO_SPEC 02:30–03:00).
 * Row 1: Morning / Afternoon / Evening, row 2: Night (SorealUI SunRise / Noon / Night icons).
 * A 00:00–24:00 slider in 5-minute steps with an "HH:MM" label. Event-driven from UTAEnvironmentService.
 */
UCLASS()
class TWINARCHITECT_API UTAPanelTimeOfDay : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	static constexpr float SliderStepHours = 5.f / 60.f;

	/** "08:00", "18:30", "24:00". Rounds to the nearest minute. */
	static FString FormatHHMM(float Hours);
	/** Snaps to the 5-minute grid, clamped to 0..24. */
	static float SnapToStep(float Hours);
	/** The preset whose time this is (within half a minute), if any. */
	static bool PresetForHours(float Hours, ETATimePreset& OutPreset);

	/** Which preset tile is highlighted (false = none). */
	bool GetActivePreset(ETATimePreset& OutPreset) const;
	float GetSliderHours() const;
	FString GetTimeLabel() const;

	/** UI actions (also used by tests). */
	void ClickPreset(ETATimePreset Preset);
	void DragSliderTo(float Hours);

protected:
	/** Builds the tree even without a player context (NativeOnInitialized is skipped then, e.g. tests / editor). */
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void BuildWidgetTree();
	void BindService();
	void HandleTimeChanged(float Hours);
	void RefreshFromHours(float Hours);
	UTAEnvironmentService* GetEnvironment() const;

	UFUNCTION() void OnMorningClicked();
	UFUNCTION() void OnAfternoonClicked();
	UFUNCTION() void OnEveningClicked();
	UFUNCTION() void OnNightClicked();
	UFUNCTION() void OnSliderChanged(float Value);

	UPROPERTY() TArray<FTAEnvTile> PresetTiles; // indexed by ETATimePreset
	UPROPERTY() TObjectPtr<USlider> TimeSlider;
	UPROPERTY() TObjectPtr<UTextBlock> TimeLabel;

	bool bHasActivePreset = false;
	ETATimePreset ActivePreset = ETATimePreset::Afternoon;
	bool bUpdatingUI = false;
	FDelegateHandle TimeHandle;
	TWeakObjectPtr<UTAEnvironmentService> BoundService;
};

/**
 * "Weather" accordion section (BT-46 / card 43, VIDEO_SPEC 03:00–03:15).
 * Row 1: Sunny / Cloudy / Rainy / Snowy, row 2: Foggy, each with our own line icon. One is active.
 */
UCLASS()
class TWINARCHITECT_API UTAPanelWeather : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	ETAWeather GetActiveWeather() const { return ActiveWeather; }
	void ClickWeather(ETAWeather Weather);
	int32 GetTileCount() const { return WeatherTiles.Num(); }

protected:
	/** Builds the tree even without a player context (NativeOnInitialized is skipped then, e.g. tests / editor). */
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void BuildWidgetTree();
	void BindService();
	void HandleWeatherChanged(ETAWeather Weather);
	void RefreshTiles();
	UTAEnvironmentService* GetEnvironment() const;

	UFUNCTION() void OnSunnyClicked();
	UFUNCTION() void OnCloudyClicked();
	UFUNCTION() void OnRainyClicked();
	UFUNCTION() void OnSnowyClicked();
	UFUNCTION() void OnFoggyClicked();

	UPROPERTY() TArray<FTAEnvTile> WeatherTiles; // indexed by ETAWeather
	ETAWeather ActiveWeather = ETAWeather::Sunny;
	FDelegateHandle WeatherHandle;
	TWeakObjectPtr<UTAEnvironmentService> BoundService;
};

namespace TAEnvUI
{
	/** Builds an icon + label tile button inside Tree. Icon texture path may fail to load (tile shows text only). */
	FTAEnvTile MakeTile(UWidgetTree* Tree, const FString& Name, const FString& Label, const TCHAR* IconPath);
	/** Light accent fill + accent text when active; white fill + navy text otherwise. */
	void StyleTile(const FTAEnvTile& Tile, bool bActive, const UTAUITheme* Theme);
}
