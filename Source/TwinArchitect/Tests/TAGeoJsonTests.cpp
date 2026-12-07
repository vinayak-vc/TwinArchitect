#include "Misc/AutomationTest.h"
#include "Geo/TAGeoJsonLoader.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAGeoJsonTest,
	"TwinArchitect.Geo.GeoJson",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAGeoJsonTest::RunTest(const FString& Parameters)
{
	const FString Sample = TEXT("{\"type\":\"FeatureCollection\",\"features\":[{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[51.5216,25.3060]}},{\"type\":\"Feature\",\"geometry\":{\"type\":\"LineString\",\"coordinates\":[[51.5200,25.3050],[51.5230,25.3075]]}},{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[999.0,25.0]}}]}");
	TArray<FTAGeoJsonFeature> Features;
	FString Err;
	TestTrue(TEXT("ParseGeoJson succeeded"), UTAGeoJsonLoader::ParseGeoJson(Sample, Features, Err));
	TestEqual(TEXT("2 valid features (invalid skipped)"), Features.Num(), 2);
	TestEqual(TEXT("First is Point"), Features[0].GeometryType, FString(TEXT("Point")));
	TestEqual(TEXT("Second is LineString"), Features[1].GeometryType, FString(TEXT("LineString")));
	return true;
}
