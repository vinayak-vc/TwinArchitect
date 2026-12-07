#pragma once

#include "CoreMinimal.h"
#include "Semantic/TAIfcParser.h"
#include "Semantic/TASemanticTypes.h"

/**
 * G2-12 (BT-107): the IFC import pipeline. Parses a file off the game thread (progress, cancel), extracts the building's metadata and
 * its element categories, and turns them into SEMANTIC ASSETS (1 building + 1 per non-empty category) with `contains` relationships and
 * an FTAIfcModelRef; the source file is copied into the project folder (ifc/<name>). Geometry is never part of the project file.
 */
struct TWINARCHITECT_API FTAIfcImportOptions
{
	/** Absolute project folder (Saved/Projects/<id>); empty = do not copy the file. */
	FString ProjectDir;
	FTAIfcParseOptions Parse;
};

struct TWINARCHITECT_API FTAIfcImportResult
{
	bool bOk = false;
	FString Error;
	/** "IFC linked - 10 element categories imported" */
	FString Message;
	TSharedPtr<FTAIfcModel> Model;
	FTAIfcModelRef Ref;
	FTASemanticAsset Building;
	TArray<FTASemanticAsset> Categories;
	TArray<FTARelationship> Relationships;
	double ParseSeconds = 0.0;
	double MeshSeconds = 0.0;
};

struct TWINARCHITECT_API FTAIfcImport
{
	/** Everything, on the calling thread (tests; the job below runs it on a worker). */
	static FTAIfcImportResult ImportFile(const FString& SourcePath, const FTAIfcImportOptions& Options = FTAIfcImportOptions());
	/** The assets of an already parsed model. */
	static void BuildAssets(const FTAIfcModel& Model, const FString& FileName, int64 FileBytes, FTAIfcImportResult& InOut);
	/** Adds the result to a store, replacing an earlier import of the same file name (its building, categories, relationships and ref). */
	static void ApplyToStore(const FTAIfcImportResult& Result, FTASemanticStore& Store);
	/** Letters, digits, '.', '-', '_' only; always ends in ".ifc"; at most 80 characters. Never a path. */
	static FString SafeFileName(const FString& FileName);
	/** The cap of Element assets: elements are summarised per category, not stored one by one. */
	static const TCHAR* GetCategoryAssetNote() { return TEXT("Elements are summarised per category."); }
};

/** An import running on a worker thread; poll it from the game thread. */
class TWINARCHITECT_API FTAIfcImportJob
{
public:
	enum class EState : uint8 { Idle, Running, Done, Failed, Cancelled };

	void Start(const FString& SourcePath, FTAIfcImportOptions Options);
	void Cancel();
	/** Call from the game thread; returns the state. */
	EState Poll();
	float GetProgress() const;
	/** "Parsing 31.6 MB..." etc. */
	FString GetStageText() const;
	const FTAIfcImportResult& GetResult() const { return Result; }
	bool IsRunning() const { return State == EState::Running; }

private:
	struct FShared;
	TSharedPtr<FShared> Shared;
	TFuture<void> Future;
	EState State = EState::Idle;
	FTAIfcImportResult Result;
};
