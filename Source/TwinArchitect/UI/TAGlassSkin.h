#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UButton;
class UObject;
class UWidget;
class UWidgetTree;

/**
 * BT-134 (round 2): the panels that were built for the light look (accordion, top bar, AI builder, components, layers, pickers ...)
 * draw white boxes, grey default buttons, dark text and dark icons. In the dark glass mode this pass fixes a widget tree in place:
 *  - a default (grey) button becomes a rounded glass button; its colour stays the button's own tint (so a panel that later tints a
 *    button with the accent colour for "selected" still works),
 *  - a plain white border becomes the glass fill,
 *  - dark text becomes the light text colour, dark T_UI_Icon_* icons are tinted light,
 *  - a text box gets the glass text box style.
 * Light mode is never touched. Each widget is changed once (the caller keeps the set).
 */
struct TWINARCHITECT_API FTAGlassSkin
{
	/** Text that cannot be read on dark glass: opaque-ish and dark. */
	static bool IsDarkText(const FLinearColor& Colour);
	/** A fill that is the plain white of the light look (what an untouched border or default button tint is). */
	static bool IsPlainWhite(const FLinearColor& Colour);
	/** The tint a skinned button gets: its own tint when a panel set one, else the glass control fill. */
	static FLinearColor ButtonTint(const FLinearColor& CurrentTint);
	/** The tint for a button in its idle state: white in the light look (a white brush), the dark control fill in the glass look. Panels that re-tint their buttons later use these so they do not turn the buttons white again. */
	static FLinearColor IdleFill();
	/** The tint for a selected tile / toggle. */
	static FLinearColor SelectedFill(const FLinearColor& Accent);

	/** The widgets built for the light look. Newer screens (designer, mapper, drawers, guide bar ...) already use dark glass colours on purpose and are not touched. */
	static bool ShouldSkin(const UObject* Widget);

	/** Skins one default-styled button. False when the button already has a custom style (made by MakeButton / Skin / a panel) and was left alone. */
	static bool SkinButton(UButton* Button);
	/** Walks the tree, changes what needs it (once per widget, remembered in Done). Returns how many widgets were changed. No-op in light mode. */
	static int32 ApplyTree(UWidgetTree* Tree, TSet<TWeakObjectPtr<UWidget>>& Done);
};
