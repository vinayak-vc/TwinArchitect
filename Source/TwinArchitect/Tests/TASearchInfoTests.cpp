#include "Misc/AutomationTest.h"
#include "Core/TATime.h"
#include "Editor.h"
#include "Geo/TAGeocoder.h"
#include "Tests/AutomationEditorCommon.h"
#include "Twin/TABuildingInfo.h"
#include "UI/TABuildingInfoWidget.h"
#include "UI/TAPanelLocation.h"

#define TA_SI_TEST(ClassName, Path) \
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(ClassName, Path, EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

// IST clock, place-name search and the building info card.

TA_SI_TEST(FTAIstTimeTest, "TwinArchitect.Time.Ist")
bool FTAIstTimeTest::RunTest(const FString& Parameters)
{
	const FDateTime Utc(2026, 12, 7, 19, 0, 0);
	TestEqual(TEXT("UTC 19:00 is IST 00:30 the next day"), TATime::ToIst(Utc), FDateTime(2026, 12, 8, 0, 30, 0));
	TestEqual(TEXT("formatted"), TATime::FormatIstLabel(Utc), FString(TEXT("08 Dec 2026, 00:30")));
	TestEqual(TEXT("clock text"), TATime::FormatIstClock(FDateTime(2026, 12, 7, 6, 15, 0)), FString(TEXT("IST 11:45")));
	return true;
}

TA_SI_TEST(FTAGeocoderTest, "TwinArchitect.Search.Geocoder")
bool FTAGeocoderTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("control characters and spaces are cleaned"), FTAGeocoder::CleanQuery(TEXT("  West\tBay\nDoha  ")), FString(TEXT("West Bay Doha")));
	TestEqual(TEXT("empty stays empty"), FTAGeocoder::CleanQuery(TEXT(" \n ")), FString());
	TestEqual(TEXT("a long query is capped"), FTAGeocoder::CleanQuery(FString::ChrN(500, TEXT('a'))).Len(), FTAGeocoder::MaxQueryLength);
	TestTrue(TEXT("no key, no request"), FTAGeocoder::BuildUrl(TEXT("Doha"), TEXT("")).IsEmpty());
	TestTrue(TEXT("no query, no request"), FTAGeocoder::BuildUrl(TEXT("  "), TEXT("k")).IsEmpty());
	const FString Url = FTAGeocoder::BuildUrl(TEXT("West Bay & Doha"), TEXT("abc123"));
	TestTrue(TEXT("the geocoder host"), Url.StartsWith(TEXT("https://geocode-api.arcgis.com/")));
	TestTrue(TEXT("the query is percent-encoded"), Url.Contains(TEXT("SingleLine=West%20Bay%20%26%20Doha")) && !Url.Contains(TEXT("& Doha")));

	const FString Good = TEXT("{\"candidates\":[{\"address\":\"West Bay, Doha, Qatar\",\"location\":{\"x\":51.52,\"y\":25.32},\"score\":99.1},"
		"{\"address\":\"Nowhere\",\"location\":{\"x\":999,\"y\":25.0},\"score\":50},{\"address\":\"No location\"},"
		"{\"location\":{\"x\":51.4,\"y\":25.3},\"score\":10}]}");
	TArray<FTAGeocodeCandidate> C;
	FString Error;
	TestTrue(TEXT("a good reply parses"), FTAGeocoder::ParseReply(Good, C, Error));
	TestEqual(TEXT("bad coordinates and entries without a location are dropped"), C.Num(), 2);
	if (C.Num() == 2)
	{
		TestEqual(TEXT("name"), C[0].Name, FString(TEXT("West Bay, Doha, Qatar")));
		TestEqual(TEXT("lat is y"), C[0].Lat, 25.32, 1e-9);
		TestEqual(TEXT("lon is x"), C[0].Lon, 51.52, 1e-9);
		TestTrue(TEXT("a candidate without a name shows its coordinates"), C[1].Name.Contains(TEXT("25.3000")));
	}
	TestTrue(TEXT("an empty list is no match, not an error"), FTAGeocoder::ParseReply(TEXT("{\"candidates\":[]}"), C, Error) && C.Num() == 0 && Error.IsEmpty());
	TestFalse(TEXT("a service error is an error"), FTAGeocoder::ParseReply(TEXT("{\"error\":{\"code\":498,\"message\":\"Invalid token\"}}"), C, Error));
	TestTrue(TEXT("and says what to do"), Error.Contains(TEXT("Geocoding")));
	TestFalse(TEXT("garbage is an error"), FTAGeocoder::ParseReply(TEXT("<html>"), C, Error));
	return true;
}

TA_SI_TEST(FTABuildingInfoTest, "TwinArchitect.Search.BuildingInfo")
bool FTABuildingInfoTest::RunTest(const FString& Parameters)
{
	FTATwinDataset Data;
	FTATwinBuilding A;
	A.Id = TEXT("a"); A.Name = TEXT("Al Baker Tower"); A.Use = TEXT("office"); A.Levels = 30; A.HeightM = 120.f; A.FootprintAreaM2 = 1500.0;
	A.Footprint = { { 25.3000, 51.5000, 0.0 }, { 25.3000, 51.5010, 0.0 }, { 25.3010, 51.5010, 0.0 }, { 25.3010, 51.5000, 0.0 } };
	A.Centroid = { 25.3005, 51.5005, 0.0 };
	FTATwinBuilding B;
	B.Id = TEXT("b"); B.Name = TEXT(""); B.HeightM = 20.f; B.bHeightEstimated = true;
	B.Footprint = { { 25.3100, 51.5100, 0.0 }, { 25.3100, 51.5110, 0.0 }, { 25.3110, 51.5110, 0.0 } };
	B.Centroid = { 25.3105, 51.5107, 0.0 };
	Data.Buildings = { A, B };

	FTABuildingInfo::FInfo Info;
	TestTrue(TEXT("a click inside a footprint finds it"), FTABuildingInfo::Find(Data, { 25.3005, 51.5005, 0.0 }, 40.0, Info) && Info.Name == TEXT("Al Baker Tower") && Info.DistanceM == 0.0);
	TestTrue(TEXT("a click just outside is the nearest within range"), FTABuildingInfo::Find(Data, { 25.3012, 51.5005, 0.0 }, 150.0, Info) && Info.Name == TEXT("Al Baker Tower") && Info.DistanceM > 0.0);
	TestFalse(TEXT("far from everything finds nothing"), FTABuildingInfo::Find(Data, { 25.4000, 51.6000, 0.0 }, 40.0, Info));

	FTABuildingInfo::Find(Data, { 25.3005, 51.5005, 0.0 }, 40.0, Info);
	const TArray<TPair<FString, FString>> Rows = FTABuildingInfo::BuildRows(Info, true);
	FString Joined;
	for (const TPair<FString, FString>& R : Rows) { Joined += R.Key + TEXT("=") + R.Value + TEXT(";"); }
	TestTrue(TEXT("a dataset building lists its facts"), Joined.Contains(TEXT("Floors=30")) && Joined.Contains(TEXT("Height=120 m;")) && Joined.Contains(TEXT("Use=office")) && Joined.Contains(TEXT("OpenStreetMap")));
	FTABuildingInfo::Find(Data, { 25.3105, 51.5107, 0.0 }, 40.0, Info);
	TestEqual(TEXT("an unnamed building is just a building"), FTABuildingInfo::Title(Info, FString(), true), FString(TEXT("Building")));
	TestTrue(TEXT("an estimated height says so"), FTABuildingInfo::BuildRows(Info, false)[0].Value.Contains(TEXT("estimated")));
	FTABuildingInfo::FInfo Outside;
	Outside.Where = { 10.0, 20.0, 0.0 };
	TestEqual(TEXT("outside the data the label name is the title"), FTABuildingInfo::Title(Outside, TEXT("Some Tower"), false), FString(TEXT("Some Tower")));
	TestEqual(TEXT("no name at all"), FTABuildingInfo::Title(Outside, FString(), false), FString(TEXT("Map location")));
	TestTrue(TEXT("outside the data the card says only the name is known"), FTABuildingInfo::BuildRows(Outside, true).Last().Value.Contains(TEXT("Only the name")));
	return true;
}

TA_SI_TEST(FTASearchPanelTest, "TwinArchitect.Search.LocationPanel")
bool FTASearchPanelTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTAPanelLocation* Panel = CreateWidget<UTAPanelLocation>(World, UTAPanelLocation::StaticClass());
	if (!TestNotNull(TEXT("panel"), Panel)) { return false; }
	Panel->TakeWidget();
	TArray<FTAGeocodeCandidate> Found;
	for (int32 I = 0; I < 8; ++I) { FTAGeocodeCandidate C; C.Name = FString::Printf(TEXT("Place %d"), I); C.Lat = 25.0 + I * 0.01; C.Lon = 51.0; Found.Add(C); }
	Panel->ShowSearchResults(Found, FString());
	TestEqual(TEXT("at most five results are shown"), Panel->GetSearchResultCount(), FTAGeocoder::MaxResults);
	TestTrue(TEXT("the status counts them"), Panel->GetSearchStatus().Contains(TEXT("5 found")));
	Panel->ShowSearchResults({}, FString());
	TestTrue(TEXT("no match says so"), Panel->GetSearchStatus().Contains(TEXT("No place found")));
	Panel->ShowSearchResults({}, TEXT("The search service could not be reached."));
	TestTrue(TEXT("an error is shown"), Panel->GetSearchStatus().Contains(TEXT("could not be reached")));
	TestFalse(TEXT("choosing with nothing listed does nothing"), Panel->ChooseSearchResult(0));

	UTABuildingInfoWidget* Card = CreateWidget<UTABuildingInfoWidget>(World, UTABuildingInfoWidget::StaticClass());
	if (TestNotNull(TEXT("card"), Card))
	{
		Card->ShowInfo(TEXT("Al Baker Tower"), { { TEXT("Floors"), TEXT("30") }, { TEXT("Height"), TEXT("120 m") } });
		TestTrue(TEXT("the card shows"), Card->IsShowing() && Card->GetRowCount() == 2 && Card->GetTitle() == TEXT("Al Baker Tower"));
		Card->HideInfo();
		TestFalse(TEXT("and hides"), Card->IsShowing());
	}
	return true;
}
