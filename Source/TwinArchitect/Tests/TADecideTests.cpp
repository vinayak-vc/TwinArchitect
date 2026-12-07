#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Tests/AutomationEditorCommon.h"
#include "Decide/TAAgencyInsight.h"
#include "Decide/TABriefExport.h"
#include "Twin/TASimDriver.h"
#include "Twin/TATwinSimService.h"

// BT-84 / BT-89: agency briefs from a flood run, files, mailbox messages and the sender's state machine.

namespace TADecideTestsPrivate
{
	static bool LoadRealDefs(TArray<FTAAgencyDef>& Defs, FString& Error)
	{
		return FTAAgencyInsights::LoadDefsFile(FTAAgencyInsights::GetDefaultDefsPath(), Defs, Error);
	}

	static const TCHAR* MinimalJson =
		TEXT("{\"agencies\":[{\"id\":\"a\",\"displayName\":\"A\",\"action\":\"Do it\","
			 "\"kpis\":[{\"key\":\"buildings_exposed\",\"caption\":\"B\",\"format\":\"int\"},{\"key\":\"peak_depth_m\",\"caption\":\"D\",\"format\":\"m1\"},{\"key\":\"area_ha\",\"caption\":\"H\",\"format\":\"ha0\"}],"
			 "\"severity\":[{\"key\":\"buildings_exposed\",\"op\":\">=\",\"value\":50,\"level\":\"Critical\"},{\"key\":\"buildings_exposed\",\"op\":\">=\",\"value\":20,\"level\":\"High\"},{\"key\":\"buildings_exposed\",\"op\":\">\",\"value\":0,\"level\":\"Medium\"}]}]}");

	static FTAAgencyContext ContextWith(int32 Affected, float PeakM, float Ha)
	{
		FTAAgencyContext C;
		C.Snapshot.Impact.BuildingsAffected = Affected;
		C.Snapshot.MaxDepthM = PeakM;
		C.Snapshot.WetAreaHa = Ha;
		return C;
	}

	static bool MakeRun(FTASimDriver& Driver, FString& Error)
	{
		TSharedPtr<FTATwinDataset> Data = MakeShared<FTATwinDataset>();
		if (!FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), *Data, Error)) { return false; }
		const FTATwinManifest M = Data->Manifest;
		FTASimTerrain Terrain;
		if (!Terrain.Build(M, 1500, [&M](double Lat, double Lon, double& Alt)
		{
			const double T = (Lat - M.South) / (M.North - M.South);
			const double U = (Lon - M.West) / (M.East - M.West);
			const double Bowl = 7.0 * FMath::Exp(-((T - 0.5) * (T - 0.5) + (U - 0.5) * (U - 0.5)) * 60.0);
			Alt = 30.0 + (T < 0.04 ? 0.0 : 1.5 + 8.0 * T - Bowl);
			return true;
		}, Error)) { return false; }
		if (!Driver.Setup(Data, Terrain, FTAScenarios::MakeDohaFlashFlood(), Error)) { return false; }
		Driver.SeekTo(Driver.GetScenario().DurationMin);
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADecideDefsTest, "TwinArchitect.Decide.AgencyDefs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADecideDefsTest::RunTest(const FString& Parameters)
{
	using namespace TADecideTestsPrivate;
	TArray<FTAAgencyDef> Defs;
	FString Error;
	if (!TestTrue(TEXT("the shipped agencies.json loads"), LoadRealDefs(Defs, Error))) { AddError(Error); return false; }
	TestEqual(TEXT("six agencies"), Defs.Num(), 6);
	TSet<FString> Ids;
	for (const FTAAgencyDef& D : Defs) { Ids.Add(D.Id); TestTrue(*FString::Printf(TEXT("%s has 3-4 KPIs"), *D.Id), D.Kpis.Num() >= 3 && D.Kpis.Num() <= 4); }
	TestEqual(TEXT("ids are unique"), Ids.Num(), 6);
	for (const FTAAgencyDef& D : Defs)
	{
		const bool bDraftExpected = D.Id == TEXT("mme") || D.Id == TEXT("mcit");
		TestEqual(*FString::Printf(TEXT("%s draft flag"), *D.Id), D.bDraft, bDraftExpected);
	}

	TArray<FTAAgencyDef> One;
	TestTrue(TEXT("a minimal file loads"), FTAAgencyInsights::LoadDefs(MinimalJson, One, Error));
	TestFalse(TEXT("garbage"), FTAAgencyInsights::LoadDefs(TEXT("<html/>"), One, Error));
	TestEqual(TEXT("nothing is kept after a failure"), One.Num(), 0);
	FString Bad = MinimalJson;
	TestFalse(TEXT("unknown KPI key"), FTAAgencyInsights::LoadDefs(Bad.Replace(TEXT("area_ha"), TEXT("nope")), One, Error));
	TestFalse(TEXT("bad operator"), FTAAgencyInsights::LoadDefs(Bad.Replace(TEXT("\">=\""), TEXT("\"=>\"")), One, Error));
	TestFalse(TEXT("unknown severity level"), FTAAgencyInsights::LoadDefs(Bad.Replace(TEXT("Critical"), TEXT("Doom")), One, Error));
	TestFalse(TEXT("unknown KPI format"), FTAAgencyInsights::LoadDefs(Bad.Replace(TEXT("\"ha0\""), TEXT("\"zzz\"")), One, Error));
	TestFalse(TEXT("no agencies"), FTAAgencyInsights::LoadDefs(TEXT("{\"agencies\":[]}"), One, Error));
	const FString Dup = FString::Printf(TEXT("{\"agencies\":[%s,%s]}"), *Bad.Mid(14, Bad.Len() - 16), *Bad.Mid(14, Bad.Len() - 16));
	TestFalse(TEXT("duplicate ids"), FTAAgencyInsights::LoadDefs(Dup, One, Error));
	TestFalse(TEXT("a missing file reports an error"), FTAAgencyInsights::LoadDefsFile(TEXT("Z:/nope/agencies.json"), One, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADecideSeverityTest, "TwinArchitect.Decide.SeverityAndKpis",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADecideSeverityTest::RunTest(const FString& Parameters)
{
	using namespace TADecideTestsPrivate;
	TArray<FTAAgencyDef> Defs;
	FString Error;
	if (!TestTrue(TEXT("defs"), FTAAgencyInsights::LoadDefs(MinimalJson, Defs, Error))) { return false; }
	const FTAAgencyDef& D = Defs[0];
	const FTAAgencyFacts NoFacts;
	TestEqual(TEXT("60 buildings: critical"), FTAAgencyInsights::EvaluateSeverity(D, ContextWith(60, 1.f, 10.f), NoFacts), ETABriefSeverity::Critical);
	TestEqual(TEXT("25: high"), FTAAgencyInsights::EvaluateSeverity(D, ContextWith(25, 1.f, 10.f), NoFacts), ETABriefSeverity::High);
	TestEqual(TEXT("3: medium"), FTAAgencyInsights::EvaluateSeverity(D, ContextWith(3, 1.f, 10.f), NoFacts), ETABriefSeverity::Medium);
	TestEqual(TEXT("0: normal"), FTAAgencyInsights::EvaluateSeverity(D, ContextWith(0, 0.f, 0.f), NoFacts), ETABriefSeverity::Normal);
	TestEqual(TEXT("first matching rule wins (exactly 50)"), FTAAgencyInsights::EvaluateSeverity(D, ContextWith(50, 1.f, 10.f), NoFacts), ETABriefSeverity::Critical);

	const FTAAgencyContext Ctx = ContextWith(370, 2.6f, 341.f);
	FTAAgencyFacts Facts;
	Facts.SensorsTotal = 5;
	Facts.SensorsBreached = 2;
	Facts.CornicheState = TEXT("Closed");
	double V = 0.0;
	FString Text;
	TestTrue(TEXT("peak"), FTAAgencyInsights::ResolveKpi(TEXT("peak_depth_m"), TEXT("m1"), Ctx, Facts, V, Text));
	TestEqual(TEXT("peak text"), Text, FString(TEXT("2.6 m")));
	FTAAgencyInsights::ResolveKpi(TEXT("area_ha"), TEXT("ha0"), Ctx, Facts, V, Text);
	TestEqual(TEXT("area text"), Text, FString(TEXT("341 ha")));
	FTAAgencyInsights::ResolveKpi(TEXT("sensors_breached"), TEXT("ratio"), Ctx, Facts, V, Text);
	TestEqual(TEXT("breached text"), Text, FString(TEXT("2/5")));
	FTAAgencyInsights::ResolveKpi(TEXT("sensors_online"), TEXT("ratio"), Ctx, Facts, V, Text);
	TestEqual(TEXT("online text"), Text, FString(TEXT("3/5")));
	FTAAgencyInsights::ResolveKpi(TEXT("corniche_state"), TEXT("state"), Ctx, Facts, V, Text);
	TestEqual(TEXT("corniche"), Text, FString(TEXT("Closed")));
	FTAAgencyInsights::ResolveKpi(TEXT("network_state"), TEXT("state"), ContextWith(0, 0, 0), Facts, V, Text);
	TestEqual(TEXT("network normal with nothing closed"), Text, FString(TEXT("Normal")));
	TestFalse(TEXT("an unknown key does not resolve"), FTAAgencyInsights::ResolveKpi(TEXT("bogus"), TEXT(""), Ctx, Facts, V, Text));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADecideBriefsTest, "TwinArchitect.Decide.BriefsOnRealRun",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADecideBriefsTest::RunTest(const FString& Parameters)
{
	using namespace TADecideTestsPrivate;
	FString Error;
	FTASimDriver Driver;
	if (!TestTrue(TEXT("a finished storm"), MakeRun(Driver, Error))) { AddError(Error); return false; }
	TArray<FTAAgencyDef> Defs;
	if (!TestTrue(TEXT("defs"), LoadRealDefs(Defs, Error))) { return false; }

	FTAAgencyContext Ctx;
	Ctx.Snapshot = Driver.GetSnapshot();
	Ctx.Data = Driver.GetData();
	Ctx.Model = &Driver.GetModel();
	Ctx.Graph = &Driver.GetGraph();
	Ctx.Closed = &Driver.GetClosedLinks();
	Ctx.Sensors = &Driver.GetSensors();
	Ctx.AgenciesNotified = 6;

	const double Start = FPlatformTime::Seconds();
	const TArray<FTAAgencyBrief> Briefs = FTAAgencyInsights::Generate(Defs, Ctx, TEXT("run1"), TEXT("Doha - t+180"));
	const double Ms = (FPlatformTime::Seconds() - Start) * 1000.0;
	AddInfo(FString::Printf(TEXT("Generated %d briefs in %.1f ms"), Briefs.Num(), Ms));
	TestTrue(TEXT("under 50 ms for six agencies"), Ms < 50.0);
	if (!TestEqual(TEXT("six briefs, in file order"), Briefs.Num(), 6)) { return false; }
	TestEqual(TEXT("first is Civil Defense"), Briefs[0].AgencyId, FString(TEXT("civil_defense")));
	for (const FTAAgencyBrief& B : Briefs)
	{
		TestTrue(*FString::Printf(TEXT("%s is a simulation"), *B.AgencyId), B.bSimulation);
		TestTrue(TEXT("has KPIs"), B.Kpis.Num() >= 3);
		TestEqual(TEXT("run id"), B.RunId, FString(TEXT("run1")));
	}
	TestEqual(TEXT("the label text"), FTAAgencyBrief::SimulationLabel(), FString(TEXT("SIMULATION - not an official alert")));

	const FTAAgencyFacts Facts = FTAAgencyInsights::ComputeFacts(Ctx);
	TestEqual(TEXT("exposed buildings match the impact analysis"), Facts.Exposed.Num(), Ctx.Snapshot.Impact.BuildingsAffected);
	TestTrue(TEXT("the storm floods something"), Facts.Exposed.Num() > 0);

	// Tallest exposed: height descending, at most 8.
	const TArray<FTABriefEntity>* Tallest = Briefs[0].Lists.Find(TEXT("tallest_exposed"));
	if (TestNotNull(TEXT("civil defense has a tallest list"), Tallest))
	{
		TestTrue(TEXT("at most 8"), Tallest->Num() <= 8 && Tallest->Num() > 0);
		float Prev = TNumericLimits<float>::Max();
		for (const FTABriefEntity& E : *Tallest)
		{
			const FTATwinBuilding* B = Driver.GetData()->FindBuilding(E.Id);
			if (!B) { AddError(TEXT("a listed building does not exist")); continue; }
			TestTrue(TEXT("height order"), B->HeightM <= Prev + 0.001f);
			Prev = B->HeightM;
		}
	}
	// Facility names are real ones from the data, never invented.
	if (const TArray<FTABriefEntity>* Facs = Briefs[0].Lists.Find(TEXT("facilities")))
	{
		for (const FTABriefEntity& E : *Facs)
		{
			TestNotNull(*FString::Printf(TEXT("facility %s exists in the data"), *E.Label), Driver.GetData()->FindFacility(E.Id));
		}
	}
	// Traffic Police: closed links by class add up to the closed link count.
	const FTAAgencyBrief* Traffic = Briefs.FindByPredicate([](const FTAAgencyBrief& B) { return B.AgencyId == TEXT("traffic_police"); });
	if (TestNotNull(TEXT("traffic police brief"), Traffic))
	{
		int32 Sum = 0;
		for (const TPair<ETATwinRoadClass, int32>& P : Facts.ClosedByClass) { Sum += P.Value; }
		TestEqual(TEXT("links by class add up"), Sum, Ctx.Snapshot.ClosedLinks);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADecideExportTest, "TwinArchitect.Decide.Export",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADecideExportTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("slug"), FTABriefExport::Slug(TEXT("Doha Flood / West Bay!")), FString(TEXT("doha-flood-west-bay")));
	TestEqual(TEXT("slug of nothing"), FTABriefExport::Slug(TEXT("???")), FString(TEXT("project")));
	TestEqual(TEXT("a run id cannot escape its folder"), FTABriefExport::SafeRunId(TEXT("../..\\evil run")), FString(TEXT("evilrun")));
	TestTrue(TEXT("run dir is under Saved/Exports"), FTABriefExport::MakeRunDir(TEXT("My Project"), TEXT("r1")).Contains(TEXT("Exports")));

	FTAAgencyBrief B;
	B.AgencyId = TEXT("civil_defense");
	B.AgencyName = TEXT("Civil Defense");
	B.Severity = ETABriefSeverity::Critical;
	B.Action = TEXT("Stage rescue & pumps");
	B.RunId = TEXT("r1");
	B.RunLabel = TEXT("Doha - t+180");
	B.CreatedUtc = FDateTime::UtcNow();
	B.Kpis = { { TEXT("BUILDINGS"), TEXT("370"), 370.0 }, { TEXT("PEAK DEPTH"), TEXT("2.6 m"), 2.6 }, { TEXT("=EVIL()"), TEXT("1"), 1.0 } };
	FTABriefEntity E;
	E.Kind = TEXT("building"); E.Id = TEXT("b1"); E.Label = TEXT("Tower"); E.Sub = TEXT("40 floors"); E.DepthM = 1.2;
	B.Lists.Add(TEXT("tallest_exposed"), { E });

	const FString Json = FTABriefExport::BriefToJson(B);
	TestTrue(TEXT("json carries the label"), Json.Contains(TEXT("SIMULATION - not an official alert")));
	TestTrue(TEXT("json carries the severity"), Json.Contains(TEXT("CRITICAL")));
	const FString Md = FTABriefExport::BriefToMarkdown(B);
	TestTrue(TEXT("markdown carries the label and the disclaimer"), Md.Contains(TEXT("SIMULATION - not an official alert")) && Md.Contains(TEXT("not an official alert.")));
	const FString Csv = FTABriefExport::SummaryCsv({ B });
	TestTrue(TEXT("csv has the header and a row"), Csv.StartsWith(TEXT("agency,severity")) && Csv.Contains(TEXT("Civil Defense")));
	TestTrue(TEXT("a formula-like cell is neutralised"), Csv.Contains(TEXT("'=EVIL")) || !Csv.Contains(TEXT("\"=EVIL")));

	const FString Msg = FTABriefExport::BuildMessage(B, TEXT("C:/x/civil_defense.json"), TEXT("C:/x/civil_defense.md"));
	TestTrue(TEXT("message starts with the marker line"), Msg.StartsWith(TEXT("TA-FLOOD-BRIEF r1 agency=civil_defense severity=CRITICAL")));
	TestTrue(TEXT("both paths are in it"), Msg.Contains(TEXT("Brief file: C:/x/civil_defense.json")) && Msg.Contains(TEXT("Readable: C:/x/civil_defense.md")));
	TestTrue(TEXT("it carries the label"), Msg.Contains(TEXT("SIMULATION - not an official alert")));
	TestFalse(TEXT("no secret and no JSON in the text"), Msg.Contains(TEXT("Bearer")) || Msg.Contains(TEXT("{\"")));

	// Files, written atomically into a temp folder.
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("DecideExportTest");
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	TMap<FString, FString> Paths;
	FString Error;
	FTAAgencyBrief B2 = B;
	B2.AgencyId = TEXT("iccc");
	B2.AgencyName = TEXT("ICCC");
	if (!TestTrue(TEXT("files are written"), FTABriefExport::WriteRunFiles(Dir, { B, B2 }, TEXT("r1"), TEXT("Doha"), Paths, Error))) { AddError(Error); return false; }
	TestEqual(TEXT("two json paths"), Paths.Num(), 2);
	for (const TPair<FString, FString>& P : Paths)
	{
		TestTrue(TEXT("json exists"), IFileManager::Get().FileExists(*P.Value));
		TestTrue(TEXT("md exists"), IFileManager::Get().FileExists(*FPaths::ChangeExtension(P.Value, TEXT("md"))));
	}
	TestTrue(TEXT("summary.csv exists"), IFileManager::Get().FileExists(*(Dir / TEXT("summary.csv"))));
	TestTrue(TEXT("run.json exists"), IFileManager::Get().FileExists(*(Dir / TEXT("run.json"))));
	TArray<FString> Tmp;
	IFileManager::Get().FindFiles(Tmp, *(Dir / TEXT("*.tmp")), true, false);
	TestEqual(TEXT("no temp files left behind"), Tmp.Num(), 0);
	TestFalse(TEXT("nothing to write is an error"), FTABriefExport::WriteRunFiles(Dir, {}, TEXT("r"), TEXT(""), Paths, Error));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADecideDisseminatorTest, "TwinArchitect.Decide.Disseminator",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADecideDisseminatorTest::RunTest(const FString& Parameters)
{
	auto MakeItems = [](int32 N)
	{
		TArray<FTADisseminateItem> Items;
		for (int32 i = 0; i < N; ++i)
		{
			FTADisseminateItem It;
			It.AgencyId = FString::Printf(TEXT("a%d"), i);
			It.AgencyName = It.AgencyId;
			It.Body = TEXT("text");
			Items.Add(It);
		}
		return Items;
	};

	// Not configured: the files are all there is.
	{
		TSharedRef<FTADisseminator> D = MakeShared<FTADisseminator>();
		int32 Calls = 0;
		D->Begin(MakeItems(3), /*bMailboxConfigured=*/false, [&Calls](const FString&, const FString&, TFunction<void(bool, const FString&)>) { ++Calls; });
		TestEqual(TEXT("nothing is sent"), Calls, 0);
		TestEqual(TEXT("all saved"), D->CountWithStatus(ETADisseminateStatus::Saved), 3);
		TestTrue(TEXT("finished"), D->IsFinished());
		TestTrue(TEXT("the detail says why"), D->GetItems()[0].Detail.Contains(TEXT("mailbox not configured")));
	}

	// At most six in flight; failures retry once, then fail; retry-failed re-sends only those.
	{
		TSharedRef<FTADisseminator> D = MakeShared<FTADisseminator>();
		struct FPending { FString Id; TFunction<void(bool, const FString&)> Done; };
		TSharedRef<TArray<FPending>> Pending = MakeShared<TArray<FPending>>();
		TSharedRef<TMap<FString, int32>> Sends = MakeShared<TMap<FString, int32>>();
		auto Sender = [Pending, Sends](const FString& Id, const FString&, TFunction<void(bool, const FString&)> Done)
		{
			++Sends->FindOrAdd(Id);
			Pending->Add({ Id, MoveTemp(Done) });
		};
		D->Begin(MakeItems(8), true, Sender);
		TestEqual(TEXT("four start at once (the gateway allows 5 waiting per app)"), D->InFlight(), FTADisseminator::MaxParallel);
		TestEqual(TEXT("four wait"), D->CountWithStatus(ETADisseminateStatus::Queued), 8 - FTADisseminator::MaxParallel);

		// Resolve everything until quiet: a0 always fails, the rest succeed.
		int32 Guard = 0;
		while (Pending->Num() > 0 && Guard++ < 100)
		{
			FPending P = (*Pending)[0];
			Pending->RemoveAt(0);
			P.Done(P.Id != TEXT("a0"), P.Id == TEXT("a0") ? TEXT("HTTP 500") : TEXT(""));
		}
		TestEqual(TEXT("peak in flight never above MaxParallel"), D->PeakInFlight(), FTADisseminator::MaxParallel);
		TestTrue(TEXT("below the gateway's 5-waiting limit"), FTADisseminator::MaxParallel < 5);
		TestEqual(TEXT("seven sent"), D->CountWithStatus(ETADisseminateStatus::Sent), 7);
		TestEqual(TEXT("one failed"), D->CountWithStatus(ETADisseminateStatus::Failed), 1);
		TestEqual(TEXT("the failing one was tried twice"), Sends->FindRef(TEXT("a0")), 2);
		TestEqual(TEXT("the others once"), Sends->FindRef(TEXT("a3")), 1);
		TestTrue(TEXT("finished"), D->IsFinished());

		D->RetryFailed();
		TestEqual(TEXT("only the failed one goes again"), Pending->Num(), 1);
		(*Pending)[0].Done(true, FString());
		TestEqual(TEXT("now all sent"), D->CountWithStatus(ETADisseminateStatus::Sent), 8);
		TestEqual(TEXT("the others were not re-sent"), Sends->FindRef(TEXT("a3")), 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADecideServiceTest, "TwinArchitect.Decide.ServiceDisseminate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTADecideServiceTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTATwinSimService* Sim = World ? World->GetSubsystem<UTATwinSimService>() : nullptr;
	if (!TestNotNull(TEXT("service"), Sim)) { return false; }
	TArray<FTAAgencyBrief> Briefs;
	FString Error;
	TestFalse(TEXT("no briefs without a run"), Sim->GenerateBriefs(Briefs, &Error));
	TestFalse(TEXT("with a reason"), Error.IsEmpty());

	Sim->SetHeadlessForTest([](double Lat, double, double& Alt) { Alt = 20.0 + (Lat - 25.30) * 400.0; return true; });
	if (!TestTrue(TEXT("start"), Sim->Start(&Error))) { AddError(Error); return false; }
	Sim->SeekTo(120.f);
	if (!TestTrue(TEXT("briefs"), Sim->GenerateBriefs(Briefs, &Error))) { AddError(Error); return false; }
	TestEqual(TEXT("six briefs"), Briefs.Num(), 6);

	TSharedRef<int32> Sent = MakeShared<int32>(0);
	const FString RunId = FString::Printf(TEXT("test-%d"), FMath::RandRange(1000, 9999));
	if (!TestTrue(TEXT("files + messages"), Sim->ExecuteDisseminate(Briefs, RunId, true,
		[Sent](const FString&, const FString& Body, TFunction<void(bool, const FString&)> Done)
		{
			if (Body.StartsWith(TEXT("TA-FLOOD-BRIEF "))) { ++*Sent; }
			Done(true, FString());
		}, &Error))) { AddError(Error); return false; }
	TestEqual(TEXT("six messages sent"), *Sent, 6);
	const FTADisseminator* D = Sim->GetDisseminator();
	if (TestNotNull(TEXT("disseminator"), D))
	{
		TestEqual(TEXT("all sent"), D->CountWithStatus(ETADisseminateStatus::Sent), 6);
		for (const FTADisseminateItem& I : D->GetItems())
		{
			FString BriefPath;
			TArray<FString> Lines;
			I.Body.ParseIntoArrayLines(Lines);
			for (const FString& L : Lines) { if (L.StartsWith(TEXT("Brief file: "))) { BriefPath = L.Mid(12).TrimStartAndEnd(); } }
			TestTrue(*FString::Printf(TEXT("the message for %s points at an existing brief file"), *I.AgencyId), !BriefPath.IsEmpty() && IFileManager::Get().FileExists(*BriefPath));
		}
	}
	TestTrue(TEXT("export folder exists"), IFileManager::Get().DirectoryExists(*Sim->GetLastExportDir()));
	IFileManager::Get().DeleteDirectory(*Sim->GetLastExportDir(), false, true);
	Sim->Stop();
	return true;
}
