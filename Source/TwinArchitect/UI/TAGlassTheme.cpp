#include "UI/TAGlassTheme.h"

FLinearColor FTAGlassTheme::Over(const FLinearColor& Top, const FLinearColor& Background)
{
	const float A = FMath::Clamp(Top.A, 0.f, 1.f);
	return FLinearColor(Top.R * A + Background.R * (1.f - A), Top.G * A + Background.G * (1.f - A), Top.B * A + Background.B * (1.f - A), 1.f);
}

double FTAGlassTheme::Luminance(const FLinearColor& C)
{
	return 0.2126 * C.R + 0.7152 * C.G + 0.0722 * C.B; // C is linear already
}

double FTAGlassTheme::ContrastRatio(const FLinearColor& Foreground, const FLinearColor& Background)
{
	const FLinearColor Bg = FLinearColor(Background.R, Background.G, Background.B, 1.f);
	const double L1 = Luminance(Over(Foreground, Bg)) + 0.05;
	const double L2 = Luminance(Bg) + 0.05;
	return FMath::Max(L1, L2) / FMath::Min(L1, L2);
}

double FTAGlassTheme::TextContrastOnPanel(const FLinearColor& Text, const FLinearColor& PanelFill, float MapBrightness)
{
	const float B = FMath::Clamp(MapBrightness, 0.f, 1.f);
	const FLinearColor Panel = Over(PanelFill, FLinearColor(B, B, B, 1.f));
	return ContrastRatio(Text, Panel);
}
