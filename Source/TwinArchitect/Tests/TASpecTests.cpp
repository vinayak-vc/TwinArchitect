#include "Misc/AutomationTest.h"
#include "AI/TASpecValidator.h"
#include "AI/TAStaticTwinProvider.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTASpecClampTest,
	"TwinArchitect.Spec.Clamp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTASpecClampTest::RunTest(const FString& Parameters)
{
	FTABuildingSpec Spec;
	Spec.Form = ETABuildingForm::Twin;
	Spec.Floors = 200;
	Spec.FloorHeight = 10.f;
	Spec.TowerCount = 1;
	Spec.SkyGardenFloors = { 0, 13, 9, 9, 150 };

	TArray<FString> Warnings;
	UTASpecValidator::Clamp(Spec, Warnings);

	TestEqual(TEXT("Floors clamped to 150"), Spec.Floors, 150);
	TestTrue(TEXT("FloorHeight clamped to 6.0"), FMath::IsNearlyEqual(Spec.FloorHeight, 6.0f, 1e-3f));
	TestEqual(TEXT("Twin forces TowerCount=2"), Spec.TowerCount, 2);
	TestEqual(TEXT("SkyGardenFloors deduped/sorted"), Spec.SkyGardenFloors, TArray<int32>({ 9, 13 }));
	TestTrue(TEXT("Warnings emitted"), Warnings.Num() > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTASpecJsonTest,
	"TwinArchitect.Spec.Json",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTASpecJsonTest::RunTest(const FString& Parameters)
{
	const FTABuildingSpec Orig = UTAStaticTwinProvider::GetFixedSpec();
	FString Json;
	TestTrue(TEXT("SpecToJson succeeds"), UTASpecValidator::SpecToJson(Orig, Json));

	FTABuildingSpec Parsed;
	FString Err;
	TestTrue(TEXT("SpecFromJson succeeds"), UTASpecValidator::SpecFromJson(Json, Parsed, Err));
	TestEqual(TEXT("Floors match"), Parsed.Floors, 18);
	TestEqual(TEXT("Form matches"), Parsed.Form, ETABuildingForm::Twin);

	// Unknown field + case-insensitive enum
	const FString WithExtra = TEXT("{\"form\":\"twist\",\"floors\":40,\"unknownField\":123}");
	TestTrue(TEXT("Unknown field ignored"), UTASpecValidator::SpecFromJson(WithExtra, Parsed, Err));
	TestEqual(TEXT("Case-insensitive form"), Parsed.Form, ETABuildingForm::Twist);

	// Bad enum rejected
	const FString BadEnum = TEXT("{\"form\":\"InvalidForm\"}");
	TestFalse(TEXT("Bad enum rejected"), UTASpecValidator::SpecFromJson(BadEnum, Parsed, Err));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTASpecStaticTest,
	"TwinArchitect.Spec.Static",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTASpecStaticTest::RunTest(const FString& Parameters)
{
	const FTABuildingSpec Spec = UTAStaticTwinProvider::GetFixedSpec();
	TestEqual(TEXT("Static summary"), Spec.Summary, FString(TEXT("Twin · 18 fl · 83 m")));
	TestEqual(TEXT("Static floors"), Spec.Floors, 18);
	TestEqual(TEXT("Static towers"), Spec.TowerCount, 2);
	return true;
}
