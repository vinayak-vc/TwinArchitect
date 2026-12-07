#include "Core/TAConsoleHome.h"
#include "Core/TALog.h"
#include "Dom/JsonObject.h"
#include "Environment/TAEnvironmentService.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace TAConsoleHomePrivate
{
	static TSharedPtr<FJsonObject> ParseObject(const FString& Json)
	{
		TSharedPtr<FJsonObject> Root;
		if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) && Root.IsValid())
		{
			return Root;
		}
		return nullptr;
	}

	struct FLayerName { const TCHAR* Key; const TCHAR* Name; };
	static const FLayerName LayerNames[] = {
		{ TEXT("bSatellite"), TEXT("Satellite") }, { TEXT("bBuildings3D"), TEXT("3D buildings") }, { TEXT("bRoadNetwork"), TEXT("Road network") },
		{ TEXT("bTrafficSignals"), TEXT("Traffic signals") }, { TEXT("bStreetLights"), TEXT("Street lights") }, { TEXT("bPowerGrid"), TEXT("Power grid") } };

	static FCriticalSection NotificationLock;
	static TArray<FTANotification> NotificationList;
}

// ---------------------------------------------------------------------------------------------------------------------
// Templates
// ---------------------------------------------------------------------------------------------------------------------

FString FTAProjectTemplates::GetTemplateDir()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Data") / TEXT("Templates"));
}

FString FTAProjectTemplates::GetTemplatePath(const FString& TemplateId)
{
	// The id is a file name: letters, digits, '-' and '_' only, so it can never point outside the template folder.
	FString Safe;
	for (const TCHAR C : TemplateId) { if ((FChar::IsAlnum(C) && C < 128) || C == TEXT('_') || C == TEXT('-')) { Safe.AppendChar(C); } }
	return GetTemplateDir() / (Safe + TEXT(".tajson"));
}

bool FTAProjectTemplates::TemplateExists(const FString& TemplateId)
{
	return FPaths::FileExists(GetTemplatePath(TemplateId));
}

bool FTAProjectTemplates::Validate(const FString& Json, FString& OutError)
{
	const TSharedPtr<FJsonObject> Root = TAConsoleHomePrivate::ParseObject(Json);
	if (!Root.IsValid())
	{
		OutError = TEXT("The template is not valid JSON.");
		return false;
	}
	int32 Version = 0;
	if (!Root->TryGetNumberField(TEXT("schemaVersion"), Version))
	{
		OutError = TEXT("The template has no schema version.");
		return false;
	}
	if (Version > SupportedSchemaVersion)
	{
		OutError = FString::Printf(TEXT("The template needs a newer app (schema %d, this app reads up to %d)."), Version, SupportedSchemaVersion);
		return false;
	}
	if (Version < 1)
	{
		OutError = TEXT("The template's schema version is not valid.");
		return false;
	}
	FString Name;
	if (!Root->TryGetStringField(TEXT("name"), Name) || Name.TrimStartAndEnd().IsEmpty())
	{
		OutError = TEXT("The template has no name.");
		return false;
	}
	const TSharedPtr<FJsonObject>* Loc = nullptr;
	double Lat = 0.0, Lon = 0.0;
	if (!Root->TryGetObjectField(TEXT("location"), Loc) || !(*Loc)->TryGetNumberField(TEXT("lat"), Lat) || !(*Loc)->TryGetNumberField(TEXT("lon"), Lon)
		|| !FMath::IsFinite(Lat) || !FMath::IsFinite(Lon) || FMath::Abs(Lat) > 90.0 || FMath::Abs(Lon) > 180.0)
	{
		OutError = TEXT("The template has no valid location.");
		return false;
	}
	return true;
}

FString FTAProjectTemplates::CreateFromTemplate(const FString& ProjectsDir, const FString& TemplateId, FString& OutError, const FString& TemplateDir)
{
	FString Path = GetTemplatePath(TemplateId);
	if (!TemplateDir.IsEmpty())
	{
		Path = TemplateDir / FPaths::GetCleanFilename(Path);
	}
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *Path))
	{
		OutError = FString::Printf(TEXT("The template '%s' is not installed."), *TemplateId);
		return FString();
	}
	if (!Validate(Json, OutError))
	{
		return FString();
	}
	TSharedPtr<FJsonObject> Root = TAConsoleHomePrivate::ParseObject(Json);
	const FGuid NewId = FGuid::NewGuid();
	const FString Now = FDateTime::UtcNow().ToString();
	Root->SetStringField(TEXT("projectId"), NewId.ToString(EGuidFormats::Digits));
	Root->SetStringField(TEXT("createdUtc"), Now);
	Root->SetStringField(TEXT("modifiedUtc"), Now);

	FString Out;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
	FJsonSerializer::Serialize(Root.ToSharedRef(), Writer);
	IFileManager::Get().MakeDirectory(*ProjectsDir, true);
	const FString NewPath = ProjectsDir / (NewId.ToString(EGuidFormats::DigitsWithHyphens) + TEXT(".tajson"));
	const FString Tmp = NewPath + TEXT(".tmp");
	if (!FFileHelper::SaveStringToFile(Out, *Tmp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) || !IFileManager::Get().Move(*NewPath, *Tmp, true))
	{
		IFileManager::Get().Delete(*Tmp);
		OutError = TEXT("The new project could not be written.");
		return FString();
	}
	return NewPath;
}

// ---------------------------------------------------------------------------------------------------------------------
// Console home
// ---------------------------------------------------------------------------------------------------------------------

int32 FTAConsoleHome::UtcOffsetHours(double Lon)
{
	return UTAEnvironmentService::TimezoneForLongitude(Lon);
}

FString FTAConsoleHome::FormatLocalTime(double Lon, const FDateTime& UtcNow)
{
	const int32 Offset = UtcOffsetHours(Lon);
	const FDateTime Local = UtcNow + FTimespan::FromHours(Offset);
	return FString::Printf(TEXT("UTC%+d %02d:%02d"), Offset, Local.GetHour(), Local.GetMinute());
}

TArray<FString> FTAConsoleHome::LayerNamesOn(const FString& ProjectJson)
{
	TArray<FString> Out;
	const TSharedPtr<FJsonObject> Root = TAConsoleHomePrivate::ParseObject(ProjectJson);
	const TSharedPtr<FJsonObject>* Layers = nullptr;
	if (!Root.IsValid() || !Root->TryGetObjectField(TEXT("layers"), Layers))
	{
		return Out;
	}
	for (const TAConsoleHomePrivate::FLayerName& L : TAConsoleHomePrivate::LayerNames)
	{
		bool b = false;
		if ((*Layers)->TryGetBoolField(L.Key, b) && b) { Out.Add(L.Name); }
	}
	return Out;
}

TArray<FString> FTAConsoleHome::ModelAndComponentNames(const FString& ProjectJson)
{
	TArray<FString> Out;
	const TSharedPtr<FJsonObject> Root = TAConsoleHomePrivate::ParseObject(ProjectJson);
	const TArray<TSharedPtr<FJsonValue>>* Comps = nullptr;
	if (!Root.IsValid() || !Root->TryGetArrayField(TEXT("components"), Comps))
	{
		return Out;
	}
	for (const TSharedPtr<FJsonValue>& V : *Comps)
	{
		const TSharedPtr<FJsonObject>* O = nullptr;
		if (!V.IsValid() || !V->TryGetObject(O)) { continue; }
		FString Name, ModelId;
		(*O)->TryGetStringField(TEXT("name"), Name);
		(*O)->TryGetStringField(TEXT("modelId"), ModelId);
		if (!Name.IsEmpty()) { Out.AddUnique(Name); }
		if (!ModelId.IsEmpty()) { Out.AddUnique(ModelId); }
	}
	return Out;
}

TArray<FTASearchHit> FTAConsoleHome::Search(const FString& ProjectsDir, const FString& Query, int32 MaxHits)
{
	TArray<FTASearchHit> Hits;
	const FString Needle = Query.TrimStartAndEnd();
	if (Needle.IsEmpty() || MaxHits <= 0)
	{
		return Hits;
	}
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(ProjectsDir / TEXT("*.tajson")), true, false);
	Files.Sort();
	for (const FString& File : Files)
	{
		if (File.EndsWith(TEXT(".autosave.tajson")) || File.Contains(TEXT(".bak"))) { continue; }
		const FString Path = ProjectsDir / File;
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *Path)) { continue; }
		const TSharedPtr<FJsonObject> Root = TAConsoleHomePrivate::ParseObject(Json);
		FString Name;
		if (!Root.IsValid() || !Root->TryGetStringField(TEXT("name"), Name)) { continue; }
		auto Add = [&](const TCHAR* Kind, const FString& Match)
		{
			if (Hits.Num() < MaxHits) { Hits.Add({ Path, Name, Kind, Match }); }
		};
		if (Name.Contains(Needle, ESearchCase::IgnoreCase)) { Add(TEXT("Project"), Name); }
		for (const FString& L : LayerNamesOn(Json)) { if (L.Contains(Needle, ESearchCase::IgnoreCase)) { Add(TEXT("Layer"), L); } }
		for (const FString& M : ModelAndComponentNames(Json)) { if (M.Contains(Needle, ESearchCase::IgnoreCase)) { Add(TEXT("Model"), M); } }
	}
	return Hits;
}

TSet<FString> FTAConsoleHome::MatchingProjectPaths(const TArray<FTASearchHit>& Hits)
{
	TSet<FString> Out;
	for (const FTASearchHit& H : Hits) { Out.Add(H.ProjectPath); }
	return Out;
}

bool FTAConsoleHome::IsInsideTwinArea(double Lat, double Lon, const FString& TwinDir)
{
	const FString Dir = TwinDir.IsEmpty() ? FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Data") / TEXT("Twin")) : TwinDir;
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*_manifest.json")), true, false);
	for (const FString& File : Files)
	{
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *(Dir / File))) { continue; }
		const TSharedPtr<FJsonObject> Root = TAConsoleHomePrivate::ParseObject(Json);
		const TSharedPtr<FJsonObject>* Box = nullptr;
		double S = 0, W = 0, N = 0, E = 0;
		if (Root.IsValid() && Root->TryGetObjectField(TEXT("bbox"), Box) && (*Box)->TryGetNumberField(TEXT("south"), S) && (*Box)->TryGetNumberField(TEXT("west"), W)
			&& (*Box)->TryGetNumberField(TEXT("north"), N) && (*Box)->TryGetNumberField(TEXT("east"), E))
		{
			if (Lat >= S && Lat <= N && Lon >= W && Lon <= E) { return true; }
		}
	}
	return false;
}

FTAConsoleStatus FTAConsoleHome::ComputeStatus(const FString& ProjectsDir, bool bMapReady, bool bAiConfigured, int32 UnreadAlerts, const FDateTime& UtcNow, const FString& TwinDir)
{
	FTAConsoleStatus S;
	S.bSystemOk = bMapReady;
	S.SystemText = !bMapReady ? TEXT("Degraded: the map is not ready") : (bAiConfigured ? TEXT("Operational") : TEXT("Operational (no AI provider set up)"));
	S.Alerts = FMath::Max(UnreadAlerts, 0);

	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(ProjectsDir / TEXT("*.tajson")), true, false);
	FDateTime Newest = FDateTime::MinValue();
	FString NewestJson;
	for (const FString& File : Files)
	{
		if (File.EndsWith(TEXT(".autosave.tajson"))) { continue; }
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *(ProjectsDir / File))) { continue; }
		const TSharedPtr<FJsonObject> Root = TAConsoleHomePrivate::ParseObject(Json);
		if (!Root.IsValid()) { continue; }
		++S.ProjectCount;
		const TSharedPtr<FJsonObject>* Loc = nullptr;
		double Lat = 0.0, Lon = 0.0;
		if (Root->TryGetObjectField(TEXT("location"), Loc) && (*Loc)->TryGetNumberField(TEXT("lat"), Lat) && (*Loc)->TryGetNumberField(TEXT("lon"), Lon) && IsInsideTwinArea(Lat, Lon, TwinDir))
		{
			++S.ActiveTwins;
		}
		FString Modified;
		FDateTime M;
		if (Root->TryGetStringField(TEXT("modifiedUtc"), Modified) && FDateTime::Parse(Modified, M) && M >= Newest)
		{
			Newest = M;
			NewestJson = Json;
		}
	}
	double Lon = 51.5216; // Doha, when there is no project yet
	if (!NewestJson.IsEmpty())
	{
		S.LiveLayers = LayerNamesOn(NewestJson).Num();
		const TSharedPtr<FJsonObject> Root = TAConsoleHomePrivate::ParseObject(NewestJson);
		const TSharedPtr<FJsonObject>* Loc = nullptr;
		if (Root.IsValid() && Root->TryGetObjectField(TEXT("location"), Loc)) { (*Loc)->TryGetNumberField(TEXT("lon"), Lon); }
	}
	S.LocalTimeText = FormatLocalTime(Lon, UtcNow);
	return S;
}

// ---------------------------------------------------------------------------------------------------------------------
// Notifications
// ---------------------------------------------------------------------------------------------------------------------

void FTANotifications::Add(const FString& Text, const FString& ProjectPath)
{
	if (Text.IsEmpty()) { return; }
	FScopeLock Lock(&TAConsoleHomePrivate::NotificationLock);
	FTANotification N;
	N.Text = Text;
	N.ProjectPath = ProjectPath;
	N.TimeUtc = FDateTime::UtcNow();
	TAConsoleHomePrivate::NotificationList.Insert(N, 0);
	if (TAConsoleHomePrivate::NotificationList.Num() > MaxKept) { TAConsoleHomePrivate::NotificationList.SetNum(MaxKept); }
}

TArray<FTANotification> FTANotifications::GetLatest()
{
	FScopeLock Lock(&TAConsoleHomePrivate::NotificationLock);
	TArray<FTANotification> Out;
	for (int32 i = 0; i < FMath::Min(MaxShown, TAConsoleHomePrivate::NotificationList.Num()); ++i) { Out.Add(TAConsoleHomePrivate::NotificationList[i]); }
	return Out;
}

int32 FTANotifications::GetUnreadCount()
{
	FScopeLock Lock(&TAConsoleHomePrivate::NotificationLock);
	int32 N = 0;
	for (const FTANotification& X : TAConsoleHomePrivate::NotificationList) { N += X.bRead ? 0 : 1; }
	return N;
}

void FTANotifications::MarkAllRead()
{
	FScopeLock Lock(&TAConsoleHomePrivate::NotificationLock);
	for (FTANotification& X : TAConsoleHomePrivate::NotificationList) { X.bRead = true; }
}

void FTANotifications::MarkRead(int32 Index)
{
	FScopeLock Lock(&TAConsoleHomePrivate::NotificationLock);
	if (TAConsoleHomePrivate::NotificationList.IsValidIndex(Index)) { TAConsoleHomePrivate::NotificationList[Index].bRead = true; }
}

void FTANotifications::Clear()
{
	FScopeLock Lock(&TAConsoleHomePrivate::NotificationLock);
	TAConsoleHomePrivate::NotificationList.Reset();
}
