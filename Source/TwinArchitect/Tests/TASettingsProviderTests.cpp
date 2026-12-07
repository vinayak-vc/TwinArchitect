#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "AI/TAAiConnectionTest.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/TATestIsolation.h"
#include "UI/TASettingsDialogWidget.h"
#include "UI/TAUITheme.h"

namespace
{
	const ETAAiProvider AllProviders[] = { ETAAiProvider::ClaudeApi, ETAAiProvider::OpenAiApi, ETAAiProvider::MailSocket, ETAAiProvider::None };
}

// BT-58: the provider choice is saved as a word and read back; first run picks what already works.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAAiProviderPersistTest,
	"TwinArchitect.Settings.AiProviderPersists",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAAiProviderPersistTest::RunTest(const FString& Parameters)
{
	for (ETAAiProvider P : AllProviders)
	{
		TestEqual(*FString::Printf(TEXT("ini text round trip: %s"), *UTASettingsSubsystem::AiProviderToIni(P)),
			UTASettingsSubsystem::AiProviderFromIni(UTASettingsSubsystem::AiProviderToIni(P), ETAAiProvider::None == P ? ETAAiProvider::ClaudeApi : ETAAiProvider::None), P);
	}
	TestEqual(TEXT("case and spaces ignored"), UTASettingsSubsystem::AiProviderFromIni(TEXT("  openai "), ETAAiProvider::None), ETAAiProvider::OpenAiApi);
	TestEqual(TEXT("unknown text -> fallback"), UTASettingsSubsystem::AiProviderFromIni(TEXT("bogus"), ETAAiProvider::MailSocket), ETAAiProvider::MailSocket);
	TestEqual(TEXT("empty text -> fallback"), UTASettingsSubsystem::AiProviderFromIni(TEXT(""), ETAAiProvider::ClaudeApi), ETAAiProvider::ClaudeApi);

	TestEqual(TEXT("label Claude"), UTASettingsSubsystem::AiProviderLabel(ETAAiProvider::ClaudeApi), FString(TEXT("Claude API")));
	TestEqual(TEXT("label OpenAI"), UTASettingsSubsystem::AiProviderLabel(ETAAiProvider::OpenAiApi), FString(TEXT("OpenAI API")));
	TestEqual(TEXT("label MailSocket"), UTASettingsSubsystem::AiProviderLabel(ETAAiProvider::MailSocket), FString(TEXT("MailSocket (agent)")));
	TestEqual(TEXT("label None"), UTASettingsSubsystem::AiProviderLabel(ETAAiProvider::None), FString(TEXT("None (static twin only)")));

	// First-run inference: Claude key, then OpenAI key, then MailSocket, else Claude.
	TestEqual(TEXT("infer: all set -> Claude"), UTASettingsSubsystem::InferProvider(true, true, true), ETAAiProvider::ClaudeApi);
	TestEqual(TEXT("infer: OpenAI + MailSocket -> OpenAI"), UTASettingsSubsystem::InferProvider(false, true, true), ETAAiProvider::OpenAiApi);
	TestEqual(TEXT("infer: MailSocket only"), UTASettingsSubsystem::InferProvider(false, false, true), ETAAiProvider::MailSocket);
	TestEqual(TEXT("infer: nothing -> Claude (so Settings shows what to fill in)"), UTASettingsSubsystem::InferProvider(false, false, false), ETAAiProvider::ClaudeApi);

	// Saved and restored through the ini (a "restart" drops the cache and re-reads the file).
	FTATestIsolation Isolation;
	UGameInstance* GI1 = NewObject<UGameInstance>();
	GI1->Init();
	UTASettingsSubsystem* Sub1 = GI1->GetSubsystem<UTASettingsSubsystem>();
	if (!TestNotNull(TEXT("settings 1"), Sub1)) { GI1->Shutdown(); return false; }
	FTASettingsData S = Sub1->GetSettings();
	S.AiProvider = ETAAiProvider::OpenAiApi;
	S.OpenAiModel = TEXT("gpt-test-model");
	Sub1->UpdateSettings(S);
	GI1->Shutdown();
	Isolation.SimulateRestart();

	UGameInstance* GI2 = NewObject<UGameInstance>();
	GI2->Init();
	UTASettingsSubsystem* Sub2 = GI2->GetSubsystem<UTASettingsSubsystem>();
	if (TestNotNull(TEXT("settings 2"), Sub2))
	{
		TestEqual(TEXT("provider restored"), Sub2->GetSettings().AiProvider, ETAAiProvider::OpenAiApi);
		TestEqual(TEXT("OpenAI model restored"), Sub2->GetSettings().OpenAiModel, FString(TEXT("gpt-test-model")));

		for (ETAAiProvider P : AllProviders)
		{
			FTASettingsData Each = Sub2->GetSettings();
			Each.AiProvider = P;
			Sub2->UpdateSettings(Each);
			Isolation.SimulateRestart();
			Sub2->LoadSettings();
			TestEqual(*FString::Printf(TEXT("restored after reload: %s"), *UTASettingsSubsystem::AiProviderToIni(P)), Sub2->GetSettings().AiProvider, P);
		}
	}
	FString IniText;
	FFileHelper::LoadFileToString(IniText, *Isolation.IniPath);
	TestTrue(TEXT("ini stores the provider as a word"), IniText.Contains(TEXT("AiProvider=None")));
	GI2->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAAiProviderInferTest,
	"TwinArchitect.Settings.AiProviderFirstRun",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAAiProviderInferTest::RunTest(const FString& Parameters)
{
	FTATestIsolation Isolation;

	// Seeding a game instance also saves a default provider to the ini; drop that so the next start is a true "first run".
	auto ForgetSavedProvider = [&Isolation]() { Isolation.ForgetSettings(); };

	// An install with an OpenAI key and no saved provider keeps working: it starts on OpenAI and saves that.
	{
		UGameInstance* Seed = NewObject<UGameInstance>();
		Seed->Init();
		Seed->GetSubsystem<UTASecretStore>()->Set(ETASecretId::OpenAiApiKey, TEXT("sk-test-openai-first-run"));
		Seed->Shutdown();
	}
	ForgetSavedProvider();
	UGameInstance* GI1 = NewObject<UGameInstance>();
	GI1->Init();
	UTASettingsSubsystem* Sub1 = GI1->GetSubsystem<UTASettingsSubsystem>();
	if (TestNotNull(TEXT("settings 1"), Sub1))
	{
		TestEqual(TEXT("first run: OpenAI key present -> OpenAI"), Sub1->GetSettings().AiProvider, ETAAiProvider::OpenAiApi);
	}
	TestTrue(TEXT("the choice was saved"), FPaths::FileExists(Isolation.IniPath));
	GI1->Shutdown();

	// MailSocket token only (default URL is set) -> MailSocket. Start from a fresh ini.
	ForgetSavedProvider();
	{
		UGameInstance* Seed = NewObject<UGameInstance>();
		Seed->Init();
		Seed->GetSubsystem<UTASecretStore>()->Clear(ETASecretId::OpenAiApiKey);
		Seed->GetSubsystem<UTASecretStore>()->Set(ETASecretId::MailSocketToken, TEXT("tok-test-first-run"));
		Seed->Shutdown();
	}
	ForgetSavedProvider();
	UGameInstance* GI2 = NewObject<UGameInstance>();
	GI2->Init();
	if (UTASettingsSubsystem* Sub2 = GI2->GetSubsystem<UTASettingsSubsystem>())
	{
		TestEqual(TEXT("first run: MailSocket token only -> MailSocket"), Sub2->GetSettings().AiProvider, ETAAiProvider::MailSocket);
	}
	GI2->Shutdown();
	return true;
}

// BT-58: the OpenAI key was never written under its own name, so it vanished on restart. All four secrets must persist.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAAllSecretsPersistTest,
	"TwinArchitect.Secrets.AllKeysPersist",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAAllSecretsPersistTest::RunTest(const FString& Parameters)
{
	FTATestIsolation Isolation;
	const FString Claude = TEXT("sk-ant-test-aaaa1111");
	const FString OpenAi = TEXT("sk-openai-test-bbbb2222");
	const FString Mail = TEXT("tok-test-cccc3333");
	const FString Arc = TEXT("arc-test-dddd4444");

	UGameInstance* GI1 = NewObject<UGameInstance>();
	GI1->Init();
	UTASecretStore* Store1 = GI1->GetSubsystem<UTASecretStore>();
	if (!TestNotNull(TEXT("store 1"), Store1)) { GI1->Shutdown(); return false; }
	Store1->Set(ETASecretId::ClaudeApiKey, Claude);
	Store1->Set(ETASecretId::OpenAiApiKey, OpenAi);
	Store1->Set(ETASecretId::MailSocketToken, Mail);
	Store1->Set(ETASecretId::ArcGisApiKey, Arc);
	GI1->Shutdown();

	UGameInstance* GI2 = NewObject<UGameInstance>();
	GI2->Init();
	UTASecretStore* Store2 = GI2->GetSubsystem<UTASecretStore>();
	if (!TestNotNull(TEXT("store 2"), Store2)) { GI2->Shutdown(); return false; }
	TestEqual(TEXT("Claude key persists"), Store2->Get(ETASecretId::ClaudeApiKey), Claude);
	TestEqual(TEXT("OpenAI key persists (and is not mixed up with another key)"), Store2->Get(ETASecretId::OpenAiApiKey), OpenAi);
	TestEqual(TEXT("MailSocket token persists"), Store2->Get(ETASecretId::MailSocketToken), Mail);
	TestEqual(TEXT("ArcGIS key persists"), Store2->Get(ETASecretId::ArcGisApiKey), Arc);
	TestTrue(TEXT("OpenAI Has()"), Store2->Has(ETASecretId::OpenAiApiKey));

	Store2->Clear(ETASecretId::OpenAiApiKey);
	GI2->Shutdown();

	UGameInstance* GI3 = NewObject<UGameInstance>();
	GI3->Init();
	if (UTASecretStore* Store3 = GI3->GetSubsystem<UTASecretStore>())
	{
		TestFalse(TEXT("cleared OpenAI key stays cleared"), Store3->Has(ETASecretId::OpenAiApiKey));
		TestTrue(TEXT("other keys untouched by the clear"), Store3->Has(ETASecretId::ClaudeApiKey) && Store3->Has(ETASecretId::MailSocketToken) && Store3->Has(ETASecretId::ArcGisApiKey));
	}
	GI3->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTANoSecretInSettingsTest,
	"TwinArchitect.Settings.NoSecretInSettings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTANoSecretInSettingsTest::RunTest(const FString& Parameters)
{
	FTATestIsolation Isolation;
	UGameInstance* GI = NewObject<UGameInstance>();
	GI->Init();
	UTASecretStore* Store = GI->GetSubsystem<UTASecretStore>();
	UTASettingsSubsystem* Sub = GI->GetSubsystem<UTASettingsSubsystem>();
	if (!TestNotNull(TEXT("store"), Store) || !TestNotNull(TEXT("settings"), Sub)) { GI->Shutdown(); return false; }

	Store->Set(ETASecretId::ClaudeApiKey, TEXT("sk-ant-LEAKCHECK-9999"));
	Store->Set(ETASecretId::OpenAiApiKey, TEXT("sk-openai-LEAKCHECK-8888"));
	Store->Set(ETASecretId::MailSocketToken, TEXT("tok-LEAKCHECK-7777"));
	FTASettingsData S = Sub->GetSettings();
	S.AiProvider = ETAAiProvider::OpenAiApi;
	Sub->UpdateSettings(S);

	FString IniText;
	FFileHelper::LoadFileToString(IniText, *Isolation.IniPath);
	TestFalse(TEXT("no secret in the settings ini"), IniText.Contains(TEXT("LEAKCHECK")));
	FString Json;
	FJsonObjectConverter::UStructToJsonObjectString(Sub->GetSettings(), Json);
	TestFalse(TEXT("no secret in the settings JSON"), Json.Contains(TEXT("LEAKCHECK")));
	TestTrue(TEXT("the provider choice itself is saved"), IniText.Contains(TEXT("AiProvider=OpenAI")));
	GI->Shutdown();
	return true;
}

// BT-58: dropdown, only the selected provider's fields, status line, show/hide, Clear confirmation, layout.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTASettingsProviderDropdownTest,
	"TwinArchitect.UI.SettingsProviderDropdown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTASettingsProviderDropdownTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	UTASettingsDialogWidget* Dialog = CreateWidget<UTASettingsDialogWidget>(World, UTASettingsDialogWidget::StaticClass());
	if (!TestNotNull(TEXT("dialog"), Dialog)) { return false; }
	TSharedRef<SWidget> Keep = Dialog->TakeWidget();

	UComboBoxString* Combo = Cast<UComboBoxString>(Dialog->WidgetTree->FindWidget(TEXT("ProviderCombo")));
	if (!TestNotNull(TEXT("provider dropdown"), Combo)) { return false; }
	TestEqual(TEXT("4 options"), Combo->GetOptionCount(), 4);
	TestEqual(TEXT("option 1"), Combo->GetOptionAtIndex(0), FString(TEXT("Claude API")));
	TestEqual(TEXT("option 2"), Combo->GetOptionAtIndex(1), FString(TEXT("OpenAI API")));
	TestEqual(TEXT("option 3"), Combo->GetOptionAtIndex(2), FString(TEXT("MailSocket (agent)")));
	TestEqual(TEXT("option 4"), Combo->GetOptionAtIndex(3), FString(TEXT("None (static twin only)")));
	TestEqual(TEXT("help text"), Dialog->GetProviderHelpText(), FString(TEXT("Choose where AI requests go. MailSocket sends them to an agent on your machine.")));
	const UTextBlock* ProviderLabel = Dialog->GetFieldLabel(Combo);
	TestTrue(TEXT("dropdown is labelled 'AI provider'"), ProviderLabel && ProviderLabel->GetText().ToString() == TEXT("AI provider"));

	// Only the selected provider's group is on screen.
	for (ETAAiProvider Selected : AllProviders)
	{
		Dialog->SelectProvider(Selected);
		TestEqual(TEXT("selection is reported"), Dialog->GetSelectedProvider(), Selected);
		for (ETAAiProvider Group : AllProviders)
		{
			TestEqual(*FString::Printf(TEXT("%s selected -> %s group %s"), *UTASettingsSubsystem::AiProviderToIni(Selected), *UTASettingsSubsystem::AiProviderToIni(Group), Selected == Group ? TEXT("visible") : TEXT("hidden")),
				Dialog->IsProviderGroupVisible(Group), Selected == Group);
		}
	}

	// Status line (no keys stored: this dialog has no game instance).
	Dialog->SelectProvider(ETAAiProvider::ClaudeApi);
	TestEqual(TEXT("status: Claude, no key"), Dialog->GetStatusLineText(), FString(TEXT("Claude API key not set")));
	Dialog->SelectProvider(ETAAiProvider::OpenAiApi);
	TestEqual(TEXT("status: OpenAI, no key"), Dialog->GetStatusLineText(), FString(TEXT("OpenAI API key not set")));
	Dialog->SelectProvider(ETAAiProvider::MailSocket);
	TestEqual(TEXT("status: MailSocket, no token"), Dialog->GetStatusLineText(), FString(TEXT("MailSocket app token not set")));
	Dialog->SelectProvider(ETAAiProvider::None);
	TestTrue(TEXT("status: None"), Dialog->GetStatusLineText().StartsWith(TEXT("No AI selected")));

	// A key typed but not yet saved already turns the status to "ready".
	Dialog->SelectProvider(ETAAiProvider::OpenAiApi);
	if (UEditableTextBox* OpenAiKey = Dialog->GetSecretBox(ETASecretId::OpenAiApiKey))
	{
		OpenAiKey->SetText(FText::FromString(TEXT("typed-key-1234")));
		Dialog->RefreshStatusLine();
		TestEqual(TEXT("status: OpenAI, typed key"), Dialog->GetStatusLineText(), FString(TEXT("OpenAI API ready · gpt-4o")));
		TestFalse(TEXT("the typed key is never echoed in the status line"), Dialog->GetStatusLineText().Contains(TEXT("typed-key")));
		OpenAiKey->SetText(FText::GetEmpty());
	}
	else
	{
		AddError(TEXT("OpenAI key box missing"));
	}

	// Show / hide.
	for (ETASecretId Id : { ETASecretId::ClaudeApiKey, ETASecretId::OpenAiApiKey, ETASecretId::MailSocketToken, ETASecretId::ArcGisApiKey })
	{
		TestFalse(TEXT("keys start hidden (dots)"), Dialog->IsKeyRevealed(Id));
		Dialog->SetKeyRevealed(Id, true);
		TestTrue(TEXT("Show reveals the text"), Dialog->IsKeyRevealed(Id));
		Dialog->SetKeyRevealed(Id, false);
		TestFalse(TEXT("Hide goes back to dots"), Dialog->IsKeyRevealed(Id));
	}

	// Clear asks first; only one confirmation at a time; switching provider closes it.
	Dialog->RequestClearSecret(ETASecretId::OpenAiApiKey);
	TestTrue(TEXT("OpenAI confirm shown"), Dialog->IsClearConfirmVisible(ETASecretId::OpenAiApiKey));
	Dialog->RequestClearSecret(ETASecretId::ClaudeApiKey);
	TestFalse(TEXT("previous confirm closed"), Dialog->IsClearConfirmVisible(ETASecretId::OpenAiApiKey));
	TestTrue(TEXT("Claude confirm shown"), Dialog->IsClearConfirmVisible(ETASecretId::ClaudeApiKey));
	Dialog->CancelClearSecret();
	TestFalse(TEXT("Keep closes the confirm"), Dialog->IsClearConfirmVisible(ETASecretId::ClaudeApiKey));
	Dialog->RequestClearSecret(ETASecretId::ClaudeApiKey);
	Dialog->SelectProvider(ETAAiProvider::MailSocket);
	TestFalse(TEXT("switching provider closes the confirm"), Dialog->IsClearConfirmVisible(ETASecretId::ClaudeApiKey));
	Dialog->ConfirmClearSecret(); // nothing pending: must not crash

	// MailSocket URL rules apply only while MailSocket is selected.
	Dialog->SelectProvider(ETAAiProvider::MailSocket);
	UEditableTextBox* Ws = Dialog->GetMailSocketWsBox();
	if (TestNotNull(TEXT("MailSocket URL box"), Ws))
	{
		FString Error;
		Ws->SetText(FText::FromString(TEXT("ws://example.com:8765")));
		TestFalse(TEXT("plain ws to another host is refused"), Dialog->ValidateDraft(Error));
		TestTrue(TEXT("the refusal explains itself"), Error.Contains(TEXT("localhost")));
		Ws->SetText(FText::FromString(TEXT("ws://127.0.0.1:8765")));
		TestTrue(TEXT("local ws is fine"), Dialog->ValidateDraft(Error));
		Ws->SetText(FText::FromString(TEXT("wss://broker.example.com")));
		TestTrue(TEXT("wss is fine"), Dialog->ValidateDraft(Error));
		Ws->SetText(FText::FromString(TEXT("https://broker.example.com")));
		TestFalse(TEXT("an http(s) URL is not a WebSocket URL"), Dialog->ValidateDraft(Error));
		Ws->SetText(FText::FromString(TEXT("ws://example.com:8765")));
		Dialog->SelectProvider(ETAAiProvider::ClaudeApi);
		TestTrue(TEXT("a bad MailSocket URL does not block saving while Claude is selected"), Dialog->ValidateDraft(Error));
	}

	// Layout: footer outside the scroll box; every input / dropdown is 36 px; every text uses a theme size.
	if (UWidget* Save = Dialog->WidgetTree->FindWidget(TEXT("SaveBtn")))
	{
		bool bInsideScroll = false;
		for (const UWidget* P = Save->GetParent(); P; P = P->GetParent()) { bInsideScroll |= P->IsA<UScrollBox>(); }
		TestFalse(TEXT("Save is outside the scrolling body (always visible)"), bInsideScroll);
	}
	else
	{
		AddError(TEXT("Save button missing"));
	}
	int32 Inputs = 0, WrongHeight = 0, WrongText = 0;
	Dialog->WidgetTree->ForEachWidget([&](UWidget* W)
	{
		if (W->IsA<UEditableTextBox>() || W->IsA<UComboBoxString>())
		{
			++Inputs;
			const USizeBox* Holder = Cast<USizeBox>(W->GetParent());
			if (!Holder || !FMath::IsNearlyEqual(Holder->GetHeightOverride(), 36.f)) { ++WrongHeight; }
		}
		if (const UTextBlock* TB = Cast<UTextBlock>(W))
		{
			const int32 Size = TB->GetFont().Size;
			if (Size != UTAUITheme::TextSizeTitle && Size != UTAUITheme::TextSizeBody && Size != UTAUITheme::TextSizeCaption) { ++WrongText; }
		}
	});
	// 11 AI / map / graphics inputs + the 3D city layer's dropdown, URL box and key box.
	TestEqual(TEXT("16 inputs (BT-141 added the Appearance dropdown, then the building highlight shape dropdown)"), Inputs, 16);
	TestEqual(TEXT("every input and dropdown sits in a 36 px holder"), WrongHeight, 0);
	TestEqual(TEXT("every text uses a theme size (no 24 pt default)"), WrongText, 0);

	// Input look: theme border, radius 6, 1 px.
	if (const UEditableTextBox* Box = Dialog->GetOpenAiModelBox())
	{
		const FSlateBrushOutlineSettings& Outline = Box->WidgetStyle.BackgroundImageNormal.OutlineSettings;
		TestTrue(TEXT("input outline is the theme border colour"), Outline.Color.GetSpecifiedColor().Equals(GetDefault<UTAUITheme>()->Border, 0.01f));
		TestTrue(TEXT("input corner radius 6"), FMath::IsNearlyEqual(static_cast<float>(Outline.CornerRadii.X), 6.f));
		TestTrue(TEXT("input outline width 1"), FMath::IsNearlyEqual(static_cast<float>(Outline.Width), 1.f));
	}
	return true;
}

// BT-58: Test connection builds one safe request per provider.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAConnectionRequestTest,
	"TwinArchitect.AI.ConnectionTest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAConnectionRequestTest::RunTest(const FString& Parameters)
{
	FTASettingsData S;

	const FString ClaudeKey = TEXT("sk-ant-TEST-KEY-1");
	FTAConnectionRequest Claude = FTAAiConnectionTest::MakeRequest(ETAAiProvider::ClaudeApi, ClaudeKey, S);
	TestTrue(TEXT("Claude request valid"), Claude.IsValid());
	TestEqual(TEXT("Claude URL"), Claude.Url, FString(TEXT("https://api.anthropic.com/v1/models")));
	TestEqual(TEXT("Claude key goes in x-api-key"), Claude.Headers.FindRef(TEXT("x-api-key")), ClaudeKey);
	TestTrue(TEXT("Claude version header"), Claude.Headers.Contains(TEXT("anthropic-version")));
	TestFalse(TEXT("the key is never in the URL"), Claude.Url.Contains(ClaudeKey));
	TestEqual(TEXT("surrounding spaces in a pasted key are dropped"), FTAAiConnectionTest::MakeRequest(ETAAiProvider::ClaudeApi, TEXT("  abc  "), S).Headers.FindRef(TEXT("x-api-key")), FString(TEXT("abc")));
	const FTAConnectionRequest NoKey = FTAAiConnectionTest::MakeRequest(ETAAiProvider::ClaudeApi, TEXT("   "), S);
	TestFalse(TEXT("Claude without a key cannot run"), NoKey.IsValid());
	TestEqual(TEXT("Claude missing-key message"), NoKey.Error, FString(TEXT("Enter the Claude API key first")));

	const FString OpenAiKey = TEXT("sk-openai-TEST-KEY-2");
	FTAConnectionRequest OpenAi = FTAAiConnectionTest::MakeRequest(ETAAiProvider::OpenAiApi, OpenAiKey, S);
	TestTrue(TEXT("OpenAI request valid"), OpenAi.IsValid());
	TestEqual(TEXT("OpenAI URL"), OpenAi.Url, FString(TEXT("https://api.openai.com/v1/models")));
	TestEqual(TEXT("OpenAI key goes in a Bearer header"), OpenAi.Headers.FindRef(TEXT("Authorization")), FString(TEXT("Bearer ")) + OpenAiKey);
	TestFalse(TEXT("the OpenAI key is never in the URL"), OpenAi.Url.Contains(OpenAiKey));
	TestEqual(TEXT("OpenAI missing-key message"), FTAAiConnectionTest::MakeRequest(ETAAiProvider::OpenAiApi, TEXT(""), S).Error, FString(TEXT("Enter the OpenAI API key first")));

	// MailSocket: the app gateway WebSocket (APP_AUTH), not an HTTP endpoint. The token goes only into the APP_AUTH frame.
	S.MailSocketWsUrl = TEXT("ws://127.0.0.1:8765");
	S.MailSocketApp = TEXT("twinarchitect");
	FTAConnectionRequest Mail = FTAAiConnectionTest::MakeRequest(ETAAiProvider::MailSocket, TEXT("tok-never-in-url"), S);
	TestTrue(TEXT("local MailSocket request valid"), Mail.IsValid());
	TestEqual(TEXT("MailSocket test targets the gateway WebSocket"), Mail.Url, FString(TEXT("ws://127.0.0.1:8765")));
	TestEqual(TEXT("no headers (the token is sent in APP_AUTH)"), Mail.Headers.Num(), 0);
	TestFalse(TEXT("the token is never in the URL"), Mail.Url.Contains(TEXT("tok-never-in-url")));
	TestEqual(TEXT("missing token message"), FTAAiConnectionTest::MakeRequest(ETAAiProvider::MailSocket, TEXT("  "), S).Error, FString(TEXT("Enter the MailSocket app token first")));
	S.MailSocketWsUrl = TEXT("wss://broker.example.com");
	TestEqual(TEXT("wss broker"), FTAAiConnectionTest::MakeRequest(ETAAiProvider::MailSocket, TEXT("t"), S).Url, FString(TEXT("wss://broker.example.com")));
	S.MailSocketWsUrl = TEXT("ws://example.com:8765");
	const FTAConnectionRequest Remote = FTAAiConnectionTest::MakeRequest(ETAAiProvider::MailSocket, TEXT("t"), S);
	TestFalse(TEXT("plain ws to a remote host is refused"), Remote.IsValid());
	TestTrue(TEXT("refusal mentions wss"), Remote.Error.Contains(TEXT("wss")));
	S.MailSocketWsUrl = TEXT("http://127.0.0.1:8766");
	TestFalse(TEXT("an http URL is not a WebSocket URL"), FTAAiConnectionTest::MakeRequest(ETAAiProvider::MailSocket, TEXT("t"), S).IsValid());
	S.MailSocketWsUrl = TEXT("ws://127.0.0.1:8765");
	S.MailSocketApp = TEXT("Bad Name!");
	TestTrue(TEXT("a bad app name is refused"), FTAAiConnectionTest::MakeRequest(ETAAiProvider::MailSocket, TEXT("t"), S).Error.Contains(TEXT("app name")));
	S.MailSocketApp = TEXT("twinarchitect");
	S.MailSocketWsUrl.Empty();
	TestEqual(TEXT("empty URL message"), FTAAiConnectionTest::MakeRequest(ETAAiProvider::MailSocket, TEXT("t"), S).Error, FString(TEXT("Enter the MailSocket WebSocket URL first")));
	TestFalse(TEXT("None cannot be tested"), FTAAiConnectionTest::MakeRequest(ETAAiProvider::None, TEXT("x"), S).IsValid());

	// One-line results.
	TestEqual(TEXT("200 Claude"), FTAAiConnectionTest::Interpret(ETAAiProvider::ClaudeApi, 200, true), FString(TEXT("Claude API key accepted")));
	TestEqual(TEXT("200 OpenAI"), FTAAiConnectionTest::Interpret(ETAAiProvider::OpenAiApi, 200, true), FString(TEXT("OpenAI API key accepted")));
	TestEqual(TEXT("200 MailSocket"), FTAAiConnectionTest::Interpret(ETAAiProvider::MailSocket, 200, true), FString(TEXT("MailSocket connected")));
	TestEqual(TEXT("401 OpenAI"), FTAAiConnectionTest::Interpret(ETAAiProvider::OpenAiApi, 401, true), FString(TEXT("OpenAI API key rejected (HTTP 401)")));
	TestEqual(TEXT("403 Claude"), FTAAiConnectionTest::Interpret(ETAAiProvider::ClaudeApi, 403, true), FString(TEXT("Claude API key rejected (HTTP 403)")));
	TestTrue(TEXT("429"), FTAAiConnectionTest::Interpret(ETAAiProvider::ClaudeApi, 429, true).Contains(TEXT("rate limit")));
	TestEqual(TEXT("500"), FTAAiConnectionTest::Interpret(ETAAiProvider::ClaudeApi, 500, true), FString(TEXT("Claude API answered HTTP 500")));
	TestTrue(TEXT("no answer"), FTAAiConnectionTest::Interpret(ETAAiProvider::MailSocket, 0, false).Contains(TEXT("did not answer")));
	TestTrue(TEXT("IsSuccess 204"), FTAAiConnectionTest::IsSuccess(204, true));
	TestFalse(TEXT("IsSuccess 401"), FTAAiConnectionTest::IsSuccess(401, true));
	TestFalse(TEXT("IsSuccess offline"), FTAAiConnectionTest::IsSuccess(200, false));

	// A request that cannot be built reports back at once, without any network call.
	bool bDone = false, bOk = true;
	FString Message;
	FTAAiConnectionTest::Run(ETAAiProvider::ClaudeApi, FString(), FTASettingsData(), [&](bool InOk, const FString& InMsg) { bDone = true; bOk = InOk; Message = InMsg; });
	TestTrue(TEXT("invalid request answers synchronously"), bDone);
	TestFalse(TEXT("and reports failure"), bOk);
	TestEqual(TEXT("with the reason"), Message, FString(TEXT("Enter the Claude API key first")));
	return true;
}
