#include "Misc/AutomationTest.h"
#include "Core/TASecretStore.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTASecretsRoundTripTest,
	"TwinArchitect.Secrets.RoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTASecretsRoundTripTest::RunTest(const FString& Parameters)
{
	const FString Original = TEXT("test-secret-value-9876");
	FTCHARToUTF8 Utf8(*Original);
	TArray<uint8> Plain;
	Plain.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());

	TArray<uint8> Encrypted;
	TestTrue(TEXT("ProtectBytes succeeds"), UTASecretStore::ProtectBytes(Plain, Encrypted));
	TestTrue(TEXT("Encrypted differs from plain"), Encrypted != Plain);

	TArray<uint8> Decrypted;
	TestTrue(TEXT("UnprotectBytes succeeds"), UTASecretStore::UnprotectBytes(Encrypted, Decrypted));

	FUTF8ToTCHAR Back(reinterpret_cast<const ANSICHAR*>(Decrypted.GetData()), Decrypted.Num());
	FString Restored(Back.Length(), Back.Get());
	TestEqual(TEXT("RoundTrip matches"), Restored, Original);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTASecretsMaskTest,
	"TwinArchitect.Secrets.Mask",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTASecretsMaskTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Empty mask"), UTASecretStore::MaskString(TEXT("")), FString());
	TestEqual(TEXT("Standard mask"), UTASecretStore::MaskString(TEXT("sk-ant-12345678")), FString(TEXT("••••5678")));
	TestEqual(TEXT("Short mask"), UTASecretStore::MaskString(TEXT("ab")), FString(TEXT("••••ab")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTASettingsEnvParseTest,
	"TwinArchitect.Settings.EnvParse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTASettingsEnvParseTest::RunTest(const FString& Parameters)
{
	const FString Sample = TEXT(
		"# comment line\n"
		"ARCGIS_API_KEY=\"abc-123\"\n"
		"  ANTHROPIC_API_KEY = 'sk-test-999' \n"
		"MAILSOCKET_TOKEN=tok_xyz\n"
		"\n"
	);

	const TMap<FString, FString> Parsed = UTASecretStore::ParseEnvContent(Sample);
	TestEqual(TEXT("Parsed count"), Parsed.Num(), 3);
	TestEqual(TEXT("ARCGIS_API_KEY"), Parsed.FindRef(TEXT("ARCGIS_API_KEY")), FString(TEXT("abc-123")));
	TestEqual(TEXT("ANTHROPIC_API_KEY"), Parsed.FindRef(TEXT("ANTHROPIC_API_KEY")), FString(TEXT("sk-test-999")));
	TestEqual(TEXT("MAILSOCKET_TOKEN"), Parsed.FindRef(TEXT("MAILSOCKET_TOKEN")), FString(TEXT("tok_xyz")));
	return true;
}

// The project .env names the MailSocket token MAILBOX_API_KEY (the owner's file): it must fill the MailSocket token like MAILSOCKET_TOKEN does.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTASecretEnvNamesTest, "TwinArchitect.Secrets.EnvNames", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTASecretEnvNamesTest::RunTest(const FString& Parameters)
{
	const TArray<FString> Mail = UTASecretStore::GetEnvNamesFor(ETASecretId::MailSocketToken);
	TestTrue(TEXT("MAILSOCKET_TOKEN is still accepted"), Mail.Contains(TEXT("MAILSOCKET_TOKEN")));
	TestTrue(TEXT("MAILBOX_API_KEY is accepted for the MailSocket token"), Mail.Contains(TEXT("MAILBOX_API_KEY")));
	TestEqual(TEXT("ArcGIS key name unchanged"), UTASecretStore::GetEnvNamesFor(ETASecretId::ArcGisApiKey), TArray<FString>{ TEXT("ARCGIS_API_KEY") });
	TestEqual(TEXT("the 3D city layer key is never read from .env"), UTASecretStore::GetEnvNamesFor(ETASecretId::CityLayerKey).Num(), 0);
	TestFalse(TEXT("MAILBOX_API_KEY is not accepted for any other secret"), UTASecretStore::GetEnvNamesFor(ETASecretId::ClaudeApiKey).Contains(TEXT("MAILBOX_API_KEY")) || UTASecretStore::GetEnvNamesFor(ETASecretId::OpenAiApiKey).Contains(TEXT("MAILBOX_API_KEY")));
	const TMap<FString, FString> Parsed = UTASecretStore::ParseEnvContent(TEXT("MAILBOX_API_KEY=abc123\nARCGIS_API_KEY=xyz\n"));
	bool bFound = false;
	for (const FString& N : Mail) { if (Parsed.Contains(N)) { bFound = true; } }
	TestTrue(TEXT("a .env with only MAILBOX_API_KEY is found through the names"), bFound);
	return true;
}
