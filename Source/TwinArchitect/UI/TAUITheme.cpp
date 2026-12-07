#include "UI/TAUITheme.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ConfigCacheIni.h"
#include "UI/TAGlassTheme.h"

#include "Blueprint/WidgetTree.h"
#include "Components/TextBlock.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Fonts/CompositeFont.h"
#include "Misc/Paths.h"

FSlateFontInfo UTAUITheme::GetPoppinsFont(ETAFontWeight Weight, int32 Size)
{
	static TSharedPtr<const FCompositeFont> CachedFonts[4];
	const int32 Idx = FMath::Clamp(static_cast<int32>(Weight), 0, 3);
	if (!CachedFonts[Idx].IsValid())
	{
		const TCHAR* FileName = TEXT("Poppins-Regular.ttf");
		switch (Weight)
		{
		case ETAFontWeight::Medium:   FileName = TEXT("Poppins-Medium.ttf"); break;
		case ETAFontWeight::SemiBold: FileName = TEXT("Poppins-SemiBold.ttf"); break;
		case ETAFontWeight::Thin:     FileName = TEXT("Poppins-Thin.ttf"); break;
		default: break;
		}
		const FString FontPath = FPaths::ProjectContentDir() / TEXT("UI/Fonts/Raw") / FileName;
		CachedFonts[Idx] = MakeShared<FStandaloneCompositeFont>(
			NAME_None,
			FontPath,
			EFontHinting::Default,
			EFontLoadingPolicy::LazyLoad);
	}
	return FSlateFontInfo(CachedFonts[Idx], Size);
}

void UTAUITheme::ApplyPoppinsToWidgetTree(UWidgetTree* Tree, int32 DefaultSize)
{
	ApplyTextStyles(Tree, DefaultSize);
}

int32 UTAUITheme::GetTextStyleSize(ETATextStyle Style)
{
	switch (Style)
	{
	case ETATextStyle::Title:   return TextSizeTitle;
	case ETATextStyle::Caption: return TextSizeCaption;
	case ETATextStyle::Button:  return TextSizeButton;
	default:                    return TextSizeBody;
	}
}

FSlateFontInfo UTAUITheme::GetTextStyleFont(ETATextStyle Style)
{
	const ETAFontWeight Weight = Style == ETATextStyle::Title ? ETAFontWeight::SemiBold
		: Style == ETATextStyle::Button ? ETAFontWeight::Medium : ETAFontWeight::Regular;
	return GetPoppinsFont(Weight, GetTextStyleSize(Style));
}

namespace TAUIThemeUtil
{
	static bool IsInsideButton(const UWidget* W)
	{
		for (const UWidget* P = W ? W->GetParent() : nullptr; P; P = P->GetParent())
		{
			if (P->IsA<UButton>())
			{
				return true;
			}
		}
		return false;
	}

	/** A UTextBlock nobody styled still carries the engine default (Roboto object, 24 pt). */
	static bool HasEngineDefaultFont(const UTextBlock* Text)
	{
		const FSlateFontInfo F = Text->GetFont();
		return F.FontObject != nullptr && F.Size >= 23.5f;
	}
}

ETATextStyle UTAUITheme::ClassifyText(const UTextBlock* Text, int32 DefaultSize)
{
	using namespace TAUIThemeUtil;
	if (!Text)
	{
		return ETATextStyle::Body;
	}
	const FString Name = Text->GetName();
	const bool bDefault = HasEngineDefaultFont(Text);
	const float Size = Text->GetFont().Size;
	if (Name.Contains(TEXT("Title")) || Name.Contains(TEXT("Header")) || (!bDefault && Size >= 15.f))
	{
		return ETATextStyle::Title;
	}
	if (IsInsideButton(Text))
	{
		return (!bDefault && Size <= 11.5f) ? ETATextStyle::Caption : ETATextStyle::Button;
	}
	if (Name.Contains(TEXT("Hint")) || Name.Contains(TEXT("Caption")) || (!bDefault && Size <= 11.5f) || (bDefault && DefaultSize <= 11))
	{
		return ETATextStyle::Caption;
	}
	return ETATextStyle::Body;
}

void UTAUITheme::ApplyTextStyles(UWidgetTree* Tree, int32 DefaultSize)
{
	if (!Tree) { return; }
	Tree->ForEachWidget([DefaultSize](UWidget* W)
	{
		UTextBlock* TB = Cast<UTextBlock>(W);
		if (!TB)
		{
			return;
		}
		const ETATextStyle Style = ClassifyText(TB, DefaultSize);
		TB->SetFont(GetTextStyleFont(Style));
		// Long text never overflows: rows / buttons truncate with an ellipsis, paragraphs wrap at the panel width.
		if (Style == ETATextStyle::Button || Cast<UHorizontalBox>(TB->GetParent()))
		{
			TB->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		}
		else
		{
			TB->SetAutoWrapText(true);
		}
	});
}

// ---------------------------------------------------------------------------
// BT-134: colour mode
// ---------------------------------------------------------------------------

namespace TAThemeMode
{
	static bool bGlass = false;
	static bool bHaveLight = false;
	struct FPalette { FLinearColor Accent, PanelBg, Border, Neutral, TextPrimary, TextMuted, Danger; };
	static FPalette Light;

	static FPalette Capture(const UTAUITheme& T) { return { T.Accent, T.PanelBg, T.Border, T.Neutral, T.TextPrimary, T.TextMuted, T.Danger }; }
	static void Write(UTAUITheme& T, const FPalette& P)
	{
		T.Accent = P.Accent; T.PanelBg = P.PanelBg; T.Border = P.Border; T.Neutral = P.Neutral;
		T.TextPrimary = P.TextPrimary; T.TextMuted = P.TextMuted; T.Danger = P.Danger;
	}
}

void UTAUITheme::ApplyThemeMode(bool bGlass)
{
	UTAUITheme* T = GetMutableDefault<UTAUITheme>();
	if (!T) { return; }
	if (!TAThemeMode::bHaveLight) { TAThemeMode::Light = TAThemeMode::Capture(*T); TAThemeMode::bHaveLight = true; }
	if (bGlass)
	{
		// Accent is both a fill (white label on it) and a text colour (on the dark glass), so it is a brighter indigo than the light theme's.
		TAThemeMode::FPalette G{ FLinearColor(0.17f, 0.22f, 0.90f, 1.f), FTAGlassTheme::Glass(), FTAGlassTheme::GlassBorder(), FTAGlassTheme::ControlFill(),
			FTAGlassTheme::TextPrimary(), FTAGlassTheme::TextMuted(), FTAGlassTheme::Danger() };
		G.PanelBg.A = 0.94f; // inner controls sit on the glass: a little more solid than the glass itself
		TAThemeMode::Write(*T, G);
	}
	else
	{
		TAThemeMode::Write(*T, TAThemeMode::Light);
	}
	TAThemeMode::bGlass = bGlass;
}

bool UTAUITheme::IsGlassMode() { return TAThemeMode::bGlass; }

void UTAUITheme::LoadSavedThemeMode()
{
	FString Mode = TEXT("glass");
	if (GConfig) { GConfig->GetString(TEXT("TwinArchitect"), TEXT("Theme"), Mode, GGameUserSettingsIni); }
	ApplyThemeMode(!Mode.Equals(TEXT("light"), ESearchCase::IgnoreCase));
}

void UTAUITheme::SaveThemeMode(bool bGlass)
{
	ApplyThemeMode(bGlass);
	if (GConfig) { GConfig->SetString(TEXT("TwinArchitect"), TEXT("Theme"), bGlass ? TEXT("glass") : TEXT("light"), GGameUserSettingsIni); GConfig->Flush(false, GGameUserSettingsIni); }
}

FLinearColor UTAUITheme::PageColour()
{
	return TAThemeMode::bGlass ? FLinearColor(0.03f, 0.05f, 0.10f, 1.f) : FLinearColor(0.957f, 0.965f, 0.973f, 1.f);
}

static FAutoConsoleCommand GTAThemeCmd(
	TEXT("ta.theme"),
	TEXT("Colour mode: ta.theme glass | light (saved; panels that are already open keep their colours until reopened)."),
	FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& Args)
	{
		if (Args.Num() >= 1 && (Args[0].Equals(TEXT("glass"), ESearchCase::IgnoreCase) || Args[0].Equals(TEXT("light"), ESearchCase::IgnoreCase)))
		{
			const bool bGlass = Args[0].Equals(TEXT("glass"), ESearchCase::IgnoreCase);
			UTAUITheme::SaveThemeMode(bGlass);
		}
		UE_LOG(LogTemp, Log, TEXT("ta.theme: %s"), UTAUITheme::IsGlassMode() ? TEXT("glass") : TEXT("light"));
	}));

