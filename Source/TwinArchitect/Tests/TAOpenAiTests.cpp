#include "Misc/AutomationTest.h"
#include "AI/TAChatService.h"
#include "AI/TAOpenAiProvider.h"
#include "AI/TASpecValidator.h"
#include "Dom/JsonObject.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAOpenAiProviderTest, "TwinArchitect.AI.OpenAiProvider",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAOpenAiProviderTest::RunTest(const FString& Parameters)
{
	FTABuildRequest Req;
	Req.Prompt = TEXT("20-floor crystal tower");
	const FString Body = FTAOpenAiProvider::BuildRequestBody(Req, TEXT("gpt-4o"));
	TestTrue(TEXT("Payload has model"), Body.Contains(TEXT("\"gpt-4o\"")));
	TestTrue(TEXT("Payload has json_schema"), Body.Contains(TEXT("\"json_schema\"")));
	TestTrue(TEXT("Payload has building_spec"), Body.Contains(TEXT("\"building_spec\"")));
	TestTrue(TEXT("Payload has messages"), Body.Contains(TEXT("\"messages\"")));

	// The schema sent to OpenAI must use exactly the validator's keys, all required (strict mode).
	TSharedPtr<FJsonObject> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Body);
	if (!TestTrue(TEXT("Payload is JSON"), FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid())) { return false; }
	const TSharedPtr<FJsonObject> Schema = Root->GetObjectField(TEXT("response_format"))->GetObjectField(TEXT("json_schema"))->GetObjectField(TEXT("schema"));
	if (!TestTrue(TEXT("Schema present"), Schema.IsValid())) { return false; }
	TestFalse(TEXT("additionalProperties false"), Schema->GetBoolField(TEXT("additionalProperties")));
	TSet<FString> Required;
	for (const TSharedPtr<FJsonValue>& V : Schema->GetArrayField(TEXT("required"))) { Required.Add(V->AsString()); }
	const TSharedPtr<FJsonObject> Props = Schema->GetObjectField(TEXT("properties"));
	for (const TPair<FString, TSharedPtr<FJsonValue>>& P : Props->Values)
	{
		TestTrue(FString::Printf(TEXT("'%s' is required"), *P.Key), Required.Contains(P.Key));
	}
	TestEqual(TEXT("required == properties"), Required.Num(), Props->Values.Num());
	for (const TCHAR* Key : { TEXT("floorHeight"), TEXT("setbackEvery"), TEXT("setbackStep"), TEXT("twistDegrees"), TEXT("helipad"),
		TEXT("towerCount"), TEXT("towerSpacing"), TEXT("skyGardenFloors"), TEXT("podiumScale"), TEXT("leanDegrees"),
		TEXT("bulgeAmount"), TEXT("crystalFacets"), TEXT("rotationDeg"), TEXT("summary") })
	{
		TestTrue(FString::Printf(TEXT("schema has validator key %s"), Key), Props->HasField(Key));
	}
	for (const TCHAR* Old : { TEXT("floorHeightM"), TEXT("setbackFloor"), TEXT("twistDeg"), TEXT("hasHelipad") })
	{
		TestFalse(FString::Printf(TEXT("old key %s gone"), Old), Props->HasField(Old));
	}

	FTABuildRequest ImgReq;
	ImgReq.Prompt = TEXT("Match this facade");
	FTAAttachment Att;
	Att.MediaType = TEXT("image/png");
	Att.Base64Data = TEXT("AAAA");
	ImgReq.Attachments.Add(Att);
	TestTrue(TEXT("Payload has image_url"), FTAOpenAiProvider::BuildRequestBody(ImgReq, TEXT("gpt-4o")).Contains(TEXT("\"image_url\"")));

	FString Delta;
	bool bDone = false;
	TestTrue(TEXT("SSE delta parses"), FTAOpenAiProvider::ParseSseDelta(TEXT("data: {\"choices\":[{\"delta\":{\"content\":\"Hello\"}}]}"), Delta, bDone));
	TestEqual(TEXT("SSE delta text"), Delta, FString(TEXT("Hello")));
	TestFalse(TEXT("SSE not done"), bDone);
	TestTrue(TEXT("SSE [DONE] parses"), FTAOpenAiProvider::ParseSseDelta(TEXT("data: [DONE]"), Delta, bDone));
	TestTrue(TEXT("SSE bDone true"), bDone);

	TestTrue(TEXT("Allows https://api.openai.com"), FTAOpenAiProvider::IsAllowedUrl(TEXT("https://api.openai.com/v1/chat/completions")));
	TestFalse(TEXT("Rejects http://"), FTAOpenAiProvider::IsAllowedUrl(TEXT("http://api.openai.com/v1/chat/completions")));
	TestFalse(TEXT("Rejects other host"), FTAOpenAiProvider::IsAllowedUrl(TEXT("https://example.com/v1/chat/completions")));

	TestEqual(TEXT("401 mapped"), FTAOpenAiProvider::MapHttpError(401), FString(TEXT("OpenAI key rejected")));
	TestEqual(TEXT("429 mapped"), FTAOpenAiProvider::MapHttpError(429), FString(TEXT("OpenAI rate limit — try again")));
	TestEqual(TEXT("0 mapped"), FTAOpenAiProvider::MapHttpError(0), FString(TEXT("OpenAI request timed out")));

	// The fixture uses the real keys; the parsed values must actually land in the spec.
	const FString Fixture = TEXT("{\"choices\":[{\"message\":{\"content\":\"{\\\"form\\\":\\\"Crystal\\\",\\\"floors\\\":20,\\\"podiumFloors\\\":3,\\\"floorHeight\\\":3.8,\\\"twistDegrees\\\":0,\\\"helipad\\\":true,\\\"towerCount\\\":1}\"}}]}");
	FTABuildingSpec Spec;
	FString Err;
	TestTrue(TEXT("ParseResponseJson succeeds"), FTAOpenAiProvider::ParseResponseJson(Fixture, Spec, Err));
	TestEqual(TEXT("Parsed floors == 20"), Spec.Floors, 20);
	TestEqual(TEXT("Parsed floorHeight == 3.8"), Spec.FloorHeight, 3.8f, 0.001f);
	TestTrue(TEXT("Parsed helipad"), Spec.bHelipad);
	TestEqual(TEXT("Parsed form"), Spec.Form, ETABuildingForm::Crystal);

	// Failure (timeout = code 0) reports Failed so the chain falls through to the static twin.
	const FTABuildResult Timeout = FTAOpenAiProvider::MakeResult(false, 0, FString());
	TestEqual(TEXT("timeout → Failed"), Timeout.Status, ETABuildResultStatus::Failed);
	const FTABuildResult Ok = FTAOpenAiProvider::MakeResult(true, 200, Fixture);
	TestEqual(TEXT("200 → Success"), Ok.Status, ETABuildResultStatus::Success);
	TestEqual(TEXT("source OpenAI"), Ok.Source, ETASpecSource::OpenAiApi);
	return true;
}

namespace
{
	/** Collects every log line written while it is attached. */
	class FTALogCapture : public FOutputDevice
	{
	public:
		FTALogCapture() { GLog->AddOutputDevice(this); }
		virtual ~FTALogCapture() override { GLog->RemoveOutputDevice(this); }
		virtual void Serialize(const TCHAR* V, ELogVerbosity::Type, const FName&) override { FScopeLock L(&Lock); Text += V; Text += TEXT("\n"); }
		FString Get() { FScopeLock L(&Lock); return Text; }
	private:
		FCriticalSection Lock;
		FString Text;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAOpenAiNoSecretLogTest, "TwinArchitect.AI.OpenAiKeyNeverLogged",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAOpenAiNoSecretLogTest::RunTest(const FString& Parameters)
{
	const FString FakeKey = TEXT("sk-test-NOT-A-REAL-KEY-7f3a91");
	const FString Prompt = TEXT("PROMPT-MARKER-tower-by-the-sea");
	FTALogCapture Capture;
	{
		FTABuildRequest Req;
		Req.Prompt = Prompt;
		// Everything BuildAsync does except the network send: build the body, create the request, handle replies.
		TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> Http = FTAOpenAiProvider::CreateHttpRequest(FakeKey, FTAOpenAiProvider::BuildRequestBody(Req, TEXT("gpt-4o")), false);
		TestTrue(TEXT("request created"), Http.IsValid());
		FTAOpenAiProvider::MakeResult(true, 401, TEXT("{\"error\":{\"message\":\"Incorrect API key provided: sk-test-NOT-A-REAL-KEY-7f3a91\"}}"));
		FTAOpenAiProvider::MakeResult(true, 200, TEXT("{\"choices\":[{\"message\":{\"content\":\"not json\"}}]}"));
		TArray<FTAChatTurn> History = { { true, Prompt } };
		FTAOpenAiProvider::CreateHttpRequest(FakeKey, FTAChatService::BuildOpenAiPayload(TEXT("gpt-4o"), TEXT("sys"), History), true);
	}
	GLog->Flush();
	const FString Logged = Capture.Get();
	TestTrue(TEXT("something was logged"), Logged.Contains(TEXT("OpenAI")));
	TestFalse(TEXT("API key never logged"), Logged.Contains(FakeKey));
	TestFalse(TEXT("prompt never logged"), Logged.Contains(Prompt));
	TestFalse(TEXT("empty key → no request"), FTAOpenAiProvider::CreateHttpRequest(FString(), TEXT("{}"), false).IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAOpenAiChatTest, "TwinArchitect.Chat.OpenAi",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAOpenAiChatTest::RunTest(const FString& Parameters)
{
	const FString Url = TEXT("http://127.0.0.1:8766");
	TestEqual(TEXT("claude selected"), FTAChatService::ResolveBackend(ETAAiProvider::ClaudeApi, true, true, true, Url), ETAChatBackend::ClaudeApi);
	TestEqual(TEXT("openai selected + key"), FTAChatService::ResolveBackend(ETAAiProvider::OpenAiApi, true, true, true, Url), ETAChatBackend::OpenAi);
	TestEqual(TEXT("openai selected, no key"), FTAChatService::ResolveBackend(ETAAiProvider::OpenAiApi, true, false, true, Url), ETAChatBackend::None);
	TestEqual(TEXT("mailsocket selected"), FTAChatService::ResolveBackend(ETAAiProvider::MailSocket, false, false, true, Url), ETAChatBackend::MailSocket);
	TestEqual(TEXT("none selected"), FTAChatService::ResolveBackend(ETAAiProvider::None, true, true, true, Url), ETAChatBackend::None);

	TArray<FTAChatTurn> History = { { true, TEXT("hi") }, { false, TEXT("hello") }, { true, TEXT("how tall?") } };
	const FString Payload = FTAChatService::BuildOpenAiPayload(TEXT("gpt-4o"), TEXT("SYS"), History);
	// Parse rather than string-match: the writer pretty-prints.
	TSharedPtr<FJsonObject> PayloadJson;
	const TSharedRef<TJsonReader<>> PayloadReader = TJsonReaderFactory<>::Create(Payload);
	if (TestTrue(TEXT("payload is JSON"), FJsonSerializer::Deserialize(PayloadReader, PayloadJson) && PayloadJson.IsValid()))
	{
		TestTrue(TEXT("stream true"), PayloadJson->GetBoolField(TEXT("stream")));
		const TArray<TSharedPtr<FJsonValue>>& Msgs = PayloadJson->GetArrayField(TEXT("messages"));
		if (TestEqual(TEXT("system + 3 turns"), Msgs.Num(), 4))
		{
			TestEqual(TEXT("system role"), Msgs[0]->AsObject()->GetStringField(TEXT("role")), FString(TEXT("system")));
			TestEqual(TEXT("assistant role"), Msgs[2]->AsObject()->GetStringField(TEXT("role")), FString(TEXT("assistant")));
			TestEqual(TEXT("last user turn"), Msgs[3]->AsObject()->GetStringField(TEXT("content")), FString(TEXT("how tall?")));
		}
	}
	TestFalse(TEXT("no tools"), Payload.Contains(TEXT("\"tools\"")));

	// Chunked SSE through the shared parser in OpenAI mode, split mid-line and mid-character.
	const FString Stream = TEXT("data: {\"choices\":[{\"delta\":{\"role\":\"assistant\"}}]}\n\n")
		TEXT("data: {\"choices\":[{\"delta\":{\"content\":\"Höhe \"}}]}\n\n")
		TEXT("data: {\"choices\":[{\"delta\":{\"content\":\"82 m\"}}]}\n\n")
		TEXT("data: [DONE]\n\n");
	FTCHARToUTF8 Utf8(*Stream);
	const uint8* Bytes = reinterpret_cast<const uint8*>(Utf8.Get());
	for (const int32 Chunk : { 1, 5, 64 })
	{
		FTAChatSseParser Parser(FTAChatSseParser::EFormat::OpenAi);
		FString Out;
		for (int32 i = 0; i < Utf8.Length(); i += Chunk)
		{
			Parser.Feed(Bytes + i, FMath::Min(Chunk, Utf8.Length() - i), Out);
		}
		TestEqual(FString::Printf(TEXT("text (chunk %d)"), Chunk), Out, FString(TEXT("Höhe 82 m")));
		TestTrue(FString::Printf(TEXT("done (chunk %d)"), Chunk), Parser.IsDone());
	}
	FTAChatSseParser ErrParser(FTAChatSseParser::EFormat::OpenAi);
	const FString ErrLine = TEXT("data: {\"error\":{\"message\":\"boom\"}}\n");
	FTCHARToUTF8 ErrUtf8(*ErrLine);
	FString Ignored;
	ErrParser.Feed(reinterpret_cast<const uint8*>(ErrUtf8.Get()), ErrUtf8.Length(), Ignored);
	TestEqual(TEXT("stream error"), ErrParser.GetError(), FString(TEXT("boom")));
	TestTrue(TEXT("401 message"), FTAChatService::ExtractOpenAiError(401, TEXT("{}")).Contains(TEXT("OpenAI key rejected")));
	return true;
}
