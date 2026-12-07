#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Models/TAGltfParser.h"
#include "TAModelLibrary.generated.h"

/** One imported model in the library (BT-52). */
struct TWINARCHITECT_API FTAModelEntry
{
	/** Folder name under Saved/Models: lower-case letters and digits only (validated, never used as a path unchecked). */
	FString Id;
	/** Display name: the file's name without extension, sanitised. */
	FString Name;
	/** "model.glb" or "model.gltf" inside the model's folder. */
	FString FileName;
	int64 SizeBytes = 0;
	int32 Triangles = 0;
	int32 Vertices = 0;
	/** Metres: X = front, Y = side, Z = up. */
	FVector SizeM = FVector::ZeroVector;
	FDateTime ImportedUtc;
};

struct TWINARCHITECT_API FTAModelImportResult
{
	bool bOk = false;
	FString Error;
	FTAModelEntry Entry;
	TArray<FString> Warnings;
	/** ImportBundled only: the library already held exactly these bytes under that id, so nothing was written. */
	bool bAlreadyPresent = false;
};

DECLARE_MULTICAST_DELEGATE(FTAOnModelLibraryChanged);

/**
 * The user's 3D model library (BT-52, "My 3D models"): Saved/Models/<id>/{model.glb | model.gltf, thumb.png, meta.json}.
 *
 * It is app-wide, not per project: a project stores only the library id of each placed model (FTAPlacedComponent::ModelId),
 * so the same model can be placed in any project on this machine. Import validates the file with our own parser FIRST and
 * stores exactly the bytes it validated (read once - no check-then-copy gap). Nothing is written for a rejected file.
 */
UCLASS()
class TWINARCHITECT_API UTAModelLibrary : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxModels = 200;
	/** Parsed models kept in memory (most recently used first). */
	static constexpr int32 MaxCachedModels = 4;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	/** A library id: 1-32 characters of a-z / 0-9. Anything else (".." , slashes ...) is refused before it touches a path. */
	static bool IsValidId(const FString& Id);
	/** ".glb" or ".gltf" (case-insensitive). */
	static bool IsSupportedExtension(const FString& Path);
	/** A display name from a file name: control characters dropped, whitespace collapsed, at most 40 characters, never empty. */
	static FString SanitizeName(const FString& FileStem);

	/** Saved/Models unless overridden. */
	FString GetRootDir() const;
	/** Tests: use another folder (and rescan it). Empty restores the default. */
	void SetRootDirOverride(const FString& Dir);

	/** Rescans the library folder. */
	void Reload();

	/** Validates, stores and indexes a model file. Never throws; every failure is a message in the result. */
	FTAModelImportResult ImportFile(const FString& SourcePath);

	/**
	 * Installs a model that ships with the app (the demo preset's models) under a FIXED id, so a project can name it before the
	 * model exists on this machine. Same validation as ImportFile. Idempotent: identical bytes already stored under the id are
	 * left alone (bAlreadyPresent); a different file under that id (a newer bundled version) replaces it. DisplayName is the
	 * library's name for it (sanitised).
	 */
	FTAModelImportResult ImportBundled(const FString& FixedId, const FString& SourcePath, const FString& DisplayName);

	/**
	 * BT-121: stores a model the app generated itself (the AI Builder's part-assembly compiler) under a new random id. The bytes go
	 * through exactly the same validation as ImportFile (our parser first, then store the validated bytes), so a generated model
	 * is held to the same limits as a file the user picked.
	 */
	FTAModelImportResult ImportGenerated(const TArray<uint8>& GlbBytes, const FString& DisplayName);

	/** Deletes a model's files. False for an unknown / invalid id. */
	bool RemoveModel(const FString& Id);

	int32 GetCount() const { return Models.Num(); }
	const TArray<FTAModelEntry>& GetModels() const { return Models; }
	const FTAModelEntry* Find(const FString& Id) const;

	FString GetModelFilePath(const FString& Id) const;
	FString GetThumbnailPath(const FString& Id) const;

	/** The parsed model (cached). Null for an unknown id or a file that no longer parses (OutError says why). */
	TSharedPtr<const FTAGltfModel> LoadModel(const FString& Id, FString* OutError = nullptr);

	/** Models currently held in the parse cache (tests). */
	int32 GetCachedModelCount() const { return Cache.Num(); }

	FTAOnModelLibraryChanged OnChanged;

private:
	/** The shared tail of ImportFile / ImportBundled. FixedId empty = a new random id. */
	FTAModelImportResult ImportBytes(const TArray<uint8>& Bytes, const FString& DisplayName, const FString& SourceName,
		const FString& FixedId);
	FString GetModelDir(const FString& Id) const;
	void AddToCache(const FString& Id, TSharedPtr<const FTAGltfModel> Model);
	void SortModels();

	TArray<FTAModelEntry> Models;
	TArray<TPair<FString, TSharedPtr<const FTAGltfModel>>> Cache;
	FString RootOverride;
};
