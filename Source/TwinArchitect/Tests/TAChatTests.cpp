#include "Misc/AutomationTest.h"
#include "AI/TAChatService.h"
#include "Core/TAProjectTypes.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace TAChatTestUtil
{
	static void FeedString(FTAChatSseParser& Parser, const FString& Text, FString& Out, int32 ChunkBytes)
	{
		const FTCHARToUTF8 Utf8(*Text);
		const uint8* Bytes = reinterpret_cast<const uint8*>(Utf8.Get());
		for (int32 i = 0; i < Utf8.Length(); i += ChunkBytes)
		{
			Parser.Feed(Bytes + i, FMath::Min(ChunkBytes, Utf8.Length() - i), Out);
		}
	}

	static FTAChatTurn Turn(bool bUser, const FString& Text)
	{
		FTAChatTurn T;
		T.bUser = bUser;
		T.Text = Text;
		return T;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAChatSseTest,
	"TwinArchitect.Chat.SseParser",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAChatSseTest::RunTest(const FString& Parameters)
{
	// Includes a multi-byte character (é, ° and an emoji) so 1-byte chunks split UTF-8 sequences.
	const FString Stream =
		TEXT("event: message_start\n")
		TEXT("data: {\"type\":\"message_start\",\"message\":{\"id\":\"msg_1\"}}\n\n")
		TEXT("event: content_block_start\r\n")
		TEXT("data: {\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"text\",\"text\":\"\"}}\r\n\r\n")
		TEXT("event: ping\ndata: {\"type\":\"ping\"}\n\n")
		TEXT("event: content_block_delta\n")
		TEXT("data: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"text_delta\",\"text\":\"Café at 25°N \"}}\n\n")
		TEXT("event: content_block_delta\n")
		TEXT("data: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"thinking_delta\",\"thinking\":\"hidden\"}}\n\n")
		TEXT("event: content_block_delta\n")
		TEXT("data: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"text_delta\",\"text\":\"\U0001F3D7 ok\"}}\n\n")
		TEXT("event: message_stop\ndata: {\"type\":\"message_stop\"}\n\n");

	for (const int32 Chunk : { 1, 3, 7, 64, 100000 })
	{
		FTAChatSseParser Parser;
		FString Out;
		TAChatTestUtil::FeedString(Parser, Stream, Out, Chunk);
		TestEqual(FString::Printf(TEXT("text (chunk %d)"), Chunk), Out, FString(TEXT("Café at 25°N \U0001F3D7 ok")));
		TestTrue(FString::Printf(TEXT("done (chunk %d)"), Chunk), Parser.IsDone());
		TestTrue(TEXT("no error"), Parser.GetError().IsEmpty());
	}

	FTAChatSseParser ErrParser;
	FString ErrOut;
	TAChatTestUtil::FeedString(ErrParser,
		TEXT("event: error\ndata: {\"type\":\"error\",\"error\":{\"type\":\"overloaded_error\",\"message\":\"Overloaded\"}}\n\n"), ErrOut, 5);
	TestEqual(TEXT("error message"), ErrParser.GetError(), FString(TEXT("Overloaded")));
	TestFalse(TEXT("not done on error"), ErrParser.IsDone());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAChatPayloadTest,
	"TwinArchitect.Chat.Payload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAChatPayloadTest::RunTest(const FString& Parameters)
{
	// 30 alternating turns -> only the last 20 are sent, starting with a user turn.
	TArray<FTAChatTurn> History;
	for (int32 i = 0; i < 30; ++i)
	{
		History.Add(TAChatTestUtil::Turn(i % 2 == 0, FString::Printf(TEXT("turn %d"), i)));
	}
	History.Add(TAChatTestUtil::Turn(true, TEXT("latest question")));

	const TArray<FTAChatTurn> Trimmed = FTAChatService::TrimHistory(History);
	TestTrue(TEXT("at most 20 turns"), Trimmed.Num() <= FTAChatService::MaxTurns);
	TestTrue(TEXT("starts with user"), Trimmed.Num() > 0 && Trimmed[0].bUser);
	TestTrue(TEXT("ends with the latest question"), Trimmed.Num() > 0 && Trimmed.Last().Text.Contains(TEXT("latest question")));
	for (int32 i = 1; i < Trimmed.Num(); ++i)
	{
		TestNotEqual(TEXT("roles alternate"), Trimmed[i].bUser, Trimmed[i - 1].bUser);
	}

	// A failed request leaves two user turns in a row: they are merged, empty turns dropped.
	TArray<FTAChatTurn> Broken = { TAChatTestUtil::Turn(false, TEXT("stray assistant")), TAChatTestUtil::Turn(true, TEXT("first")),
		TAChatTestUtil::Turn(false, TEXT("  ")), TAChatTestUtil::Turn(true, TEXT("second")) };
	const TArray<FTAChatTurn> Fixed = FTAChatService::TrimHistory(Broken);
	TestEqual(TEXT("merged into one user turn"), Fixed.Num(), 1);
	TestEqual(TEXT("merged text"), Fixed.Num() == 1 ? Fixed[0].Text : FString(), FString(TEXT("first\n\nsecond")));

	const FString Payload = FTAChatService::BuildApiPayload(TEXT("claude-opus-5-5"), TEXT("medium"), TEXT("SYSTEM"), History);
	TSharedPtr<FJsonObject> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Payload);
	if (!TestTrue(TEXT("payload is JSON"), FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid()))
	{
		return false;
	}
	TestTrue(TEXT("stream on"), Root->GetBoolField(TEXT("stream")));
	TestEqual(TEXT("model"), Root->GetStringField(TEXT("model")), FString(TEXT("claude-opus-5-5")));
	TestEqual(TEXT("system"), Root->GetStringField(TEXT("system")), FString(TEXT("SYSTEM")));
	TestFalse(TEXT("no tools"), Root->HasField(TEXT("tools")));
	const TArray<TSharedPtr<FJsonValue>>& Messages = Root->GetArrayField(TEXT("messages"));
	TestTrue(TEXT("<= 20 messages"), Messages.Num() <= 20 && Messages.Num() > 0);
	TestEqual(TEXT("first role"), Messages[0]->AsObject()->GetStringField(TEXT("role")), FString(TEXT("user")));
	TestFalse(TEXT("payload carries no api key header data"), Payload.Contains(TEXT("x-api-key")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAChatSystemPromptTest,
	"TwinArchitect.Chat.SystemPrompt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAChatSystemPromptTest::RunTest(const FString& Parameters)
{
	FTAProjectData Project;
	Project.Name = TEXT("Doha Tower");
	Project.Environment.TimeOfDayHours = 15.5f;
	Project.Components.AddDefaulted(3);
	const FString NoBuilding = FTAChatService::BuildSystemPrompt(Project);
	TestTrue(TEXT("name"), NoBuilding.Contains(TEXT("Doha Tower")));
	TestTrue(TEXT("location"), NoBuilding.Contains(TEXT("lat 25.30600, lon 51.52160")));
	TestTrue(TEXT("components"), NoBuilding.Contains(TEXT("Components placed: 3")));
	TestTrue(TEXT("time"), NoBuilding.Contains(TEXT("15:30")));
	TestTrue(TEXT("no building"), NoBuilding.Contains(TEXT("Building: none yet")));

	FTABuildingInstance Building;
	Building.Spec.Floors = 10;
	Building.Spec.FloorHeight = 4.f;
	Project.AiStructure = Building;
	TestTrue(TEXT("building summary"), FTAChatService::BuildSystemPrompt(Project).Contains(TEXT("10 floors, 40 m tall")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAChatMailSocketTest,
	"TwinArchitect.Chat.MailSocket",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAChatMailSocketTest::RunTest(const FString& Parameters)
{
	// MailSocket chat = one APP_REQUEST (requestType "chat") whose payload carries the context and the trimmed history.
	const TArray<FTAChatTurn> History = { TAChatTestUtil::Turn(true, TEXT("How tall is it?")) };
	const TSharedRef<FJsonObject> Payload = FTAChatService::BuildMailSocketChatPayload(TEXT("ctx"), History);
	TestEqual(TEXT("context"), Payload->GetStringField(TEXT("context")), FString(TEXT("ctx")));
	const TArray<TSharedPtr<FJsonValue>>& Messages = Payload->GetArrayField(TEXT("messages"));
	if (TestEqual(TEXT("one message"), Messages.Num(), 1))
	{
		TestEqual(TEXT("role"), Messages[0]->AsObject()->GetStringField(TEXT("role")), FString(TEXT("user")));
		TestEqual(TEXT("carries the question"), Messages[0]->AsObject()->GetStringField(TEXT("text")), FString(TEXT("How tall is it?")));
	}
	TestTrue(TEXT("tells the agent how to answer"), Payload->HasField(TEXT("instructions")));
	TestFalse(TEXT("no correlation marker any more (requestId correlates)"), Payload->HasField(TEXT("correlationId")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAChatConfigTest,
	"TwinArchitect.Chat.NoConfig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAChatConfigTest::RunTest(const FString& Parameters)
{
	// BT-58: chat uses the provider chosen in Settings. Having another provider's key does not matter.
	const FString Url = TEXT("http://127.0.0.1:8766");
	TestEqual(TEXT("claude selected + key"), FTAChatService::ResolveBackend(ETAAiProvider::ClaudeApi, true, true, true, Url), ETAChatBackend::ClaudeApi);
	TestEqual(TEXT("claude selected, no key: not routed to MailSocket"), FTAChatService::ResolveBackend(ETAAiProvider::ClaudeApi, false, true, true, Url), ETAChatBackend::None);
	TestEqual(TEXT("mailsocket selected"), FTAChatService::ResolveBackend(ETAAiProvider::MailSocket, true, true, true, Url), ETAChatBackend::MailSocket);
	TestEqual(TEXT("mailsocket: no token"), FTAChatService::ResolveBackend(ETAAiProvider::MailSocket, true, true, false, Url), ETAChatBackend::None);
	TestEqual(TEXT("mailsocket: no url"), FTAChatService::ResolveBackend(ETAAiProvider::MailSocket, false, false, true, TEXT("")), ETAChatBackend::None);
	TestEqual(TEXT("none selected: chat is off"), FTAChatService::ResolveBackend(ETAAiProvider::None, true, true, true, Url), ETAChatBackend::None);
	TestEqual(TEXT("message"), FString(FTAChatService::NoConfigMessage),
		FString(TEXT("Chat needs an AI provider. Pick Claude, OpenAI or MailSocket in Settings > AI and add its key.")));

	// Without a game instance the service has no secrets/settings: Send must report the no-config message, not crash.
	TSharedRef<FTAChatService> Service = MakeShared<FTAChatService>(nullptr);
	TestEqual(TEXT("no GI -> none"), Service->ResolveBackend(), ETAChatBackend::None);
	bool bDone = false;
	FString Error;
	Service->Send({ TAChatTestUtil::Turn(true, TEXT("hi")) }, nullptr, [&](bool bOk, const FString& Err) { bDone = !bOk; Error = Err; });
	TestTrue(TEXT("done synchronously with failure"), bDone);
	TestEqual(TEXT("no-config error"), Error, FString(FTAChatService::NoConfigMessage));
	TestFalse(TEXT("not busy"), Service->IsBusy());

	// API error text never echoes the request; it uses the server message.
	const FString Err401 = FTAChatService::ExtractApiError(401, TEXT("{\"type\":\"error\",\"error\":{\"type\":\"authentication_error\",\"message\":\"invalid x-api-key\"}}"));
	TestTrue(TEXT("401 text"), Err401.Contains(TEXT("rejected")));
	TestTrue(TEXT("500 text"), FTAChatService::ExtractApiError(500, TEXT("not json")).Contains(TEXT("(500)")));
	return true;
}
