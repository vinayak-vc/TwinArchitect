#include "Misc/AutomationTest.h"
#include "Engine/GameInstance.h"
#include "UI/TAFriendlyError.h"
#include "UI/TAToastSubsystem.h"

// BT-139: friendly errors: plain words, one fix button, no jargon, no secrets, no paths.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAFriendlyErrorRulesTest, "TwinArchitect.FriendlyError.Rules", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAFriendlyErrorRulesTest::RunTest(const FString& Parameters)
{
	struct FCase { const TCHAR* Raw; bool bError; ETAToastFix Fix; bool bRewritten; };
	const FCase Cases[] = {
		{ TEXT("HTTP 401 from the API"),                                  true,  ETAToastFix::OpenSettings,  true },
		{ TEXT("Anthropic request failed: HTTP 403"),                     true,  ETAToastFix::OpenSettings,  true },
		{ TEXT("HTTP 429: rate limit reached"),                           true,  ETAToastFix::None,          true },
		{ TEXT("HTTP 503 service unavailable"),                           true,  ETAToastFix::None,          true },
		{ TEXT("Request timed out after 180 s"),                          true,  ETAToastFix::None,          true },
		{ TEXT("Invalid JSON response"),                                  true,  ETAToastFix::OpenSettings,  true },
		{ TEXT("Missing choices"),                                        true,  ETAToastFix::OpenSettings,  true },
		{ TEXT("stream error"),                                           true,  ETAToastFix::OpenSettings,  true },
		{ TEXT("The MailSocket agent's answer holds no JSON building spec"), true, ETAToastFix::OpenSettings, true },
		{ TEXT("The ArcGIS map is not ready"),                            false, ETAToastFix::None,          true },
		{ TEXT("Could not write the CSV summary"),                        true,  ETAToastFix::None,          true },
		// Already plain: kept, with a fix button where there is one.
		{ TEXT("Enter the Claude API key first"),                         true,  ETAToastFix::OpenSettings,  false },
		{ TEXT("No AI provider selected"),                                true,  ETAToastFix::OpenSettings,  false },
		{ TEXT("This is not a valid GeoJSON file (it is cut off or has extra text after the end)."), true, ETAToastFix::OpenLayers, false },
		{ TEXT("The model library is not available."),                    true,  ETAToastFix::OpenModels,    false },
		{ TEXT("Describe what to build first."),                          true,  ETAToastFix::OpenAiBuilder, false },
		// Nothing to fix and nothing technical: untouched.
		{ TEXT("Could not read a location there - zoom in or click on the map ground."), false, ETAToastFix::None, false },
		{ TEXT("Flood simulation finished"),                              false, ETAToastFix::None,          false },
	};
	for (const FCase& C : Cases)
	{
		const FTAFriendlyError F = FTAFriendlyError::Translate(C.Raw, C.bError);
		TestEqual(*FString::Printf(TEXT("fix for '%s'"), C.Raw), F.Fix, C.Fix);
		TestEqual(*FString::Printf(TEXT("rewritten for '%s'"), C.Raw), F.bRewritten, C.bRewritten);
		TestFalse(*FString::Printf(TEXT("text for '%s' is never empty"), C.Raw), F.Text.IsEmpty());
		TestEqual(*FString::Printf(TEXT("a fix always has a label and only a fix does ('%s')"), C.Raw), F.Fix != ETAToastFix::None, !F.FixLabel.IsEmpty());
		if (!C.bRewritten) { TestEqual(*FString::Printf(TEXT("a plain message is kept: '%s'"), C.Raw), F.Text, FString(C.Raw)); }
		const FTAFriendlyError Again = FTAFriendlyError::Translate(F.Text, C.bError);
		TestEqual(*FString::Printf(TEXT("translating twice changes nothing ('%s')"), C.Raw), Again.Text, F.Text);
	}

	// A technical error with no rule becomes the generic sentence; a warning with the same text is only redacted.
	const FTAFriendlyError Tech = FTAFriendlyError::Translate(TEXT("EXCEPTION_ACCESS_VIOLATION reading 0x0000000000000008 in UTAThing::Run"), true);
	TestTrue(TEXT("generic sentence"), Tech.bRewritten && Tech.Text.Contains(TEXT("Something went wrong")) && Tech.Fix == ETAToastFix::None);
	TestFalse(TEXT("a warning is not made generic"), FTAFriendlyError::Translate(TEXT("Failed to do a thing"), false).bRewritten);

	// Every text and label the rules can produce is plain: none of the jargon words.
	const TCHAR* Jargon[] = { TEXT("JSON"), TEXT("HTTP"), TEXT("nullptr"), TEXT("exception"), TEXT("0x"), TEXT("::"), TEXT("token"), TEXT("WebSocket"), TEXT("endpoint"), TEXT("stream"), TEXT("stack"), TEXT("API") };
	for (const FString& T : FTAFriendlyError::AllRewrittenTexts())
	{
		TestTrue(TEXT("a rewritten text is a real sentence or label"), T.Len() >= 6);
		for (const TCHAR* J : Jargon) { TestFalse(*FString::Printf(TEXT("'%s' has no jargon word '%s'"), *T, J), T.Contains(J, ESearchCase::IgnoreCase)); }
	}

	// Robustness.
	TestEqual(TEXT("empty stays empty"), FTAFriendlyError::Translate(TEXT(""), true).Text, FString());
	const FString Long = FString::ChrN(20000, TEXT('a')) + TEXT(" HTTP 500");
	TestTrue(TEXT("a very long message does not crash and is rewritten"), FTAFriendlyError::Translate(Long, true).bRewritten);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAFriendlyErrorRedactTest, "TwinArchitect.FriendlyError.Redact", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAFriendlyErrorRedactTest::RunTest(const FString& Parameters)
{
	const FString Key = TEXT("sk-ABCDEF1234567890abcdefXYZ");
	const FString Long = TEXT("AbCdEfGhIjKlMnOpQrStUvWxYz0123456789AbCdEfGh");
	struct FCase { FString Raw; FString MustNotContain; };
	const FCase Cases[] = {
		{ TEXT("Rejected key ") + Key + TEXT(" by the server"), Key },
		{ TEXT("Authorization: Bearer ") + Long, Long },
		{ TEXT("failed with api_key=hunter2hunter2 and more"), TEXT("hunter2") },
		{ TEXT("a long secret ") + Long + TEXT(" in the text"), Long },
		{ TEXT("Could not read C:\\Users\\Some Name\\Documents\\roads.geojson now"), TEXT("Some Name") },
		{ TEXT("Could not read C:\\Users\\Some Name\\Documents\\roads.geojson now"), TEXT("Users") },
		{ TEXT("Folder D:/Projects/My Twin/Saved/Exports is read-only"), TEXT("My Twin") },
		{ TEXT("Cannot open /Users/someone/file.glb"), TEXT("someone") },
	};
	for (const FCase& C : Cases)
	{
		TestFalse(*FString::Printf(TEXT("'%s' is removed from '%s'"), *C.MustNotContain, *C.Raw), FTAFriendlyError::Redact(C.Raw).Contains(C.MustNotContain));
		// The same through Translate: whatever rule fires, the text on screen has no secret or path.
		TestFalse(TEXT("and also from the translated text"), FTAFriendlyError::Translate(C.Raw, true).Text.Contains(C.MustNotContain));
	}
	TestEqual(TEXT("ordinary text is untouched"), FTAFriendlyError::Redact(TEXT("Pick a place on the map first.")), FString(TEXT("Pick a place on the map first.")));
	TestEqual(TEXT("a short word with a slash is untouched"), FTAFriendlyError::Redact(TEXT("input/output")), FString(TEXT("input/output")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAFriendlyErrorToastTest, "TwinArchitect.FriendlyError.Toast", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAFriendlyErrorToastTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>();
	UTAToastSubsystem* Toast = NewObject<UTAToastSubsystem>(GI);
	if (!TestNotNull(TEXT("toast subsystem"), Toast)) { return false; }
	ETAToastFix Handled = ETAToastFix::None;
	int32 Calls = 0;
	Toast->FixHandler = [&](ETAToastFix F) { Handled = F; ++Calls; };

	const FGuid Info = Toast->Show(TEXT("HTTP 401 shown as info stays as it is"), ETAToastKind::Info);
	const FGuid Err = Toast->Show(TEXT("HTTP 401 from the API"), ETAToastKind::Error);
	TestEqual(TEXT("two toasts"), Toast->GetActiveToasts().Num(), 2);
	TestEqual(TEXT("an info toast is untouched"), Toast->GetActiveToasts()[0].Text, FString(TEXT("HTTP 401 shown as info stays as it is")));
	TestTrue(TEXT("and has no fix"), Toast->GetActiveToasts()[0].Fix == ETAToastFix::None);
	TestFalse(TEXT("an error toast shows plain words"), Toast->GetActiveToasts()[1].Text.Contains(TEXT("HTTP")));
	TestTrue(TEXT("with the Settings fix"), Toast->GetActiveToasts()[1].Fix == ETAToastFix::OpenSettings && !Toast->GetActiveToasts()[1].FixLabel.IsEmpty());

	TestFalse(TEXT("a toast without a fix cannot be fixed"), Toast->RequestFix(Info));
	TestEqual(TEXT("and the handler was not called"), Calls, 0);
	TestTrue(TEXT("the fix runs"), Toast->RequestFix(Err));
	TestTrue(TEXT("the handler got the right action once"), Handled == ETAToastFix::OpenSettings && Calls == 1);
	TestEqual(TEXT("the toast is gone"), Toast->GetActiveToasts().Num(), 1);
	TestFalse(TEXT("a second request does nothing"), Toast->RequestFix(Err));
	TestEqual(TEXT("the handler is not called again"), Calls, 1);
	TestFalse(TEXT("an unknown toast id does nothing"), Toast->RequestFix(FGuid::NewGuid()));
	return true;
}
