#pragma once

#include "CoreMinimal.h"
#include "Components/ComboBoxString.h"
#include "Styling/SlateBrush.h"
#include "TAStyledControls.generated.h"

class UButton;
class UEditableTextBox;
class UTAUITheme;
class UMultiLineEditableTextBox;
class UWidgetTree;

/**
 * BT-58: light-theme controls for the Settings dialog (and anything else that needs them).
 * The stock UMG combo box and text box use the dark editor style, which is unreadable on the white SorealUI cards.
 */

/** A UComboBoxString that starts with the theme's font, colours and a white rounded body, so no code can forget to style it. */
UCLASS()
class TWINARCHITECT_API UTAStyledComboBox : public UComboBoxString
{
	GENERATED_BODY()

public:
	UTAStyledComboBox(const FObjectInitializer& ObjectInitializer);
};

enum class ETAButtonVariant : uint8
{
	Primary,   // accent fill, white text (Save, Test connection)
	Secondary, // white with a border (Cancel, tabs)
	Link       // text only (Clear, Show/Hide)
};

namespace TAStyledControls
{
	/** Fill + 1 px outline, rounded. Radius 6 matches the card spec. */
	TWINARCHITECT_API FSlateBrush MakeRoundedBrush(const FLinearColor& Fill, const FLinearColor& Outline, float Radius = 6.f, float OutlineWidth = 1.f);

	/** Border #CFD9DE, radius 6, 13 pt theme font, focus ring in the accent colour. Height comes from the SizeBox that wraps it. */
	TWINARCHITECT_API void StyleTextBox(UEditableTextBox* Box, const UTAUITheme* Theme);
	/** Same dark look for a multi-line box (the AI builder prompt was white with white text). */
	TWINARCHITECT_API void StyleMultiLineTextBox(UMultiLineEditableTextBox* Box, const UTAUITheme* Theme);

	/** A themed button holding one text block (named "<Name>_Text" so ApplyTextStyles gives it the Button style). */
	TWINARCHITECT_API UButton* MakeButton(UWidgetTree* Tree, const TCHAR* Name, const FString& Label, ETAButtonVariant Variant, const UTAUITheme* Theme);

	/** Used for selected tabs and highlighted rows. */
	TWINARCHITECT_API FLinearColor TintedAccent(const UTAUITheme* Theme, float Amount);
}
