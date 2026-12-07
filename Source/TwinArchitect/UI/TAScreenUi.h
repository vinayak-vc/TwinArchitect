#pragma once

#include "CoreMinimal.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Rules/TARuleFeeds.h"
#include "Rules/TARuleTypes.h"
#include "UI/TAFloodInsightsDrawer.h"
#include "UI/TAScreenControls.h"
#include "UI/TAStyledControls.h"
#include "UI/TAUITheme.h"

// Small builders shared by the G2 screens (Use Case Designer, Semantic Mapper): light-theme text, buttons, cards, pills, fields.
namespace TADesignerUi
{
	static const FLinearColor Page(0.957f, 0.965f, 0.973f, 1.f);
	static const FLinearColor Blue(0.145f, 0.388f, 0.922f, 1.f);
	static const FLinearColor Amber(0.96f, 0.62f, 0.04f, 1.f);
	static const FLinearColor Green(0.09f, 0.64f, 0.29f, 1.f);
	static const FLinearColor Red(0.86f, 0.15f, 0.15f, 1.f);
	static const FLinearColor Grey(0.62f, 0.65f, 0.70f, 1.f);

	static const TCHAR* OperatorNames[] = { TEXT("rises above"), TEXT("falls below"), TEXT("crosses"), TEXT("is above"), TEXT("is below"), TEXT("equals"), TEXT("between"), TEXT("rises within window by") };

	static TArray<FString> OperatorOptions()
	{
		TArray<FString> O;
		for (const TCHAR* N : OperatorNames) { O.Add(N); }
		return O;
	}
	static ETARuleOperator OperatorFromName(const FString& Name)
	{
		for (int32 I = 0; I < UE_ARRAY_COUNT(OperatorNames); ++I) { if (Name == OperatorNames[I]) { return static_cast<ETARuleOperator>(I); } }
		return ETARuleOperator::IsAbove;
	}
	static FString OperatorName(ETARuleOperator Op) { return OperatorNames[FMath::Clamp(static_cast<int32>(Op), 0, 7)]; }

	/** Text inside a scroll box or a narrow column does not wrap by itself: a column sets this (device-independent px) while it builds. 0 = no explicit wrap width. */
	inline float GWrapAt = 0.f;

	static UTextBlock* Txt(UWidgetTree* T, const FString& S, int32 Size, const FLinearColor& C, bool bBold = false, bool bWrap = true)
	{
		UTextBlock* B = T->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		B->SetText(FText::FromString(S));
		B->SetColorAndOpacity(FSlateColor(C));
		B->SetFont(UTAUITheme::GetPoppinsFont(bBold ? ETAFontWeight::SemiBold : ETAFontWeight::Regular, Size));
		B->SetAutoWrapText(bWrap);
		if (bWrap && GWrapAt > 0.f) { B->SetWrapTextAt(GWrapAt); }
		return B;
	}

	static FString Plural(int32 N, const TCHAR* One, const TCHAR* Many) { return FString::Printf(TEXT("%d %s"), N, N == 1 ? One : Many); }

	/** A rounded, flat button look from one colour (the stock UMG button tints a dark grey brush, which made every button unreadable). */
	static void Skin(UButton* B, const FLinearColor& Bg, bool bEnabled = true)
	{
		FButtonStyle St = B->GetStyle();
		auto Mk = [](const FLinearColor& C) { return TAStyledControls::MakeRoundedBrush(C, C, 6.f, 0.f); };
		const FLinearColor Faded = FMath::Lerp(Bg, UTAUITheme::PageColour(), 0.55f); // a disabled button sinks into the page
		St.SetNormal(bEnabled ? Mk(Bg) : Mk(Faded));
		St.SetHovered(bEnabled ? Mk(FMath::Lerp(Bg, FLinearColor::White, 0.18f)) : Mk(Faded));
		St.SetPressed(bEnabled ? Mk(FMath::Lerp(Bg, FLinearColor::Black, 0.18f)) : Mk(Faded));
		St.SetDisabled(Mk(Faded));
		St.SetNormalPadding(FMargin(10.f, 5.f));
		St.SetPressedPadding(FMargin(10.f, 6.f, 10.f, 4.f));
		B->SetStyle(St);
		B->SetBackgroundColor(FLinearColor::White);
	}

	static UTAInsightsButton* Btn(UWidgetTree* T, const FString& Label, const FLinearColor& Bg, const FLinearColor& Fg, TFunction<void()> Cb, bool bEnabled = true, int32 Size = UTAUITheme::TextSizeCaption)
	{
		UTAInsightsButton* B = T->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
		Skin(B, Bg, bEnabled);
		B->SetContent(Txt(T, Label, Size, bEnabled ? Fg : FLinearColor(0.45f, 0.48f, 0.55f, 1.f), true, false));
		B->SetIsEnabled(bEnabled);
		B->Setup(0, [Cb](int32) { if (Cb) { Cb(); } });
		return B;
	}

	/** A button whose content is a whole row / card (left-aligned, filling the button). */
	static UTAInsightsButton* RowButton(UWidgetTree* T, UWidget* Content, const FLinearColor& Bg, TFunction<void()> Cb, bool bEnabled = true)
	{
		UTAInsightsButton* B = T->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
		Skin(B, Bg, bEnabled);
		B->SetContent(Content);
		if (UButtonSlot* S = Cast<UButtonSlot>(B->GetContentSlot())) { S->SetHorizontalAlignment(HAlign_Fill); S->SetVerticalAlignment(VAlign_Fill); }
		B->SetIsEnabled(bEnabled);
		B->Setup(0, [Cb](int32) { if (Cb) { Cb(); } });
		return B;
	}

	/** A palette tile: a bold title over a muted caption, both wrapped. */
	static UTAInsightsButton* TileButton(UWidgetTree* T, const FString& Title, const FString& Caption, const FLinearColor& Bg, const FLinearColor& TitleColour, const FLinearColor& CaptionColour, TFunction<void()> Cb, bool bEnabled = true)
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		V->AddChildToVerticalBox(Txt(T, Title, UTAUITheme::TextSizeBody, TitleColour, true, true));
		V->AddChildToVerticalBox(Txt(T, Caption, UTAUITheme::TextSizeCaption, CaptionColour, false, true));
		return RowButton(T, V, Bg, MoveTemp(Cb), bEnabled);
	}

	static UBorder* Card(UWidgetTree* T, UWidget* Content, const UTAUITheme* Th, const FMargin& Pad = FMargin(12.f))
	{
		UBorder* B = T->ConstructWidget<UBorder>(UBorder::StaticClass());
		B->SetBrush(TAStyledControls::MakeRoundedBrush(Th->PanelBg, Th->Border, 8.f, 1.f));
		B->SetPadding(Pad);
		B->SetContent(Content);
		return B;
	}

	static UBorder* Pill(UWidgetTree* T, const FString& Label, const FLinearColor& Colour)
	{
		UBorder* B = T->ConstructWidget<UBorder>(UBorder::StaticClass());
		B->SetBrush(TAStyledControls::MakeRoundedBrush(Colour, Colour, 10.f, 0.f));
		B->SetPadding(FMargin(8.f, 2.f));
		B->SetContent(Txt(T, Label, UTAUITheme::TextSizeCaption, FLinearColor::White, true, false));
		return B;
	}

	static void AddV(UVerticalBox* V, UWidget* W, const FMargin& Pad = FMargin(0.f, 0.f, 0.f, 6.f))
	{
		if (UVerticalBoxSlot* S = V->AddChildToVerticalBox(W)) { S->SetPadding(Pad); }
	}
	static UHorizontalBoxSlot* AddH(UHorizontalBox* H, UWidget* W, const FMargin& Pad = FMargin(0.f, 0.f, 6.f, 0.f), bool bFill = false)
	{
		UHorizontalBoxSlot* S = H->AddChildToHorizontalBox(W);
		if (S) { S->SetPadding(Pad); S->SetVerticalAlignment(VAlign_Center); if (bFill) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); } }
		return S;
	}
	static USizeBox* Sized(UWidgetTree* T, UWidget* W, float Width, float Height = 0.f)
	{
		USizeBox* S = T->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		if (Width > 0.f) { S->SetWidthOverride(Width); }
		if (Height > 0.f) { S->SetHeightOverride(Height); }
		S->SetContent(W);
		return S;
	}
	static UWidget* Connector(UWidgetTree* T, const FLinearColor& Colour)
	{
		UBorder* B = T->ConstructWidget<UBorder>(UBorder::StaticClass());
		B->SetBrush(TAStyledControls::MakeRoundedBrush(Colour, Colour, 1.f, 0.f));
		return Sized(T, B, 3.f, 16.f);
	}
	/** Adds a widget at its own size on the left (a connector stub must not stretch across the column). */
	static void AddVLeft(UVerticalBox* V, UWidget* W, const FMargin& Pad = FMargin(0.f))
	{
		if (UVerticalBoxSlot* S = V->AddChildToVerticalBox(W)) { S->SetPadding(Pad); S->SetHorizontalAlignment(HAlign_Left); }
	}
	static UTAFieldBox* Field(UWidgetTree* T, const UTAUITheme* Th, const FString& Text, const FString& Hint, TFunction<void(const FString&)> OnCommit)
	{
		UTAFieldBox* F = T->ConstructWidget<UTAFieldBox>(UTAFieldBox::StaticClass());
		F->Setup(Text, Hint, MoveTemp(OnCommit), Th);
		return F;
	}
	static UTAChoiceBox* Choice(UWidgetTree* T, const TArray<FString>& Options, const FString& Selected, TFunction<void(const FString&)> OnChosen)
	{
		UTAChoiceBox* C = T->ConstructWidget<UTAChoiceBox>(UTAChoiceBox::StaticClass());
		C->Setup(Options, Selected, MoveTemp(OnChosen));
		return C;
	}
	static FString Num(double V)
	{
		FString S = FString::Printf(TEXT("%.2f"), V);
		while (S.EndsWith(TEXT("0")) && S.Contains(TEXT("."))) { S.LeftChopInline(1); }
		if (S.EndsWith(TEXT("."))) { S.LeftChopInline(1); }
		return S;
	}
	static FString SourceLabel(const FTAFeedHistory& F, const FString& Id) { return Id.IsEmpty() ? FString() : FString::Printf(TEXT("%s (%s)"), *F.GetDisplayName(Id), *Id); }
	static FString SourceIdOf(const FString& Label)
	{
		int32 Open = INDEX_NONE;
		return (Label.FindLastChar(TEXT('('), Open) && Label.EndsWith(TEXT(")"))) ? Label.Mid(Open + 1, Label.Len() - Open - 2) : Label;
	}
	static TArray<FString> SourceOptions(const FTAFeedHistory& F)
	{
		TArray<FString> O;
		for (const FTAFeedDef& D : FTAFeeds::GetDefaults()) { O.Add(SourceLabel(F, D.Id)); }
		return O;
	}
}
