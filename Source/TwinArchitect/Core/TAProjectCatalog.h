#pragma once

#include "CoreMinimal.h"
#include "Core/TAProjectTypes.h"

/** One row of the Console project grid (BT-49). */
struct TWINARCHITECT_API FTAProjectSummary
{
	FString Path;           // absolute path of <id>.tajson
	FGuid ProjectId;
	FString Name;
	FTAGeoPoint Location;
	FDateTime ModifiedUtc;
	FString BuildingSummary; // e.g. "Twin · 18 floors · 82.8 m" or "No AI structure"
	int32 ComponentCount = 0;
	FString ThumbnailPath;   // <id>.png next to the project file (may not exist)

	FString GetLocationLabel() const;
};

enum class ETAProjectSort : uint8
{
	LastEdited, // newest first
	Name,       // A-Z, case-insensitive
};

/**
 * File-level project management for the Console screen. Pure static helpers so they can be unit-tested
 * against a temp directory. Every destructive call is restricted to files inside the given projects dir.
 */
class TWINARCHITECT_API FTAProjectCatalog
{
public:
	static constexpr int32 ThumbnailWidth = 512;
	static constexpr int32 ThumbnailHeight = 288;

	/** All <id>.tajson files in Dir (autosaves, backups and Trash excluded). */
	static TArray<FTAProjectSummary> ListProjects(const FString& Dir);

	/** Keeps rows whose name contains Search (case-insensitive; empty = all) and sorts them. */
	static void FilterAndSort(TArray<FTAProjectSummary>& Rows, const FString& Search, ETAProjectSort Sort);

	static bool ReadSummary(const FString& Path, FTAProjectSummary& Out);
	static FString GetThumbnailPath(const FString& ProjectPath);

	/** Creates a new empty project file in Dir. Returns its path, or empty on failure. */
	static FString CreateProject(const FString& Dir, const FString& Name, const FTAGeoPoint& Location);

	/** Changes the name stored in the project file (the file name is the GUID and does not change). */
	static bool RenameProject(const FString& Dir, const FString& Path, const FString& NewName);

	/** Copies a project under a new GUID named "<name> copy" (thumbnail included). Returns the new path. */
	static FString DuplicateProject(const FString& Dir, const FString& Path);

	/**
	 * Moves the project file and its backups, autosave and thumbnail to Dir/Trash/<timestamp>/.
	 * Refuses (returns false, touches nothing) unless Path is a .tajson directly inside Dir.
	 */
	static bool MoveToTrash(const FString& Dir, const FString& Path);

	/** True only for a *.tajson (not autosave) file that sits directly in Dir, after resolving ".." etc. */
	static bool IsManagedProjectFile(const FString& Dir, const FString& Path);

	/** Resizes a captured RGBA bitmap to 512x288 (centre crop to 16:9) and writes it as PNG. */
	static bool WriteThumbnail(const FString& ProjectPath, int32 Width, int32 Height, const TArray<FColor>& Pixels);
};
