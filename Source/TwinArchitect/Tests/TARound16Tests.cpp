#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Components/StaticMeshComponent.h"
#include "Tests/AutomationEditorCommon.h"
#include "Blueprint/UserWidget.h"
#include "Building/TAFloorComponent.h"
#include "Components/TAComponentMeshBuilder.h"
#include "Components/TAOutline.h"
#include "UI/TAGlassTheme.h"
#include "UI/TAShortcuts.h"

// BT-126 outline stencil, BT-129 visible line width, BT-134 glass tokens and contrast, BT-132 shortcuts and hints.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAOutlineTest, "TwinArchitect.Outline.Stencil",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAOutlineTest::RunTest(const FString& Parameters)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(GetTransientPackage());
	TestTrue(TEXT("starts without outline"), FTAOutline::GetLevel(C) == ETAOutlineLevel::None);
	FTAOutline::Apply(C, ETAOutlineLevel::Hover);
	TestTrue(TEXT("hover: custom depth on, stencil 1"), C->bRenderCustomDepth && C->CustomDepthStencilValue == FTAOutline::HoverStencil);
	TestTrue(TEXT("level reads hover"), FTAOutline::GetLevel(C) == ETAOutlineLevel::Hover);
	FTAOutline::Apply(C, ETAOutlineLevel::Selected);
	TestTrue(TEXT("selected: stencil 2"), C->bRenderCustomDepth && C->CustomDepthStencilValue == FTAOutline::SelectedStencil);
	TestTrue(TEXT("level reads selected"), FTAOutline::GetLevel(C) == ETAOutlineLevel::Selected);
	FTAOutline::Apply(C, ETAOutlineLevel::None);
	TestTrue(TEXT("deselect: custom depth off, stencil 0"), !C->bRenderCustomDepth && C->CustomDepthStencilValue == 0);
	TestTrue(TEXT("level reads none"), FTAOutline::GetLevel(C) == ETAOutlineLevel::None);
	FTAOutline::Apply(nullptr, ETAOutlineLevel::Selected); // must not crash
	UStaticMeshComponent* D = NewObject<UStaticMeshComponent>(GetTransientPackage());
	FTAOutline::ApplyAll({ C, D, nullptr }, ETAOutlineLevel::Selected);
	TestTrue(TEXT("apply all reaches every component"), FTAOutline::GetLevel(C) == ETAOutlineLevel::Selected && FTAOutline::GetLevel(D) == ETAOutlineLevel::Selected);
	TestEqual(TEXT("stencil for none is 0"), FTAOutline::StencilFor(ETAOutlineLevel::None), 0);

	// A floor: selection wins over hover, un-hovering a selected floor keeps the strong outline, clearing both removes it.
	UTAFloorComponent* F = NewObject<UTAFloorComponent>(GetTransientPackage());
	F->SetHoveredHighlight(true);
	TestTrue(TEXT("floor hover outline"), FTAOutline::GetLevel(F) == ETAOutlineLevel::Hover);
	F->SetSelectedHighlight(true);
	TestTrue(TEXT("floor selected outline wins"), FTAOutline::GetLevel(F) == ETAOutlineLevel::Selected);
	F->SetHoveredHighlight(false);
	TestTrue(TEXT("unhover keeps the selection outline"), FTAOutline::GetLevel(F) == ETAOutlineLevel::Selected);
	F->SetSelectedHighlight(false);
	TestTrue(TEXT("deselect clears it"), FTAOutline::GetLevel(F) == ETAOutlineLevel::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTALineWidthTest, "TwinArchitect.Draw.VisibleLineWidth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTALineWidthTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("a normal road stays as drawn near the camera"), FTAComponentMeshBuilder::VisibleWidthM(8.f, 50.f), 8.f);
	TestEqual(TEXT("a hair-thin line is lifted to the minimum"), FTAComponentMeshBuilder::VisibleWidthM(0.1f, 0.f), FTAComponentMeshBuilder::MinLineVisibleWidthM);
	TestEqual(TEXT("far away the line widens with the distance"), FTAComponentMeshBuilder::VisibleWidthM(8.f, 10000.f), 10000.f * FTAComponentMeshBuilder::LinePixelsAtDistance, 0.001f);
	TestTrue(TEXT("never narrower than drawn"), FTAComponentMeshBuilder::VisibleWidthM(8.f, 100000.f) >= 8.f);
	TestEqual(TEXT("a bad width uses the minimum"), FTAComponentMeshBuilder::VisibleWidthM(NAN, 0.f), FTAComponentMeshBuilder::MinLineVisibleWidthM);
	TestEqual(TEXT("a bad distance is ignored"), FTAComponentMeshBuilder::VisibleWidthM(8.f, NAN), 8.f);
	TestTrue(TEXT("lines ride above the terrain tiles"), FTAComponentMeshBuilder::LineLiftM > FTAComponentMeshBuilder::TerrainLiftM);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGlassThemeTest, "TwinArchitect.Theme.GlassContrast",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAGlassThemeTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("white on black is 21:1"), FTAGlassTheme::ContrastRatio(FLinearColor::White, FLinearColor::Black), 21.0, 0.01);
	TestEqual(TEXT("same colour is 1:1"), FTAGlassTheme::ContrastRatio(FLinearColor::Gray, FLinearColor::Gray), 1.0, 0.001);
	// Every text colour is readable on every glass fill, over a bright map and a dark map.
	struct FCase { const TCHAR* Name; FLinearColor Text; };
	const FCase Texts[] = { { TEXT("primary"), FTAGlassTheme::TextPrimary() }, { TEXT("muted"), FTAGlassTheme::TextMuted() } };
	const FLinearColor Fills[] = { FTAGlassTheme::Glass(), FTAGlassTheme::GlassSolid() };
	for (const FCase& T : Texts)
	{
		for (const FLinearColor& Fill : Fills)
		{
			const bool bSolid = Fill.A > 0.95f;
			// Primary text must read over any map; muted text over any map behind the solid glass and over a dark or mid map behind the translucent glass.
			const bool bPrimary = T.Text.Equals(FTAGlassTheme::TextPrimary());
			const TArray<float> Maps = (bSolid || bPrimary) ? TArray<float>({ 0.f, 0.5f, 1.f }) : TArray<float>({ 0.f, 0.25f, 0.5f });
			for (const float Map : Maps)
			{
				const double R = FTAGlassTheme::TextContrastOnPanel(T.Text, Fill, Map);
				TestTrue(*FString::Printf(TEXT("%s text on %s glass over a map of %.2f has contrast %.1f (needs 4.5)"), T.Name, bSolid ? TEXT("solid") : TEXT("translucent"), Map, R), R >= FTAGlassTheme::MinTextContrast);
			}
		}
	}
	// Status colours on the solid glass.
	for (const FLinearColor& C : { FTAGlassTheme::Success(), FTAGlassTheme::Warn(), FTAGlassTheme::Danger() })
	{
		TestTrue(TEXT("status colour readable on solid glass"), FTAGlassTheme::TextContrastOnPanel(C, FTAGlassTheme::GlassSolid(), 1.f) >= FTAGlassTheme::MinTextContrast);
	}
	TestTrue(TEXT("white text on the accent button is readable"), FTAGlassTheme::ContrastRatio(FLinearColor::White, FTAGlassTheme::Accent()) >= 3.0);
	TestTrue(TEXT("glass is translucent so the map shows through"), FTAGlassTheme::Glass().A < 0.9f && FTAGlassTheme::Glass().A > 0.4f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAShortcutsTest, "TwinArchitect.UX.ShortcutsAndHints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAShortcutsTest::RunTest(const FString& Parameters)
{
	TSet<FString> Keys;
	for (const FTAShortcut& S : FTAShortcuts::All())
	{
		Keys.Add(S.Keys);
		TestFalse(TEXT("every shortcut has an action text"), S.Action.IsEmpty());
		TestFalse(TEXT("and a group"), S.Group.IsEmpty());
	}
	for (const TCHAR* Needed : { TEXT("F1"), TEXT("Esc"), TEXT("Ctrl + Z / Ctrl + Y"), TEXT("Delete"), TEXT("Page Up / Page Down"), TEXT("F6"), TEXT("F7"), TEXT("F8"), TEXT("F9") })
	{
		TestTrue(*FString::Printf(TEXT("the list contains %s"), Needed), Keys.Contains(Needed));
	}
	TestTrue(TEXT("several groups"), FTAShortcuts::Groups().Num() >= 4);

	FTAHintState S;
	TestTrue(TEXT("idle hint mentions the map and F1"), FTAShortcuts::HintFor(S).Contains(TEXT("map")) && FTAShortcuts::HintFor(S).Contains(TEXT("F1")));
	S.bSimulating = true;
	TestTrue(TEXT("simulating hint points at insights"), FTAShortcuts::HintFor(S).Contains(TEXT("F7")));
	S.bInsightsOpen = true;
	TestTrue(TEXT("insights open hint"), FTAShortcuts::HintFor(S).Contains(TEXT("drawer")));
	S.bComponentSelected = true;
	TestTrue(TEXT("selection hint mentions delete and undo"), FTAShortcuts::HintFor(S).Contains(TEXT("Delete")) && FTAShortcuts::HintFor(S).Contains(TEXT("Ctrl+Z")));
	S.bFloorSelected = true;
	TestTrue(TEXT("floor hint mentions Page Up"), FTAShortcuts::HintFor(S).Contains(TEXT("Page Up")));
	S.bPlacingBuilding = true;
	TestTrue(TEXT("placing hint says what to click"), FTAShortcuts::HintFor(S).Contains(TEXT("place the building")));
	S.bDrawing = true;
	TestTrue(TEXT("drawing hint wins and names Enter and Esc"), FTAShortcuts::HintFor(S).Contains(TEXT("Enter")) && FTAShortcuts::HintFor(S).Contains(TEXT("Esc")));

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTAShortcutsOverlay* Overlay = World ? CreateWidget<UTAShortcutsOverlay>(World, UTAShortcutsOverlay::StaticClass()) : nullptr;
	if (!TestNotNull(TEXT("overlay"), Overlay)) { return false; }
	Overlay->TakeWidget();
	TestEqual(TEXT("one row per shortcut"), Overlay->GetRowCount(), FTAShortcuts::All().Num());
	TestFalse(TEXT("hidden at first"), Overlay->IsShowing());
	Overlay->Toggle();
	TestTrue(TEXT("F1 shows it"), Overlay->IsShowing());
	Overlay->Hide();
	TestFalse(TEXT("Esc hides it"), Overlay->IsShowing());
	return true;
}
