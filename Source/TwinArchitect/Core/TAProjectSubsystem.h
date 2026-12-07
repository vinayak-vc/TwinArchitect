#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "Core/TAProjectTypes.h"
#include "TAProjectSubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FTAOnProjectChanged, ETAChangeKind);

/**
 * Single owner of FTAProjectData for the running application.
 * All mutations go through typed mutators, which mark the project dirty and broadcast OnProjectChanged.
 */
UCLASS()
class TWINARCHITECT_API UTAProjectSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Number of rolling backups kept next to a save file (<file>.bak1 is the newest). */
	static constexpr int32 MaxBackups = 3;
	/** Autosave cadence while the project is dirty. */
	static constexpr float AutosaveIntervalSeconds = 120.f;

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Project")
	void NewProject();

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Project")
	bool Load(const FString& Path);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Project")
	bool Save();

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Project")
	bool SaveAs(const FString& Path);

	const FTAProjectData& GetProject() const { return Project; }

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Project")
	bool IsDirty() const { return bDirty; }

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Project")
	FString GetCurrentSavePath() const { return CurrentSavePath; }

	static FString GetDefaultSavePath(const FGuid& ProjectId);
	static FString GetProjectsDir();

	// --- Backups (.bak1..MaxBackups) ---
	static FString GetBackupPath(const FString& SavePath, int32 Index);
	/** Shifts .bak(N-1) -> .bakN and the current file -> .bak1. Called by SaveAs before replacing an existing file. */
	static void RotateBackups(const FString& SavePath, int32 Count = MaxBackups);

	// --- Autosave / recovery ---
	/** <dir>/<id>.tajson -> <dir>/<id>.autosave.tajson */
	static FString GetAutosavePathFor(const FString& SavePath);
	/** Inverse of GetAutosavePathFor. Empty if the path is not an autosave file. */
	static FString GetSavePathForAutosave(const FString& AutosavePath);
	/** Writes the current state to the autosave file (atomic). Does not clear the dirty flag. */
	bool WriteAutosave();
	/** Newest autosave in Dir that is newer than its main .tajson (or whose main file is missing). Empty if none. */
	static FString FindRecoverableAutosave(const FString& Dir);
	/** Loads an autosave, keeps the main save path, and leaves the project dirty. */
	bool RecoverFromAutosave(const FString& AutosavePath);
	static void DiscardAutosave(const FString& AutosavePath);

	/** Order in which Load() broadcasts change kinds (location -> layers -> environment -> building -> components -> facade -> camera). */
	static const TArray<ETAChangeKind>& GetLoadApplyOrder();

	// Typed mutators
	void SetLocation(const FTAGeoPoint& NewLocation);
	void SetBuildSite(const FTAGeoPoint& NewSite);
	/** Sets the build site WITHOUT telling anyone (no re-placing of every component, no environment re-apply): for cinematics, where that cost a 2.7 s hitch. */
	void SetBuildSiteQuiet(const FTAGeoPoint& NewSite) { Project.BuildSite = NewSite; }
	FTAGeoPoint GetBuildSite() const;
	void ClearBuildSite();
	void SetAiStructure(const FTABuildingInstance& NewBuilding);
	void ClearAiStructure();
	void AddComponent(const FTAPlacedComponent& Component);
	bool UpdateComponent(const FTAPlacedComponent& Component);
	bool RemoveComponent(const FGuid& ComponentId);
	/** Inserts at Index (clamped); used by undo so a restored component keeps its list position (BT-43). */
	void InsertComponent(int32 Index, const FTAPlacedComponent& Component);
	void SetEnvironment(const FTAEnvironmentState& NewEnvironment);
	void SetLayers(const FTALayerState& NewLayers);
	/** BT-47: sets (or clears, with an empty string) the uploaded roads file. Marks dirty and broadcasts Layers. No-op when unchanged. */
	void SetUploadedRoadsPath(const FString& RelativePath);
	/** Project facade + the AI structure's spec facade, kept in sync (card 33). No-op when unchanged. Broadcasts Facade. */
	void SetFacade(ETAFacadePreset NewFacade);
	/** Stores AiStructure.Opacity, the facade opacity multiplier 0..1 (no-op without a structure or when unchanged). Broadcasts BuildingView. */
	void SetBuildingOpacity(float Opacity);
	/** Stores AiStructure.bExploded (no-op without a structure). Broadcasts BuildingView, not AiStructure. */
	void SetBuildingExploded(bool bExploded);
	void RenameProject(const FString& NewName);

	// G2-00 (schema v3): use cases, work orders, semantic store. Each marks dirty and broadcasts its change kind.
	/** Inserts, or replaces the use case with the same Id. */
	void UpsertUseCase(const FTAUseCaseDef& UseCase);
	bool RemoveUseCase(const FGuid& UseCaseId);
	void UpsertWorkOrder(const FTAWorkOrder& Order);

	/** BT-140: adds or replaces a camera path (sanitised: name, key count, durations). False when the path has no usable keys or the limit of paths is reached. */
	bool UpsertCameraPath(const FTACameraPath& Path);
	bool RemoveCameraPath(const FGuid& Id);
	void SetSemanticStore(const FTASemanticStore& Store);
	void UpsertSemanticAsset(const FTASemanticAsset& Asset);
	void AddRelationship(const FTARelationship& Relationship);
	bool RemoveRelationship(const FGuid& RelationshipId);

	/** The schema this build writes. Older files are migrated on load; newer ones are refused. */
	static constexpr int32 CurrentSchemaVersion = 3;

	// Pure JSON helpers (public for unit testing)
	static bool SerializeProjectToJson(const FTAProjectData& Data, FString& OutJson);
	static bool DeserializeProjectFromJson(const FString& JsonString, FTAProjectData& OutData);
	static void Migrate(int32 FromVersion, TSharedPtr<FJsonObject> JsonObj);
	/** Writes <Path>.tmp then renames it over Path. */
	static bool WriteFileAtomic(const FString& Path, const FString& Contents);

	FTAOnProjectChanged OnProjectChanged;
	/** Fires once at the start of applying a loaded / recovered / new project, before the per-kind broadcasts. */
	FSimpleMulticastDelegate OnProjectLoaded;

private:
	void MarkDirtyAndNotify(ETAChangeKind Kind);
	bool ReadProjectFile(const FString& Path, FTAProjectData& OutData) const;
	void ApplyLoadedProject(FTAProjectData&& Data, const FString& SavePath, bool bMarkDirty);
	bool TickAutosave(float DeltaTime);

	FTSTicker::FDelegateHandle AutosaveTickHandle;

	FTAProjectData Project;
	FString CurrentSavePath;
	bool bDirty = false;
};
