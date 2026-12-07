#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "Core/TAConsoleHome.h"
#include "Core/TAProjectCatalog.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UI/TAConsoleWidget.h"

// BT-91 / BT-92: console home (time, search, status chips, notifications) and the project templates.

namespace TAConsoleHomeTestsPrivate
{
	static FString TempDir()
	{
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("Temp") / (TEXT("TAConsoleHome_") + FGuid::NewGuid().ToString());
		IFileManager::Get().MakeDirectory(*Dir, true);
		return Dir;
	}

	/** Writes a small project file; layers is a list of ON layer keys; components are "name|modelId". */
	static FString WriteProject(const FString& Dir, const FString& Name, double Lat, double Lon, const TArray<FString>& LayersOn, const TArray<FString>& Comps, const FDateTime& Modified)
	{
		auto On = [&LayersOn](const TCHAR* Key) { return LayersOn.Contains(Key) ? TEXT("true") : TEXT("false"); };
		FString CompJson;
		for (const FString& C : Comps)
		{
			FString N, M;
			C.Split(TEXT("|"), &N, &M);
			CompJson += FString::Printf(TEXT("%s{\"name\":\"%s\",\"modelId\":\"%s\"}"), CompJson.IsEmpty() ? TEXT("") : TEXT(","), *N, *M);
		}
		const FString Json = FString::Printf(TEXT("{\"schemaVersion\":1,\"projectId\":\"x\",\"name\":\"%s\",\"modifiedUtc\":\"%s\",\"location\":{\"lat\":%f,\"lon\":%f,\"alt\":0},"
			"\"components\":[%s],\"layers\":{\"bSatellite\":%s,\"bBuildings3D\":%s,\"bRoadNetwork\":%s,\"bTrafficSignals\":%s,\"bStreetLights\":%s,\"bPowerGrid\":%s}}"),
			*Name, *Modified.ToString(), Lat, Lon, *CompJson, On(TEXT("bSatellite")), On(TEXT("bBuildings3D")), On(TEXT("bRoadNetwork")), On(TEXT("bTrafficSignals")), On(TEXT("bStreetLights")), On(TEXT("bPowerGrid")));
		const FString Path = Dir / (FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens) + TEXT(".tajson"));
		FFileHelper::SaveStringToFile(Json, *Path);
		return Path;
	}

	static TSharedPtr<FJsonObject> ReadJson(const FString& Path)
	{
		FString Text;
		TSharedPtr<FJsonObject> Root;
		if (FFileHelper::LoadFileToString(Text, *Path)) { FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root); }
		return Root;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAConsoleHomeTimeTest, "TwinArchitect.ConsoleHome.LocalTime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAConsoleHomeTimeTest::RunTest(const FString& Parameters)
{
	const FDateTime Noon(2026, 12, 6, 12, 13, 0);
	TestEqual(TEXT("Doha is UTC+3"), FTAConsoleHome::UtcOffsetHours(51.5216), 3);
	TestEqual(TEXT("Doha local time"), FTAConsoleHome::FormatLocalTime(51.5216, Noon), FString(TEXT("UTC+3 15:13")));
	TestEqual(TEXT("New York is UTC-5"), FTAConsoleHome::FormatLocalTime(-74.0, Noon), FString(TEXT("UTC-5 07:13")));
	TestEqual(TEXT("Greenwich"), FTAConsoleHome::FormatLocalTime(0.0, Noon), FString(TEXT("UTC+0 12:13")));
	TestEqual(TEXT("minutes are zero padded"), FTAConsoleHome::FormatLocalTime(51.5, FDateTime(2026, 12, 6, 20, 5, 0)), FString(TEXT("UTC+3 23:05")));
	TestEqual(TEXT("it wraps past midnight"), FTAConsoleHome::FormatLocalTime(51.5, FDateTime(2026, 12, 6, 22, 30, 0)), FString(TEXT("UTC+3 01:30")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAConsoleHomeSearchTest, "TwinArchitect.ConsoleHome.Search",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAConsoleHomeSearchTest::RunTest(const FString& Parameters)
{
	using namespace TAConsoleHomeTestsPrivate;
	const FString Dir = TempDir();
	const FDateTime Now = FDateTime::UtcNow();
	const FString A = WriteProject(Dir, TEXT("Doha flood resilience"), 25.32, 51.53, { TEXT("bSatellite"), TEXT("bTrafficSignals") }, { TEXT("Harbour crane|crane_01") }, Now);
	const FString B = WriteProject(Dir, TEXT("Park study"), 25.10, 51.10, { TEXT("bSatellite") }, { TEXT("Bench|bench_a") }, Now);
	FFileHelper::SaveStringToFile(TEXT("{\"name\":\"autosave hidden\"}"), *(Dir / TEXT("zz.autosave.tajson")));

	TestEqual(TEXT("an empty query finds nothing"), FTAConsoleHome::Search(Dir, TEXT("  ")).Num(), 0);
	TArray<FTASearchHit> Hits = FTAConsoleHome::Search(Dir, TEXT("flood"));
	if (TestEqual(TEXT("a project by name"), Hits.Num(), 1)) { TestTrue(TEXT("it is a Project hit on A"), Hits[0].Kind == TEXT("Project") && Hits[0].ProjectPath == A); }
	Hits = FTAConsoleHome::Search(Dir, TEXT("TRAFFIC"));
	if (TestEqual(TEXT("a layer that is on, case-insensitive"), Hits.Num(), 1)) { TestTrue(TEXT("a Layer hit on A"), Hits[0].Kind == TEXT("Layer") && Hits[0].ProjectPath == A && Hits[0].Match == TEXT("Traffic signals")); }
	TestEqual(TEXT("a layer that is off is not found"), FTAConsoleHome::Search(Dir, TEXT("power")).Num(), 0);
	Hits = FTAConsoleHome::Search(Dir, TEXT("crane"));
	if (TestEqual(TEXT("a model by id or name"), Hits.Num(), 2)) { TestTrue(TEXT("Model hits"), Hits[0].Kind == TEXT("Model") && Hits[1].Kind == TEXT("Model")); }
	Hits = FTAConsoleHome::Search(Dir, TEXT("satellite"));
	TestEqual(TEXT("a layer in two projects: two hits"), Hits.Num(), 2);
	TestEqual(TEXT("matching paths dedupe"), FTAConsoleHome::MatchingProjectPaths(Hits).Num(), 2);
	TestEqual(TEXT("an autosave is never searched"), FTAConsoleHome::Search(Dir, TEXT("autosave")).Num(), 0);
	TestEqual(TEXT("the hit cap holds"), FTAConsoleHome::Search(Dir, TEXT("satellite"), 1).Num(), 1);
	TestEqual(TEXT("no match"), FTAConsoleHome::Search(Dir, TEXT("zzzzz")).Num(), 0);
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAConsoleHomeStatusTest, "TwinArchitect.ConsoleHome.StatusChips",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAConsoleHomeStatusTest::RunTest(const FString& Parameters)
{
	using namespace TAConsoleHomeTestsPrivate;
	const FString Dir = TempDir();
	const FDateTime Now(2026, 12, 6, 12, 0, 0);
	// Inside the West Bay twin area (25.29-25.345 N, 51.49-51.55 E) and outside it.
	WriteProject(Dir, TEXT("Old"), 25.30, 51.52, { TEXT("bSatellite") }, {}, FDateTime(2026, 12, 1, 0, 0, 0));
	WriteProject(Dir, TEXT("New"), 40.0, -74.0, { TEXT("bSatellite"), TEXT("bBuildings3D"), TEXT("bRoadNetwork") }, {}, FDateTime(2026, 12, 5, 0, 0, 0));

	FTAConsoleStatus S = FTAConsoleHome::ComputeStatus(Dir, true, true, 3, Now);
	TestEqual(TEXT("two projects"), S.ProjectCount, 2);
	TestEqual(TEXT("one project is inside the twin area"), S.ActiveTwins, 1);
	TestEqual(TEXT("live layers come from the most recently edited project"), S.LiveLayers, 3);
	TestEqual(TEXT("alerts pass through"), S.Alerts, 3);
	TestEqual(TEXT("time at that project's location (New York)"), S.LocalTimeText, FString(TEXT("UTC-5 07:00")));
	TestTrue(TEXT("operational"), S.bSystemOk && S.SystemText == TEXT("Operational"));
	S = FTAConsoleHome::ComputeStatus(Dir, true, false, 0, Now);
	TestTrue(TEXT("operational but says no AI provider"), S.bSystemOk && S.SystemText.Contains(TEXT("no AI provider")));
	S = FTAConsoleHome::ComputeStatus(Dir, false, true, 0, Now);
	TestTrue(TEXT("degraded when the map is not ready"), !S.bSystemOk && S.SystemText.StartsWith(TEXT("Degraded")));
	S = FTAConsoleHome::ComputeStatus(Dir, true, true, -4, Now);
	TestEqual(TEXT("alerts never negative"), S.Alerts, 0);
	IFileManager::Get().DeleteDirectory(*Dir, false, true);

	const FString Empty = TempDir();
	S = FTAConsoleHome::ComputeStatus(Empty, true, true, 0, Now);
	TestEqual(TEXT("no projects"), S.ProjectCount, 0);
	TestEqual(TEXT("so no live layers"), S.LiveLayers, 0);
	TestEqual(TEXT("and the time falls back to Doha"), S.LocalTimeText, FString(TEXT("UTC+3 15:00")));
	IFileManager::Get().DeleteDirectory(*Empty, false, true);

	TestTrue(TEXT("the West Bay data area contains the template's location"), FTAConsoleHome::IsInsideTwinArea(25.32, 51.53));
	TestFalse(TEXT("a far place is outside"), FTAConsoleHome::IsInsideTwinArea(0.0, 0.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAConsoleHomeNotificationsTest, "TwinArchitect.ConsoleHome.Notifications",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAConsoleHomeNotificationsTest::RunTest(const FString& Parameters)
{
	FTANotifications::Clear();
	TestEqual(TEXT("none at first"), FTANotifications::GetUnreadCount(), 0);
	FTANotifications::Add(TEXT("first"), TEXT("C:/p1.tajson"));
	FTANotifications::Add(TEXT("second"));
	FTANotifications::Add(TEXT(""));
	TestEqual(TEXT("an empty text is ignored"), FTANotifications::GetLatest().Num(), 2);
	TestEqual(TEXT("newest first"), FTANotifications::GetLatest()[0].Text, FString(TEXT("second")));
	TestEqual(TEXT("two unread"), FTANotifications::GetUnreadCount(), 2);
	FTANotifications::MarkRead(1);
	TestEqual(TEXT("one read"), FTANotifications::GetUnreadCount(), 1);
	TestTrue(TEXT("the project path is kept"), FTANotifications::GetLatest()[1].ProjectPath == TEXT("C:/p1.tajson") && FTANotifications::GetLatest()[1].bRead);
	FTANotifications::MarkRead(99); // harmless
	FTANotifications::MarkAllRead();
	TestEqual(TEXT("all read"), FTANotifications::GetUnreadCount(), 0);
	for (int32 i = 0; i < 150; ++i) { FTANotifications::Add(FString::Printf(TEXT("n%d"), i)); }
	TestEqual(TEXT("the list shows the latest 20"), FTANotifications::GetLatest().Num(), FTANotifications::MaxShown);
	TestEqual(TEXT("the newest is on top"), FTANotifications::GetLatest()[0].Text, FString(TEXT("n149")));
	TestEqual(TEXT("at most 100 are kept"), FTANotifications::GetUnreadCount(), FTANotifications::MaxKept);
	FTANotifications::Clear();
	TestEqual(TEXT("cleared"), FTANotifications::GetLatest().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAProjectTemplateTest, "TwinArchitect.Template.DohaFlood",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAProjectTemplateTest::RunTest(const FString& Parameters)
{
	using namespace TAConsoleHomeTestsPrivate;
	TestTrue(TEXT("the template ships"), FTAProjectTemplates::TemplateExists(FTAProjectTemplates::FloodTemplateId()));
	FString Raw, Error;
	FFileHelper::LoadFileToString(Raw, *FTAProjectTemplates::GetTemplatePath(FTAProjectTemplates::FloodTemplateId()));
	TestTrue(TEXT("it validates"), FTAProjectTemplates::Validate(Raw, Error));

	const FString Dir = TempDir();
	const FString P1 = FTAProjectTemplates::CreateFromTemplate(Dir, FTAProjectTemplates::FloodTemplateId(), Error);
	const FString P2 = FTAProjectTemplates::CreateFromTemplate(Dir, FTAProjectTemplates::FloodTemplateId(), Error);
	if (!TestTrue(TEXT("two copies are written"), !P1.IsEmpty() && !P2.IsEmpty())) { AddError(Error); return false; }
	TestTrue(TEXT("each copy has its own file (a new project id)"), P1 != P2);
	TestEqual(TEXT("both are in the projects folder"), FTAProjectCatalog::ListProjects(Dir).Num(), 2);

	FTAProjectSummary Row;
	if (TestTrue(TEXT("the catalog reads the copy"), FTAProjectCatalog::ReadSummary(P1, Row)))
	{
		TestEqual(TEXT("name"), Row.Name, FString(TEXT("Doha flood resilience")));
		TestEqual(TEXT("location lat"), Row.Location.Lat, 25.32, 0.0001);
		TestEqual(TEXT("location lon"), Row.Location.Lon, 51.53, 0.0001);
		TestTrue(TEXT("the id is not the template's zero id"), Row.ProjectId.IsValid());
	}
	const TSharedPtr<FJsonObject> J = ReadJson(P1);
	if (TestTrue(TEXT("the copy is valid JSON"), J.IsValid()))
	{
		FString Weather;
		J->GetObjectField(TEXT("environment"))->TryGetStringField(TEXT("weather"), Weather);
		TestEqual(TEXT("weather comes through: rainy"), Weather, FString(TEXT("Rainy")));
		double Pitch = 0, Dist = 0;
		J->TryGetNumberField(TEXT("cameraPitch"), Pitch);
		J->TryGetNumberField(TEXT("cameraDistance"), Dist);
		TestEqual(TEXT("camera pitch"), Pitch, -40.0);
		TestEqual(TEXT("camera distance"), Dist, 3200.0);
		TestEqual(TEXT("the five layers the template turns on"), FTAConsoleHome::LayerNamesOn(FFileHelper::LoadFileToString(Raw, *P1) ? Raw : FString()).Num(), 5);
		FString Id1, Id2;
		J->TryGetStringField(TEXT("projectId"), Id1);
		ReadJson(P2)->TryGetStringField(TEXT("projectId"), Id2);
		TestTrue(TEXT("the two copies have different ids"), Id1 != Id2 && Id1 != TEXT("00000000000000000000000000000000"));
	}

	// Bad templates and bad ids.
	FString E;
	TestFalse(TEXT("not json"), FTAProjectTemplates::Validate(TEXT("nope"), E));
	TestFalse(TEXT("no schema version"), FTAProjectTemplates::Validate(TEXT("{\"name\":\"x\",\"location\":{\"lat\":1,\"lon\":1}}"), E));
	TestFalse(TEXT("a newer schema is refused with a clear message"), FTAProjectTemplates::Validate(TEXT("{\"schemaVersion\":9,\"name\":\"x\",\"location\":{\"lat\":1,\"lon\":1}}"), E));
	TestTrue(TEXT("the message says newer app"), E.Contains(TEXT("newer app")));
	TestFalse(TEXT("no name"), FTAProjectTemplates::Validate(TEXT("{\"schemaVersion\":1,\"name\":\" \",\"location\":{\"lat\":1,\"lon\":1}}"), E));
	TestFalse(TEXT("a bad location"), FTAProjectTemplates::Validate(TEXT("{\"schemaVersion\":1,\"name\":\"x\",\"location\":{\"lat\":95,\"lon\":1}}"), E));
	TestTrue(TEXT("a minimal good one"), FTAProjectTemplates::Validate(TEXT("{\"schemaVersion\":1,\"name\":\"x\",\"location\":{\"lat\":1,\"lon\":1}}"), E));
	TestTrue(TEXT("a missing template gives nothing"), FTAProjectTemplates::CreateFromTemplate(Dir, TEXT("nope"), E).IsEmpty() && E.Contains(TEXT("not installed")));
	TestTrue(TEXT("an id cannot climb out of the template folder"), FTAProjectTemplates::GetTemplatePath(TEXT("../../Secrets")).StartsWith(FTAProjectTemplates::GetTemplateDir()));
	TestFalse(TEXT("and a traversal id does not find a file"), FTAProjectTemplates::TemplateExists(TEXT("../Templates/doha_flood_resilience/../../x")));

	const FString BadDir = TempDir();
	FFileHelper::SaveStringToFile(TEXT("{\"schemaVersion\":9,\"name\":\"future\",\"location\":{\"lat\":1,\"lon\":1}}"), *(BadDir / TEXT("future.tajson")));
	TestTrue(TEXT("a template from the future is refused"), FTAProjectTemplates::CreateFromTemplate(Dir, TEXT("future"), E, BadDir).IsEmpty() && E.Contains(TEXT("newer app")));
	IFileManager::Get().DeleteDirectory(*BadDir, false, true);
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAConsoleHomeWidgetTest, "TwinArchitect.ConsoleHome.Widget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAConsoleHomeWidgetTest::RunTest(const FString& Parameters)
{
	using namespace TAConsoleHomeTestsPrivate;
	const FString Dir = TempDir();
	FTAProjectCatalog::CreateProject(Dir, TEXT("Alpha"), FTAGeoPoint{ 25.30, 51.52, 0.0 }); // inside the twin area
	FTAProjectCatalog::CreateProject(Dir, TEXT("Beta"), FTAGeoPoint{ 40.0, -74.0, 0.0 });
	FTANotifications::Clear();
	FTANotifications::Add(TEXT("Disseminated to 6/6 agencies (SIMULATION)"));

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTAConsoleWidget* W = CreateWidget<UTAConsoleWidget>(World, UTAConsoleWidget::StaticClass());
	if (!TestNotNull(TEXT("console"), W)) { return false; }
	W->SetProjectsDir(Dir);
	TSharedPtr<SWidget> Slate = W->TakeWidget();
	W->Refresh();
	TestEqual(TEXT("both projects show"), W->GetVisibleCardCount(), 2);
	TestEqual(TEXT("four capability cards"), W->GetCapabilityCardCount(), 4);
	TestTrue(TEXT("the chips are filled in"), W->GetChipText(TEXT("twins")).Contains(TEXT("1 of 2")) && W->GetChipText(TEXT("alerts")).Contains(TEXT("1")) && W->GetChipText(TEXT("time")).StartsWith(TEXT("UTC")));
	TestTrue(TEXT("live layers come from the newest project (a new project has satellite and 3D buildings on)"), W->GetChipText(TEXT("layers")).Contains(TEXT("2")));
	TestEqual(TEXT("one notification row"), W->GetNotificationRowCount(), 1);
	TestFalse(TEXT("the list starts closed"), W->IsNotificationListOpen());
	W->ToggleNotifications();
	TestTrue(TEXT("the bell opens it"), W->IsNotificationListOpen());
	TestEqual(TEXT("opening reads them: no unread left"), FTANotifications::GetUnreadCount(), 0);
	TestTrue(TEXT("and the alerts chip says 0"), W->GetChipText(TEXT("alerts")).Contains(TEXT("0")));
	W->ToggleNotifications();
	TestFalse(TEXT("and closes"), W->IsNotificationListOpen());
	TestTrue(TEXT("the hero text is the spec's"), FString(UTAConsoleWidget::HeroTitle()) == TEXT("Digital Twin Builder") && FString(UTAConsoleWidget::HeroLine()).Contains(TEXT("Create live digital replicas")));

	// Missing template: a clear failure, no project created.
	FString Error;
	TestFalse(TEXT("a missing template fails"), W->CreateFromTemplateAndOpen(TEXT("nope"), &Error));
	TestEqual(TEXT("and creates nothing"), FTAProjectCatalog::ListProjects(Dir).Num(), 2);
	FTANotifications::Clear();
	W->ReleaseSlateResources(true);
	Slate.Reset();
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}
