#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Styling/SlateBrush.h"
#include "Fonts/SlateFontInfo.h"
#include "TAUITheme.generated.h"

UENUM(BlueprintType)
enum class ETAFontWeight : uint8
{
	Regular,
	Medium,
	SemiBold,
	Thin
};

/** BT-63: the four text styles every panel uses (sizes in UTAUITheme::TextSize*). */
enum class ETATextStyle : uint8
{
	Title,
	Body,
	Caption,
	Button
};

/**
 * Central SorealUI light-theme DataAsset for Twin Architect.
 * Widgets read colours, 9-slice brushes, and font sizes from this asset
 * rather than hard-coding textures or hex values.
 */
class UWidgetTree;

UCLASS(BlueprintType)
class TWINARCHITECT_API UTAUITheme : public UDataAsset
{
	GENERATED_BODY()

public:
	static FSlateFontInfo GetPoppinsFont(ETAFontWeight Weight, int32 Size);
	/** Kept for existing callers: forwards to ApplyTextStyles (DefaultSize <= 11 makes un-styled text Caption). */
	static void ApplyPoppinsToWidgetTree(UWidgetTree* Tree, int32 DefaultSize = 13);

	// BT-63 typography: Title 16 / Body 13 / Caption 11 / Button 13. Nothing renders larger than Title.
	static constexpr int32 TextSizeTitle = 16;
	static constexpr int32 TextSizeBody = 13;
	static constexpr int32 TextSizeCaption = 11;
	static constexpr int32 TextSizeButton = 13;
	/** BT-63: fixed left-panel width at 1920x1080 (UMG DPI scaling handles other resolutions). */
	static constexpr float LeftPanelWidth = 340.f;
	/** BT-4: map nav buttons are NavButtonSize square with a NavIconSize icon. */
	static constexpr float NavButtonSize = 32.f;
	static constexpr float NavIconSize = 20.f;
	/** BT-63: chip / tile grids (AI forms, facade presets, component types) are 2 columns at the 340 px panel width. */
	static constexpr int32 TileGridColumns = 2;
	/** Settings dialog card size (BT-58: 560x640; it still fits a 1280x720 window). */
	static constexpr float SettingsDialogWidth = 560.f;
	static constexpr float SettingsDialogHeight = 640.f;

	/**
	 * BT-134: the colour mode. Glass = dark glass panels with light text (FTAGlassTheme tokens); Light = the original SorealUI light look.
	 * Switching rewrites the colour tokens of the default theme object, so every widget that reads them follows; open panels keep their
	 * old colours until they are rebuilt (reopen them). Saved in the user's game ini as [TwinArchitect] Theme=glass|light; the game starts in glass.
	 */
	static void ApplyThemeMode(bool bGlass);
	static bool IsGlassMode();
	static void LoadSavedThemeMode();
	/** Applies the mode and remembers it in the user ini (what `ta.theme` and the Settings dialog do). */
	static void SaveThemeMode(bool bGlass);
	/** The Settings dialog's two choices. */
	static const TCHAR* ThemeOptionGlass() { return TEXT("Dark glass"); }
	static const TCHAR* ThemeOptionLight() { return TEXT("Light"); }
	static bool IsGlassOption(const FString& Option) { return !Option.Equals(ThemeOptionLight(), ESearchCase::IgnoreCase); }
	/** The full-screen page colour behind the G2 screens (near white in Light, dark navy in Glass). */
	static FLinearColor PageColour();

	static int32 GetTextStyleSize(ETATextStyle Style);
	static FSlateFontInfo GetTextStyleFont(ETATextStyle Style);
	/**
	 * The one typography helper: gives every UTextBlock in Tree a theme style. Text inside a button -> Button (ellipsis);
	 * names containing Title/Header or explicit sizes >= 15 -> Title; explicit sizes <= 11 -> Caption; else Body.
	 * Text in a horizontal row gets ellipsis, other text wraps. Idempotent.
	 */
	static void ApplyTextStyles(UWidgetTree* Tree, int32 DefaultSize = TextSizeBody);
	static ETATextStyle ClassifyText(const class UTextBlock* Text, int32 DefaultSize);

	// Colours (UI_ASSETS.md §1)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Colours")
	FLinearColor Accent = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("5D5FEF")));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Colours")
	FLinearColor AccentTint = FLinearColor(0.345f, 0.384f, 0.922f, 0.10f); // #5862EB @ 10%

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Colours")
	FLinearColor PanelBg = FLinearColor::White; // #FFFFFF

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Colours")
	FLinearColor Border = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("CFD9DE")));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Colours")
	FLinearColor Neutral = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("DEDFE4")));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Colours")
	FLinearColor Warm = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("EFB15D")));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Colours")
	FLinearColor TextPrimary = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("1F2A44")));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Colours")
	FLinearColor TextMuted = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("6B7280")));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Colours")
	FLinearColor Danger = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("DC2626")));

	// 9-slice brushes
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Brushes")
	FSlateBrush PanelBrush;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Brushes")
	FSlateBrush PopupBrush;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Brushes")
	FSlateBrush PrimaryButtonBrush;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Brushes")
	FSlateBrush SecondaryButtonBrush;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Brushes")
	FSlateBrush TileBrush;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Brushes")
	FSlateBrush TileSelectedBrush;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Brushes")
	FSlateBrush InputBrush;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Brushes")
	FSlateBrush SliderTrackBrush;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Brushes")
	FSlateBrush SliderFillBrush;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Brushes")
	FSlateBrush KnobBrush;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Brushes")
	FSlateBrush ToggleOnBrush;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Brushes")
	FSlateBrush ToggleOffBrush;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Brushes")
	FSlateBrush CheckboxBrush;

	// Font sizes
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Typography")
	TObjectPtr<class UFontFace> BodyFontFace;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Typography")
	int32 FontSizeTitle = 16;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Typography")
	int32 FontSizeBody = 13;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Theme|Typography")
	int32 FontSizeSmall = 11;
};
