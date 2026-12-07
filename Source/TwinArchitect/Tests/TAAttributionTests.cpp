#include "Misc/AutomationTest.h"
#include "Geo/TAAttributionService.h"
#include "UI/TAAttributionFooterWidget.h"
#include "UI/TASplashWidget.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAAttributionDynamicTest,
	"TwinArchitect.Geo.AttributionDynamic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAAttributionDynamicTest::RunTest(const FString& Parameters)
{
	FTALayerState Layers;
	Layers.bBuildings3D = false;
	const FString BaseText = UTAAttributionService::BuildAttributionText(Layers);
	TestTrue(TEXT("Base contains Vantor"), BaseText.Contains(TEXT("Vantor")));
	TestFalse(TEXT("Base omits OSM buildings"), BaseText.Contains(TEXT("OpenStreetMap")));

	Layers.bBuildings3D = true;
	const FString WithBuildings = UTAAttributionService::BuildAttributionText(Layers);
	TestTrue(TEXT("WithBuildings contains OSM"), WithBuildings.Contains(TEXT("OpenStreetMap")));
	// The owner rebranded the footer text (2026-12-07): "Powered by ViitorX".
	TestEqual(TEXT("Powered by text"), UTAAttributionService::GetPoweredByEsriText(), FString(TEXT("Powered by ViitorX")));

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (TestNotNull(TEXT("World created"), World))
	{
		UTAAttributionFooterWidget* Footer = CreateWidget<UTAAttributionFooterWidget>(World, UTAAttributionFooterWidget::StaticClass());
		TestNotNull(TEXT("Footer created"), Footer);
		if (Footer)
		{
			Footer->TakeWidget();
			Footer->RefreshAttribution(Layers);
			TestTrue(TEXT("Footer has OSM"), Footer->GetDisplayedSourcesText().Contains(TEXT("OpenStreetMap")));
		}

		UTASplashWidget* Splash = CreateWidget<UTASplashWidget>(World, UTASplashWidget::StaticClass());
		TestNotNull(TEXT("Splash created"), Splash);
		if (Splash) { Splash->TakeWidget(); }
	}
	return true;
}
