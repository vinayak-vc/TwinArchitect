#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Core/TASettingsSubsystem.h"
#include "AI/TAProviderChain.h"
#include "Engine/GameInstance.h"
#include "Tests/TATestIsolation.h"

class FFakeBuildingProvider : public ITABuildingProvider
{
public:
	FString Name = TEXT("Fake");
	ETAAiProvider Kind = ETAAiProvider::None;
	bool bConfigured = true;
	ETABuildResultStatus ResultStatus = ETABuildResultStatus::Success;
	ETASpecSource ResultSource = ETASpecSource::ClaudeApi;
	int32 Calls = 0;

	virtual FString GetProviderName() const override { return Name; }
	virtual ETAAiProvider GetKind() const override { return Kind; }
	virtual bool IsConfigured() const override { return bConfigured; }
	virtual void BuildAsync(const FTABuildRequest& Request, TFunction<void(const FTABuildResult&)> OnDone) override
	{
		++Calls;
		FTABuildResult Res;
		Res.Status = ResultStatus;
		Res.Source = ResultSource;
		Res.Spec.Floors = 24;
		Res.Reason = Name;
		if (OnDone) { OnDone(Res); }
	}
};

// BT-58: only the provider selected in Settings runs; if it is missing or fails, the static twin is built with the reason.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAProviderChainTest,
	"TwinArchitect.AI.Chain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAProviderChainTest::RunTest(const FString& Parameters)
{
	FTATestIsolation Isolation; // empty secret store, throw-away ini
	UGameInstance* GI = NewObject<UGameInstance>();
	GI->Init();
	UTAProviderChain* Chain = GI->GetSubsystem<UTAProviderChain>();
	UTASettingsSubsystem* SettingsSub = GI->GetSubsystem<UTASettingsSubsystem>();
	if (!TestNotNull(TEXT("ProviderChain"), Chain) || !TestNotNull(TEXT("Settings"), SettingsSub))
	{
		GI->Shutdown();
		return false;
	}

	TSharedPtr<FFakeBuildingProvider> Api = MakeShared<FFakeBuildingProvider>();
	Api->Name = TEXT("ClaudeAPI");
	Api->Kind = ETAAiProvider::ClaudeApi;
	Api->ResultSource = ETASpecSource::ClaudeApi;

	TSharedPtr<FFakeBuildingProvider> OpenAi = MakeShared<FFakeBuildingProvider>();
	OpenAi->Name = TEXT("OpenAI");
	OpenAi->Kind = ETAAiProvider::OpenAiApi;
	OpenAi->ResultSource = ETASpecSource::OpenAiApi;

	TSharedPtr<FFakeBuildingProvider> Mail = MakeShared<FFakeBuildingProvider>();
	Mail->Name = TEXT("MailSocket");
	Mail->Kind = ETAAiProvider::MailSocket;
	Mail->ResultSource = ETASpecSource::MailSocket;

	auto Select = [&](ETAAiProvider P)
	{
		FTASettingsData S = SettingsSub->GetSettings();
		S.AiProvider = P;
		SettingsSub->UpdateSettings(S, false);
	};
	auto ResetCalls = [&]() { Api->Calls = OpenAi->Calls = Mail->Calls = 0; };
	auto Run = [&]() { FTABuildResult Out; Chain->Build(FTABuildRequest(), [&Out](const FTABuildResult& R) { Out = R; }); return Out; };
	Chain->SetProviders({ Api, OpenAi, Mail });

	// 1. Claude selected, Claude ok: only Claude was asked.
	Select(ETAAiProvider::ClaudeApi);
	ResetCalls();
	FTABuildResult Out = Run();
	TestEqual(TEXT("Claude ok"), Out.Source, ETASpecSource::ClaudeApi);
	TestEqual(TEXT("Claude asked once"), Api->Calls, 1);
	TestEqual(TEXT("OpenAI and MailSocket not asked"), OpenAi->Calls + Mail->Calls, 0);

	// 2. Claude selected, Claude fails: static twin with Claude's reason. MailSocket is NOT tried as a fallback.
	Api->ResultStatus = ETABuildResultStatus::Failed;
	ResetCalls();
	Out = Run();
	TestEqual(TEXT("Claude fails -> static"), Out.Source, ETASpecSource::StaticFallback);
	TestEqual(TEXT("Claude failure reason is passed on"), Out.Reason, FString(TEXT("ClaudeAPI")));
	TestEqual(TEXT("MailSocket not tried after Claude failed"), Mail->Calls, 0);
	Api->ResultStatus = ETABuildResultStatus::Success;

	// 3. OpenAI selected.
	Select(ETAAiProvider::OpenAiApi);
	ResetCalls();
	Out = Run();
	TestEqual(TEXT("OpenAI ok"), Out.Source, ETASpecSource::OpenAiApi);
	TestEqual(TEXT("Claude not asked when OpenAI is selected"), Api->Calls, 0);

	// 4. MailSocket selected.
	Select(ETAAiProvider::MailSocket);
	ResetCalls();
	Out = Run();
	TestEqual(TEXT("MailSocket ok"), Out.Source, ETASpecSource::MailSocket);
	TestEqual(TEXT("Claude not asked when MailSocket is selected"), Api->Calls, 0);

	// 5. None: straight to the static twin, nobody is asked.
	Select(ETAAiProvider::None);
	ResetCalls();
	Out = Run();
	TestEqual(TEXT("None -> static"), Out.Source, ETASpecSource::StaticFallback);
	TestEqual(TEXT("None asks nobody"), Api->Calls + OpenAi->Calls + Mail->Calls, 0);
	TestTrue(TEXT("None says why"), Out.Reason.StartsWith(TEXT("No AI selected")));

	// 6. The selected provider is not set up: static twin that says what is missing, the provider is not called.
	Select(ETAAiProvider::ClaudeApi);
	Api->bConfigured = false;
	ResetCalls();
	Out = Run();
	TestEqual(TEXT("Unconfigured -> static"), Out.Source, ETASpecSource::StaticFallback);
	TestEqual(TEXT("Unconfigured says what is missing"), Out.Reason, FString(TEXT("Claude API key not set")));
	TestEqual(TEXT("Unconfigured provider is not called"), Api->Calls, 0);
	Api->bConfigured = true;

	// 7. No providers at all -> static.
	Chain->SetProviders({});
	TestEqual(TEXT("No providers -> static"), Run().Source, ETASpecSource::StaticFallback);

	// 8. Cancel -> no fallback.
	Api->ResultStatus = ETABuildResultStatus::Cancelled;
	Chain->SetProviders({ Api, OpenAi, Mail });
	Select(ETAAiProvider::ClaudeApi);
	TestEqual(TEXT("Cancel is not turned into a static build"), Run().Status, ETABuildResultStatus::Cancelled);

	GI->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAProviderChainDefaultProvidersTest, "TwinArchitect.AI.DefaultProvidersAndMailSocketApp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAProviderChainDefaultProvidersTest::RunTest(const FString& Parameters)
{
	FTATestIsolation Isolation;
	UGameInstance* GI = NewObject<UGameInstance>();
	if (!TestNotNull(TEXT("GameInstance created"), GI))
	{
		return false;
	}
	GI->Init();

	UTAProviderChain* Chain = GI->GetSubsystem<UTAProviderChain>();
	if (!TestNotNull(TEXT("ProviderChain subsystem exists"), Chain))
	{
		GI->Shutdown();
		return false;
	}

	const TArray<TSharedPtr<ITABuildingProvider>>& Providers = Chain->GetProviders();
	TestEqual(TEXT("Default provider count is 3"), Providers.Num(), 3);
	if (Providers.Num() == 3)
	{
		TestEqual(TEXT("Provider[0] is ClaudeApi"), Providers[0]->GetProviderName(), FString(TEXT("ClaudeApi")));
		TestEqual(TEXT("Provider[1] is OpenAI"), Providers[1]->GetProviderName(), FString(TEXT("OpenAI")));
		TestEqual(TEXT("Provider[2] is MailSocket"), Providers[2]->GetProviderName(), FString(TEXT("MailSocket")));
		TestEqual(TEXT("Provider[0] kind"), Providers[0]->GetKind(), ETAAiProvider::ClaudeApi);
		TestEqual(TEXT("Provider[1] kind"), Providers[1]->GetKind(), ETAAiProvider::OpenAiApi);
		TestEqual(TEXT("Provider[2] kind"), Providers[2]->GetKind(), ETAAiProvider::MailSocket);
	}

	UTASettingsSubsystem* SettingsSub = GI->GetSubsystem<UTASettingsSubsystem>();
	if (TestNotNull(TEXT("SettingsSubsystem exists"), SettingsSub))
	{
		TestEqual(TEXT("Default MailSocket app"), SettingsSub->GetSettings().MailSocketApp, FString(TEXT("twinarchitect")));
		TestEqual(TEXT("Default MailSocket gateway URL"), SettingsSub->GetSettings().MailSocketWsUrl, FString(TEXT("ws://127.0.0.1:8765")));
	}

	GI->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAMailSocketAppPersistTest, "TwinArchitect.Settings.MailSocketAppPersists",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAMailSocketAppPersistTest::RunTest(const FString& Parameters)
{
	FTATestIsolation Isolation; // saves go to a throw-away ini
	UGameInstance* GI = NewObject<UGameInstance>();
	if (!TestNotNull(TEXT("GameInstance created"), GI))
	{
		return false;
	}
	GI->Init();

	UTASettingsSubsystem* SettingsSub = GI->GetSubsystem<UTASettingsSubsystem>();
	if (!TestNotNull(TEXT("SettingsSubsystem exists"), SettingsSub))
	{
		GI->Shutdown();
		return false;
	}

	FTASettingsData Modified = SettingsSub->GetSettings();
	Modified.MailSocketApp = TEXT("demo-app");
	Modified.Units = TEXT("feet");
	SettingsSub->UpdateSettings(Modified);
	FString IniText;
	TestTrue(TEXT("settings ini was written"), FFileHelper::LoadFileToString(IniText, *UTASettingsSubsystem::GetUserIniPath()));
	TestTrue(TEXT("settings ini holds the app name"), IniText.Contains(TEXT("MailSocketApp=demo-app")));
	TestFalse(TEXT("the app token is never written to the settings ini"), IniText.Contains(TEXT("MailSocketToken")));

	SettingsSub->LoadSettings();
	TestEqual(TEXT("app name reloads"), SettingsSub->GetSettings().MailSocketApp, FString(TEXT("demo-app")));
	TestEqual(TEXT("other values kept"), SettingsSub->GetSettings().Units, FString(TEXT("feet")));

	GI->Shutdown();
	return true;
}

class FTestFailingProvider : public ITABuildingProvider
{
public:
	virtual FString GetProviderName() const override { return TEXT("MockMailSocket"); }
	virtual ETAAiProvider GetKind() const override { return ETAAiProvider::MailSocket; }
	virtual bool IsConfigured() const override { return true; }
	virtual void BuildAsync(const FTABuildRequest& Request, TFunction<void(const FTABuildResult&)> OnDone) override
	{
		(void)Request;
		FTABuildResult R;
		R.Status = ETABuildResultStatus::Failed;
		R.Reason = TEXT("MailSocket timed out");
		if (OnDone) { OnDone(R); }
	}
	virtual void Cancel() override {}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAFallbackReasonPreservedTest, "TwinArchitect.AI.FallbackReasonPreserved",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAFallbackReasonPreservedTest::RunTest(const FString& Parameters)
{
	FTATestIsolation Isolation;
	UGameInstance* GI = NewObject<UGameInstance>();
	GI->Init();
	UTAProviderChain* Chain = GI->GetSubsystem<UTAProviderChain>();
	UTASettingsSubsystem* SettingsSub = GI->GetSubsystem<UTASettingsSubsystem>();
	FTASettingsData S = SettingsSub->GetSettings();
	S.AiProvider = ETAAiProvider::MailSocket;
	SettingsSub->UpdateSettings(S, false);
	Chain->SetProviders({ MakeShared<FTestFailingProvider>() });

	FTABuildResult Captured;
	Chain->Build(FTABuildRequest(), [&Captured](const FTABuildResult& R) { Captured = R; });
	TestEqual(TEXT("Fell back to StaticFallback"), Captured.Source, ETASpecSource::StaticFallback);
	TestEqual(TEXT("Preserved actual provider error"), Captured.Reason, FString(TEXT("MailSocket timed out")));

	GI->Shutdown();
	return true;
}
