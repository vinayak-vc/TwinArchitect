#include "Core/TAProjectSubsystem.h"
#include "Camera/TACameraPaths.h"
#include "Core/TALog.h"
#include "HAL/FileManager.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

void UTAProjectSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	NewProject();

	// Autosave every AutosaveIntervalSeconds while dirty (BT-13).
	AutosaveTickHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UTAProjectSubsystem::TickAutosave), AutosaveIntervalSeconds);
}

void UTAProjectSubsystem::Deinitialize()
{
	if (AutosaveTickHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(AutosaveTickHandle);
		AutosaveTickHandle.Reset();
	}
	Super::Deinitialize();
}

bool UTAProjectSubsystem::TickAutosave(float DeltaTime)
{
	(void)DeltaTime;
	if (bDirty)
	{
		WriteAutosave();
	}
	return true; // keep ticking
}

void UTAProjectSubsystem::NewProject()
{
	Project = FTAProjectData();
	Project.ProjectId = FGuid::NewGuid();
	Project.CreatedUtc = FDateTime::UtcNow();
	Project.ModifiedUtc = Project.CreatedUtc;
	CurrentSavePath = GetDefaultSavePath(Project.ProjectId);
	bDirty = false;
	OnProjectChanged.Broadcast(ETAChangeKind::ProjectLoaded);
}

FString UTAProjectSubsystem::GetDefaultSavePath(const FGuid& ProjectId)
{
	return GetProjectsDir() / (ProjectId.ToString(EGuidFormats::DigitsWithHyphens) + TEXT(".tajson"));
}

FString UTAProjectSubsystem::GetProjectsDir()
{
	return FPaths::ProjectSavedDir() / TEXT("Projects");
}

const TArray<ETAChangeKind>& UTAProjectSubsystem::GetLoadApplyOrder()
{
	// Card 47: location -> layers -> environment -> building -> components -> camera.
	// Facade sits after components (it restyles the building); the rename refreshes the header last.
	static const TArray<ETAChangeKind> Order = {
		ETAChangeKind::Location,
		ETAChangeKind::Layers,
		ETAChangeKind::Environment,
		ETAChangeKind::AiStructure,
		ETAChangeKind::Components,
		ETAChangeKind::UseCases,
		ETAChangeKind::WorkOrders,
		ETAChangeKind::Semantic,
		ETAChangeKind::Facade,
		ETAChangeKind::Camera,
		ETAChangeKind::ProjectRenamed,
	};
	return Order;
}

bool UTAProjectSubsystem::ReadProjectFile(const FString& Path, FTAProjectData& OutData) const
{
	if (Path.IsEmpty() || !FPaths::FileExists(Path))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Load failed: file does not exist: %s"), *Path);
		return false;
	}

	FString JsonString;
	if (!FFileHelper::LoadFileToString(JsonString, *Path))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Load failed: could not read file: %s"), *Path);
		return false;
	}

	if (!DeserializeProjectFromJson(JsonString, OutData))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Load failed: malformed project JSON in %s"), *Path);
		return false;
	}
	return true;
}

void UTAProjectSubsystem::ApplyLoadedProject(FTAProjectData&& Data, const FString& SavePath, bool bMarkDirty)
{
	Project = MoveTemp(Data);
	CurrentSavePath = SavePath;
	bDirty = bMarkDirty;

	OnProjectLoaded.Broadcast(); // temporary overrides (e.g. "Hide surroundings") reset here

	// Listeners apply state in a fixed order. ProjectLoaded is NOT broadcast here, so the building
	// service spawns exactly once (on AiStructure), without animation.
	for (const ETAChangeKind Kind : GetLoadApplyOrder())
	{
		OnProjectChanged.Broadcast(Kind);
	}
}

bool UTAProjectSubsystem::Load(const FString& Path)
{
	FTAProjectData Loaded;
	if (!ReadProjectFile(Path, Loaded))
	{
		return false;
	}
	ApplyLoadedProject(MoveTemp(Loaded), Path, /*bMarkDirty=*/false);
	return true;
}

bool UTAProjectSubsystem::Save()
{
	if (CurrentSavePath.IsEmpty())
	{
		if (!Project.ProjectId.IsValid())
		{
			Project.ProjectId = FGuid::NewGuid();
		}
		CurrentSavePath = GetDefaultSavePath(Project.ProjectId);
	}
	return SaveAs(CurrentSavePath);
}

bool UTAProjectSubsystem::WriteFileAtomic(const FString& Path, const FString& Contents)
{
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);

	const FString TempPath = Path + TEXT(".tmp");
	if (!FFileHelper::SaveStringToFile(Contents, *TempPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogTwinArchitect, Error, TEXT("Could not write temp file %s"), *TempPath);
		return false;
	}
	if (!IFileManager::Get().Move(*Path, *TempPath, /*bReplace=*/true, /*bEvenIfReadOnly=*/true))
	{
		UE_LOG(LogTwinArchitect, Error, TEXT("Could not rename %s to %s"), *TempPath, *Path);
		IFileManager::Get().Delete(*TempPath);
		return false;
	}
	return true;
}

FString UTAProjectSubsystem::GetBackupPath(const FString& SavePath, int32 Index)
{
	return FString::Printf(TEXT("%s.bak%d"), *SavePath, Index);
}

void UTAProjectSubsystem::RotateBackups(const FString& SavePath, int32 Count)
{
	if (Count <= 0 || !FPaths::FileExists(SavePath))
	{
		return;
	}
	IFileManager& FM = IFileManager::Get();
	// Drop the oldest, then shift each one up: bak(N-1) -> bakN ... bak1 -> bak2.
	FM.Delete(*GetBackupPath(SavePath, Count), false, true, true);
	for (int32 i = Count - 1; i >= 1; --i)
	{
		const FString From = GetBackupPath(SavePath, i);
		if (FPaths::FileExists(From))
		{
			FM.Move(*GetBackupPath(SavePath, i + 1), *From, true, true);
		}
	}
	// Copy (not move) the current file, so the main save stays in place if the write that follows fails.
	if (FM.Copy(*GetBackupPath(SavePath, 1), *SavePath, true, true) != COPY_OK)
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Could not create backup of %s"), *SavePath);
	}
}

bool UTAProjectSubsystem::SaveAs(const FString& Path)
{
	if (Path.IsEmpty())
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("SaveAs failed: empty path"));
		return false;
	}

	Project.ModifiedUtc = FDateTime::UtcNow();

	FString JsonString;
	if (!SerializeProjectToJson(Project, JsonString))
	{
		UE_LOG(LogTwinArchitect, Error, TEXT("SaveAs failed: could not serialize project to JSON"));
		return false;
	}

	RotateBackups(Path, MaxBackups);

	if (!WriteFileAtomic(Path, JsonString))
	{
		UE_LOG(LogTwinArchitect, Error, TEXT("SaveAs failed for %s"), *Path);
		return false;
	}

	// A real save supersedes any autosave for this file (and for the previous path, after a Save As).
	DiscardAutosave(GetAutosavePathFor(Path));
	if (!CurrentSavePath.IsEmpty() && CurrentSavePath != Path)
	{
		DiscardAutosave(GetAutosavePathFor(CurrentSavePath));
	}

	CurrentSavePath = Path;
	bDirty = false;
	return true;
}

FString UTAProjectSubsystem::GetAutosavePathFor(const FString& SavePath)
{
	if (SavePath.IsEmpty())
	{
		return FString();
	}
	return FPaths::GetPath(SavePath) / (FPaths::GetBaseFilename(SavePath) + TEXT(".autosave.tajson"));
}

FString UTAProjectSubsystem::GetSavePathForAutosave(const FString& AutosavePath)
{
	static const FString Suffix = TEXT(".autosave.tajson");
	if (!AutosavePath.EndsWith(Suffix))
	{
		return FString();
	}
	return AutosavePath.LeftChop(Suffix.Len()) + TEXT(".tajson");
}

bool UTAProjectSubsystem::WriteAutosave()
{
	if (CurrentSavePath.IsEmpty())
	{
		CurrentSavePath = GetDefaultSavePath(Project.ProjectId);
	}
	FString JsonString;
	if (!SerializeProjectToJson(Project, JsonString))
	{
		return false;
	}
	const FString AutoPath = GetAutosavePathFor(CurrentSavePath);
	const bool bOk = WriteFileAtomic(AutoPath, JsonString);
	if (bOk)
	{
		UE_LOG(LogTwinArchitect, Log, TEXT("Autosaved project to %s"), *AutoPath);
	}
	return bOk;
}

FString UTAProjectSubsystem::FindRecoverableAutosave(const FString& Dir)
{
	TArray<FString> Found;
	IFileManager::Get().FindFiles(Found, *(Dir / TEXT("*.autosave.tajson")), /*Files=*/true, /*Directories=*/false);

	FString Best;
	FDateTime BestTime = FDateTime::MinValue();
	for (const FString& Name : Found)
	{
		const FString AutoPath = Dir / Name;
		const FDateTime AutoTime = IFileManager::Get().GetTimeStamp(*AutoPath);
		const FString MainPath = GetSavePathForAutosave(AutoPath);
		if (FPaths::FileExists(MainPath) && AutoTime <= IFileManager::Get().GetTimeStamp(*MainPath))
		{
			continue; // the real save is newer; nothing to recover
		}
		if (AutoTime > BestTime)
		{
			BestTime = AutoTime;
			Best = AutoPath;
		}
	}
	return Best;
}

bool UTAProjectSubsystem::RecoverFromAutosave(const FString& AutosavePath)
{
	const FString MainPath = GetSavePathForAutosave(AutosavePath);
	FTAProjectData Recovered;
	if (MainPath.IsEmpty() || !ReadProjectFile(AutosavePath, Recovered))
	{
		return false;
	}
	// Keep pointing at the main file: the user still has to Save to make the recovery permanent.
	ApplyLoadedProject(MoveTemp(Recovered), MainPath, /*bMarkDirty=*/true);
	return true;
}

void UTAProjectSubsystem::DiscardAutosave(const FString& AutosavePath)
{
	if (!AutosavePath.IsEmpty() && FPaths::FileExists(AutosavePath))
	{
		IFileManager::Get().Delete(*AutosavePath, false, true, true);
	}
}

void UTAProjectSubsystem::SetLocation(const FTAGeoPoint& NewLocation)
{
	Project.Location = NewLocation;
	MarkDirtyAndNotify(ETAChangeKind::Location);
}

void UTAProjectSubsystem::SetBuildSite(const FTAGeoPoint& NewSite)
{
	Project.BuildSite = NewSite;
	MarkDirtyAndNotify(ETAChangeKind::Location);
}

FTAGeoPoint UTAProjectSubsystem::GetBuildSite() const
{
	return Project.BuildSite.IsSet() ? Project.BuildSite.GetValue() : Project.Location;
}

void UTAProjectSubsystem::ClearBuildSite()
{
	Project.BuildSite.Reset();
}

void UTAProjectSubsystem::SetAiStructure(const FTABuildingInstance& NewBuilding)
{
	Project.AiStructure = NewBuilding;
	// A new build sets the facade to spec.facade (card 33), so a later load does not re-apply a stale preset.
	Project.Facade = NewBuilding.Spec.Facade;
	MarkDirtyAndNotify(ETAChangeKind::AiStructure);
}

void UTAProjectSubsystem::ClearAiStructure()
{
	Project.AiStructure.Reset();
	MarkDirtyAndNotify(ETAChangeKind::AiStructure);
}

void UTAProjectSubsystem::AddComponent(const FTAPlacedComponent& Component)
{
	Project.Components.Add(Component);
	MarkDirtyAndNotify(ETAChangeKind::Components);
}

bool UTAProjectSubsystem::UpdateComponent(const FTAPlacedComponent& Component)
{
	for (FTAPlacedComponent& Existing : Project.Components)
	{
		if (Existing.Id == Component.Id)
		{
			Existing = Component;
			MarkDirtyAndNotify(ETAChangeKind::Components);
			return true;
		}
	}
	return false;
}

bool UTAProjectSubsystem::RemoveComponent(const FGuid& ComponentId)
{
	const int32 Removed = Project.Components.RemoveAll([&ComponentId](const FTAPlacedComponent& Item)
	{
		return Item.Id == ComponentId;
	});
	if (Removed > 0)
	{
		MarkDirtyAndNotify(ETAChangeKind::Components);
		return true;
	}
	return false;
}

void UTAProjectSubsystem::InsertComponent(int32 Index, const FTAPlacedComponent& Component)
{
	Project.Components.Insert(Component, FMath::Clamp(Index, 0, Project.Components.Num()));
	MarkDirtyAndNotify(ETAChangeKind::Components);
}

void UTAProjectSubsystem::SetEnvironment(const FTAEnvironmentState& NewEnvironment)
{
	Project.Environment = NewEnvironment;
	MarkDirtyAndNotify(ETAChangeKind::Environment);
}

void UTAProjectSubsystem::SetLayers(const FTALayerState& NewLayers)
{
	Project.Layers = NewLayers;
	MarkDirtyAndNotify(ETAChangeKind::Layers);
}

void UTAProjectSubsystem::SetUploadedRoadsPath(const FString& RelativePath)
{
	if (Project.UploadedRoadsPath == RelativePath)
	{
		return;
	}
	Project.UploadedRoadsPath = RelativePath;
	MarkDirtyAndNotify(ETAChangeKind::Layers);
}

void UTAProjectSubsystem::SetFacade(ETAFacadePreset NewFacade)
{
	const bool bSpecSame = !Project.AiStructure.IsSet() || Project.AiStructure->Spec.Facade == NewFacade;
	if (Project.Facade == NewFacade && bSpecSame)
	{
		return;
	}
	Project.Facade = NewFacade;
	if (Project.AiStructure.IsSet())
	{
		Project.AiStructure->Spec.Facade = NewFacade;
	}
	MarkDirtyAndNotify(ETAChangeKind::Facade);
}

void UTAProjectSubsystem::SetBuildingOpacity(float Opacity)
{
	const float Clamped = FMath::Clamp(Opacity, 0.f, 1.f);
	if (!Project.AiStructure.IsSet() || FMath::IsNearlyEqual(Project.AiStructure->Opacity, Clamped, 1e-4f))
	{
		return;
	}
	Project.AiStructure->Opacity = Clamped;
	MarkDirtyAndNotify(ETAChangeKind::BuildingView);
}

void UTAProjectSubsystem::SetBuildingExploded(bool bExploded)
{
	if (!Project.AiStructure.IsSet() || Project.AiStructure->bExploded == bExploded)
	{
		return;
	}
	Project.AiStructure->bExploded = bExploded;
	MarkDirtyAndNotify(ETAChangeKind::BuildingView);
}

void UTAProjectSubsystem::RenameProject(const FString& NewName)
{
	Project.Name = NewName;
	MarkDirtyAndNotify(ETAChangeKind::ProjectRenamed);
}

void UTAProjectSubsystem::UpsertUseCase(const FTAUseCaseDef& UseCase)
{
	FTAUseCaseDef Copy = UseCase;
	if (!Copy.Id.IsValid())
	{
		Copy.Id = FGuid::NewGuid();
	}
	if (FTAUseCaseDef* Existing = Project.UseCases.FindByPredicate([&Copy](const FTAUseCaseDef& U) { return U.Id == Copy.Id; }))
	{
		*Existing = Copy;
	}
	else
	{
		Project.UseCases.Add(Copy);
	}
	MarkDirtyAndNotify(ETAChangeKind::UseCases);
}

bool UTAProjectSubsystem::RemoveUseCase(const FGuid& UseCaseId)
{
	const int32 Removed = Project.UseCases.RemoveAll([&UseCaseId](const FTAUseCaseDef& U) { return U.Id == UseCaseId; });
	if (Removed > 0)
	{
		MarkDirtyAndNotify(ETAChangeKind::UseCases);
	}
	return Removed > 0;
}

void UTAProjectSubsystem::UpsertWorkOrder(const FTAWorkOrder& Order)
{
	FTAWorkOrder Copy = Order;
	if (!Copy.Id.IsValid())
	{
		Copy.Id = FGuid::NewGuid();
	}
	if (FTAWorkOrder* Existing = Project.WorkOrders.FindByPredicate([&Copy](const FTAWorkOrder& W) { return W.Id == Copy.Id; }))
	{
		*Existing = Copy;
	}
	else
	{
		Project.WorkOrders.Add(Copy);
	}
	MarkDirtyAndNotify(ETAChangeKind::WorkOrders);
}

bool UTAProjectSubsystem::UpsertCameraPath(const FTACameraPath& Path)
{
	FTACameraPath Clean;
	if (!FTACameraPaths::Sanitize(Path, Clean)) { return false; }
	if (!Clean.Id.IsValid()) { Clean.Id = FGuid::NewGuid(); }
	if (FTACameraPath* Existing = Project.CameraPaths.FindByPredicate([&Clean](const FTACameraPath& P) { return P.Id == Clean.Id; }))
	{
		*Existing = Clean;
	}
	else
	{
		if (Project.CameraPaths.Num() >= FTACameraPaths::MaxPaths) { return false; }
		Project.CameraPaths.Add(Clean);
	}
	MarkDirtyAndNotify(ETAChangeKind::CameraPaths);
	return true;
}

bool UTAProjectSubsystem::RemoveCameraPath(const FGuid& Id)
{
	const int32 Removed = Project.CameraPaths.RemoveAll([&Id](const FTACameraPath& P) { return P.Id == Id; });
	if (Removed > 0) { MarkDirtyAndNotify(ETAChangeKind::CameraPaths); }
	return Removed > 0;
}

void UTAProjectSubsystem::SetSemanticStore(const FTASemanticStore& Store)
{
	Project.Semantic = Store;
	MarkDirtyAndNotify(ETAChangeKind::Semantic);
}

void UTAProjectSubsystem::UpsertSemanticAsset(const FTASemanticAsset& Asset)
{
	FTASemanticAsset Copy = Asset;
	if (!Copy.Id.IsValid())
	{
		Copy.Id = FGuid::NewGuid();
	}
	if (FTASemanticAsset* Existing = Project.Semantic.Assets.FindByPredicate([&Copy](const FTASemanticAsset& A) { return A.Id == Copy.Id; }))
	{
		*Existing = Copy;
	}
	else
	{
		Project.Semantic.Assets.Add(Copy);
	}
	MarkDirtyAndNotify(ETAChangeKind::Semantic);
}

void UTAProjectSubsystem::AddRelationship(const FTARelationship& Relationship)
{
	FTARelationship Copy = Relationship;
	if (!Copy.Id.IsValid())
	{
		Copy.Id = FGuid::NewGuid();
	}
	Project.Semantic.Relationships.Add(Copy);
	MarkDirtyAndNotify(ETAChangeKind::Semantic);
}

bool UTAProjectSubsystem::RemoveRelationship(const FGuid& RelationshipId)
{
	const int32 Removed = Project.Semantic.Relationships.RemoveAll([&RelationshipId](const FTARelationship& R) { return R.Id == RelationshipId; });
	if (Removed > 0)
	{
		MarkDirtyAndNotify(ETAChangeKind::Semantic);
	}
	return Removed > 0;
}

void UTAProjectSubsystem::MarkDirtyAndNotify(ETAChangeKind Kind)
{
	Project.ModifiedUtc = FDateTime::UtcNow();
	bDirty = true;
	OnProjectChanged.Broadcast(Kind);
}

bool UTAProjectSubsystem::SerializeProjectToJson(const FTAProjectData& Data, FString& OutJson)
{
	TSharedPtr<FJsonObject> RootObj = FJsonObjectConverter::UStructToJsonObject(Data);
	if (!RootObj.IsValid())
	{
		return false;
	}

	if (Data.AiStructure.IsSet())
	{
		TSharedPtr<FJsonObject> AiObj = FJsonObjectConverter::UStructToJsonObject(Data.AiStructure.GetValue());
		if (!AiObj.IsValid())
		{
			return false;
		}
		RootObj->SetObjectField(TEXT("aiStructure"), AiObj);
	}
	else
	{
		RootObj->SetField(TEXT("aiStructure"), MakeShared<FJsonValueNull>());
	}

	if (Data.BuildSite.IsSet())
	{
		if (TSharedPtr<FJsonObject> SiteObj = FJsonObjectConverter::UStructToJsonObject(Data.BuildSite.GetValue()))
		{
			RootObj->SetObjectField(TEXT("buildSite"), SiteObj);
		}
	}
	else
	{
		RootObj->SetField(TEXT("buildSite"), MakeShared<FJsonValueNull>());
	}

	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutJson);
	return FJsonSerializer::Serialize(RootObj.ToSharedRef(), Writer);
}

bool UTAProjectSubsystem::DeserializeProjectFromJson(const FString& JsonString, FTAProjectData& OutData)
{
	TSharedPtr<FJsonObject> RootObj;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);
	if (!FJsonSerializer::Deserialize(Reader, RootObj) || !RootObj.IsValid())
	{
		return false;
	}

	int32 SchemaVersion = 0;
	if (!RootObj->TryGetNumberField(TEXT("schemaVersion"), SchemaVersion) || SchemaVersion <= 0)
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Project JSON missing valid schemaVersion"));
		return false;
	}

	if (SchemaVersion > CurrentSchemaVersion)
	{
		// Saved by a newer version: do not guess (the caller shows "This project was saved by a newer version of Twin Architect").
		UE_LOG(LogTwinArchitect, Warning, TEXT("Project schema %d is newer than this build (%d): refusing to load"), SchemaVersion, CurrentSchemaVersion);
		return false;
	}
	if (SchemaVersion < CurrentSchemaVersion)
	{
		Migrate(SchemaVersion, RootObj);
		FString MigratedName;
		RootObj->TryGetStringField(TEXT("name"), MigratedName);
		UE_LOG(LogTwinArchitect, Log, TEXT("Migrated project schema %d -> %d (%s)"), SchemaVersion, CurrentSchemaVersion, *MigratedName);
	}

	FTAProjectData Parsed;
	if (!FJsonObjectConverter::JsonObjectToUStruct(RootObj.ToSharedRef(), &Parsed, 0, 0))
	{
		return false;
	}

	if (RootObj->HasTypedField<EJson::Object>(TEXT("aiStructure")))
	{
		TSharedPtr<FJsonObject> AiObj = RootObj->GetObjectField(TEXT("aiStructure"));
		FTABuildingInstance AiInstance;
		if (!FJsonObjectConverter::JsonObjectToUStruct(AiObj.ToSharedRef(), &AiInstance, 0, 0))
		{
			return false;
		}
		Parsed.AiStructure = AiInstance;
	}
	else
	{
		Parsed.AiStructure.Reset();
	}

	if (RootObj->HasTypedField<EJson::Object>(TEXT("buildSite")))
	{
		TSharedPtr<FJsonObject> SiteObj = RootObj->GetObjectField(TEXT("buildSite"));
		FTAGeoPoint SiteVal;
		if (FJsonObjectConverter::JsonObjectToUStruct(SiteObj.ToSharedRef(), &SiteVal, 0, 0))
		{
			Parsed.BuildSite = SiteVal;
		}
	}

	// Sanitise the v3 blocks: duplicate ids keep the first; a relationship that names a missing asset is dropped.
	{
		TSet<FGuid> Seen;
		const int32 AssetsBefore = Parsed.Semantic.Assets.Num();
		Parsed.Semantic.Assets.RemoveAll([&Seen](const FTASemanticAsset& A) { bool bDup = false; Seen.Add(A.Id, &bDup); return !A.Id.IsValid() || bDup; });
		TSet<FGuid> RelSeen;
		const int32 RelBefore = Parsed.Semantic.Relationships.Num();
		Parsed.Semantic.Relationships.RemoveAll([&Seen, &RelSeen](const FTARelationship& R)
		{
			bool bDup = false;
			RelSeen.Add(R.Id, &bDup);
			return !R.Id.IsValid() || bDup || !Seen.Contains(R.FromId) || !Seen.Contains(R.ToId);
		});
		const int32 DroppedAssets = AssetsBefore - Parsed.Semantic.Assets.Num();
		const int32 DroppedRels = RelBefore - Parsed.Semantic.Relationships.Num();
		if (DroppedAssets > 0 || DroppedRels > 0)
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("Project load: dropped %d duplicate / invalid semantic assets and %d dangling relationships"), DroppedAssets, DroppedRels);
		}
		TSet<FGuid> UcSeen;
		Parsed.UseCases.RemoveAll([&UcSeen](const FTAUseCaseDef& U) { bool bDup = false; UcSeen.Add(U.Id, &bDup); return !U.Id.IsValid() || bDup; });
	}
	Parsed.SchemaVersion = CurrentSchemaVersion; // the next Save() writes the current schema
	OutData = MoveTemp(Parsed);
	return true;
}

void UTAProjectSubsystem::Migrate(int32 FromVersion, TSharedPtr<FJsonObject> JsonObj)
{
	if (!JsonObj.IsValid())
	{
		return;
	}
	// v1 -> v2: the G3 additions (sensors, scenario, use-case flow) are not saved in the project in this build: nothing to add.
	// v2 -> v3 (G2-00): the use cases, work orders and semantic store start empty. Every old field is left as it is.
	if (FromVersion < 3)
	{
		if (!JsonObj->HasTypedField<EJson::Array>(TEXT("useCases")))
		{
			JsonObj->SetArrayField(TEXT("useCases"), TArray<TSharedPtr<FJsonValue>>());
		}
		if (!JsonObj->HasTypedField<EJson::Array>(TEXT("workOrders")))
		{
			JsonObj->SetArrayField(TEXT("workOrders"), TArray<TSharedPtr<FJsonValue>>());
		}
		if (!JsonObj->HasTypedField<EJson::Object>(TEXT("semantic")))
		{
			TSharedPtr<FJsonObject> Semantic = MakeShared<FJsonObject>();
			Semantic->SetArrayField(TEXT("assets"), TArray<TSharedPtr<FJsonValue>>());
			Semantic->SetArrayField(TEXT("relationships"), TArray<TSharedPtr<FJsonValue>>());
			Semantic->SetArrayField(TEXT("ifcModels"), TArray<TSharedPtr<FJsonValue>>());
			JsonObj->SetObjectField(TEXT("semantic"), Semantic);
		}
	}
	JsonObj->SetNumberField(TEXT("schemaVersion"), CurrentSchemaVersion);
}
