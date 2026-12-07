#include "Models/TAModelLibrary.h"
#include "Models/TAModelThumbnail.h"
#include "Core/TALog.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace TAModelLibraryPrivate
{
	static const TCHAR* GlbName = TEXT("model.glb");
	static const TCHAR* GltfName = TEXT("model.gltf");
	static const TCHAR* ThumbName = TEXT("thumb.png");
	static const TCHAR* MetaName = TEXT("meta.json");

	static FString NewId()
	{
		return FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower().Left(16);
	}

	/** Writes through a .tmp file and a rename, so a crash never leaves half a model. */
	static bool WriteFileAtomic(const FString& Path, TConstArrayView<uint8> Bytes)
	{
		const FString Tmp = Path + TEXT(".tmp");
		if (!FFileHelper::SaveArrayToFile(Bytes, *Tmp))
		{
			IFileManager::Get().Delete(*Tmp);
			return false;
		}
		if (!IFileManager::Get().Move(*Path, *Tmp, /*Replace=*/true))
		{
			IFileManager::Get().Delete(*Tmp);
			return false;
		}
		return true;
	}

	static bool WriteMeta(const FString& Path, const FTAModelEntry& E, const FString& SourceName)
	{
		FString Json;
		const TSharedRef<TJsonWriter<>> W = TJsonWriterFactory<>::Create(&Json);
		W->WriteObjectStart();
		W->WriteValue(TEXT("name"), E.Name);
		W->WriteValue(TEXT("source"), SourceName);
		W->WriteValue(TEXT("bytes"), static_cast<double>(E.SizeBytes));
		W->WriteValue(TEXT("triangles"), E.Triangles);
		W->WriteValue(TEXT("vertices"), E.Vertices);
		W->WriteValue(TEXT("sizeX"), E.SizeM.X);
		W->WriteValue(TEXT("sizeY"), E.SizeM.Y);
		W->WriteValue(TEXT("sizeZ"), E.SizeM.Z);
		W->WriteValue(TEXT("importedUtc"), E.ImportedUtc.ToIso8601());
		W->WriteObjectEnd();
		W->Close();
		FTCHARToUTF8 Utf8(*Json);
		return WriteFileAtomic(Path, TConstArrayView<uint8>(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length()));
	}
}

void UTAModelLibrary::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Reload();
}

bool UTAModelLibrary::IsValidId(const FString& Id)
{
	if (Id.IsEmpty() || Id.Len() > 32)
	{
		return false;
	}
	for (const TCHAR C : Id)
	{
		if (!((C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('0') && C <= TEXT('9'))))
		{
			return false;
		}
	}
	return true;
}

bool UTAModelLibrary::IsSupportedExtension(const FString& Path)
{
	const FString Ext = FPaths::GetExtension(Path).ToLower();
	return Ext == TEXT("glb") || Ext == TEXT("gltf");
}

FString UTAModelLibrary::SanitizeName(const FString& FileStem)
{
	FString Out;
	bool bLastSpace = true;
	for (const TCHAR C : FileStem)
	{
		if ((C < 32 && C != TEXT('\t') && C != TEXT('\n') && C != TEXT('\r')) || C == 127)
		{
			continue; // control characters
		}
		const bool bSpace = (C == TEXT(' ') || C == TEXT('\t') || C == TEXT('\n') || C == TEXT('\r'));
		if (bSpace && bLastSpace)
		{
			continue;
		}
		Out.AppendChar(bSpace ? TEXT(' ') : C);
		bLastSpace = bSpace;
	}
	Out = Out.TrimStartAndEnd().Left(40).TrimEnd();
	return Out.IsEmpty() ? FString(TEXT("Model")) : Out;
}

FString UTAModelLibrary::GetRootDir() const
{
	return RootOverride.IsEmpty() ? FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Models")) : RootOverride;
}

void UTAModelLibrary::SetRootDirOverride(const FString& Dir)
{
	RootOverride = Dir.IsEmpty() ? FString() : FPaths::ConvertRelativePathToFull(Dir);
	Cache.Reset();
	Reload();
}

FString UTAModelLibrary::GetModelDir(const FString& Id) const
{
	return IsValidId(Id) ? GetRootDir() / Id : FString();
}

FString UTAModelLibrary::GetModelFilePath(const FString& Id) const
{
	const FString Dir = GetModelDir(Id);
	if (Dir.IsEmpty())
	{
		return FString();
	}
	const FTAModelEntry* E = Find(Id);
	return Dir / (E ? E->FileName : FString(TAModelLibraryPrivate::GlbName));
}

FString UTAModelLibrary::GetThumbnailPath(const FString& Id) const
{
	const FString Dir = GetModelDir(Id);
	return Dir.IsEmpty() ? FString() : Dir / TAModelLibraryPrivate::ThumbName;
}

const FTAModelEntry* UTAModelLibrary::Find(const FString& Id) const
{
	return Models.FindByPredicate([&Id](const FTAModelEntry& E) { return E.Id == Id; });
}

void UTAModelLibrary::SortModels()
{
	Models.Sort([](const FTAModelEntry& A, const FTAModelEntry& B)
	{
		return A.ImportedUtc != B.ImportedUtc ? A.ImportedUtc < B.ImportedUtc : A.Id < B.Id;
	});
}

void UTAModelLibrary::Reload()
{
	using namespace TAModelLibraryPrivate;
	Models.Reset();
	TArray<FString> Folders;
	IFileManager::Get().FindFiles(Folders, *(GetRootDir() / TEXT("*")), /*Files=*/false, /*Directories=*/true);
	for (const FString& Id : Folders)
	{
		if (!IsValidId(Id) || Models.Num() >= MaxModels)
		{
			continue; // stray folders are left alone, never loaded
		}
		const FString Dir = GetRootDir() / Id;
		FTAModelEntry E;
		E.Id = Id;
		if (IFileManager::Get().FileExists(*(Dir / GlbName)))
		{
			E.FileName = GlbName;
		}
		else if (IFileManager::Get().FileExists(*(Dir / GltfName)))
		{
			E.FileName = GltfName;
		}
		else
		{
			continue;
		}
		E.SizeBytes = FMath::Max<int64>(0, IFileManager::Get().FileSize(*(Dir / E.FileName)));
		E.Name = Id;
		E.ImportedUtc = IFileManager::Get().GetTimeStamp(*(Dir / E.FileName));

		FString MetaText;
		TSharedPtr<FJsonObject> Meta;
		if (FFileHelper::LoadFileToString(MetaText, *(Dir / MetaName)) && MetaText.Len() < 65536
			&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(MetaText), Meta) && Meta.IsValid())
		{
			FString Name;
			if (Meta->TryGetStringField(TEXT("name"), Name))
			{
				E.Name = SanitizeName(Name);
			}
			double D = 0;
			E.Triangles = Meta->TryGetNumberField(TEXT("triangles"), D) ? static_cast<int32>(FMath::Clamp(D, 0.0, 2.0e9)) : 0;
			E.Vertices = Meta->TryGetNumberField(TEXT("vertices"), D) ? static_cast<int32>(FMath::Clamp(D, 0.0, 2.0e9)) : 0;
			Meta->TryGetNumberField(TEXT("sizeX"), E.SizeM.X);
			Meta->TryGetNumberField(TEXT("sizeY"), E.SizeM.Y);
			Meta->TryGetNumberField(TEXT("sizeZ"), E.SizeM.Z);
			FString Iso;
			FDateTime Parsed;
			if (Meta->TryGetStringField(TEXT("importedUtc"), Iso) && FDateTime::ParseIso8601(*Iso, Parsed))
			{
				E.ImportedUtc = Parsed;
			}
		}
		Models.Add(MoveTemp(E));
	}
	SortModels();
	OnChanged.Broadcast();
}

FTAModelImportResult UTAModelLibrary::ImportFile(const FString& SourcePath)
{
	using namespace TAModelLibraryPrivate;
	FTAModelImportResult Result;

	if (SourcePath.IsEmpty() || !IsSupportedExtension(SourcePath))
	{
		Result.Error = TEXT("Pick a .glb or .gltf file.");
		return Result;
	}
	if (Models.Num() >= MaxModels)
	{
		Result.Error = FString::Printf(TEXT("The model library is full (%d models). Delete one first."), MaxModels);
		return Result;
	}

	const FTAGltfLimits Limits;
	const int64 Size = IFileManager::Get().FileSize(*SourcePath);
	if (Size < 0)
	{
		Result.Error = TEXT("The file could not be found.");
		return Result;
	}
	if (Size > Limits.MaxFileBytes)
	{
		Result.Error = FString::Printf(TEXT("The file is too large (%lld MB, the limit is %lld MB)."),
			Size / (1024 * 1024), Limits.MaxFileBytes / (1024 * 1024));
		return Result;
	}
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *SourcePath))
	{
		Result.Error = TEXT("The file could not be read.");
		return Result;
	}

	return ImportBytes(Bytes, SanitizeName(FPaths::GetBaseFilename(SourcePath)), FPaths::GetCleanFilename(SourcePath), FString());
}

FTAModelImportResult UTAModelLibrary::ImportBundled(const FString& FixedId, const FString& SourcePath, const FString& DisplayName)
{
	FTAModelImportResult Result;
	if (!IsValidId(FixedId))
	{
		Result.Error = TEXT("The bundled model has an invalid id.");
		return Result;
	}
	if (SourcePath.IsEmpty() || !IsSupportedExtension(SourcePath))
	{
		Result.Error = TEXT("The bundled model must be a .glb or .gltf file.");
		return Result;
	}
	const FTAGltfLimits Limits;
	const int64 Size = IFileManager::Get().FileSize(*SourcePath);
	if (Size < 0)
	{
		Result.Error = FString::Printf(TEXT("The bundled model %s is missing."), *FPaths::GetCleanFilename(SourcePath));
		return Result;
	}
	if (Size > Limits.MaxFileBytes)
	{
		Result.Error = TEXT("The bundled model is too large.");
		return Result;
	}
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *SourcePath))
	{
		Result.Error = TEXT("The bundled model could not be read.");
		return Result;
	}
	return ImportBytes(Bytes, SanitizeName(DisplayName), FPaths::GetCleanFilename(SourcePath), FixedId);
}

FTAModelImportResult UTAModelLibrary::ImportGenerated(const TArray<uint8>& GlbBytes, const FString& DisplayName)
{
	return ImportBytes(GlbBytes, SanitizeName(DisplayName), TEXT("generated.glb"), FString());
}

FTAModelImportResult UTAModelLibrary::ImportBytes(const TArray<uint8>& Bytes, const FString& DisplayName, const FString& SourceName,
	const FString& FixedId)
{
	using namespace TAModelLibraryPrivate;
	FTAModelImportResult Result;
	const FTAGltfLimits Limits;
	const bool bFixed = !FixedId.IsEmpty();

	// Validate the very bytes that will be stored.
	FTAGltfResult Parsed = FTAGltf::Parse(Bytes, Limits);
	if (!Parsed.bOk)
	{
		Result.Error = Parsed.Error;
		UE_LOG(LogTwinArchitect, Warning, TEXT("Model import refused: %s"), *Parsed.Error);
		return Result;
	}
	const bool bGlb = FTAGltf::LooksLikeGlb(Bytes);

	FTAModelEntry Entry;
	if (bFixed)
	{
		Entry.Id = FixedId;
		if (const FTAModelEntry* Existing = Find(FixedId))
		{
			// The same bytes are already there: nothing to do (the common case after the first start).
			TArray<uint8> Stored;
			const FString StoredPath = GetRootDir() / FixedId / Existing->FileName;
			if (Existing->FileName == (bGlb ? GlbName : GltfName) && FFileHelper::LoadFileToArray(Stored, *StoredPath) && Stored == Bytes
				&& IFileManager::Get().FileExists(*(GetRootDir() / FixedId / ThumbName)))
			{
				Result.bOk = true;
				Result.bAlreadyPresent = true;
				Result.Entry = *Existing;
				return Result;
			}
			if (Existing->FileName != (bGlb ? GlbName : GltfName))
			{
				IFileManager::Get().Delete(*StoredPath); // a .glb replacing a .gltf (or the reverse): drop the old file
			}
		}
		else if (Models.Num() >= MaxModels)
		{
			Result.Error = FString::Printf(TEXT("The model library is full (%d models). Delete one first."), MaxModels);
			return Result;
		}
	}
	else
	{
		if (Models.Num() >= MaxModels)
		{
			Result.Error = FString::Printf(TEXT("The model library is full (%d models). Delete one first."), MaxModels);
			return Result;
		}
		Entry.Id = NewId();
		while (Find(Entry.Id) || IFileManager::Get().DirectoryExists(*(GetRootDir() / Entry.Id)))
		{
			Entry.Id = NewId();
		}
	}
	Entry.Name = DisplayName;
	Entry.FileName = bGlb ? GlbName : GltfName;
	Entry.SizeBytes = Bytes.Num();
	Entry.Triangles = Parsed.Model.TriangleCount;
	Entry.Vertices = Parsed.Model.VertexCount;
	Entry.SizeM = Parsed.Model.GetSizeM();
	Entry.ImportedUtc = FDateTime::UtcNow();

	const FString Dir = GetRootDir() / Entry.Id;
	if (!IFileManager::Get().MakeDirectory(*Dir, /*Tree=*/true))
	{
		Result.Error = TEXT("The model library folder could not be created.");
		return Result;
	}
	auto Abort = [&](const TCHAR* Message)
	{
		IFileManager::Get().DeleteDirectory(*Dir, /*RequireExists=*/false, /*Tree=*/true);
		if (bFixed)
		{
			// A bundled model that was being replaced is gone from disk now: do not keep an index entry for it.
			Models.RemoveAll([&Entry](const FTAModelEntry& E) { return E.Id == Entry.Id; });
			Cache.RemoveAll([&Entry](const TPair<FString, TSharedPtr<const FTAGltfModel>>& P) { return P.Key == Entry.Id; });
		}
		Result.Error = Message;
		return Result;
	};
	if (!WriteFileAtomic(Dir / Entry.FileName, Bytes))
	{
		return Abort(TEXT("The model could not be saved to the library."));
	}
	TArray<uint8> Png;
	if (FTAModelThumbnail::RenderPng(Parsed.Model, FTAModelThumbnail::DefaultSize, Png))
	{
		if (!WriteFileAtomic(Dir / ThumbName, Png))
		{
			Parsed.Warnings.Add(TEXT("The thumbnail could not be saved."));
		}
	}
	else
	{
		Parsed.Warnings.Add(TEXT("No thumbnail could be made."));
	}
	if (!WriteMeta(Dir / MetaName, Entry, SourceName))
	{
		return Abort(TEXT("The model could not be saved to the library."));
	}

	if (bFixed)
	{
		Models.RemoveAll([&Entry](const FTAModelEntry& E) { return E.Id == Entry.Id; }); // replacing a changed bundled model
	}
	Models.Add(Entry);
	SortModels();
	const TSharedRef<FTAGltfModel> Shared = MakeShared<FTAGltfModel>(MoveTemp(Parsed.Model));
	AddToCache(Entry.Id, Shared);
	Result.bOk = true;
	Result.Entry = Entry;
	Result.Warnings = MoveTemp(Parsed.Warnings);
	UE_LOG(LogTwinArchitect, Log, TEXT("Model imported: %s (%d triangles, %.1f x %.1f x %.1f m)"),
		*Entry.Name, Entry.Triangles, Entry.SizeM.X, Entry.SizeM.Y, Entry.SizeM.Z);
	OnChanged.Broadcast();
	return Result;
}

bool UTAModelLibrary::RemoveModel(const FString& Id)
{
	if (!IsValidId(Id) || !Find(Id))
	{
		return false;
	}
	IFileManager::Get().DeleteDirectory(*GetModelDir(Id), /*RequireExists=*/false, /*Tree=*/true);
	Models.RemoveAll([&Id](const FTAModelEntry& E) { return E.Id == Id; });
	Cache.RemoveAll([&Id](const TPair<FString, TSharedPtr<const FTAGltfModel>>& P) { return P.Key == Id; });
	OnChanged.Broadcast();
	return true;
}

void UTAModelLibrary::AddToCache(const FString& Id, TSharedPtr<const FTAGltfModel> Model)
{
	Cache.RemoveAll([&Id](const TPair<FString, TSharedPtr<const FTAGltfModel>>& P) { return P.Key == Id; });
	Cache.Insert(TPair<FString, TSharedPtr<const FTAGltfModel>>(Id, MoveTemp(Model)), 0);
	while (Cache.Num() > MaxCachedModels)
	{
		Cache.Pop();
	}
}

TSharedPtr<const FTAGltfModel> UTAModelLibrary::LoadModel(const FString& Id, FString* OutError)
{
	if (!IsValidId(Id) || !Find(Id))
	{
		if (OutError) { *OutError = TEXT("This model is not in the library."); }
		return nullptr;
	}
	for (int32 i = 0; i < Cache.Num(); ++i)
	{
		if (Cache[i].Key == Id)
		{
			TSharedPtr<const FTAGltfModel> Hit = Cache[i].Value;
			if (i != 0)
			{
				AddToCache(Id, Hit); // most recently used first
			}
			return Hit;
		}
	}
	FTAGltfResult Parsed = FTAGltf::ParseFile(GetModelFilePath(Id));
	if (!Parsed.bOk)
	{
		if (OutError) { *OutError = Parsed.Error; }
		UE_LOG(LogTwinArchitect, Warning, TEXT("Model %s no longer loads: %s"), *Id, *Parsed.Error);
		return nullptr;
	}
	const TSharedRef<FTAGltfModel> Shared = MakeShared<FTAGltfModel>(MoveTemp(Parsed.Model));
	TSharedPtr<const FTAGltfModel> Model = Shared;
	AddToCache(Id, Model);
	return Model;
}
