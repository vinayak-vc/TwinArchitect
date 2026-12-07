#include "Misc/AutomationTest.h"
#include "Geo/TAMapActor.h"

// The 3D buildings scene layer must point at a live Esri service. The old OpenStreetMap_3D_Buildings_v1 service answers 404
// ("Requested Service not available"), so nothing was ever drawn: this test keeps the URL from drifting back.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTABuildingsUrlTest, "TwinArchitect.Geo.BuildingsServiceUrl", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTABuildingsUrlTest::RunTest(const FString& Parameters)
{
	const FString Url = ATAMapActor::GetBuildingsServiceUrl();
	TestTrue(TEXT("https"), Url.StartsWith(TEXT("https://")));
	TestTrue(TEXT("Esri's 3D basemap host"), Url.StartsWith(TEXT("https://basemaps3d.arcgis.com/arcgis/rest/services/")));
	TestTrue(TEXT("the live Open 3D Buildings service"), Url.EndsWith(TEXT("/Open3D_Buildings_v1/SceneServer")));
	TestFalse(TEXT("not the retired service"), Url.Contains(TEXT("OpenStreetMap_3D_Buildings")));
	TestFalse(TEXT("no key or token in the URL (it is public, and a key must never sit in a URL)"), Url.Contains(TEXT("token")) || Url.Contains(TEXT("key")) || Url.Contains(TEXT("?")));
	return true;
}

// The draw preview must stay visible from any camera height.
#include "Components/TADrawTool.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADrawPreviewSizeTest, "TwinArchitect.DrawTool.PreviewSize", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTADrawPreviewSizeTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("close up: the minimum"), UTADrawTool::ScreenScaledSize(100.0, 0.006f, 35.f, 4000.f), 35.f);
	TestTrue(TEXT("500 m up the dot is several metres, not 35 cm"), UTADrawTool::ScreenScaledSize(50000.0, 0.006f, 35.f, 4000.f) > 250.f);
	TestEqual(TEXT("from space: the maximum"), UTADrawTool::ScreenScaledSize(1.0e9, 0.006f, 35.f, 4000.f), 4000.f);
	float Prev = 0.f;
	for (double D = 0.0; D <= 2.0e6; D += 5.0e4) { const float S = UTADrawTool::ScreenScaledSize(D, 0.006f, 35.f, 4000.f); TestTrue(TEXT("farther is never smaller"), S >= Prev); Prev = S; }
	TestEqual(TEXT("NaN distance is the minimum"), UTADrawTool::ScreenScaledSize(std::numeric_limits<double>::quiet_NaN(), 0.006f, 35.f, 4000.f), 35.f);
	TestEqual(TEXT("negative distance is the minimum"), UTADrawTool::ScreenScaledSize(-5.0, 0.006f, 35.f, 4000.f), 35.f);
	TestEqual(TEXT("a max below the min cannot go under the min"), UTADrawTool::ScreenScaledSize(1.0e6, 0.006f, 35.f, 10.f), 35.f);
	return true;
}
