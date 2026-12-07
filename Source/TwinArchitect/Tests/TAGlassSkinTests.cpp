#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "UI/TAAccordionWidget.h"
#include "UI/TAGlassSkin.h"
#include "UI/TAGlassTheme.h"
#include "UI/TAStyledControls.h"
#include "UI/TAUITheme.h"
#include "UI/TAUseCaseDesignerScreen.h"

// BT-134 round 2: the dark glass pass over the widgets built for the light look.

namespace TAGlassSkinTestsPrivate
{
	struct FModeGuard
	{
		bool bWas = UTAUITheme::IsGlassMode();
		~FModeGuard() { UTAUITheme::ApplyThemeMode(bWas); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGlassSkinRulesTest, "TwinArchitect.GlassSkin.Rules", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAGlassSkinRulesTest::RunTest(const FString& Parameters)
{
	// Dark text (the navy and grey of the light look) is dark; light text and transparent text are not.
	TestTrue(TEXT("navy text is dark"), FTAGlassSkin::IsDarkText(FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("1F2A44")))));
	TestTrue(TEXT("muted grey is dark enough to need fixing"), FTAGlassSkin::IsDarkText(FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("6B7280")))));
	TestFalse(TEXT("white text is not"), FTAGlassSkin::IsDarkText(FLinearColor::White));
	TestFalse(TEXT("the glass text colour is not"), FTAGlassSkin::IsDarkText(FTAGlassTheme::TextPrimary()));
	TestFalse(TEXT("an amber label is not"), FTAGlassSkin::IsDarkText(FTAGlassTheme::Warn()));
	TestFalse(TEXT("see-through text is not judged"), FTAGlassSkin::IsDarkText(FLinearColor(0.f, 0.f, 0.f, 0.1f)));
	TestTrue(TEXT("plain white"), FTAGlassSkin::IsPlainWhite(FLinearColor::White));
	TestFalse(TEXT("off-white is a deliberate colour"), FTAGlassSkin::IsPlainWhite(FLinearColor(0.96f, 0.97f, 0.99f, 1.f)));
	TestFalse(TEXT("translucent white is deliberate too"), FTAGlassSkin::IsPlainWhite(FLinearColor(1.f, 1.f, 1.f, 0.5f)));
	TestEqual(TEXT("an untinted button gets the glass control fill"), FTAGlassSkin::ButtonTint(FLinearColor::White), FTAGlassTheme::ControlFill());
	const FLinearColor Accent(0.17f, 0.22f, 0.9f, 1.f);
	TestEqual(TEXT("a tinted button keeps its tint"), FTAGlassSkin::ButtonTint(Accent), Accent);

	// Only the legacy widgets are skinned.
	TestTrue(TEXT("the accordion is legacy"), FTAGlassSkin::ShouldSkin(GetDefault<UTAAccordionWidget>()));
	TestFalse(TEXT("the designer screen already uses glass colours"), FTAGlassSkin::ShouldSkin(GetDefault<UTAUseCaseDesignerScreen>()));
	TestFalse(TEXT("null"), FTAGlassSkin::ShouldSkin(nullptr));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGlassSkinTreeTest, "TwinArchitect.GlassSkin.Tree", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAGlassSkinTreeTest::RunTest(const FString& Parameters)
{
	TAGlassSkinTestsPrivate::FModeGuard Guard;
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	UWidgetTree* Tree = NewObject<UWidgetTree>(GetTransientPackage());
	UVerticalBox* Root = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Tree->RootWidget = Root;

	UButton* Plain = Tree->ConstructWidget<UButton>(UButton::StaticClass());
	UButton* Tinted = Tree->ConstructWidget<UButton>(UButton::StaticClass());
	const FLinearColor Accent(0.17f, 0.22f, 0.9f, 1.f);
	Tinted->SetBackgroundColor(Accent);
	UTAUITheme::ApplyThemeMode(true);
	UButton* Custom = TAStyledControls::MakeButton(Tree, TEXT("Custom"), TEXT("Custom"), ETAButtonVariant::Primary, Th);
	const FSlateBrush CustomBefore = Custom->GetStyle().Normal;
	UTextBlock* Dark = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	Dark->SetColorAndOpacity(FSlateColor(FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("1F2A44")))));
	UTextBlock* Light = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	Light->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	UBorder* White = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
	White->SetBrushColor(FLinearColor::White);
	UBorder* Coloured = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
	const FLinearColor Chip(0.9f, 0.7f, 0.1f, 1.f);
	Coloured->SetBrushColor(Chip);
	for (UWidget* W : TArray<UWidget*>{ Plain, Tinted, Custom, Dark, Light, White, Coloured }) { Root->AddChildToVerticalBox(W); }

	// Light mode: nothing is touched.
	UTAUITheme::ApplyThemeMode(false);
	TSet<TWeakObjectPtr<UWidget>> DoneLight;
	TestEqual(TEXT("light mode changes nothing"), FTAGlassSkin::ApplyTree(Tree, DoneLight), 0);
	TestTrue(TEXT("the white border is still white"), FTAGlassSkin::IsPlainWhite(White->GetBrushColor()));

	// Glass mode.
	UTAUITheme::ApplyThemeMode(true);
	TSet<TWeakObjectPtr<UWidget>> Done;
	const int32 Changed = FTAGlassSkin::ApplyTree(Tree, Done);
	TestTrue(TEXT("something was changed"), Changed >= 4);
	TestEqual(TEXT("a default button became a rounded glass button"), Plain->GetStyle().Normal.DrawAs, ESlateBrushDrawType::RoundedBox);
	TestEqual(TEXT("with the control fill as its tint"), Plain->GetBackgroundColor(), FTAGlassTheme::ControlFill());
	TestEqual(TEXT("a tinted button keeps its tint"), Tinted->GetBackgroundColor(), Accent);
	TestEqual(TEXT("and is rounded too"), Tinted->GetStyle().Normal.DrawAs, ESlateBrushDrawType::RoundedBox);
	TestTrue(TEXT("a button the app already styled is left alone"), FMath::IsNearlyEqual(Custom->GetStyle().Normal.TintColor.GetSpecifiedColor().R, CustomBefore.TintColor.GetSpecifiedColor().R));
	TestEqual(TEXT("dark text became light"), Dark->GetColorAndOpacity().GetSpecifiedColor(), Th->TextPrimary);
	TestEqual(TEXT("light text is kept"), Light->GetColorAndOpacity().GetSpecifiedColor(), FLinearColor::White);
	TestEqual(TEXT("a plain white border became the glass fill"), White->GetBrushColor(), FTAGlassTheme::Glass());
	TestEqual(TEXT("a coloured border is a deliberate colour and stays"), Coloured->GetBrushColor(), Chip);
	TestEqual(TEXT("a second pass changes nothing (each widget once)"), FTAGlassSkin::ApplyTree(Tree, Done), 0);
	// A selection tint set later still shows: the button brush is white, so the tint is the colour.
	Plain->SetBackgroundColor(Accent);
	TestEqual(TEXT("a later selected tint is what the button shows"), Plain->GetBackgroundColor(), Accent);
	TestTrue(TEXT("on a white rounded brush"), Plain->GetStyle().Normal.TintColor.GetSpecifiedColor().Equals(FLinearColor::White, 0.01f));
	TestEqual(TEXT("a null tree is fine"), FTAGlassSkin::ApplyTree(nullptr, Done), 0);
	return true;
}
