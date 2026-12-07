#include "Misc/AutomationTest.h"
#include "AI/TAProviderChain.h"
#include "UI/TASettingsDialogWidget.h"
#include "Engine/GameInstance.h"
#include "Blueprint/WidgetTree.h"
#include "Tests/TATestIsolation.h"

// BT-58: the one status line, for every provider and every missing-field combination.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTASettingsTierInfoTest,
	"TwinArchitect.UI.SettingsTierInfo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTASettingsTierInfoTest::RunTest(const FString& Parameters)
{
	FTASettingsData S;

	S.AiProvider = ETAAiProvider::ClaudeApi;
	TestEqual(TEXT("Claude with key"), UTAProviderChain::DescribeActiveTier(true, false, false, S), FString(TEXT("Claude API ready · claude-opus-5-5")));
	TestEqual(TEXT("Claude without key"), UTAProviderChain::DescribeActiveTier(false, true, true, S), FString(TEXT("Claude API key not set")));

	S.AiProvider = ETAAiProvider::OpenAiApi;
	TestEqual(TEXT("OpenAI with key"), UTAProviderChain::DescribeActiveTier(false, true, false, S), FString(TEXT("OpenAI API ready · gpt-4o")));
	S.OpenAiModel = TEXT("my-model");
	TestTrue(TEXT("OpenAI shows the chosen model"), UTAProviderChain::DescribeActiveTier(false, true, false, S).EndsWith(TEXT("my-model")));
	TestEqual(TEXT("OpenAI without key"), UTAProviderChain::DescribeActiveTier(true, false, true, S), FString(TEXT("OpenAI API key not set")));

	S.AiProvider = ETAAiProvider::MailSocket;
	TestEqual(TEXT("MailSocket ready"), UTAProviderChain::DescribeActiveTier(false, false, true, S),
		FString(TEXT("MailSocket ready · app twinarchitect")));
	TestEqual(TEXT("MailSocket without token"), UTAProviderChain::DescribeActiveTier(true, true, false, S), FString(TEXT("MailSocket app token not set")));
	FTASettingsData NoApp = S;
	NoApp.MailSocketApp.Empty();
	TestEqual(TEXT("MailSocket without app name"), UTAProviderChain::DescribeActiveTier(false, false, true, NoApp), FString(TEXT("MailSocket app name not set")));
	FTASettingsData NoUrl = S;
	NoUrl.MailSocketWsUrl.Empty();
	TestEqual(TEXT("MailSocket without URL (token present)"), UTAProviderChain::DescribeActiveTier(false, false, true, NoUrl), FString(TEXT("MailSocket WebSocket URL not set")));
	TestEqual(TEXT("MailSocket without URL or token: the URL comes first"), UTAProviderChain::DescribeActiveTier(false, false, false, NoUrl), FString(TEXT("MailSocket WebSocket URL not set")));

	S.AiProvider = ETAAiProvider::None;
	TestTrue(TEXT("None, even with every key"), UTAProviderChain::DescribeActiveTier(true, true, true, S).StartsWith(TEXT("No AI selected")));

	// Secrets survive a "restart" (a new GameInstance reading the same file). The real secrets.bin is never touched.
	FTATestIsolation Isolation;
	UGameInstance* GI1 = NewObject<UGameInstance>();
	GI1->Init();
	UTASecretStore* Store1 = GI1->GetSubsystem<UTASecretStore>();
	TestNotNull(TEXT("SecretStore1"), Store1);
	Store1->Set(ETASecretId::ClaudeApiKey, TEXT("sk-ant-test-secret-1234"));
	TestFalse(TEXT("Masked secret not empty"), Store1->Mask(ETASecretId::ClaudeApiKey).IsEmpty());
	TestFalse(TEXT("Masked secret hides raw value"), Store1->Mask(ETASecretId::ClaudeApiKey).Contains(TEXT("sk-ant-test-secret")));

	UGameInstance* GI2 = NewObject<UGameInstance>();
	GI2->Init();
	UTASecretStore* Store2 = GI2->GetSubsystem<UTASecretStore>();
	TestNotNull(TEXT("SecretStore2"), Store2);
	TestFalse(TEXT("Persisted masked secret not empty"), Store2->Mask(ETASecretId::ClaudeApiKey).IsEmpty());
	Store2->Clear(ETASecretId::ClaudeApiKey);
	TestTrue(TEXT("Cleared test secret"), Store2->Mask(ETASecretId::ClaudeApiKey).IsEmpty());

	// Shut both instances down: an Init'd-but-never-shut-down GameInstance crashes the GC on the next map load.
	GI2->Shutdown();
	GI1->Shutdown();
	return true;
}
