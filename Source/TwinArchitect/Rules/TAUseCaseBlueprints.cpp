#include "Rules/TAUseCaseBlueprints.h"

#include "Core/TALog.h"

#include "HAL/FileManager.h"
#include "Dom/JsonObject.h"
#include "JsonObjectConverter.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

FString FTABlueprintLibrary::GetDirectory()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Data/UseCases/blueprints"));
}

bool FTABlueprintLibrary::ParseBlueprint(const FString& Json, FTABlueprint& Out, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		OutError = TEXT("not valid JSON");
		return false;
	}
	FTAUseCaseDef Def;
	if (!FJsonObjectConverter::JsonObjectToUStruct(Root.ToSharedRef(), &Def, 0, 0))
	{
		OutError = TEXT("not a use case");
		return false;
	}
	if (Def.BlueprintId.IsNone() || Def.Name.TrimStartAndEnd().IsEmpty())
	{
		OutError = TEXT("a blueprint needs a blueprintId and a name");
		return false;
	}
	Def.Id.Invalidate();
	Def.Status = ETAUseCaseStatus::Draft;
	Def.Version = 0;
	Def.DeployedSnapshotJson.Reset();
	Out.Id = Def.BlueprintId;
	Out.Title = Def.Name;
	Out.Sector = Def.Sector;
	Out.Template = Def;
	Out.RequiredFeeds.Reset();
	const TArray<TSharedPtr<FJsonValue>>* Feeds = nullptr;
	if (Root->TryGetArrayField(TEXT("requiredFeeds"), Feeds))
	{
		for (const TSharedPtr<FJsonValue>& V : *Feeds)
		{
			FString S;
			if (V.IsValid() && V->TryGetString(S) && !S.IsEmpty()) { Out.RequiredFeeds.Add(S); }
		}
	}
	Root->TryGetStringField(TEXT("note"), Out.Note);
	return true;
}

TArray<FTABlueprint> FTABlueprintLibrary::LoadAll(const FString& DirectoryIn)
{
	const FString Dir = DirectoryIn.IsEmpty() ? GetDirectory() : DirectoryIn;
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.json")), true, false);
	Files.Sort();
	TArray<FTABlueprint> Out;
	for (const FString& File : Files)
	{
		FString Json;
		FTABlueprint B;
		FString Error;
		if (FFileHelper::LoadFileToString(Json, *(Dir / File)) && ParseBlueprint(Json, B, Error))
		{
			Out.Add(B);
		}
		else
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("Blueprint %s skipped: %s"), *File, *Error);
		}
	}
	// The card's order: the one from the video first.
	static const TCHAR* Order[] = { TEXT("flood_early_warning"), TEXT("traffic_congestion_relief"), TEXT("energy_peak_shaving"),
		TEXT("air_quality_response"), TEXT("crowd_safety"), TEXT("water_leak_detection"), TEXT("waste_collection_optimisation") };
	auto Rank = [](const FName& Id)
	{
		for (int32 I = 0; I < UE_ARRAY_COUNT(Order); ++I) { if (Id == FName(Order[I])) { return I; } }
		return 100;
	};
	Out.StableSort([&Rank](const FTABlueprint& A, const FTABlueprint& B) { return Rank(A.Id) < Rank(B.Id); });
	return Out;
}

FTAUseCaseDef FTABlueprintLibrary::Instantiate(const FTABlueprint& Blueprint, const FString& DistrictId)
{
	FTAUseCaseDef UC = Blueprint.Template;
	UC.Id = FGuid::NewGuid();
	UC.Status = ETAUseCaseStatus::Draft;
	UC.Version = 0;
	UC.DeployedSnapshotJson.Reset();
	UC.BlueprintId = Blueprint.Id;
	if (!DistrictId.IsEmpty()) { UC.DeployToDistrictId = DistrictId; }
	for (FTARuleAction& A : UC.Actions) { A.Id = FGuid::NewGuid(); }
	return UC;
}

const FTAUseCaseDef* FTABlueprintLibrary::FindInstance(const FName& BlueprintId, const TArray<FTAUseCaseDef>& UseCases)
{
	const FTAUseCaseDef* Best = nullptr;
	for (const FTAUseCaseDef& U : UseCases)
	{
		if (U.BlueprintId != BlueprintId) { continue; }
		const bool bLive = U.Status != ETAUseCaseStatus::Draft;
		if (!Best || (bLive && Best->Status == ETAUseCaseStatus::Draft) || (bLive == (Best->Status != ETAUseCaseStatus::Draft) && U.DeployedUtc > Best->DeployedUtc))
		{
			Best = &U;
		}
	}
	return Best;
}

bool FTABlueprintLibrary::IsLive(const FName& BlueprintId, const TArray<FTAUseCaseDef>& UseCases)
{
	for (const FTAUseCaseDef& U : UseCases)
	{
		if (U.BlueprintId == BlueprintId && U.Status != ETAUseCaseStatus::Draft) { return true; }
	}
	return false;
}
