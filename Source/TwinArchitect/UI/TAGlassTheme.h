#pragma once

#include "CoreMinimal.h"

/**
 * BT-134: the dark-glass colour tokens of the premium look, in one place (no hard-coded colours in panels), plus the contrast check
 * the tests use. Text colours are checked against the glass fill composited over the worst-case map behind it (bright and dark).
 */
struct TWINARCHITECT_API FTAGlassTheme
{
	static FLinearColor Glass()          { return FLinearColor(0.03f, 0.05f, 0.10f, 0.88f); } // dark navy, 88%: the blurred map still shows, white text stays >= 4.5:1 even over a white map
	static FLinearColor GlassSolid()     { return FLinearColor(0.03f, 0.05f, 0.10f, 0.96f); } // small panels, legends, chips
	static FLinearColor GlassBorder()    { return FLinearColor(1.f, 1.f, 1.f, 0.10f); }
	static FLinearColor TextPrimary()    { return FLinearColor(0.96f, 0.97f, 0.99f, 1.f); }
	static FLinearColor TextMuted()      { return FLinearColor(0.78f, 0.82f, 0.90f, 1.f); }
	static FLinearColor Accent()         { return FLinearColor(0.09f, 0.27f, 0.75f, 1.f); }
	static FLinearColor ControlFill()    { return FLinearColor(0.10f, 0.14f, 0.22f, 1.f); }
	static FLinearColor Success()        { return FLinearColor(0.20f, 0.80f, 0.45f, 1.f); }
	static FLinearColor Warn()           { return FLinearColor(1.00f, 0.72f, 0.20f, 1.f); }
	static FLinearColor Danger()         { return FLinearColor(1.00f, 0.50f, 0.50f, 1.f); }

	/** A (possibly translucent) colour drawn over an opaque background. */
	static FLinearColor Over(const FLinearColor& Top, const FLinearColor& Background);
	/** WCAG relative luminance of a linear colour (alpha ignored). */
	static double Luminance(const FLinearColor& C);
	/** WCAG contrast ratio, 1..21, of a foreground over a background (the foreground is composited over it first). */
	static double ContrastRatio(const FLinearColor& Foreground, const FLinearColor& Background);
	/** Contrast of a text colour on a panel fill over a map of the given brightness (0 black .. 1 white). */
	static double TextContrastOnPanel(const FLinearColor& Text, const FLinearColor& PanelFill, float MapBrightness);
	static constexpr double MinTextContrast = 4.5;
};
