#include "Misc/AutomationTest.h"
#include "AI/TAAppGateway.h"
#include "AI/TAMailSocketProvider.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

// MailSocket over the app gateway (MailSocketTactics Documentation/APP_GATEWAY_GUIDE.md section 2 and APP_GATEWAY.md section 2).

namespace TAMailSocketTestUtil
{
	static TSharedPtr<FJsonObject> Parse(const FString& Json)
	{
		TSharedPtr<FJsonObject> Obj;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Obj);
		return Obj;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAMailSocketTest,
	"TwinArchitect.AI.MailSocket",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAMailSocketTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("http localhost allowed"), FTAMailSocketProvider::IsUrlAllowed(TEXT("http://localhost:8000")));
	TestTrue(TEXT("ws 127.0.0.1 allowed"), FTAMailSocketProvider::IsUrlAllowed(TEXT("ws://127.0.0.1:8765")));
	TestFalse(TEXT("http remote rejected"), FTAMailSocketProvider::IsUrlAllowed(TEXT("http://example.com")));
	TestFalse(TEXT("ws remote rejected"), FTAMailSocketProvider::IsUrlAllowed(TEXT("ws://example.com:8765")));
	TestTrue(TEXT("https remote allowed"), FTAMailSocketProvider::IsUrlAllowed(TEXT("https://example.com")));
	TestTrue(TEXT("wss remote allowed"), FTAMailSocketProvider::IsUrlAllowed(TEXT("wss://example.com")));
	TestFalse(TEXT("userinfo @ rejected"), FTAMailSocketProvider::IsUrlAllowed(TEXT("http://localhost:80@evil.com")));
	TestFalse(TEXT("localhost.evil.com rejected"), FTAMailSocketProvider::IsUrlAllowed(TEXT("http://localhost.evil.com")));
	TestFalse(TEXT("127.0.0.1.evil.com rejected"), FTAMailSocketProvider::IsUrlAllowed(TEXT("ws://127.0.0.1.evil.com")));

	// Request payload: what the agent needs, no local file paths.
	FTABuildRequest Req;
	Req.Prompt = TEXT("Twin tower");
	Req.Site.Lat = 25.3;
	Req.Site.Lon = 51.5;
	Req.ImagePaths.Add(TEXT("C:/Users/someone/secret/plan.png"));
	TestEqual(TEXT("tower requestType"), FTAMailSocketProvider::RequestTypeFor(Req), FString(TEXT("building")));
	const TSharedRef<FJsonObject> Payload = FTAMailSocketProvider::BuildRequestPayload(Req);
	TestEqual(TEXT("prompt sent"), Payload->GetStringField(TEXT("prompt")), FString(TEXT("Twin tower")));
	TestEqual(TEXT("kind building"), Payload->GetStringField(TEXT("kind")), FString(TEXT("building")));
	TestTrue(TEXT("answer format included"), Payload->GetStringField(TEXT("instructions")).Contains(TEXT("ONE JSON object")));
	TestEqual(TEXT("attachments counted"), static_cast<int32>(Payload->GetNumberField(TEXT("attachmentsNotSent"))), 1);
	TestFalse(TEXT("no local path leaves the app"), UTAAppGatewaySubsystem::PayloadToText(MakeShared<FJsonValueObject>(Payload)).Contains(TEXT("secret")));

	FTABuildRequest ModelReq;
	ModelReq.Kind = ETABuildKind::Model;
	ModelReq.SystemPromptOverride = TEXT("shape catalogue");
	TestEqual(TEXT("model requestType"), FTAMailSocketProvider::RequestTypeFor(ModelReq), FString(TEXT("model")));
	TestEqual(TEXT("model instructions"), FTAMailSocketProvider::BuildRequestPayload(ModelReq)->GetStringField(TEXT("instructions")), FString(TEXT("shape catalogue")));

	// Answers: a JSON object, text with a fence, or bare JSON in text.
	FTABuildingSpec Spec;
	FString Err;
	TSharedRef<FJsonObject> SpecObj = MakeShared<FJsonObject>();
	SpecObj->SetStringField(TEXT("form"), TEXT("Twin"));
	SpecObj->SetNumberField(TEXT("floors"), 20);
	TestTrue(TEXT("object payload"), FTAMailSocketProvider::ExtractSpecFromPayload(MakeShared<FJsonValueObject>(SpecObj), Spec, Err));
	TestEqual(TEXT("object floors"), Spec.Floors, 20);
	TestTrue(TEXT("fenced text payload"), FTAMailSocketProvider::ExtractSpecFromPayload(
		MakeShared<FJsonValueString>(TEXT("Here it is:\n```json\n{\"floors\":30,\"form\":\"Twin\"}\n```")), Spec, Err));
	TestEqual(TEXT("fenced floors"), Spec.Floors, 30);
	TestTrue(TEXT("bare JSON text payload"), FTAMailSocketProvider::ExtractSpecFromPayload(MakeShared<FJsonValueString>(TEXT("{\"floors\":12,\"form\":\"Box\"}")), Spec, Err));
	TestEqual(TEXT("bare floors"), Spec.Floors, 12);
	TestFalse(TEXT("plain prose is refused"), FTAMailSocketProvider::ExtractSpecFromPayload(MakeShared<FJsonValueString>(TEXT("I cannot do that")), Spec, Err));
	TestFalse(TEXT("null is refused"), FTAMailSocketProvider::ExtractSpecFromPayload(MakeShared<FJsonValueNull>(), Spec, Err));

	FString ModelText;
	TestTrue(TEXT("model text from fence"), FTAMailSocketProvider::ExtractModelTextFromPayload(MakeShared<FJsonValueString>(TEXT("```json\n{\"name\":\"Bench\"}\n```")), ModelText, Err));
	TestEqual(TEXT("model JSON unwrapped"), ModelText, FString(TEXT("{\"name\":\"Bench\"}")));
	TestFalse(TEXT("empty model answer refused"), FTAMailSocketProvider::ExtractModelTextFromPayload(MakeShared<FJsonValueString>(TEXT("  ")), ModelText, Err));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAAppGatewayFramesTest,
	"TwinArchitect.AI.AppGatewayFrames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAAppGatewayFramesTest::RunTest(const FString& Parameters)
{
	using namespace TAMailSocketTestUtil;

	// APP_AUTH: {"type":"APP_AUTH","app":"<name>","token":"<token>"}
	const TSharedPtr<FJsonObject> Auth = Parse(UTAAppGatewaySubsystem::BuildAuthFrame(TEXT("twinarchitect"), TEXT("tok")));
	if (!TestTrue(TEXT("auth frame is JSON"), Auth.IsValid())) { return false; }
	TestEqual(TEXT("auth type"), Auth->GetStringField(TEXT("type")), FString(TEXT("APP_AUTH")));
	TestEqual(TEXT("auth app"), Auth->GetStringField(TEXT("app")), FString(TEXT("twinarchitect")));
	TestEqual(TEXT("auth token"), Auth->GetStringField(TEXT("token")), FString(TEXT("tok")));
	TestFalse(TEXT("no agentId (that is the agent protocol)"), Auth->HasField(TEXT("agentId")));

	// APP_REQUEST: {"type":"APP_REQUEST","requestId":..,"requestType":"chat","payload":<any JSON>}
	TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
	P->SetStringField(TEXT("prompt"), TEXT("hi"));
	const TSharedPtr<FJsonObject> Req = Parse(UTAAppGatewaySubsystem::BuildRequestFrame(TEXT("r-1"), TEXT("building"), MakeShared<FJsonValueObject>(P)));
	if (!TestTrue(TEXT("request frame is JSON"), Req.IsValid())) { return false; }
	TestEqual(TEXT("request type"), Req->GetStringField(TEXT("type")), FString(TEXT("APP_REQUEST")));
	TestEqual(TEXT("request id"), Req->GetStringField(TEXT("requestId")), FString(TEXT("r-1")));
	TestEqual(TEXT("requestType"), Req->GetStringField(TEXT("requestType")), FString(TEXT("building")));
	TestEqual(TEXT("payload kept as JSON"), Req->GetObjectField(TEXT("payload"))->GetStringField(TEXT("prompt")), FString(TEXT("hi")));
	const TSharedPtr<FJsonObject> Chat = Parse(UTAAppGatewaySubsystem::BuildRequestFrame(TEXT("r-2"), FString(), MakeShared<FJsonValueString>(TEXT("q"))));
	TestEqual(TEXT("default requestType is chat"), Chat->GetStringField(TEXT("requestType")), FString(TEXT("chat")));
	TestEqual(TEXT("string payload"), Chat->GetStringField(TEXT("payload")), FString(TEXT("q")));

	// Broker frames.
	FTAGatewayFrame F;
	TestTrue(TEXT("auth ok"), UTAAppGatewaySubsystem::ParseFrame(TEXT("{\"type\":\"APP_AUTH_OK\",\"app\":\"twinarchitect\"}"), F));
	TestEqual(TEXT("auth ok type"), F.Type, FString(TEXT("APP_AUTH_OK")));
	TestEqual(TEXT("auth ok app"), F.App, FString(TEXT("twinarchitect")));
	TestTrue(TEXT("ack"), UTAAppGatewaySubsystem::ParseFrame(TEXT("{\"type\":\"APP_ACK\",\"requestId\":\"r-1\",\"state\":\"queued\"}"), F));
	TestEqual(TEXT("ack state"), F.State, FString(TEXT("queued")));
	TestTrue(TEXT("response with text"), UTAAppGatewaySubsystem::ParseFrame(TEXT("{\"type\":\"APP_RESPONSE\",\"requestId\":\"r-1\",\"payload\":\"About 83 m.\\nTwo lines.\"}"), F));
	TestEqual(TEXT("response id"), F.RequestId, FString(TEXT("r-1")));
	TestEqual(TEXT("text payload decoded"), UTAAppGatewaySubsystem::PayloadToText(F.Payload), FString(TEXT("About 83 m.\nTwo lines.")));
	TestTrue(TEXT("response with JSON"), UTAAppGatewaySubsystem::ParseFrame(TEXT("{\"type\":\"APP_RESPONSE\",\"requestId\":\"r-1\",\"payload\":{\"floors\":9}}"), F));
	TestEqual(TEXT("JSON payload serialized"), UTAAppGatewaySubsystem::PayloadToText(F.Payload), FString(TEXT("{\"floors\":9}")));
	TestTrue(TEXT("error with null id"), UTAAppGatewaySubsystem::ParseFrame(TEXT("{\"type\":\"APP_ERROR\",\"requestId\":null,\"code\":\"UNAUTHORIZED\",\"message\":\"Invalid app credentials\"}"), F));
	TestTrue(TEXT("null id reads as empty"), F.RequestId.IsEmpty());
	TestEqual(TEXT("error code"), F.Code, FString(TEXT("UNAUTHORIZED")));
	TestFalse(TEXT("garbage"), UTAAppGatewaySubsystem::ParseFrame(TEXT("not json"), F));
	TestFalse(TEXT("no type"), UTAAppGatewaySubsystem::ParseFrame(TEXT("{\"requestId\":\"x\"}"), F));

	// UI text for the errors the guide says to handle.
	TestTrue(TEXT("no agent"), UTAAppGatewaySubsystem::DescribeError(TEXT("NO_AGENT_AVAILABLE"), FString()).Contains(TEXT("not available right now")));
	TestTrue(TEXT("timeout"), UTAAppGatewaySubsystem::DescribeError(TEXT("TIMEOUT"), FString()).Contains(TEXT("did not answer in time")));
	TestTrue(TEXT("rate limited"), UTAAppGatewaySubsystem::DescribeError(TEXT("RATE_LIMITED"), FString()).Contains(TEXT("10 a minute")));
	TestTrue(TEXT("too large"), UTAAppGatewaySubsystem::DescribeError(TEXT("TOO_LARGE"), FString()).Contains(TEXT("64 KB")));
	TestTrue(TEXT("unauthorized"), UTAAppGatewaySubsystem::DescribeError(TEXT("UNAUTHORIZED"), TEXT("Invalid app credentials")).Contains(TEXT("token")));
	TestEqual(TEXT("AI-chosen code shows the AI's message"), UTAAppGatewaySubsystem::DescribeError(TEXT("OUT_OF_SCOPE"), TEXT("Only building questions.")),
		FString(TEXT("The assistant could not answer (OUT_OF_SCOPE): Only building questions.")));

	// Limits and naming.
	TestTrue(TEXT("app name ok"), UTAAppGatewaySubsystem::IsValidAppName(TEXT("twinarchitect")));
	TestTrue(TEXT("app name with - and _"), UTAAppGatewaySubsystem::IsValidAppName(TEXT("demo-app_2")));
	TestFalse(TEXT("uppercase refused"), UTAAppGatewaySubsystem::IsValidAppName(TEXT("TwinArchitect")));
	TestFalse(TEXT("too short"), UTAAppGatewaySubsystem::IsValidAppName(TEXT("a")));
	TestFalse(TEXT("too long"), UTAAppGatewaySubsystem::IsValidAppName(FString::ChrN(33, TEXT('a'))));
	const FString Id = UTAAppGatewaySubsystem::MakeRequestId();
	TestTrue(TEXT("request id within 1-128"), UTAAppGatewaySubsystem::IsValidRequestId(Id));
	TestNotEqual(TEXT("request ids are unique"), Id, UTAAppGatewaySubsystem::MakeRequestId());
	TestFalse(TEXT("129 chars refused"), UTAAppGatewaySubsystem::IsValidRequestId(FString::ChrN(129, TEXT('x'))));
	TestEqual(TEXT("backoff 1 s"), UTAAppGatewaySubsystem::BackoffSec(0), 1.f);
	TestEqual(TEXT("backoff 8 s"), UTAAppGatewaySubsystem::BackoffSec(3), 8.f);
	TestEqual(TEXT("backoff capped at 30 s"), UTAAppGatewaySubsystem::BackoffSec(12), 30.f);
	TestTrue(TEXT("payload limit 64 KB"), UTAAppGatewaySubsystem::MaxPayloadBytes == 65536);
	TestTrue(TEXT("a 70 KB payload is over the limit"), UTAAppGatewaySubsystem::PayloadBytes(MakeShared<FJsonValueString>(FString::ChrN(70 * 1024, TEXT('x')))) > UTAAppGatewaySubsystem::MaxPayloadBytes);
	TestTrue(TEXT("local deadline covers pickup (30 s) + answer (120 s)"), UTAAppGatewaySubsystem::MinLocalDeadlineSec >= 150);
	return true;
}
