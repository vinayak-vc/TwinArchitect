#include "Misc/AutomationTest.h"
#include "Core/TAProjectTypes.h"
#include "Core/TAProjectSubsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTADataDefaultsTest,
	"TwinArchitect.Data.Defaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTADataDefaultsTest::RunTest(const FString& Parameters)
{
	FTAProjectData Data;
	TestEqual(TEXT("SchemaVersion is the current one (3)"), Data.SchemaVersion, 3);
	TestEqual(TEXT("Default name"), Data.Name, FString(TEXT("New project")));
	TestTrue(TEXT("Default Lat is Doha 25.3060"), FMath::IsNearlyEqual(Data.Location.Lat, 25.3060, 1e-4));
	TestTrue(TEXT("Default Lon is Doha 51.5216"), FMath::IsNearlyEqual(Data.Location.Lon, 51.5216, 1e-4));
	TestFalse(TEXT("AiStructure unset by default"), Data.AiStructure.IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTADataMalformedTest,
	"TwinArchitect.Data.Malformed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTADataMalformedTest::RunTest(const FString& Parameters)
{
	FTAProjectData OutData;
	TestFalse(TEXT("Empty string rejected"), UTAProjectSubsystem::DeserializeProjectFromJson(TEXT(""), OutData));
	TestFalse(TEXT("Invalid JSON rejected"), UTAProjectSubsystem::DeserializeProjectFromJson(TEXT("{not valid json"), OutData));
	TestFalse(TEXT("Missing schemaVersion rejected"), UTAProjectSubsystem::DeserializeProjectFromJson(TEXT("{\"name\":\"Test\"}"), OutData));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTADataRoundTripTest,
	"TwinArchitect.Data.RoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTADataRoundTripTest::RunTest(const FString& Parameters)
{
	FTAProjectData Original;
	Original.ProjectId = FGuid::NewGuid();
	Original.Name = TEXT("Doha West Bay Tower");
	Original.Location = { 25.3174, 51.5320, 0.0 };
	Original.Facade = ETAFacadePreset::BlueGlass;

	FTABuildingInstance Ai;
	Ai.Id = FGuid::NewGuid();
	Ai.Site = Original.Location;
	Ai.Source = ETAAiSource::ClaudeApi;
	Ai.Prompt = TEXT("40-storey twisted glass tower");
	Ai.Spec.Form = ETABuildingForm::Twist;
	Ai.Spec.Floors = 40;
	Ai.Spec.TwistDegrees = 120.f;
	Ai.Spec.SkyGardenFloors = { 12, 26 };
	Ai.Spec.Summary = TEXT("Twist · 40 fl · 184 m");
	Original.AiStructure = Ai;

	for (int32 i = 0; i < 3; ++i)
	{
		FTAPlacedComponent Comp;
		Comp.Id = FGuid::NewGuid();
		Comp.Type = static_cast<ETAComponentType>(i);
		Comp.Name = FString::Printf(TEXT("Component %d"), i + 1);
		Comp.Points.Add({ 25.31 + i * 0.001, 51.53 + i * 0.001, 0.0 });
		Comp.Height = 25.f + i * 10.f;
		Original.Components.Add(Comp);
	}

	FString Json;
	TestTrue(TEXT("Serialize succeeds"), UTAProjectSubsystem::SerializeProjectToJson(Original, Json));

	FTAProjectData Loaded;
	TestTrue(TEXT("Deserialize succeeds"), UTAProjectSubsystem::DeserializeProjectFromJson(Json, Loaded));

	TestEqual(TEXT("ProjectId matches"), Loaded.ProjectId, Original.ProjectId);
	TestEqual(TEXT("Name matches"), Loaded.Name, Original.Name);
	TestTrue(TEXT("Lat matches"), FMath::IsNearlyEqual(Loaded.Location.Lat, Original.Location.Lat, 1e-6));
	TestTrue(TEXT("Lon matches"), FMath::IsNearlyEqual(Loaded.Location.Lon, Original.Location.Lon, 1e-6));
	TestEqual(TEXT("Facade matches"), Loaded.Facade, Original.Facade);
	TestTrue(TEXT("AiStructure is set"), Loaded.AiStructure.IsSet());
	if (Loaded.AiStructure.IsSet())
	{
		TestEqual(TEXT("AiStructure Id matches"), Loaded.AiStructure->Id, Original.AiStructure->Id);
		TestEqual(TEXT("AiStructure Floors matches"), Loaded.AiStructure->Spec.Floors, 40);
		TestEqual(TEXT("AiStructure Form matches"), Loaded.AiStructure->Spec.Form, ETABuildingForm::Twist);
		TestEqual(TEXT("AiStructure SkyGardenFloors count"), Loaded.AiStructure->Spec.SkyGardenFloors.Num(), 2);
	}
	TestEqual(TEXT("Components count matches"), Loaded.Components.Num(), 3);
	for (int32 i = 0; i < 3; ++i)
	{
		TestEqual(TEXT("Component Id matches"), Loaded.Components[i].Id, Original.Components[i].Id);
		TestEqual(TEXT("Component Name matches"), Loaded.Components[i].Name, Original.Components[i].Name);
	}

	return true;
}
