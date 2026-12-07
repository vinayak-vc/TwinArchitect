#include "Geo/TAGeoJsonLoader.h"
#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tasks/Task.h"

static bool IsValidGeoCoord(double Lat, double Lon)
{
	return FMath::IsFinite(Lat) && FMath::IsFinite(Lon)
		&& Lat >= -90.0 && Lat <= 90.0
		&& Lon >= -180.0 && Lon <= 180.0;
}

bool UTAGeoJsonLoader::ParseGeoJson(const FString& JsonString, TArray<FTAGeoJsonFeature>& OutFeatures, FString& OutError)
{
	OutFeatures.Empty();
	TSharedPtr<FJsonObject> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = TEXT("Invalid GeoJSON");
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Features = nullptr;
	if (!Root->TryGetArrayField(TEXT("features"), Features))
	{
		OutError = TEXT("Missing features array");
		return false;
	}
	if (Features->Num() > MaxFeatures)
	{
		OutError = TEXT("GeoJSON exceeds max feature count");
		return false;
	}

	for (const TSharedPtr<FJsonValue>& FeatVal : *Features)
	{
		const TSharedPtr<FJsonObject>* FeatObj = nullptr;
		if (!FeatVal.IsValid() || !FeatVal->TryGetObject(FeatObj)) { continue; }

		const TSharedPtr<FJsonObject>* GeomObj = nullptr;
		if (!(*FeatObj)->TryGetObjectField(TEXT("geometry"), GeomObj)) { continue; }

		FString GeomType;
		(*GeomObj)->TryGetStringField(TEXT("type"), GeomType);

		const TArray<TSharedPtr<FJsonValue>>* Coords = nullptr;
		if (!(*GeomObj)->TryGetArrayField(TEXT("coordinates"), Coords)) { continue; }

		FTAGeoJsonFeature OutFeat;
		OutFeat.GeometryType = GeomType;

		if (GeomType == TEXT("Point") && Coords->Num() >= 2)
		{
			const double Lon = (*Coords)[0]->AsNumber();
			const double Lat = (*Coords)[1]->AsNumber();
			if (IsValidGeoCoord(Lat, Lon))
			{
				OutFeat.Points.Add({ Lat, Lon, 0.0 });
				OutFeatures.Add(MoveTemp(OutFeat));
			}
		}
		else if (GeomType == TEXT("LineString"))
		{
			for (const TSharedPtr<FJsonValue>& PtVal : *Coords)
			{
				const TArray<TSharedPtr<FJsonValue>>* PtArr = nullptr;
				if (PtVal.IsValid() && PtVal->TryGetArray(PtArr) && PtArr->Num() >= 2)
				{
					const double Lon = (*PtArr)[0]->AsNumber();
					const double Lat = (*PtArr)[1]->AsNumber();
					if (IsValidGeoCoord(Lat, Lon))
					{
						OutFeat.Points.Add({ Lat, Lon, 0.0 });
					}
				}
			}
			if (OutFeat.Points.Num() >= 2)
			{
				OutFeatures.Add(MoveTemp(OutFeat));
			}
		}
	}
	return true;
}

void UTAGeoJsonLoader::LoadLayerAsync(const FString& FilePath, TFunction<void(bool bSuccess, TArray<FTAGeoJsonFeature> Features, FString Error)> Callback)
{
	UE::Tasks::Launch(UE_SOURCE_LOCATION, [FilePath, Callback = MoveTemp(Callback)]() mutable
	{
		TArray<FTAGeoJsonFeature> Features;
		FString Error;
		const int64 SizeBytes = IFileManager::Get().FileSize(*FilePath);
		bool bOk = false;
		if (SizeBytes > 0 && SizeBytes <= MaxGeoJsonBytes)
		{
			FString JsonStr;
			if (FFileHelper::LoadFileToString(JsonStr, *FilePath))
			{
				bOk = ParseGeoJson(JsonStr, Features, Error);
			}
			else
			{
				Error = TEXT("Failed to read GeoJSON file");
			}
		}
		else
		{
			Error = TEXT("GeoJSON file size out of range (1 B .. 10 MB)");
		}
		if (Callback)
		{
			AsyncTask(ENamedThreads::GameThread, [Callback = MoveTemp(Callback), bOk, Features = MoveTemp(Features), Error = MoveTemp(Error)]() mutable
			{
				Callback(bOk, MoveTemp(Features), MoveTemp(Error));
			});
		}
	});
}
