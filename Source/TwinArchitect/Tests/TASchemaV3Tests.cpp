#include "Misc/AutomationTest.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Rules/TAUseCaseBlueprints.h"

// G2-00 (BT-95): project schema v3 (use cases, work orders, semantic store) with the migration chain.

namespace TASchemaTestsPrivate
{
	static FTAUseCaseDef MakeUseCase(int32 N)
	{
		FTAUseCaseDef UC;
		UC.Id = FGuid::NewGuid();
		UC.Name = FString::Printf(TEXT("Use case %d"), N);
		UC.Sector = TEXT("Public Safety");
		UC.DeployToDistrictId = TEXT("district:west-bay");
		UC.Objective = TEXT("An objective");
		UC.BlueprintId = FName(TEXT("flood_early_warning"));
		UC.Trigger.SourceId = TEXT("wl_corniche");
		UC.Trigger.Value = 18.0;
		UC.Trigger.Unit = TEXT("cm");
		UC.Trigger.EventName = FName(TEXT("flood.sim.complete"));
		UC.Conditions.Logic = ETAConditionLogic::All;
		UC.Conditions.Conditions.Add({ TEXT("tide_offshore"), ETARuleOperator::IsAbove, 1.8, 0.0, TEXT("m") });
		FTARuleAction A;
		A.Id = FGuid::NewGuid();
		A.Kind = ETARuleActionKind::NotifyTeam;
		A.Params.Add(TEXT("team"), TEXT("Ops duty"));
		A.bStopOnFailure = true;
		UC.Actions.Add(A);
		UC.TargetKpis.Add({ TEXT("Earlier warning"), TEXT("-45"), TEXT("min"), FName(TEXT("sensorUptime")) });
		UC.Status = ETAUseCaseStatus::Deployed;
		UC.Version = 3;
		UC.CooldownMin = 15;
		UC.DeployedUtc = FDateTime(2026, 12, 6, 10, 0, 0);
		UC.DeployedSnapshotJson = TEXT("{\"name\":\"x\"}");
		return UC;
	}

	static FTASemanticAsset MakeAsset(const TCHAR* Name, ETASemanticKind Kind)
	{
		FTASemanticAsset A;
		A.Id = FGuid::NewGuid();
		A.Kind = Kind;
		A.Name = Name;
		A.SourceRef = TEXT("ifc:2O2Fr$t4X7Zf8NOew3FLOH");
		A.OntologyClassId = TEXT("ifc:IfcWall");
		A.Tags = { TEXT("#walls"), TEXT("#envelope") };
		A.Metadata.Add(TEXT("Pset_WallCommon.FireRating"), TEXT("2HR"));
		A.UserMetadata.Add(TEXT("Owner"), TEXT("Facilities"));
		A.TagMethod = ETATagMethod::Rule;
		A.Confidence = 0.9f;
		A.bTagged = true;
		return A;
	}

	static FTAProjectData MakeFullProject()
	{
		FTAProjectData D;
		D.ProjectId = FGuid::NewGuid();
		D.Name = TEXT("Schema test");
		D.UseCases.Add(MakeUseCase(1));
		FTAWorkOrder W;
		W.Id = FGuid::NewGuid();
		W.UseCaseId = D.UseCases[0].Id;
		W.Title = TEXT("Inspect the corniche sensor");
		W.Crew = TEXT("Field crew A");
		W.Priority = TEXT("High");
		W.Lat = 25.32;
		W.Lon = 51.52;
		W.Status = ETAWorkOrderStatus::InProgress;
		W.CreatedUtc = FDateTime(2026, 12, 6, 11, 0, 0);
		D.WorkOrders.Add(W);
		const FTASemanticAsset B = MakeAsset(TEXT("Hospital"), ETASemanticKind::Building);
		FTASemanticAsset C = MakeAsset(TEXT("Walls"), ETASemanticKind::ElementCategory);
		C.ParentId = B.Id;
		D.Semantic.Assets = { B, C };
		FTARelationship R;
		R.Id = FGuid::NewGuid();
		R.FromId = B.Id;
		R.ToId = C.Id;
		R.Type = FName(TEXT("contains"));
		D.Semantic.Relationships.Add(R);
		FTAIfcModelRef M;
		M.Id = FGuid::NewGuid();
		M.FileName = TEXT("hospital.ifc");
		M.StoredRelPath = TEXT("ifc/hospital.ifc");
		M.SizeBytes = 31600000;
		M.Schema = TEXT("IFC4");
		M.BuildingAssetId = B.Id;
		M.ViewLocation = FVector(1, 2, 3);
		M.ViewRotation = FVector(0, 0, 90);
		M.ViewScale = FVector(1, 1, 1);
		M.bPlacedInTwin = true;
		M.PlacedLat = 25.3201;
		M.PlacedLon = 51.5262;
		M.LinkedInventoryId = TEXT("b123");
		D.Semantic.IfcModels.Add(M);
		return D;
	}
}

using namespace TASchemaTestsPrivate;

#define TA_SCHEMA_TEST(ClassName, Path) \
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(ClassName, Path, EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

TA_SCHEMA_TEST(FTASchemaRoundTripTest, "TwinArchitect.Schema.V3RoundTrip")
bool FTASchemaRoundTripTest::RunTest(const FString& Parameters)
{
	const FTAProjectData Data = MakeFullProject();
	FString Json;
	TestTrue(TEXT("serialises"), UTAProjectSubsystem::SerializeProjectToJson(Data, Json));
	TestTrue(TEXT("the file says schema 3"), Json.Contains(TEXT("\"schemaVersion\": 3")) || Json.Contains(TEXT("\"schemaVersion\":3")));
	TestTrue(TEXT("with the three new blocks"), Json.Contains(TEXT("\"useCases\"")) && Json.Contains(TEXT("\"workOrders\"")) && Json.Contains(TEXT("\"semantic\"")));
	FTAProjectData Back;
	if (!TestTrue(TEXT("reads back"), UTAProjectSubsystem::DeserializeProjectFromJson(Json, Back))) { return false; }
	TestEqual(TEXT("one use case"), Back.UseCases.Num(), 1);
	const FTAUseCaseDef& U = Back.UseCases[0];
	const FTAUseCaseDef& O = Data.UseCases[0];
	TestEqual(TEXT("id"), U.Id, O.Id);
	TestEqual(TEXT("name"), U.Name, O.Name);
	TestEqual(TEXT("blueprint id"), U.BlueprintId, O.BlueprintId);
	TestEqual(TEXT("trigger source"), U.Trigger.SourceId, O.Trigger.SourceId);
	TestEqual(TEXT("trigger value"), U.Trigger.Value, 18.0);
	TestEqual(TEXT("trigger event"), U.Trigger.EventName, O.Trigger.EventName);
	TestEqual(TEXT("logic"), U.Conditions.Logic, ETAConditionLogic::All);
	TestEqual(TEXT("condition"), U.Conditions.Conditions.Num(), 1);
	TestEqual(TEXT("condition operator"), U.Conditions.Conditions[0].Operator, ETARuleOperator::IsAbove);
	TestEqual(TEXT("action kind"), U.Actions[0].Kind, ETARuleActionKind::NotifyTeam);
	TestEqual(TEXT("action param"), U.Actions[0].Params.FindRef(TEXT("team")), FString(TEXT("Ops duty")));
	TestTrue(TEXT("stop on failure"), U.Actions[0].bStopOnFailure);
	TestEqual(TEXT("kpi"), U.TargetKpis[0].MeasureKey, FName(TEXT("sensorUptime")));
	TestEqual(TEXT("status"), U.Status, ETAUseCaseStatus::Deployed);
	TestEqual(TEXT("version"), U.Version, 3);
	TestEqual(TEXT("cooldown"), U.CooldownMin, 15);
	TestEqual(TEXT("deployed time"), U.DeployedUtc, O.DeployedUtc);
	TestEqual(TEXT("snapshot"), U.DeployedSnapshotJson, O.DeployedSnapshotJson);
	TestEqual(TEXT("one work order"), Back.WorkOrders.Num(), 1);
	TestEqual(TEXT("its status"), Back.WorkOrders[0].Status, ETAWorkOrderStatus::InProgress);
	TestEqual(TEXT("its crew"), Back.WorkOrders[0].Crew, FString(TEXT("Field crew A")));
	TestEqual(TEXT("two assets"), Back.Semantic.Assets.Num(), 2);
	TestEqual(TEXT("asset tags"), Back.Semantic.Assets[0].Tags.Num(), 2);
	TestEqual(TEXT("asset metadata"), Back.Semantic.Assets[0].Metadata.FindRef(TEXT("Pset_WallCommon.FireRating")), FString(TEXT("2HR")));
	TestEqual(TEXT("user metadata"), Back.Semantic.Assets[0].UserMetadata.FindRef(TEXT("Owner")), FString(TEXT("Facilities")));
	TestEqual(TEXT("parent"), Back.Semantic.Assets[1].ParentId, Back.Semantic.Assets[0].Id);
	TestEqual(TEXT("relationship type"), Back.Semantic.Relationships[0].Type, FName(TEXT("contains")));
	TestEqual(TEXT("ifc file name"), Back.Semantic.IfcModels[0].FileName, FString(TEXT("hospital.ifc")));
	TestEqual(TEXT("ifc size"), Back.Semantic.IfcModels[0].SizeBytes, static_cast<int64>(31600000));
	TestEqual(TEXT("ifc rotation"), Back.Semantic.IfcModels[0].ViewRotation.Z, 90.0);
	TestTrue(TEXT("ifc is placed"), Back.Semantic.IfcModels[0].bPlacedInTwin);
	TestFalse(TEXT("the IFC path is relative"), FPaths::IsRelative(Back.Semantic.IfcModels[0].StoredRelPath) == false);
	FString Again;
	UTAProjectSubsystem::SerializeProjectToJson(Back, Again);
	TestEqual(TEXT("and written out again, the same text"), Again, Json);
	return true;
}

TA_SCHEMA_TEST(FTASchemaMigrateTest, "TwinArchitect.Schema.MigrateV1")
bool FTASchemaMigrateTest::RunTest(const FString& Parameters)
{
	const FString V1 = TEXT("{\"schemaVersion\":1,\"projectId\":\"0123456789ABCDEF0123456789ABCDEF\",\"name\":\"Old project\","
		"\"location\":{\"lat\":25.33,\"lon\":51.5,\"alt\":0},\"cameraHeading\":12.5,\"components\":[{\"id\":\"11111111111111111111111111111111\",\"type\":\"Trees\",\"name\":\"T\",\"points\":[{\"lat\":25.3,\"lon\":51.5,\"alt\":0}]}]}");
	FTAProjectData D;
	if (!TestTrue(TEXT("a v1 file loads"), UTAProjectSubsystem::DeserializeProjectFromJson(V1, D))) { return false; }
	TestEqual(TEXT("and is schema 3 now"), D.SchemaVersion, 3);
	TestEqual(TEXT("the name is unchanged"), D.Name, FString(TEXT("Old project")));
	TestEqual(TEXT("the location is unchanged"), D.Location.Lat, 25.33, 1e-9);
	TestEqual(TEXT("the camera is unchanged"), D.CameraHeading, 12.5f);
	TestEqual(TEXT("the component is unchanged"), D.Components.Num(), 1);
	TestEqual(TEXT("no use cases"), D.UseCases.Num(), 0);
	TestEqual(TEXT("no work orders"), D.WorkOrders.Num(), 0);
	TestEqual(TEXT("an empty semantic store"), D.Semantic.Assets.Num() + D.Semantic.Relationships.Num() + D.Semantic.IfcModels.Num(), 0);
	FString Saved;
	UTAProjectSubsystem::SerializeProjectToJson(D, Saved);
	TestTrue(TEXT("saved back as schema 3"), Saved.Contains(TEXT("\"schemaVersion\": 3")) || Saved.Contains(TEXT("\"schemaVersion\":3")));

	// A v2 file (the G3 build) loads the same way.
	const FString V2 = TEXT("{\"schemaVersion\":2,\"projectId\":\"0123456789ABCDEF0123456789ABCDEF\",\"name\":\"V2\",\"location\":{\"lat\":25.33,\"lon\":51.5,\"alt\":0}}");
	TestTrue(TEXT("a v2 file loads"), UTAProjectSubsystem::DeserializeProjectFromJson(V2, D) && D.SchemaVersion == 3 && D.UseCases.Num() == 0);
	return true;
}

TA_SCHEMA_TEST(FTASchemaRefuseNewerTest, "TwinArchitect.Schema.RefuseNewer")
bool FTASchemaRefuseNewerTest::RunTest(const FString& Parameters)
{
	FTAProjectData D;
	AddExpectedError(TEXT("newer than this build"), EAutomationExpectedErrorFlags::Contains, 0);
	TestFalse(TEXT("schema 4 is refused"), UTAProjectSubsystem::DeserializeProjectFromJson(TEXT("{\"schemaVersion\":4,\"name\":\"Future\"}"), D));
	TestFalse(TEXT("schema 0 is refused"), UTAProjectSubsystem::DeserializeProjectFromJson(TEXT("{\"schemaVersion\":0,\"name\":\"x\"}"), D));
	TestFalse(TEXT("no version is refused"), UTAProjectSubsystem::DeserializeProjectFromJson(TEXT("{\"name\":\"x\"}"), D));
	return true;
}

TA_SCHEMA_TEST(FTASchemaSanitiseTest, "TwinArchitect.Schema.DanglingAndDuplicates")
bool FTASchemaSanitiseTest::RunTest(const FString& Parameters)
{
	FTAProjectData Data = MakeFullProject();
	// A duplicate asset id, a relationship to a missing asset, a duplicate relationship id, a duplicate use case id.
	const FTASemanticAsset DupAsset = Data.Semantic.Assets[0];
	Data.Semantic.Assets.Add(DupAsset);
	FTARelationship Dangling = Data.Semantic.Relationships[0];
	Dangling.Id = FGuid::NewGuid();
	Dangling.ToId = FGuid::NewGuid();
	const FTARelationship DupRel = Data.Semantic.Relationships[0];
	Data.Semantic.Relationships.Add(Dangling);
	Data.Semantic.Relationships.Add(DupRel);
	const FTAUseCaseDef DupUc = Data.UseCases[0];
	Data.UseCases.Add(DupUc);
	FString Json;
	UTAProjectSubsystem::SerializeProjectToJson(Data, Json);
	FTAProjectData Back;
	AddExpectedError(TEXT("dropped"), EAutomationExpectedErrorFlags::Contains, 0);
	TestTrue(TEXT("still loads"), UTAProjectSubsystem::DeserializeProjectFromJson(Json, Back));
	TestEqual(TEXT("the duplicate asset is dropped"), Back.Semantic.Assets.Num(), 2);
	TestEqual(TEXT("the dangling and the duplicate relationship are dropped"), Back.Semantic.Relationships.Num(), 1);
	TestEqual(TEXT("the duplicate use case is dropped"), Back.UseCases.Num(), 1);
	return true;
}

TA_SCHEMA_TEST(FTASchemaChangeKindsTest, "TwinArchitect.Schema.ChangeKinds")
bool FTASchemaChangeKindsTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	GI->Init();
	UTAProjectSubsystem* P = GI->GetSubsystem<UTAProjectSubsystem>();
	if (!TestNotNull(TEXT("project subsystem"), P)) { return false; }
	TArray<ETAChangeKind> Seen;
	P->OnProjectChanged.AddLambda([&Seen](ETAChangeKind K) { Seen.Add(K); });
	P->NewProject();
	Seen.Reset();

	FTAUseCaseDef UC = MakeUseCase(1);
	P->UpsertUseCase(UC);
	TestTrue(TEXT("UseCases raised and the project is dirty"), Seen.Contains(ETAChangeKind::UseCases) && P->IsDirty());
	TestEqual(TEXT("one use case"), P->GetProject().UseCases.Num(), 1);
	UC.Name = TEXT("Renamed");
	P->UpsertUseCase(UC);
	TestEqual(TEXT("an upsert replaces"), P->GetProject().UseCases.Num(), 1);
	TestEqual(TEXT("with the new name"), P->GetProject().UseCases[0].Name, FString(TEXT("Renamed")));
	Seen.Reset();
	FTAWorkOrder W;
	W.Title = TEXT("W");
	P->UpsertWorkOrder(W);
	TestTrue(TEXT("WorkOrders raised"), Seen.Contains(ETAChangeKind::WorkOrders));
	TestTrue(TEXT("an order without an id got one"), P->GetProject().WorkOrders[0].Id.IsValid());
	Seen.Reset();
	P->UpsertSemanticAsset(MakeAsset(TEXT("A"), ETASemanticKind::Building));
	TestTrue(TEXT("Semantic raised by an asset"), Seen.Contains(ETAChangeKind::Semantic));
	Seen.Reset();
	FTARelationship R;
	R.FromId = P->GetProject().Semantic.Assets[0].Id;
	R.ToId = R.FromId;
	R.Type = FName(TEXT("adjacent_to"));
	P->AddRelationship(R);
	TestTrue(TEXT("Semantic raised by a relationship"), Seen.Contains(ETAChangeKind::Semantic));
	TestTrue(TEXT("a relationship got an id"), P->GetProject().Semantic.Relationships[0].Id.IsValid());
	Seen.Reset();
	TestTrue(TEXT("a relationship can be removed"), P->RemoveRelationship(P->GetProject().Semantic.Relationships[0].Id) && Seen.Contains(ETAChangeKind::Semantic));
	TestFalse(TEXT("removing an unknown one says so"), P->RemoveRelationship(FGuid::NewGuid()));
	TestTrue(TEXT("a use case can be removed"), P->RemoveUseCase(UC.Id) && P->GetProject().UseCases.Num() == 0);
	TestFalse(TEXT("removing an unknown one says so"), P->RemoveUseCase(FGuid::NewGuid()));
	Seen.Reset();
	P->SetSemanticStore(FTASemanticStore());
	TestTrue(TEXT("a whole store can be replaced"), Seen.Contains(ETAChangeKind::Semantic));

	// The load order applies the new kinds after the components.
	const TArray<ETAChangeKind>& Order = UTAProjectSubsystem::GetLoadApplyOrder();
	const int32 C = Order.IndexOfByKey(ETAChangeKind::Components);
	TestTrue(TEXT("use cases, work orders and semantic come after components"),
		Order.IndexOfByKey(ETAChangeKind::UseCases) > C && Order.IndexOfByKey(ETAChangeKind::WorkOrders) > C && Order.IndexOfByKey(ETAChangeKind::Semantic) > C);
	GI->Shutdown();
	return true;
}

TA_SCHEMA_TEST(FTASchemaPerfTest, "TwinArchitect.Schema.SavePerf")
bool FTASchemaPerfTest::RunTest(const FString& Parameters)
{
	FTAProjectData D;
	D.ProjectId = FGuid::NewGuid();
	for (int32 I = 0; I < 50; ++I) { D.UseCases.Add(MakeUseCase(I)); }
	for (int32 I = 0; I < 500; ++I) { D.Semantic.Assets.Add(MakeAsset(*FString::Printf(TEXT("Asset %d"), I), ETASemanticKind::Element)); }
	for (int32 I = 0; I < 2000; ++I)
	{
		FTARelationship R;
		R.Id = FGuid::NewGuid();
		R.FromId = D.Semantic.Assets[I % 500].Id;
		R.ToId = D.Semantic.Assets[(I * 7 + 1) % 500].Id;
		R.Type = FName(TEXT("adjacent_to"));
		D.Semantic.Relationships.Add(R);
	}
	FString Json;
	const double Start = FPlatformTime::Seconds();
	UTAProjectSubsystem::SerializeProjectToJson(D, Json);
	const double Ms = (FPlatformTime::Seconds() - Start) * 1000.0;
	FTAProjectData Back;
	const double Start2 = FPlatformTime::Seconds();
	UTAProjectSubsystem::DeserializeProjectFromJson(Json, Back);
	const double Ms2 = (FPlatformTime::Seconds() - Start2) * 1000.0;
	AddInfo(FString::Printf(TEXT("Save of 50 use cases, 500 assets and 2000 relationships: serialise %.1f ms, load %.1f ms, %d KB"), Ms, Ms2, Json.Len() / 1024));
	TestEqual(TEXT("everything came back"), Back.Semantic.Relationships.Num(), 2000);
	TestTrue(TEXT("serialising stays under 50 ms"), Ms < 50.0);
	return true;
}
