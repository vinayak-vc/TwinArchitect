#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
#include "Components/Image.h"
#include "UI/TAComponentListView.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "UI/TAAccordionWidget.h"
#include "UI/TAHudWidget.h"
#include "UI/TAPanelAiBuilder.h"
#include "UI/TAPanelComponents.h"
#include "UI/TAPanelModels.h"
#include "UI/TASettingsDialogWidget.h"
#include "UI/TASplashWidget.h"
#include "UI/TAUITheme.h"

// BT-4: splash timing - visible for at least 1.5 s, fades over 0.4 s, a click only requests the fade,
// and a first-frame hitch can't skip it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTASplashTimingTest,
	"TwinArchitect.UI.SplashTiming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTASplashTimingTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("not fading -> opaque"), UTASplashWidget::ComputeOpacity(5.f, -1.f), 1.f);
	TestEqual(TEXT("fade midpoint"), UTASplashWidget::ComputeOpacity(1.7f, 1.5f), 0.5f, 1e-4f);
	TestEqual(TEXT("fade done"), UTASplashWidget::ComputeOpacity(2.0f, 1.5f), 0.f);

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTASplashWidget* Splash = CreateWidget<UTASplashWidget>(World, UTASplashWidget::StaticClass());
	if (!TestNotNull(TEXT("splash"), Splash)) { return false; }
	TSharedRef<SWidget> Keep = Splash->TakeWidget();

	// A 5 s first-frame hitch is clamped: the splash is still fully visible afterwards.
	Splash->SetMapReady();
	Splash->RequestFade();
	TestEqual(TEXT("hitch frame keeps the splash opaque"), Splash->Step(5.f), 1.f);
	TestFalse(TEXT("no fade before 1.5 s even with map ready + click"), Splash->IsFading());

	while (Splash->GetElapsed() < UTASplashWidget::MinShowSeconds - 0.06f)
	{
		Splash->Step(0.05f);
	}
	TestFalse(TEXT("still not fading just before 1.5 s"), Splash->IsFading());
	Splash->Step(0.1f);
	TestTrue(TEXT("fade starts once 1.5 s have passed"), Splash->IsFading());
	TestTrue(TEXT("fade started at ~1.5 s"), Splash->GetElapsed() >= UTASplashWidget::MinShowSeconds && Splash->GetElapsed() < 1.65f);

	// Steps stay <= MaxStepSeconds (0.1 s) so the clamp doesn't slow the timeline down.
	Splash->Step(0.1f);
	Splash->Step(0.1f);
	TestTrue(TEXT("half-way through the 0.4 s fade"), Splash->GetRenderOpacity() > 0.3f && Splash->GetRenderOpacity() < 0.7f);
	Splash->Step(0.1f);
	Splash->Step(0.05f);
	TestFalse(TEXT("not finished after 0.35 s of fade"), Splash->IsFinished());
	Splash->Step(0.1f);
	TestTrue(TEXT("finished after 0.45 s of fade"), Splash->IsFinished());
	return true;
}

// BT-4 + BT-63: 340 px scrolling accordion, 32x32 nav buttons with 20 px icons, no empty section body,
// 2-column tile grids, Components ListView entry class, theme text styles.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAHudPolishTest,
	"TwinArchitect.UI.HudPolish",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAHudPolishTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTAHudWidget* Hud = CreateWidget<UTAHudWidget>(World, UTAHudWidget::StaticClass());
	if (!TestNotNull(TEXT("hud"), Hud)) { return false; }
	TSharedRef<SWidget> Keep = Hud->TakeWidget();

	// --- Left panel ---
	UTAAccordionWidget* Acc = Hud->GetAccordion();
	if (!TestNotNull(TEXT("accordion"), Acc)) { return false; }
	TestEqual(TEXT("panel width is 340"), Acc->GetPanelWidth(), 340.f);
	TestNotNull(TEXT("accordion content scrolls"), Acc->GetScrollContainer());

	const ETAAccordionSection Sections[] = {
		ETAAccordionSection::ProjectLocation, ETAAccordionSection::AiBuilder, ETAAccordionSection::Components,
		ETAAccordionSection::FacadeMaterial, ETAAccordionSection::TimeOfDay, ETAAccordionSection::Weather,
		ETAAccordionSection::My3DModels, ETAAccordionSection::Layers };
	for (const ETAAccordionSection S : Sections)
	{
		UVerticalBox* Body = Acc->GetSectionBody(S);
		TestTrue(*FString::Printf(TEXT("section %d body is never empty"), static_cast<int32>(S)), Body && Body->GetChildrenCount() > 0);
	}
	// BT-52: the section now holds the real My 3D models panel (import button + list); with an empty library it
	// shows the empty-state line and the header badge reads "(0)".
	UTAPanelModels* ModelsPanel = Hud->GetPanelModels();
	if (TestNotNull(TEXT("My 3D models panel is mounted"), ModelsPanel))
	{
		TestTrue(TEXT("panel sits in the My 3D models body"),
			Acc->GetSectionBody(ETAAccordionSection::My3DModels) && ModelsPanel->GetParent() == Acc->GetSectionBody(ETAAccordionSection::My3DModels));
		TestTrue(TEXT("empty-state line is shown"), ModelsPanel->IsEmptyStateVisible());
		TestTrue(TEXT("empty-state text"), UTAPanelModels::GetEmptyText().StartsWith(TEXT("No 3D models yet")));
		TestNotNull(TEXT("Import model button"), ModelsPanel->GetImportButton());
	}
	TestEqual(TEXT("header badge with no models"), Acc->GetHeaderTitle(ETAAccordionSection::My3DModels), FString(TEXT("My 3D models (0)")));
	TestEqual(TEXT("FillEmptySections is idempotent"), Acc->FillEmptySections(), 0);

	// --- Nav column ---
	const TArray<TObjectPtr<UButton>>& Nav = Hud->GetNavButtons();
	TestEqual(TEXT("exactly 5 nav buttons"), Nav.Num(), 5);
	for (int32 i = 0; i < Nav.Num(); ++i)
	{
		USizeBox* Box = Nav[i] ? Cast<USizeBox>(Nav[i]->GetParent()) : nullptr;
		if (TestNotNull(*FString::Printf(TEXT("nav %d sits in a SizeBox"), i), Box))
		{
			TestEqual(TEXT("nav button 32 wide"), Box->GetWidthOverride(), UTAUITheme::NavButtonSize);
			TestEqual(TEXT("nav button 32 tall"), Box->GetHeightOverride(), UTAUITheme::NavButtonSize);
		}
		// BT-123: the icon textures rendered as dots; each button now shows its key: + - N W C.
		static const TCHAR* Keys[5] = { TEXT("+"), TEXT("\u2212"), TEXT("N"), TEXT("W"), TEXT("C") };
		UTextBlock* Label = Nav[i] ? Cast<UTextBlock>(Nav[i]->GetChildAt(0)) : nullptr;
		if (TestNotNull(*FString::Printf(TEXT("nav %d has a text label"), i), Label))
		{
			TestEqual(*FString::Printf(TEXT("nav %d shows its key"), i), Label->GetText().ToString(), FString(Keys[i]));
			TestTrue(*FString::Printf(TEXT("nav %d label is big enough to read (>= 14)"), i), Label->GetFont().Size >= 14);
		}
		TestFalse(TEXT("nav tooltip set"), Nav[i] && Nav[i]->GetToolTipText().IsEmpty());
	}

	// --- 2-column AI form grid with ellipsis labels ---
	UTAPanelAiBuilder* Ai = Hud->GetPanelAiBuilder();
	if (TestNotNull(TEXT("AI builder panel"), Ai) && Ai->WidgetTree)
	{
		int32 Tiles = 0, MaxCol = -1;
		Ai->WidgetTree->ForEachWidget([&](UWidget* W)
		{
			if (const UUniformGridSlot* GS = Cast<UUniformGridSlot>(W->Slot))
			{
				if (W->GetName().StartsWith(TEXT("FormTile_")))
				{
					++Tiles;
					MaxCol = FMath::Max(MaxCol, GS->GetColumn());
				}
			}
		});
		TestEqual(TEXT("12 form tiles"), Tiles, 12);
		TestEqual(TEXT("form grid has 2 columns"), MaxCol + 1, UTAUITheme::TileGridColumns);

		int32 TooBig = 0, Styled = 0;
		Ai->WidgetTree->ForEachWidget([&](UWidget* W)
		{
			if (const UTextBlock* TB = Cast<UTextBlock>(W))
			{
				++Styled;
				if (TB->GetFont().Size > UTAUITheme::TextSizeTitle) { ++TooBig; }
			}
		});
		TestTrue(TEXT("AI panel has text"), Styled > 0);
		TestEqual(TEXT("no AI panel text larger than Title (16)"), TooBig, 0);
	}

	// --- Components ListView entry class ---
	UTAPanelComponents* Comp = Hud->GetPanelComponents();
	if (TestNotNull(TEXT("components panel"), Comp))
	{
		UTAComponentListView* List = Comp->GetListView();
		if (TestNotNull(TEXT("placed list view"), List))
		{
			TestNotNull(TEXT("ListView has an EntryWidgetClass"), List->GetEntryWidgetClass().Get());
		}
	}
	return true;
}

// BT-63 / BT-58: Settings dialog is a fixed 560x640 card and every field has a visible label (incl. "MailSocket project").
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTASettingsLabelsTest,
	"TwinArchitect.UI.SettingsLabels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTASettingsLabelsTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTASettingsDialogWidget* Dialog = CreateWidget<UTASettingsDialogWidget>(World, UTASettingsDialogWidget::StaticClass());
	if (!TestNotNull(TEXT("dialog"), Dialog)) { return false; }
	TSharedRef<SWidget> Keep = Dialog->TakeWidget();

	TestEqual(TEXT("card is 560x640"), Dialog->GetCardSize(), FVector2D(560.f, 640.f));

	int32 Fields = 0, Labelled = 0;
	bool bProjectLabel = false;
	Dialog->WidgetTree->ForEachWidget([&](UWidget* W)
	{
		if (!W->IsA<UEditableTextBox>() && !W->IsA<UComboBoxString>())
		{
			return;
		}
		++Fields;
		const UTextBlock* Label = Dialog->GetFieldLabel(W);
		if (Label && !Label->GetText().IsEmpty() && Label->GetVisibility() != ESlateVisibility::Collapsed && Label->GetVisibility() != ESlateVisibility::Hidden)
		{
			++Labelled;
			bProjectLabel |= Label->GetText().ToString() == TEXT("MailSocket app name");
		}
	});
	// AI provider, Claude (key, model, effort), OpenAI (key, model), MailSocket (WebSocket URL, app name, app token), ArcGIS key,
	// graphics preset, and the 3D city layer (dropdown, URL, key).
	TestEqual(TEXT("16 settings fields (BT-141 added Appearance, the building highlight shape dropdown the 16th)"), Fields, 16);
	TestEqual(TEXT("every field has a visible label"), Labelled, Fields);
	TestTrue(TEXT("'MailSocket app name' label present"), bProjectLabel);

	int32 TooBig = 0;
	Dialog->WidgetTree->ForEachWidget([&](UWidget* W)
	{
		if (const UTextBlock* TB = Cast<UTextBlock>(W))
		{
			if (TB->GetFont().Size > UTAUITheme::TextSizeTitle) { ++TooBig; }
		}
	});
	TestEqual(TEXT("no dialog text larger than Title"), TooBig, 0);
	return true;
}
