#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTASmokeTest,
	"TwinArchitect.Smoke",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTASmokeTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Smoke test sanity check"), true);
	return true;
}
