#include "Misc/AutomationTest.h"
#include "AI/TAClaudeApiProvider.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAClaudeApiTest,
	"TwinArchitect.AI.ClaudeApi",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAClaudeApiTest::RunTest(const FString& Parameters)
{
	FTABuildRequest Req;
	Req.Prompt = TEXT("18 storey twin tower with helipad");
	FTASettingsData Settings;
	const FString Payload = FTAClaudeApiProvider::BuildRequestPayload(Req, Settings);

	TestTrue(TEXT("Has max_tokens 16000"), Payload.Contains(TEXT("16000")));
	TestTrue(TEXT("Has fallbacks default"), Payload.Contains(TEXT("fallbacks")));
	TestTrue(TEXT("Has output_config"), Payload.Contains(TEXT("output_config")));
	TestFalse(TEXT("No temperature"), Payload.Contains(TEXT("\"temperature\"")));
	TestFalse(TEXT("No thinking"), Payload.Contains(TEXT("\"thinking\"")));

	FTABuildResult RefusalRes;
	FTAClaudeApiProvider::ParseResponseBody(200, TEXT("{\"stop_reason\":\"refusal\"}"), RefusalRes);
	TestEqual(TEXT("Refusal status"), RefusalRes.Status, ETABuildResultStatus::Refused);
	TestEqual(TEXT("Refusal message"), RefusalRes.Reason, FString(TEXT("Claude declined this request")));

	FTABuildResult MaxTokRes;
	FTAClaudeApiProvider::ParseResponseBody(200, TEXT("{\"stop_reason\":\"max_tokens\"}"), MaxTokRes);
	TestEqual(TEXT("MaxTokens status"), MaxTokRes.Status, ETABuildResultStatus::Failed);

	FTABuildResult ErrRes;
	FTAClaudeApiProvider::ParseResponseBody(401, TEXT("{}"), ErrRes);
	TestEqual(TEXT("401 status"), ErrRes.Status, ETABuildResultStatus::Failed);
	TestTrue(TEXT("401 reason"), ErrRes.Reason.Contains(TEXT("401")));

	FTABuildRequest ImgReq;
	ImgReq.Prompt = TEXT("Twisted tower");
	FTAAttachment Att;
	Att.MediaType = TEXT("image/jpeg");
	Att.Base64Data = TEXT("QUJD");
	ImgReq.Attachments.Add(Att);
	const FString ImgPayload = FTAClaudeApiProvider::BuildRequestPayload(ImgReq, FTASettingsData());
	TestFalse(TEXT("Payload non-empty"), ImgPayload.IsEmpty());
	TestTrue(TEXT("Payload has image block"), ImgPayload.Contains(TEXT("\"image\"")) && ImgPayload.Contains(TEXT("\"QUJD\"")));

	return true;
}
