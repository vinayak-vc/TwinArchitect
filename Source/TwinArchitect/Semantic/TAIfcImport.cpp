#include "Semantic/TAIfcImport.h"

#include "Async/Async.h"
#include "HAL/ThreadSafeBool.h"
#include "HAL/ThreadSafeCounter.h"
#include "Misc/ScopeLock.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

FString FTAIfcImport::SafeFileName(const FString& FileName)
{
	FString Base = FPaths::GetBaseFilename(FileName);
	FString Out;
	for (const TCHAR C : Base)
	{
		if ((C < 128 && FChar::IsAlnum(C)) || C == TEXT('-') || C == TEXT('_') || C == TEXT('.')) { Out.AppendChar(C); }
		else if (C == TEXT(' ')) { Out.AppendChar(TEXT('_')); }
	}
	Out.ReplaceInline(TEXT(".."), TEXT("_")); // never a path component
	if (Out.Len() > 76) { Out.LeftInline(76); }
	if (Out.IsEmpty()) { Out = TEXT("model"); }
	return Out + TEXT(".ifc");
}

void FTAIfcImport::BuildAssets(const FTAIfcModel& M, const FString& FileName, int64 FileBytes, FTAIfcImportResult& R)
{
	// The building.
	FTASemanticAsset B;
	B.Id = FGuid::NewGuid();
	B.Kind = ETASemanticKind::Building;
	B.Name = !M.BuildingName.IsEmpty() ? M.BuildingName : (!M.ProjectName.IsEmpty() ? M.ProjectName : FPaths::GetBaseFilename(FileName));
	B.SourceRef = M.BuildingGlobalId.IsEmpty() ? FString(TEXT("ifc:file/")) + SafeFileName(FileName) : TEXT("ifc:") + M.BuildingGlobalId;
	B.OntologyClassId = TEXT("citygml:Building");
	B.Metadata.Add(TEXT("Name"), B.Name);
	if (!M.ProjectName.IsEmpty()) { B.Metadata.Add(TEXT("Project"), M.ProjectName); }
	if (!M.SiteName.IsEmpty()) { B.Metadata.Add(TEXT("Site"), M.SiteName); }
	B.Metadata.Add(TEXT("Schema"), M.Schema);
	if (!M.Application.IsEmpty()) { B.Metadata.Add(TEXT("Authoring application"), M.Application); }
	B.Metadata.Add(TEXT("File"), SafeFileName(FileName));
	B.Metadata.Add(TEXT("File size"), FString::Printf(TEXT("%.1f MB"), FileBytes / (1024.0 * 1024.0)));
	B.Metadata.Add(TEXT("Elements"), FString::FromInt(M.Elements.Num()));
	B.Metadata.Add(TEXT("Storeys"), FString::FromInt(M.Storeys.Num()));
	if (M.Storeys.Num() > 0) { B.Metadata.Add(TEXT("Storey names"), FString::Join(M.Storeys, TEXT(", ")).Left(300)); }
	B.Metadata.Add(TEXT("Length unit (m)"), FString::SanitizeFloat(M.LengthUnitToMetres));
	if (M.bHasGeolocation)
	{
		B.Metadata.Add(TEXT("Site latitude"), FString::Printf(TEXT("%.6f"), M.Latitude));
		B.Metadata.Add(TEXT("Site longitude"), FString::Printf(TEXT("%.6f"), M.Longitude));
		B.Metadata.Add(TEXT("Site elevation (m)"), FString::Printf(TEXT("%.2f"), M.Elevation));
	}
	if (M.Bounds.IsValid)
	{
		const FVector S = M.Bounds.GetSize();
		B.Metadata.Add(TEXT("Size (m)"), FString::Printf(TEXT("%.1f x %.1f x %.1f"), S.X, S.Y, S.Z));
	}
	R.Building = B;

	// The categories (only non-empty ones), each `contained` by the building.
	R.Categories.Reset();
	R.Relationships.Reset();
	const TArray<FTAIfcCategoryDef>& Defs = FTAIfcCategories::GetAll();
	for (int32 C = 0; C < M.Categories.Num() && C < Defs.Num(); ++C)
	{
		const FTAIfcCategorySummary& S = M.Categories[C];
		if (S.Elements <= 0) { continue; }
		FTASemanticAsset A;
		A.Id = FGuid::NewGuid();
		A.Kind = ETASemanticKind::ElementCategory;
		A.Name = Defs[C].Name;
		A.SourceRef = FString::Printf(TEXT("ifc:%s#category/%d"), *SafeFileName(FileName), C);
		A.ParentId = B.Id;
		A.Metadata.Add(TEXT("Elements"), FString::FromInt(S.Elements));
		A.Metadata.Add(TEXT("Triangles"), FString::Printf(TEXT("%lld"), S.Triangles));
		TArray<TPair<FString, int32>> Classes;
		for (const TPair<FString, int32>& P : S.Classes) { Classes.Add(TPair<FString, int32>(P.Key, P.Value)); }
		Classes.Sort([](const TPair<FString, int32>& X, const TPair<FString, int32>& Y) { return X.Value != Y.Value ? X.Value > Y.Value : X.Key < Y.Key; });
		TArray<FString> Parts;
		for (const TPair<FString, int32>& P : Classes) { Parts.Add(FString::Printf(TEXT("%s:%d"), *P.Key, P.Value)); }
		A.Metadata.Add(TEXT("IFC classes"), FString::Join(Parts, TEXT(", ")).Left(400));
		R.Categories.Add(A);
		FTARelationship Rel;
		Rel.Id = FGuid::NewGuid();
		Rel.FromId = B.Id;
		Rel.ToId = A.Id;
		Rel.Type = FName(TEXT("contains"));
		R.Relationships.Add(Rel);
	}

	// The model reference (the file itself is copied by ImportFile).
	R.Ref = FTAIfcModelRef();
	R.Ref.Id = FGuid::NewGuid();
	R.Ref.FileName = FPaths::GetCleanFilename(FileName);
	R.Ref.StoredRelPath = TEXT("ifc/") + SafeFileName(FileName);
	R.Ref.SizeBytes = FileBytes;
	R.Ref.Schema = M.Schema;
	R.Ref.BuildingAssetId = B.Id;
	R.Message = FString::Printf(TEXT("IFC linked - %d element categories imported"), R.Categories.Num());
}

FTAIfcImportResult FTAIfcImport::ImportFile(const FString& SourcePath, const FTAIfcImportOptions& Options)
{
	FTAIfcImportResult R;
	FTAIfcResult Parsed = FTAIfcParser::ParseFile(SourcePath, Options.Parse);
	R.ParseSeconds = Parsed.ParseSeconds;
	R.MeshSeconds = Parsed.MeshSeconds;
	if (!Parsed.bOk)
	{
		R.Error = Parsed.Error;
		return R;
	}
	R.Model = MakeShared<FTAIfcModel>(MoveTemp(Parsed.Model));
	BuildAssets(*R.Model, SourcePath, Parsed.FileBytes, R);

	// Keep the source with the project (project-relative path in the model ref).
	if (!Options.ProjectDir.IsEmpty())
	{
		const FString Dir = FPaths::ConvertRelativePathToFull(Options.ProjectDir) / TEXT("ifc");
		const FString Dest = Dir / SafeFileName(SourcePath);
		IFileManager::Get().MakeDirectory(*Dir, true);
		if (IFileManager::Get().Copy(*Dest, *SourcePath) != COPY_OK)
		{
			R = FTAIfcImportResult();
			R.Error = TEXT("The IFC file could not be stored with the project.");
			return R;
		}
	}
	R.bOk = true;
	return R;
}

void FTAIfcImport::ApplyToStore(const FTAIfcImportResult& R, FTASemanticStore& Store)
{
	if (!R.bOk) { return; }
	// Replace an earlier import of the same file: its building, category assets, relationships and ref.
	TArray<FGuid> OldBuildings;
	for (const FTAIfcModelRef& M : Store.IfcModels) { if (M.StoredRelPath == R.Ref.StoredRelPath) { OldBuildings.Add(M.BuildingAssetId); } }
	if (OldBuildings.Num() > 0)
	{
		TSet<FGuid> Gone(OldBuildings);
		for (const FTASemanticAsset& A : Store.Assets) { if (Gone.Contains(A.ParentId)) { Gone.Add(A.Id); } }
		Store.Assets.RemoveAll([&Gone](const FTASemanticAsset& A) { return Gone.Contains(A.Id); });
		Store.Relationships.RemoveAll([&Gone](const FTARelationship& X) { return Gone.Contains(X.FromId) || Gone.Contains(X.ToId); });
		Store.IfcModels.RemoveAll([&R](const FTAIfcModelRef& M) { return M.StoredRelPath == R.Ref.StoredRelPath; });
	}
	Store.Assets.Add(R.Building);
	Store.Assets.Append(R.Categories);
	Store.Relationships.Append(R.Relationships);
	Store.IfcModels.Add(R.Ref);
}

// ---- the job ----

struct FTAIfcImportJob::FShared
{
	FThreadSafeBool bFinished;
	TSharedPtr<FThreadSafeBool> Cancel = MakeShared<FThreadSafeBool>(false);
	FThreadSafeCounter Progress1000;
	mutable FCriticalSection TextLock;
	FString Stage;
	FTAIfcImportResult Result;
	bool bCancelled = false;
};

void FTAIfcImportJob::Start(const FString& SourcePath, FTAIfcImportOptions Options)
{
	if (State == EState::Running) { return; }
	Result = FTAIfcImportResult();
	Shared = MakeShared<FShared>();
	State = EState::Running;
	const TSharedPtr<FShared> S = Shared;
	Options.Parse.Cancel = S->Cancel;
	Options.Parse.Progress = [S](float F, const FString& Text)
	{
		S->Progress1000.Set(static_cast<int32>(FMath::Clamp(F, 0.f, 1.f) * 1000.f));
		FScopeLock Lock(&S->TextLock);
		S->Stage = Text;
	};
	{
		FScopeLock Lock(&S->TextLock);
		S->Stage = TEXT("Parsing the file...");
	}
	Future = Async(EAsyncExecution::ThreadPool, [S, SourcePath, Options]()
	{
		FTAIfcImportResult R = FTAIfcImport::ImportFile(SourcePath, Options);
		S->bCancelled = static_cast<bool>(*S->Cancel);
		S->Result = MoveTemp(R);
		S->bFinished = true;
	});
}

void FTAIfcImportJob::Cancel()
{
	if (Shared.IsValid()) { *Shared->Cancel = true; }
}

FTAIfcImportJob::EState FTAIfcImportJob::Poll()
{
	if (State == EState::Running && Shared.IsValid() && static_cast<bool>(Shared->bFinished))
	{
		if (Future.IsValid()) { Future.Wait(); }
		Result = MoveTemp(Shared->Result);
		State = Shared->bCancelled && !Result.bOk ? EState::Cancelled : (Result.bOk ? EState::Done : EState::Failed);
	}
	return State;
}

float FTAIfcImportJob::GetProgress() const
{
	if (State == EState::Done) { return 1.f; }
	return Shared.IsValid() ? Shared->Progress1000.GetValue() / 1000.f : 0.f;
}

FString FTAIfcImportJob::GetStageText() const
{
	if (!Shared.IsValid()) { return FString(); }
	FScopeLock Lock(&Shared->TextLock);
	return Shared->Stage;
}
