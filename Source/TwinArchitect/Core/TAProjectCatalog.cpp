#include "Core/TAProjectCatalog.h"
#include "Core/TALog.h"
#include "Core/TAProjectSubsystem.h"
#include "Geo/TARoadsImport.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	const TCHAR* ProjectExt = TEXT(".tajson");
	const TCHAR* AutosaveSuffix = TEXT(".autosave.tajson");

	FString FullPath(const FString& In)
	{
		FString Out = FPaths::ConvertRelativePathToFull(In);
		FPaths::NormalizeFilename(Out);
		FPaths::CollapseRelativeDirectories(Out);
		return Out;
	}

	bool ReadProject(const FString& Path, FTAProjectData& Out)
	{
		FString Json;
		return FFileHelper::LoadFileToString(Json, *Path) && UTAProjectSubsystem::DeserializeProjectFromJson(Json, Out);
	}

	bool WriteProject(const FString& Path, const FTAProjectData& Data)
	{
		FString Json;
		return UTAProjectSubsystem::SerializeProjectToJson(Data, Json) && UTAProjectSubsystem::WriteFileAtomic(Path, Json);
	}
}

FString FTAProjectSummary::GetLocationLabel() const
{
	return FString::Printf(TEXT("%.4f, %.4f"), Location.Lat, Location.Lon);
}

FString FTAProjectCatalog::GetThumbnailPath(const FString& ProjectPath)
{
	return FPaths::GetPath(ProjectPath) / (FPaths::GetBaseFilename(ProjectPath) + TEXT(".png"));
}

bool FTAProjectCatalog::ReadSummary(const FString& Path, FTAProjectSummary& Out)
{
	FTAProjectData Data;
	if (!ReadProject(Path, Data))
	{
		return false;
	}
	Out.Path = Path;
	Out.ProjectId = Data.ProjectId;
	Out.Name = Data.Name;
	Out.Location = Data.Location;
	Out.ModifiedUtc = Data.ModifiedUtc;
	Out.ComponentCount = Data.Components.Num();
	Out.ThumbnailPath = GetThumbnailPath(Path);
	if (Data.AiStructure.IsSet())
	{
		const FTABuildingSpec& Spec = Data.AiStructure->Spec;
		Out.BuildingSummary = FString::Printf(TEXT("%s · %d floors · %.0f m"),
			*UEnum::GetDisplayValueAsText(Spec.Form).ToString(), Spec.Floors, Spec.Floors * Spec.FloorHeight);
	}
	else
	{
		Out.BuildingSummary = TEXT("No AI structure");
	}
	return true;
}

TArray<FTAProjectSummary> FTAProjectCatalog::ListProjects(const FString& Dir)
{
	TArray<FTAProjectSummary> Rows;
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.tajson")), /*Files=*/true, /*Directories=*/false);
	for (const FString& File : Files)
	{
		if (File.EndsWith(AutosaveSuffix))
		{
			continue;
		}
		FTAProjectSummary Row;
		if (ReadSummary(Dir / File, Row))
		{
			Rows.Add(MoveTemp(Row));
		}
		else
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("Console: skipping unreadable project %s"), *File);
		}
	}
	return Rows;
}

void FTAProjectCatalog::FilterAndSort(TArray<FTAProjectSummary>& Rows, const FString& Search, ETAProjectSort Sort)
{
	const FString Needle = Search.TrimStartAndEnd();
	if (!Needle.IsEmpty())
	{
		Rows.RemoveAll([&Needle](const FTAProjectSummary& R) { return !R.Name.Contains(Needle, ESearchCase::IgnoreCase); });
	}
	if (Sort == ETAProjectSort::Name)
	{
		Rows.StableSort([](const FTAProjectSummary& A, const FTAProjectSummary& B)
		{
			return A.Name.Compare(B.Name, ESearchCase::IgnoreCase) < 0;
		});
	}
	else
	{
		Rows.StableSort([](const FTAProjectSummary& A, const FTAProjectSummary& B) { return A.ModifiedUtc > B.ModifiedUtc; });
	}
}

FString FTAProjectCatalog::CreateProject(const FString& Dir, const FString& Name, const FTAGeoPoint& Location)
{
	FTAProjectData Data;
	Data.ProjectId = FGuid::NewGuid();
	Data.Name = Name.TrimStartAndEnd().IsEmpty() ? FString(TEXT("New project")) : Name.TrimStartAndEnd();
	Data.Location = Location;
	Data.CreatedUtc = FDateTime::UtcNow();
	Data.ModifiedUtc = Data.CreatedUtc;
	const FString Path = Dir / (Data.ProjectId.ToString(EGuidFormats::DigitsWithHyphens) + ProjectExt);
	return WriteProject(Path, Data) ? Path : FString();
}

bool FTAProjectCatalog::RenameProject(const FString& Dir, const FString& Path, const FString& NewName)
{
	const FString Trimmed = NewName.TrimStartAndEnd();
	FTAProjectData Data;
	if (Trimmed.IsEmpty() || !IsManagedProjectFile(Dir, Path) || !ReadProject(Path, Data))
	{
		return false;
	}
	Data.Name = Trimmed;
	Data.ModifiedUtc = FDateTime::UtcNow();
	return WriteProject(Path, Data);
}

FString FTAProjectCatalog::DuplicateProject(const FString& Dir, const FString& Path)
{
	FTAProjectData Data;
	if (!IsManagedProjectFile(Dir, Path) || !ReadProject(Path, Data))
	{
		return FString();
	}
	const FString OldRoadsPath = Data.UploadedRoadsPath;
	Data.ProjectId = FGuid::NewGuid();
	Data.Name += TEXT(" copy");
	Data.CreatedUtc = FDateTime::UtcNow();
	Data.ModifiedUtc = Data.CreatedUtc;

	// BT-47: the copy gets its own uploaded roads file (<new id>/roads.geojson) so the two projects never share or lose it.
	if (!OldRoadsPath.IsEmpty())
	{
		FString OldFull, NewRelative, Ignored;
		Data.UploadedRoadsPath.Empty();
		if (FTARoadsImport::ResolveStoredPath(Dir, OldRoadsPath, OldFull) && FPaths::FileExists(OldFull)
			&& FTARoadsImport::CopyIntoProject(OldFull, Dir, Data.ProjectId, NewRelative, Ignored))
		{
			Data.UploadedRoadsPath = NewRelative;
		}
	}
	const FString NewPath = Dir / (Data.ProjectId.ToString(EGuidFormats::DigitsWithHyphens) + ProjectExt);
	if (!WriteProject(NewPath, Data))
	{
		return FString();
	}
	const FString Thumb = GetThumbnailPath(Path);
	if (FPaths::FileExists(Thumb))
	{
		IFileManager::Get().Copy(*GetThumbnailPath(NewPath), *Thumb, true, true);
	}
	return NewPath;
}

bool FTAProjectCatalog::IsManagedProjectFile(const FString& Dir, const FString& Path)
{
	if (Dir.IsEmpty() || Path.IsEmpty())
	{
		return false;
	}
	const FString FullDir = FullPath(Dir);
	const FString FullFile = FullPath(Path);
	// Must sit DIRECTLY in Dir (not in Trash or any other sub-folder) and be a real project file.
	return FPaths::GetPath(FullFile).Equals(FullDir, ESearchCase::IgnoreCase)
		&& FullFile.EndsWith(ProjectExt)
		&& !FullFile.EndsWith(AutosaveSuffix)
		&& FPaths::FileExists(FullFile);
}

bool FTAProjectCatalog::MoveToTrash(const FString& Dir, const FString& Path)
{
	if (!IsManagedProjectFile(Dir, Path))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Console: refusing to trash %s (not a project inside %s)"), *Path, *Dir);
		return false;
	}
	const FString FullFile = FullPath(Path);
	const FString TrashDir = FullPath(Dir) / TEXT("Trash") / FDateTime::UtcNow().ToString(TEXT("%Y%m%d_%H%M%S_%s"));
	IFileManager& FM = IFileManager::Get();
	if (!FM.MakeDirectory(*TrashDir, true))
	{
		return false;
	}

	// The main file must move; the companions are best-effort.
	if (!FM.Move(*(TrashDir / FPaths::GetCleanFilename(FullFile)), *FullFile, true, true))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Console: could not move %s to trash"), *FullFile);
		return false;
	}
	TArray<FString> Companions = {
		UTAProjectSubsystem::GetAutosavePathFor(FullFile),
		GetThumbnailPath(FullFile),
	};
	for (int32 i = 1; i <= UTAProjectSubsystem::MaxBackups; ++i)
	{
		Companions.Add(UTAProjectSubsystem::GetBackupPath(FullFile, i));
	}
	for (const FString& Companion : Companions)
	{
		if (FPaths::FileExists(Companion))
		{
			FM.Move(*(TrashDir / FPaths::GetCleanFilename(Companion)), *Companion, true, true);
		}
	}
	return true;
}

bool FTAProjectCatalog::WriteThumbnail(const FString& ProjectPath, int32 Width, int32 Height, const TArray<FColor>& Pixels)
{
	if (Width <= 0 || Height <= 0 || Pixels.Num() != Width * Height)
	{
		return false;
	}
	// Centre-crop to 16:9 so the thumbnail is never stretched.
	const float TargetAspect = static_cast<float>(ThumbnailWidth) / ThumbnailHeight;
	int32 CropW = Width;
	int32 CropH = Height;
	if (static_cast<float>(Width) / Height > TargetAspect)
	{
		CropW = FMath::RoundToInt(Height * TargetAspect);
	}
	else
	{
		CropH = FMath::RoundToInt(Width / TargetAspect);
	}
	const int32 X0 = (Width - CropW) / 2;
	const int32 Y0 = (Height - CropH) / 2;
	TArray<FColor> Cropped;
	Cropped.SetNumUninitialized(CropW * CropH);
	for (int32 Y = 0; Y < CropH; ++Y)
	{
		FMemory::Memcpy(&Cropped[Y * CropW], &Pixels[(Y0 + Y) * Width + X0], CropW * sizeof(FColor));
	}

	TArray<FColor> Resized;
	FImageUtils::ImageResize(CropW, CropH, Cropped, ThumbnailWidth, ThumbnailHeight, Resized, /*bLinearSpace=*/false);

	TArray64<uint8> Png;
	FImageUtils::PNGCompressImageArray(ThumbnailWidth, ThumbnailHeight, TArrayView64<const FColor>(Resized.GetData(), Resized.Num()), Png);
	return Png.Num() > 0 && FFileHelper::SaveArrayToFile(Png, *GetThumbnailPath(ProjectPath));
}
