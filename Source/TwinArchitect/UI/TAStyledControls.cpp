#include "UI/TAStyledControls.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/MultiLineEditableTextBox.h"
#include "Components/TextBlock.h"
#include "Styling/SlateTypes.h"
#include "UI/TAUITheme.h"

namespace TAStyledControls
{
	FSlateBrush MakeRoundedBrush(const FLinearColor& Fill, const FLinearColor& Outline, float Radius, float OutlineWidth)
	{
		FSlateBrush Brush;
		Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush.TintColor = FSlateColor(Fill);
		Brush.OutlineSettings = FSlateBrushOutlineSettings(Radius, FSlateColor(Outline), OutlineWidth);
		return Brush;
	}

	FLinearColor TintedAccent(const UTAUITheme* Theme, float Amount)
	{
		// The base is the panel fill (white in the light look, the dark glass in the dark one), so a hover tint never goes pale on dark panels.
		const FLinearColor White(Theme->PanelBg.R, Theme->PanelBg.G, Theme->PanelBg.B, 1.f);
		return FLinearColor(
			FMath::Lerp(White.R, Theme->Accent.R, Amount),
			FMath::Lerp(White.G, Theme->Accent.G, Amount),
			FMath::Lerp(White.B, Theme->Accent.B, Amount),
			1.f);
	}

	void StyleTextBox(UEditableTextBox* Box, const UTAUITheme* Theme)
	{
		if (!Box || !Theme)
		{
			return;
		}
		FEditableTextBoxStyle Style = Box->WidgetStyle;
		Style.BackgroundImageNormal = MakeRoundedBrush(Theme->PanelBg, Theme->Border);
		Style.BackgroundImageHovered = MakeRoundedBrush(Theme->PanelBg, Theme->TextMuted);
		Style.BackgroundImageFocused = MakeRoundedBrush(Theme->PanelBg, Theme->Accent, 6.f, 1.5f);
		Style.BackgroundImageReadOnly = MakeRoundedBrush(Theme->Neutral, Theme->Border);
		Style.Padding = FMargin(10.f, 0.f);
		Style.ForegroundColor = FSlateColor(Theme->TextPrimary);
		Style.TextStyle.Font = UTAUITheme::GetTextStyleFont(ETATextStyle::Body);
		Style.TextStyle.ColorAndOpacity = FSlateColor(Theme->TextPrimary);
		Box->WidgetStyle = Style;
	}

	void StyleMultiLineTextBox(UMultiLineEditableTextBox* Box, const UTAUITheme* Theme)
	{
		if (!Box || !Theme) { return; }
		FEditableTextBoxStyle Style = Box->WidgetStyle;
		Style.BackgroundImageNormal = MakeRoundedBrush(Theme->PanelBg, Theme->Border);
		Style.BackgroundImageHovered = MakeRoundedBrush(Theme->PanelBg, Theme->TextMuted);
		Style.BackgroundImageFocused = MakeRoundedBrush(Theme->PanelBg, Theme->Accent, 6.f, 1.5f);
		Style.BackgroundImageReadOnly = MakeRoundedBrush(Theme->Neutral, Theme->Border);
		Style.Padding = FMargin(10.f, 8.f);
		Style.ForegroundColor = FSlateColor(Theme->TextPrimary);
		Style.TextStyle.Font = UTAUITheme::GetTextStyleFont(ETATextStyle::Body);
		Style.TextStyle.ColorAndOpacity = FSlateColor(Theme->TextPrimary);
		Box->WidgetStyle = Style;
		Box->SetTextStyle(Style.TextStyle);
		Box->SetForegroundColor(Theme->TextPrimary);
	}

	UButton* MakeButton(UWidgetTree* Tree, const TCHAR* Name, const FString& Label, ETAButtonVariant Variant, const UTAUITheme* Theme)
	{
		UButton* Btn = Tree->ConstructWidget<UButton>(UButton::StaticClass(), Name);

		FButtonStyle Style;
		FLinearColor TextColour = Theme->TextPrimary;
		switch (Variant)
		{
		case ETAButtonVariant::Primary:
			Style.Normal = MakeRoundedBrush(Theme->Accent, Theme->Accent);
			Style.Hovered = MakeRoundedBrush(TintedAccent(Theme, 0.85f), Theme->Accent);
			Style.Pressed = MakeRoundedBrush(TintedAccent(Theme, 0.7f), Theme->Accent);
			TextColour = FLinearColor::White;
			break;
		case ETAButtonVariant::Link:
			Style.Normal = MakeRoundedBrush(FLinearColor(0.f, 0.f, 0.f, 0.f), FLinearColor(0.f, 0.f, 0.f, 0.f));
			Style.Hovered = MakeRoundedBrush(TintedAccent(Theme, 0.1f), FLinearColor(0.f, 0.f, 0.f, 0.f));
			Style.Pressed = MakeRoundedBrush(TintedAccent(Theme, 0.2f), FLinearColor(0.f, 0.f, 0.f, 0.f));
			TextColour = Theme->Accent;
			break;
		default:
			Style.Normal = MakeRoundedBrush(Theme->PanelBg, Theme->Border);
			Style.Hovered = MakeRoundedBrush(TintedAccent(Theme, 0.08f), Theme->Border);
			Style.Pressed = MakeRoundedBrush(TintedAccent(Theme, 0.16f), Theme->Border);
			break;
		}
		Style.Disabled = MakeRoundedBrush(Theme->Neutral, Theme->Border);
		Style.NormalPadding = FMargin(14.f, 6.f);
		Style.PressedPadding = FMargin(14.f, 7.f, 14.f, 5.f);
		Btn->SetStyle(Style);

		UTextBlock* Text = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *FString::Printf(TEXT("%s_Text"), Name));
		Text->SetText(FText::FromString(Label));
		Text->SetColorAndOpacity(FSlateColor(TextColour));
		Btn->SetContent(Text);
		return Btn;
	}
}

UTAStyledComboBox::UTAStyledComboBox(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// InitFont / InitForegroundColor are the supported way to set these before the Slate widget exists (they cannot change later).
	InitFont(UTAUITheme::GetTextStyleFont(ETATextStyle::Body));

	const UTAUITheme* Theme = GetDefault<UTAUITheme>();
	InitForegroundColor(FSlateColor(Theme->TextPrimary));

	FComboBoxStyle Style = GetWidgetStyle();
	FButtonStyle& Button = Style.ComboButtonStyle.ButtonStyle;
	Button.Normal = TAStyledControls::MakeRoundedBrush(Theme->PanelBg, Theme->Border);
	Button.Hovered = TAStyledControls::MakeRoundedBrush(TAStyledControls::TintedAccent(Theme, 0.08f), Theme->Border);
	Button.Pressed = TAStyledControls::MakeRoundedBrush(TAStyledControls::TintedAccent(Theme, 0.16f), Theme->Border);
	Button.Disabled = TAStyledControls::MakeRoundedBrush(Theme->Neutral, Theme->Border);
	Style.ContentPadding = FMargin(10.f, 4.f);
	// The popup list sits on this brush: it was the engine's white, which made light text unreadable on the dark glass.
	Style.ComboButtonStyle.MenuBorderBrush = TAStyledControls::MakeRoundedBrush(FLinearColor(Theme->PanelBg.R, Theme->PanelBg.G, Theme->PanelBg.B, 1.f), Theme->Border, 6.f, 1.f);
	Style.ComboButtonStyle.MenuBorderPadding = FMargin(2.f);
	Style.ComboButtonStyle.DownArrowImage.TintColor = FSlateColor(Theme->TextPrimary);
	SetWidgetStyle(Style);

	// The dropdown list: white rows, soft accent on hover / selection, dark text.
	FTableRowStyle Row = GetItemStyle();
	const FSlateBrush White = TAStyledControls::MakeRoundedBrush(Theme->PanelBg, Theme->PanelBg, 0.f, 0.f);
	const FSlateBrush Hover = TAStyledControls::MakeRoundedBrush(TAStyledControls::TintedAccent(Theme, 0.1f), TAStyledControls::TintedAccent(Theme, 0.1f), 0.f, 0.f);
	Row.EvenRowBackgroundBrush = White;
	Row.OddRowBackgroundBrush = White;
	Row.EvenRowBackgroundHoveredBrush = Hover;
	Row.OddRowBackgroundHoveredBrush = Hover;
	Row.ActiveBrush = Hover;
	Row.ActiveHoveredBrush = Hover;
	Row.InactiveBrush = Hover;
	Row.InactiveHoveredBrush = Hover;
	Row.TextColor = FSlateColor(Theme->TextPrimary);
	Row.SelectedTextColor = FSlateColor(Theme->TextPrimary);
	SetItemStyle(Row);
}
