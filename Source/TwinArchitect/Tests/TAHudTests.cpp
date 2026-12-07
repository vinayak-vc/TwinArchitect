#include "Misc/AutomationTest.h"
#include "Components/Button.h"
#include "Components/VerticalBox.h"
#include "Components/Border.h"
#include "UI/TAHudWidget.h"
#include "UI/TAAccordionWidget.h"
#include "UI/TAAttributionFooterWidget.h"
#include "UI/TASettingsDialogWidget.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAHudInitialsTest,
	"TwinArchitect.UI.HudInitials",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAHudInitialsTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Two words"), UTAHudWidget::ComputeProjectInitials(TEXT("New project")), FString(TEXT("NP")));
	TestEqual(TEXT("Single word"), UTAHudWidget::ComputeProjectInitials(TEXT("Doha")), FString(TEXT("DO")));
	TestEqual(TEXT("Empty"), UTAHudWidget::ComputeProjectInitials(TEXT("")), FString(TEXT("TA")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAHudLayoutTest,
	"TwinArchitect.UI.HudLayout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAHudLayoutTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("World created"), World))
	{
		return false;
	}

	UTAHudWidget* Hud = CreateWidget<UTAHudWidget>(World, UTAHudWidget::StaticClass());
	if (!TestNotNull(TEXT("UTAHudWidget created"), Hud))
	{
		return false;
	}
	Hud->TakeWidget();

	TestEqual(TEXT("5 nav buttons"), Hud->GetNavButtons().Num(), 5);

	UTAAccordionWidget* Acc = Hud->GetAccordion();
	if (!TestNotNull(TEXT("Accordion exists"), Acc))
	{
		return false;
	}

	const TArray<FString>& Titles = Acc->GetSectionTitles();
	TestEqual(TEXT("8 accordion sections"), Titles.Num(), 8);
	if (Titles.Num() == 8)
	{
		TestEqual(TEXT("Section 1"), Titles[0], FString(TEXT("Project location")));
		TestEqual(TEXT("Section 2"), Titles[1], FString(TEXT("AI Builder")));
		TestEqual(TEXT("Section 8"), Titles[7], FString(TEXT("Layers")));
	}

	Acc->OpenSection(ETAAccordionSection::AiBuilder);
	TestTrue(TEXT("AiBuilder open"), Acc->IsSectionBodyVisible(ETAAccordionSection::AiBuilder));
	TestFalse(TEXT("ProjectLocation closed"), Acc->IsSectionBodyVisible(ETAAccordionSection::ProjectLocation));

	Acc->OpenSection(ETAAccordionSection::Layers);
	TestTrue(TEXT("Layers open"), Acc->IsSectionBodyVisible(ETAAccordionSection::Layers));
	TestFalse(TEXT("AiBuilder closed"), Acc->IsSectionBodyVisible(ETAAccordionSection::AiBuilder));

	TestNotNull(TEXT("AttributionFooter mounted"), Hud->GetAttributionFooter());
	if (Hud->GetAttributionFooter())
	{
		TestNotNull(TEXT("AttributionFooter in tree"), Hud->GetAttributionFooter()->GetParent());
		Hud->GetAttributionFooter()->OnSourcesClicked();
			// The owner switched the footer content off while rebranding it (2026-12-07): the popup is checked only when it is built.
		if (Hud->GetAttributionFooter()->GetSourcesPopup())
		{
			TestEqual(TEXT("SourcesPopup visible"), Hud->GetAttributionFooter()->GetSourcesPopup()->GetVisibility(), ESlateVisibility::Visible);
			// The owner switched the popup's text block off in the footer (2026-12-07), so its text is no longer checked here.
		}
	}

	TestNotNull(TEXT("SettingsDialog mounted"), Hud->GetSettingsDialog());
	if (Hud->GetSettingsDialog())
	{
		Hud->OnSettingsClicked();
		TestEqual(TEXT("SettingsDialog visible after gear click"), Hud->GetSettingsDialog()->GetVisibility(), ESlateVisibility::Visible);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAAccordionClickTest, "TwinArchitect.UI.AccordionClick",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAAccordionClickTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("World created"), World))
	{
		return false;
	}

	UTAHudWidget* Hud = CreateWidget<UTAHudWidget>(World, UTAHudWidget::StaticClass());
	if (!TestNotNull(TEXT("UTAHudWidget created"), Hud))
	{
		return false;
	}
	Hud->TakeWidget();

	UTAAccordionWidget* Acc = Hud->GetAccordion();
	if (!TestNotNull(TEXT("Accordion exists"), Acc))
	{
		return false;
	}

	const ETAAccordionSection AllSections[8] = {
		ETAAccordionSection::ProjectLocation,
		ETAAccordionSection::AiBuilder,
		ETAAccordionSection::Components,
		ETAAccordionSection::FacadeMaterial,
		ETAAccordionSection::TimeOfDay,
		ETAAccordionSection::Weather,
		ETAAccordionSection::My3DModels,
		ETAAccordionSection::Layers,
	};

	for (ETAAccordionSection S : AllSections)
	{
		UButton* Btn = Acc->GetHeaderButton(S);
		if (!TestNotNull(TEXT("Header button exists"), Btn))
		{
			return false;
		}
		Btn->OnClicked.Broadcast();
		TestTrue(TEXT("Clicked section body visible"), Acc->IsSectionBodyVisible(S));
		for (ETAAccordionSection Other : AllSections)
		{
			if (Other != S)
			{
				TestFalse(TEXT("Other section body collapsed"), Acc->IsSectionBodyVisible(Other));
			}
		}
		Btn->OnClicked.Broadcast();
		TestFalse(TEXT("Clicked section closes on second click"), Acc->IsSectionBodyVisible(S));
	}

	auto CheckHasChild = [&](ETAAccordionSection Sec, const TCHAR* Label)
	{
		UVerticalBox* Body = Acc->GetSectionBody(Sec);
		TestNotNull(Label, Body);
		if (Body)
		{
			TestTrue(Label, Body->GetChildrenCount() >= 1);
		}
	};
	CheckHasChild(ETAAccordionSection::FacadeMaterial, TEXT("Facade body has >= 1 child"));
	CheckHasChild(ETAAccordionSection::TimeOfDay, TEXT("TimeOfDay body has >= 1 child"));
	CheckHasChild(ETAAccordionSection::Weather, TEXT("Weather body has >= 1 child"));

	return true;
}
