#include "Misc/AutomationTest.h"
#include "Components/ComboBoxString.h"
#include "Components/Button.h"
#include "Blueprint/WidgetTree.h"
#include "Engine/World.h"
#include "Misc/ConfigCacheIni.h"
#include "Tests/AutomationEditorCommon.h"
#include "UI/TAGuideBar.h"
#include "UI/TASettingsDialogWidget.h"
#include "UI/TAShortcuts.h"
#include "UI/TAUITheme.h"

// BT-141: Settings: "Show the tour again" and the Appearance (theme) choice.

namespace TAAppearanceTestsPrivate
{
	/** The theme and tour flags live in the user's ini: tests remember them and put them back. */
	struct FUserSettingsGuard
	{
		FString Theme;
		bool bHadTheme = false;
		bool bTourDone = FTATourState::IsDone();
		bool bWasGlass = UTAUITheme::IsGlassMode();
		FUserSettingsGuard()
		{
			bHadTheme = GConfig && GConfig->GetString(TEXT("TwinArchitect"), TEXT("Theme"), Theme, GGameUserSettingsIni);
		}
		~FUserSettingsGuard()
		{
			if (GConfig)
			{
				if (bHadTheme) { GConfig->SetString(TEXT("TwinArchitect"), TEXT("Theme"), *Theme, GGameUserSettingsIni); }
				else { GConfig->RemoveKey(TEXT("TwinArchitect"), TEXT("Theme"), GGameUserSettingsIni); }
				GConfig->Flush(false, GGameUserSettingsIni);
			}
			FTATourState::SetDone(bTourDone);
			UTAUITheme::ApplyThemeMode(bWasGlass);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAThemeSaveTest, "TwinArchitect.Appearance.ThemeSave", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAThemeSaveTest::RunTest(const FString& Parameters)
{
	TAAppearanceTestsPrivate::FUserSettingsGuard Guard;
	TestTrue(TEXT("the Glass option means glass"), UTAUITheme::IsGlassOption(UTAUITheme::ThemeOptionGlass()));
	TestFalse(TEXT("the Light option means light"), UTAUITheme::IsGlassOption(UTAUITheme::ThemeOptionLight()));
	TestFalse(TEXT("light is recognised in any case"), UTAUITheme::IsGlassOption(TEXT("LIGHT")));
	TestTrue(TEXT("anything unknown falls back to glass (the default)"), UTAUITheme::IsGlassOption(TEXT("")) && UTAUITheme::IsGlassOption(TEXT("neon")));

	UTAUITheme::SaveThemeMode(false);
	TestFalse(TEXT("saved light is applied"), UTAUITheme::IsGlassMode());
	UTAUITheme::ApplyThemeMode(true); // a different mode in memory...
	UTAUITheme::LoadSavedThemeMode(); // ...then the saved one comes back
	TestFalse(TEXT("and it is what loads next time"), UTAUITheme::IsGlassMode());
	UTAUITheme::SaveThemeMode(true);
	UTAUITheme::ApplyThemeMode(false);
	UTAUITheme::LoadSavedThemeMode();
	TestTrue(TEXT("saved glass loads as glass"), UTAUITheme::IsGlassMode());
	FString Stored;
	TestTrue(TEXT("the ini holds a readable value"), GConfig && GConfig->GetString(TEXT("TwinArchitect"), TEXT("Theme"), Stored, GGameUserSettingsIni) && (Stored == TEXT("glass") || Stored == TEXT("light")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAAppearanceSettingsTest, "TwinArchitect.Appearance.SettingsDialog", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAAppearanceSettingsTest::RunTest(const FString& Parameters)
{
	TAAppearanceTestsPrivate::FUserSettingsGuard Guard;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTAUITheme::ApplyThemeMode(true);
	UTASettingsDialogWidget* Dialog = CreateWidget<UTASettingsDialogWidget>(World, UTASettingsDialogWidget::StaticClass());
	if (!TestNotNull(TEXT("dialog"), Dialog)) { return false; }
	TSharedRef<SWidget> Keep = Dialog->TakeWidget();
	UComboBoxString* Combo = Dialog->GetThemeCombo();
	if (!TestNotNull(TEXT("an Appearance dropdown exists"), Combo)) { return false; }
	TestEqual(TEXT("two choices"), Combo->GetOptionCount(), 2);
	TestEqual(TEXT("Dark glass first"), Combo->GetOptionAtIndex(0), FString(UTAUITheme::ThemeOptionGlass()));
	TestEqual(TEXT("Light second"), Combo->GetOptionAtIndex(1), FString(UTAUITheme::ThemeOptionLight()));
	TestEqual(TEXT("it shows the mode in force"), Combo->GetSelectedOption(), FString(UTAUITheme::ThemeOptionGlass()));
	TestTrue(TEXT("opening the dialog did not change the mode (a code selection is not a user choice)"), UTAUITheme::IsGlassMode());
	TestNotNull(TEXT("the tour button exists"), Cast<UButton>(Dialog->WidgetTree->FindWidget(TEXT("ShowTourButton"))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAShortcutsTourButtonTest, "TwinArchitect.Appearance.ShortcutsTour", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAShortcutsTourButtonTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTAShortcutsOverlay* Overlay = CreateWidget<UTAShortcutsOverlay>(World, UTAShortcutsOverlay::StaticClass());
	if (!TestNotNull(TEXT("overlay"), Overlay)) { return false; }
	Overlay->SetContextWorld(World);
	Overlay->TakeWidget();
	TestNotNull(TEXT("the card has a Show the tour button"), Cast<UButton>(Overlay->WidgetTree->FindWidget(TEXT("ShortcutsTourButton"))));
	int32 Calls = 0;
	Overlay->PressShowTour(); // no owner yet: nothing happens
	Overlay->OnShowTour = [&Calls]() { ++Calls; };
	Overlay->PressShowTour();
	TestEqual(TEXT("the owner is told"), Calls, 1);
	TestTrue(TEXT("the shortcut rows are unchanged by the button"), Overlay->GetRowCount() > 10);
	return true;
}
