#include "UI/TAGlassSkin.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/Image.h"
#include "Components/MultiLineEditableTextBox.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "UI/TAGlassTheme.h"
#include "UI/TAStyledControls.h"
#include "UI/TAUITheme.h"

namespace TAGlassSkinPrivate
{
	static bool SameBrush(const FSlateBrush& A, const FSlateBrush& B)
	{
		return A.DrawAs == B.DrawAs && A.GetResourceObject() == B.GetResourceObject()
			&& A.TintColor.GetSpecifiedColor().Equals(B.TintColor.GetSpecifiedColor(), 0.001f)
			&& A.OutlineSettings.Color.GetSpecifiedColor().Equals(B.OutlineSettings.Color.GetSpecifiedColor(), 0.001f)
			&& A.OutlineSettings.CornerRadii.Equals(B.OutlineSettings.CornerRadii, 0.01f)
			&& A.OutlineSettings.Width == B.OutlineSettings.Width;
	}

	/** True when the button still has the engine's default look (nothing in the app styled it). */
	static bool HasDefaultStyle(const UButton* Button)
	{
		const UButton* Default = GetDefault<UButton>();
		return SameBrush(Button->GetStyle().Normal, Default->GetStyle().Normal) && SameBrush(Button->GetStyle().Hovered, Default->GetStyle().Hovered);
	}
}

bool FTAGlassSkin::ShouldSkin(const UObject* Widget)
{
	static const TSet<FName> Legacy = {
		TEXT("TAHudWidget"), TEXT("TAAccordionWidget"), TEXT("TAPanelLocation"), TEXT("TAPanelAiBuilder"), TEXT("TAPanelComponents"), TEXT("TAPanelFacade"),
		TEXT("TAPanelTimeOfDay"), TEXT("TAPanelWeather"), TEXT("TAPanelLayers"), TEXT("TAPanelModels"), TEXT("TAComponentRowWidget"), TEXT("TAColorPickerWidget"),
		TEXT("TADashboardPanelWidget"), TEXT("TAFloorPlanPopupWidget"), TEXT("TAChatPanelWidget"), TEXT("TAConfirmDialogWidget"), TEXT("TAProjectCardWidget"),
		TEXT("TAConsoleWidget"), TEXT("TASettingsDialogWidget"), TEXT("TAStatusPillWidget"), TEXT("TAAttributionFooterWidget")
	};
	if (!Widget) { return false; }
	for (const UClass* C = Widget->GetClass(); C; C = C->GetSuperClass())
	{
		if (Legacy.Contains(C->GetFName())) { return true; }
	}
	return false;
}

bool FTAGlassSkin::IsDarkText(const FLinearColor& C)
{
	if (C.A < 0.5f) { return false; }
	const double Luminance = 0.2126 * C.R + 0.7152 * C.G + 0.0722 * C.B; // linear
	return Luminance < 0.2; // the navy and the mid grey (6B7280, 0.17) of the light look; the accent blue (0.26) and amber (0.5) are not touched
}

bool FTAGlassSkin::IsPlainWhite(const FLinearColor& C)
{
	return C.R >= 0.98f && C.G >= 0.98f && C.B >= 0.98f && C.A >= 0.98f;
}

FLinearColor FTAGlassSkin::ButtonTint(const FLinearColor& Current)
{
	return IsPlainWhite(Current) ? FTAGlassTheme::ControlFill() : Current;
}

FLinearColor FTAGlassSkin::IdleFill()
{
	return UTAUITheme::IsGlassMode() ? FTAGlassTheme::ControlFill() : FLinearColor::White;
}

FLinearColor FTAGlassSkin::SelectedFill(const FLinearColor& Accent)
{
	return UTAUITheme::IsGlassMode() ? FMath::Lerp(FTAGlassTheme::ControlFill(), Accent, 0.55f) : Accent.CopyWithNewOpacity(0.35f);
}

bool FTAGlassSkin::SkinButton(UButton* Button)
{
	using namespace TAGlassSkinPrivate;
	if (!Button || !HasDefaultStyle(Button)) { return false; }
	FButtonStyle St = Button->GetStyle();
	// White brushes: the button's own tint (set by whoever uses it) gives the colour, so "selected" tints keep working.
	auto Mk = [](const FLinearColor& Fill, const FLinearColor& Outline, float Width) { return TAStyledControls::MakeRoundedBrush(Fill, Outline, 6.f, Width); };
	const FLinearColor Clear(0.f, 0.f, 0.f, 0.f);
	St.SetNormal(Mk(FLinearColor::White, Clear, 0.f));
	St.SetHovered(Mk(FLinearColor::White, FLinearColor(0.6f, 0.7f, 1.f, 0.9f), 1.5f)); // a hover ring: a tint cannot lighten a dark fill
	St.SetPressed(Mk(FLinearColor(0.78f, 0.78f, 0.78f, 1.f), Clear, 0.f));
	St.SetDisabled(Mk(FLinearColor(0.45f, 0.45f, 0.45f, 1.f), Clear, 0.f));
	St.SetNormalPadding(FMargin(8.f, 3.f)); // small: the 32 px nav buttons and 36 px bars must fit their text
	St.SetPressedPadding(FMargin(8.f, 4.f, 8.f, 2.f));
	Button->SetStyle(St);
	Button->SetBackgroundColor(ButtonTint(Button->GetBackgroundColor()));
	return true;
}

namespace TAGlassSkinPrivate
{
	/**
	 * The line icons are dark glyphs, and a tint can only darken, so on the dark glass they would vanish. A white copy of the picture (same
	 * shape, alpha kept) is made once per icon from the editor's source data and then tinted. Without source data (a cooked build) it returns null.
	 */
	static UTexture2D* WhiteCopy(UTexture2D* Src)
	{
#if WITH_EDITORONLY_DATA
		if (!Src) { return nullptr; }
		static TMap<TWeakObjectPtr<UTexture2D>, UTexture2D*> Cache;
		if (UTexture2D** Found = Cache.Find(Src)) { return *Found; }
		UTexture2D* Out = nullptr;
		if (Src->Source.IsValid() && Src->Source.GetFormat() == TSF_BGRA8 && Src->Source.GetNumSlices() == 1)
		{
			TArray64<uint8> Data;
			const int32 W = static_cast<int32>(Src->Source.GetSizeX()), H = static_cast<int32>(Src->Source.GetSizeY());
			if (Src->Source.GetMipData(Data, 0) && Data.Num() == static_cast<int64>(W) * H * 4)
			{
				for (int64 I = 0; I < Data.Num(); I += 4) { Data[I] = 255; Data[I + 1] = 255; Data[I + 2] = 255; } // BGR to white, alpha kept
				Out = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8, NAME_None, TConstArrayView64<uint8>(Data.GetData(), Data.Num()));
				if (Out) { Out->AddToRoot(); Out->Filter = Src->Filter; }
			}
		}
		Cache.Add(Src, Out);
		return Out;
#else
		return nullptr;
#endif
	}

	static double LuminanceOf(const FLinearColor& C) { return 0.2126 * C.R + 0.7152 * C.G + 0.0722 * C.B; }

	static void CollectTexts(UWidget* W, TArray<UTextBlock*>& Out, int32 Depth = 0)
	{
		if (!W || Depth > 8) { return; }
		if (UTextBlock* T = Cast<UTextBlock>(W)) { Out.Add(T); return; }
		if (UPanelWidget* P = Cast<UPanelWidget>(W)) { for (int32 I = 0; I < P->GetChildrenCount(); ++I) { CollectTexts(P->GetChildAt(I), Out, Depth + 1); } }
	}
}

int32 FTAGlassSkin::ApplyTree(UWidgetTree* Tree, TSet<TWeakObjectPtr<UWidget>>& Done)
{
	using namespace TAGlassSkinPrivate;
	if (!Tree || !UTAUITheme::IsGlassMode()) { return 0; }
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	int32 Changed = 0;
	// Pass 1: buttons. A button with a light fill (the amber "Build" button) keeps dark text on it: that text is protected from pass 2.
	TSet<UTextBlock*> Protected;
	Tree->ForEachWidget([&](UWidget* W)
	{
		UButton* B = Cast<UButton>(W);
		if (!B || Done.Contains(W)) { return; }
		Done.Add(W);
		if (SkinButton(B)) { ++Changed; }
		else if (IsPlainWhite(B->GetBackgroundColor()) && IsPlainWhite(B->GetStyle().Normal.TintColor.GetSpecifiedColor()))
		{
			// A tile with its own white brush (the type, facade and time-of-day tiles): its idle look is the dark control fill too.
			B->SetBackgroundColor(FTAGlassTheme::ControlFill());
			++Changed;
		}
		// The colour the button really shows: its tint times the fill of its normal brush (a styled button has a dark brush and a white tint).
		const FLinearColor Fill = B->GetBackgroundColor() * B->GetStyle().Normal.TintColor.GetSpecifiedColor();
		if (LuminanceOf(Fill) > 0.3 && Fill.A > 0.5f)
		{
			TArray<UTextBlock*> Texts;
			CollectTexts(B->GetContent(), Texts);
			for (UTextBlock* T : Texts) { Protected.Add(T); if (!IsDarkText(T->GetColorAndOpacity().GetSpecifiedColor())) { T->SetColorAndOpacity(FSlateColor(FLinearColor(0.06f, 0.08f, 0.12f, 1.f))); ++Changed; } }
		}
	});
	// Pass 2: everything else.
	Tree->ForEachWidget([&](UWidget* W)
	{
		if (!W || Done.Contains(W)) { return; }
		Done.Add(W);
		if (UTextBlock* T = Cast<UTextBlock>(W))
		{
			const FLinearColor Col = T->GetColorAndOpacity().GetSpecifiedColor();
			if (!Protected.Contains(T) && IsDarkText(Col)) { T->SetColorAndOpacity(FSlateColor(Th->TextPrimary)); ++Changed; }
			// Links and status lines in the accent blue are too dark on the glass: a lighter blue of the same hue.
			else if (!Protected.Contains(T) && FMath::Abs(Col.R - Th->Accent.R) < 0.06f && FMath::Abs(Col.G - Th->Accent.G) < 0.06f && FMath::Abs(Col.B - Th->Accent.B) < 0.06f)
			{
				T->SetColorAndOpacity(FSlateColor(FLinearColor(0.45f, 0.58f, 1.f, 1.f)));
				++Changed;
			}
		}
		else if (UBorder* Bo = Cast<UBorder>(W))
		{
			// A border that is plain white and has no picture is a light-look panel.
			const bool bNoPicture = Bo->Background.GetResourceObject() == nullptr;
			if (bNoPicture && IsPlainWhite(Bo->GetBrushColor())) { Bo->SetBrushColor(FTAGlassTheme::Glass()); ++Changed; }
		}
		else if (UImage* Im = Cast<UImage>(W))
		{
			if (const UObject* Res = Im->GetBrush().GetResourceObject())
			{
				if (Res->GetName().StartsWith(TEXT("T_UI_Icon")))
				{
					if (UTexture2D* White = WhiteCopy(Cast<UTexture2D>(const_cast<UObject*>(Res)))) { Im->SetBrushFromTexture(White); }
					Im->SetColorAndOpacity(Th->TextPrimary);
					++Changed;
				}
			}
		}
		else if (UMultiLineEditableTextBox* ML = Cast<UMultiLineEditableTextBox>(W))
		{
			TAStyledControls::StyleMultiLineTextBox(ML, Th);
			++Changed;
		}
		else if (UEditableTextBox* Box = Cast<UEditableTextBox>(W))
		{
			TAStyledControls::StyleTextBox(Box, Th);
			++Changed;
		}
	});
	return Changed;
}
