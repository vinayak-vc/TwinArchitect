#include "Misc/AutomationTest.h"
#include "UI/TAUITheme.h"
#include "UI/TAGlassTheme.h"
#include "Engine/FontFace.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAUIThemeDefaultsTest,
	"TwinArchitect.UI.ThemeDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAUIThemeDefaultsTest::RunTest(const FString& Parameters)
{
	UTAUITheme* Theme = NewObject<UTAUITheme>();
	TestNotNull(TEXT("UTAUITheme created"), Theme);

	const FColor AccentSRGB = Theme->Accent.ToFColorSRGB();
	TestEqual(TEXT("Accent R"), AccentSRGB.R, static_cast<uint8>(0x5D));
	TestEqual(TEXT("Accent G"), AccentSRGB.G, static_cast<uint8>(0x5F));
	TestEqual(TEXT("Accent B"), AccentSRGB.B, static_cast<uint8>(0xEF));

	const FColor BorderSRGB = Theme->Border.ToFColorSRGB();
	TestEqual(TEXT("Border R"), BorderSRGB.R, static_cast<uint8>(0xCF));
	TestEqual(TEXT("Border G"), BorderSRGB.G, static_cast<uint8>(0xD9));
	TestEqual(TEXT("Border B"), BorderSRGB.B, static_cast<uint8>(0xDE));

	TestEqual(TEXT("FontSizeBody"), Theme->FontSizeBody, 13);
	// BT-63 text styles
	TestEqual(TEXT("Title 16"), UTAUITheme::GetTextStyleSize(ETATextStyle::Title), 16);
	TestEqual(TEXT("Body 13"), UTAUITheme::GetTextStyleSize(ETATextStyle::Body), 13);
	TestEqual(TEXT("Caption 11"), UTAUITheme::GetTextStyleSize(ETATextStyle::Caption), 11);
	TestEqual(TEXT("Button 13"), UTAUITheme::GetTextStyleSize(ETATextStyle::Button), 13);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAUIThemeAssetLoadTest,
	"TwinArchitect.UI.ThemeAssetLoad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAUIThemeAssetLoadTest::RunTest(const FString& Parameters)
{
	UTAUITheme* Theme = LoadObject<UTAUITheme>(nullptr, TEXT("/Game/UI/DA_UITheme.DA_UITheme"));
	if (!TestNotNull(TEXT("DA_UITheme loaded"), Theme))
	{
		return false;
	}
	TestNotNull(TEXT("PrimaryButtonBrush has resource"), Theme->PrimaryButtonBrush.GetResourceObject());
	TestNotNull(TEXT("SecondaryButtonBrush has resource"), Theme->SecondaryButtonBrush.GetResourceObject());
	TestNotNull(TEXT("PopupBrush has resource"), Theme->PopupBrush.GetResourceObject());
	TestNotNull(TEXT("InputBrush has resource"), Theme->InputBrush.GetResourceObject());
	TestNotNull(TEXT("PanelBrush has resource"), Theme->PanelBrush.GetResourceObject());
	TestNotNull(TEXT("TileBrush has resource"), Theme->TileBrush.GetResourceObject());
	TestNotNull(TEXT("ToggleOnBrush has resource"), Theme->ToggleOnBrush.GetResourceObject());
	TestNotNull(TEXT("ToggleOffBrush has resource"), Theme->ToggleOffBrush.GetResourceObject());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAUIThemeFontTest,
	"TwinArchitect.UI.ThemeFont",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAUIThemeFontTest::RunTest(const FString& Parameters)
{
	const ETAFontWeight Weights[] = {
		ETAFontWeight::Regular, ETAFontWeight::Medium,
		ETAFontWeight::SemiBold, ETAFontWeight::Thin
	};
	for (ETAFontWeight W : Weights)
	{
		const FSlateFontInfo Info = UTAUITheme::GetPoppinsFont(W, 14);
		TestTrue(TEXT("Has CompositeFont"), Info.HasValidFont());
		TestEqual(TEXT("Font size 14"), Info.Size, 14.f);
	}
	return true;
}

// BT-134: the colour mode switch. Glass makes text light on dark with readable contrast, Light restores the original tokens exactly.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAThemeModeTest, "TwinArchitect.Theme.Mode", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAThemeModeTest::RunTest(const FString& Parameters)
{
	UTAUITheme::ApplyThemeMode(false);
	const UTAUITheme* T = GetDefault<UTAUITheme>();
	const FLinearColor LightAccent = T->Accent, LightPanel = T->PanelBg, LightText = T->TextPrimary;
	UTAUITheme::ApplyThemeMode(true);
	TestTrue(TEXT("glass is on"), UTAUITheme::IsGlassMode());
	TestTrue(TEXT("glass text is lighter than the panel"), FTAGlassTheme::Luminance(T->TextPrimary) > FTAGlassTheme::Luminance(T->PanelBg) + 0.5);
	for (const float MapBrightness : { 0.f, 0.5f, 1.f })
	{
		TestTrue(TEXT("primary text readable on glass over any map"), FTAGlassTheme::TextContrastOnPanel(T->TextPrimary, T->PanelBg, MapBrightness) >= FTAGlassTheme::MinTextContrast);
		TestTrue(TEXT("muted text readable on glass over any map"), FTAGlassTheme::TextContrastOnPanel(T->TextMuted, T->PanelBg, MapBrightness) >= FTAGlassTheme::MinTextContrast);
	}
	TestTrue(TEXT("accent text (bold UI emphasis, 3:1) readable on the glass over a dark map"), FTAGlassTheme::TextContrastOnPanel(T->Accent, T->PanelBg, 0.f) >= 3.0);
	TestTrue(TEXT("white label on an accent button is readable (large bold text, 3:1)"), FTAGlassTheme::ContrastRatio(FLinearColor::White, T->Accent) >= 3.0);
	TestTrue(TEXT("the page colour is dark in glass"), FTAGlassTheme::Luminance(UTAUITheme::PageColour()) < 0.05);
	UTAUITheme::ApplyThemeMode(false);
	TestFalse(TEXT("glass is off"), UTAUITheme::IsGlassMode());
	TestEqual(TEXT("light accent restored"), T->Accent, LightAccent);
	TestEqual(TEXT("light panel restored"), T->PanelBg, LightPanel);
	TestEqual(TEXT("light text restored"), T->TextPrimary, LightText);
	TestTrue(TEXT("the page colour is light again"), FTAGlassTheme::Luminance(UTAUITheme::PageColour()) > 0.8);
	return true;
}

