#include "Geo/TARoadsImport.h"
#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Internationalization/Text.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tasks/Task.h"

namespace
{
	/** Counts bracket nesting outside strings. True when it ever exceeds Max. Linear, no allocation. */
	bool ExceedsNesting(const FString& Json, int32 Max)
	{
		int32 Depth = 0;
		bool bInString = false;
		bool bEscaped = false;
		for (const TCHAR C : Json)
		{
			if (bInString)
			{
				if (bEscaped) { bEscaped = false; }
				else if (C == TEXT('\\')) { bEscaped = true; }
				else if (C == TEXT('"')) { bInString = false; }
				continue;
			}
			if (C == TEXT('"')) { bInString = true; }
			else if (C == TEXT('[') || C == TEXT('{')) { if (++Depth > Max) { return true; } }
			else if (C == TEXT(']') || C == TEXT('}')) { if (Depth > 0) { --Depth; } }
		}
		return false;
	}

	/** Printable ASCII only, at most 40 characters: file text shown in a message is never raw. */
	FString SanitizeForMessage(const FString& In)
	{
		FString Out;
		for (int32 i = 0; i < In.Len() && Out.Len() < 40; ++i)
		{
			const TCHAR C = In[i];
			Out.AppendChar((C >= 0x20 && C < 0x7F && C != TEXT('"')) ? C : TEXT('?'));
		}
		if (In.Len() > 40) { Out += TEXT("..."); }
		return Out.IsEmpty() ? FString(TEXT("unknown")) : Out;
	}

	bool IsWgs84CrsName(const FString& Name)
	{
		const FString L = Name.TrimStartAndEnd().ToLower();
		return L.Contains(TEXT("crs84")) || L == TEXT("4326") || L.EndsWith(TEXT("epsg:4326")) || L.EndsWith(TEXT("epsg::4326"));
	}

	bool IsFiniteCoord(double Lat, double Lon)
	{
		return FMath::IsFinite(Lat) && FMath::IsFinite(Lon) && Lat >= -90.0 && Lat <= 90.0 && Lon >= -180.0 && Lon <= 180.0;
	}

	FString Num(int64 N)
	{
		return FText::AsNumber(N).ToString();
	}

	struct FRoadsCollector
	{
		FTARoadsImportResult& Out;

		void AddLine(const TArray<TSharedPtr<FJsonValue>>& Coordinates)
		{
			FTAGeoJsonFeature Line;
			Line.GeometryType = TEXT("LineString");
			for (const TSharedPtr<FJsonValue>& Vertex : Coordinates)
			{
				if (Out.VertexCount + Line.Points.Num() >= FTARoadsImport::MaxVertices)
				{
					Out.bTruncated = true;
					break;
				}
				const TArray<TSharedPtr<FJsonValue>>* Pair = nullptr;
				if (Vertex.IsValid() && Vertex->TryGetArray(Pair) && Pair->Num() >= 2
					&& (*Pair)[0].IsValid() && (*Pair)[0]->Type == EJson::Number
					&& (*Pair)[1].IsValid() && (*Pair)[1]->Type == EJson::Number)
				{
					// GeoJSON order is [longitude, latitude(, altitude)]; altitude is ignored (roads follow the terrain).
					const double Lon = (*Pair)[0]->AsNumber();
					const double Lat = (*Pair)[1]->AsNumber();
					if (IsFiniteCoord(Lat, Lon))
					{
						Line.Points.Add({ Lat, Lon, 0.0 });
						continue;
					}
				}
				++Out.DroppedVertices;
			}
			if (Line.Points.Num() >= 2)
			{
				Out.VertexCount += Line.Points.Num();
				Out.Lines.Add(MoveTemp(Line));
			}
			else
			{
				++Out.SkippedLines;
			}
		}

		void AddGeometry(const TSharedPtr<FJsonObject>& Geometry, int32 Depth)
		{
			if (Out.bTruncated) { return; }
			if (!Geometry.IsValid()) { ++Out.SkippedShapes; return; }
			FString Type;
			Geometry->TryGetStringField(TEXT("type"), Type);

			const TArray<TSharedPtr<FJsonValue>>* Coords = nullptr;
			if (Type == TEXT("LineString") && Geometry->TryGetArrayField(TEXT("coordinates"), Coords))
			{
				AddLine(*Coords);
			}
			else if (Type == TEXT("MultiLineString") && Geometry->TryGetArrayField(TEXT("coordinates"), Coords))
			{
				for (const TSharedPtr<FJsonValue>& Member : *Coords)
				{
					const TArray<TSharedPtr<FJsonValue>>* Inner = nullptr;
					if (Out.bTruncated) { break; }
					if (Member.IsValid() && Member->TryGetArray(Inner)) { AddLine(*Inner); } else { ++Out.SkippedLines; }
				}
			}
			else if (Type == TEXT("GeometryCollection") && Depth < 4)
			{
				const TArray<TSharedPtr<FJsonValue>>* Members = nullptr;
				if (Geometry->TryGetArrayField(TEXT("geometries"), Members))
				{
					for (const TSharedPtr<FJsonValue>& Member : *Members)
					{
						const TSharedPtr<FJsonObject>* Obj = nullptr;
						if (Member.IsValid() && Member->TryGetObject(Obj)) { AddGeometry(*Obj, Depth + 1); } else { ++Out.SkippedShapes; }
					}
				}
			}
			else
			{
				++Out.SkippedShapes; // Point, Polygon, ... or a malformed geometry
			}
		}

		void AddFeature(const TSharedPtr<FJsonObject>& Feature)
		{
			const TSharedPtr<FJsonObject>* Geometry = nullptr;
			if (Feature.IsValid() && Feature->TryGetObjectField(TEXT("geometry"), Geometry)) // "properties" is never read
			{
				AddGeometry(*Geometry, 0);
			}
			else
			{
				++Out.SkippedShapes; // null or missing geometry
			}
		}
	};
}

bool FTARoadsImport::Parse(const FString& Json, FTARoadsImportResult& Out)
{
	Out = FTARoadsImportResult();

	if (Json.TrimStartAndEnd().IsEmpty())
	{
		Out.Error = TEXT("The file is empty.");
		return false;
	}
	if (ExceedsNesting(Json, MaxJsonDepth))
	{
		Out.Error = TEXT("This is not a valid GeoJSON file (it is nested far too deeply).");
		return false;
	}

	// The root is always an object, so the text must end with its closing brace. The JSON reader stops after the first
	// value and would silently ignore a cut-off tail or trailing junk.
	int32 End = Json.Len() - 1;
	while (End >= 0 && FChar::IsWhitespace(Json[End])) { --End; }
	if (End < 0 || Json[End] != TEXT('}'))
	{
		Out.Error = TEXT("This is not a valid GeoJSON file (it is cut off or has extra text after the end).");
		return false;
	}

	TSharedPtr<FJsonObject> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		Out.Error = TEXT("This is not a valid GeoJSON file (it could not be read as a JSON object).");
		return false;
	}

	// Legacy GeoJSON "crs" member: anything other than WGS84 lon/lat is refused, never guessed.
	const TSharedPtr<FJsonObject>* Crs = nullptr;
	if (Root->TryGetObjectField(TEXT("crs"), Crs) && Crs && Crs->IsValid())
	{
		FString CrsName;
		const TSharedPtr<FJsonObject>* Props = nullptr;
		if ((*Crs)->TryGetObjectField(TEXT("properties"), Props) && Props && Props->IsValid())
		{
			(*Props)->TryGetStringField(TEXT("name"), CrsName);
		}
		if (!IsWgs84CrsName(CrsName))
		{
			Out.Error = FString::Printf(TEXT("Unsupported coordinate system \"%s\". Only WGS84 longitude/latitude (EPSG:4326) is supported. Reproject the file and try again."),
				*SanitizeForMessage(CrsName));
			return false;
		}
	}

	FRoadsCollector Collector{ Out };
	FString Type;
	Root->TryGetStringField(TEXT("type"), Type);
	if (Type == TEXT("FeatureCollection"))
	{
		const TArray<TSharedPtr<FJsonValue>>* Features = nullptr;
		if (!Root->TryGetArrayField(TEXT("features"), Features))
		{
			Out.Error = TEXT("This GeoJSON FeatureCollection has no features list.");
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Features)
		{
			if (Out.bTruncated) { break; }
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (Value.IsValid() && Value->TryGetObject(Obj)) { Collector.AddFeature(*Obj); } else { ++Out.SkippedShapes; }
		}
	}
	else if (Type == TEXT("Feature"))
	{
		Collector.AddFeature(Root);
	}
	else if (Type == TEXT("LineString") || Type == TEXT("MultiLineString") || Type == TEXT("GeometryCollection"))
	{
		Collector.AddGeometry(Root, 0);
	}
	else
	{
		Out.Error = TEXT("This is not a GeoJSON roads file (expected a FeatureCollection of LineString or MultiLineString).");
		return false;
	}

	if (Out.Lines.Num() == 0)
	{
		Out.Error = TEXT("No road lines found. The file needs LineString or MultiLineString shapes in WGS84.");
		return false;
	}
	return true;
}

bool FTARoadsImport::LoadAndParseFile(const FString& Path, FTARoadsImportResult& Out)
{
	Out = FTARoadsImportResult();

	const FString Ext = FPaths::GetExtension(Path).ToLower();
	if (Ext != TEXT("geojson") && Ext != TEXT("json"))
	{
		Out.Error = TEXT("Pick a .geojson or .json file.");
		return false;
	}
	const int64 Size = IFileManager::Get().FileSize(*Path);
	if (Size < 0)
	{
		Out.Error = TEXT("The file could not be found.");
		return false;
	}
	if (Size == 0)
	{
		Out.Error = TEXT("The file is empty.");
		return false;
	}
	if (Size > MaxFileBytes)
	{
		Out.Error = FString::Printf(TEXT("The file is too large (%lld MB). The limit is %lld MB."),
			(Size + 1024 * 1024 - 1) / (1024 * 1024), MaxFileBytes / (1024 * 1024));
		return false;
	}
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *Path))
	{
		Out.Error = TEXT("The file could not be read.");
		return false;
	}
	return Parse(Json, Out);
}

void FTARoadsImport::ImportAsync(const FString& Path, TFunction<void(FTARoadsImportResult Result)> OnDone)
{
	UE::Tasks::Launch(UE_SOURCE_LOCATION, [Path, OnDone = MoveTemp(OnDone)]() mutable
	{
		FTARoadsImportResult Result;
		LoadAndParseFile(Path, Result);
		AsyncTask(ENamedThreads::GameThread, [OnDone = MoveTemp(OnDone), Result = MoveTemp(Result)]() mutable
		{
			if (OnDone) { OnDone(MoveTemp(Result)); }
		});
	});
}

FString FTARoadsImport::Summarize(const FTARoadsImportResult& R)
{
	if (!R.Error.IsEmpty())
	{
		return R.Error;
	}
	FString S = FString::Printf(TEXT("Uploaded roads: %s lines, %s points"), *Num(R.Lines.Num()), *Num(R.VertexCount));
	if (R.SkippedShapes > 0)
	{
		S += FString::Printf(TEXT(" · skipped %s other shape%s (not roads)"), *Num(R.SkippedShapes), R.SkippedShapes == 1 ? TEXT("") : TEXT("s"));
	}
	if (R.SkippedLines > 0)
	{
		S += FString::Printf(TEXT(" · skipped %s line%s with fewer than 2 valid points"), *Num(R.SkippedLines), R.SkippedLines == 1 ? TEXT("") : TEXT("s"));
	}
	if (R.DroppedVertices > 0)
	{
		S += FString::Printf(TEXT(" · ignored %s invalid point%s"), *Num(R.DroppedVertices), R.DroppedVertices == 1 ? TEXT("") : TEXT("s"));
	}
	if (R.bTruncated)
	{
		S += FString::Printf(TEXT(" · truncated at %s points"), *Num(MaxVertices));
	}
	return S;
}

FString FTARoadsImport::GetRelativeStoredPath(const FGuid& ProjectId)
{
	return ProjectId.ToString(EGuidFormats::DigitsWithHyphens) / TEXT("roads.geojson");
}

bool FTARoadsImport::IsSafeRelativePath(const FString& Relative)
{
	if (Relative.IsEmpty() || Relative.Len() > 200)
	{
		return false;
	}
	if (Relative.Contains(TEXT("..")) || Relative.Contains(TEXT("\\")) || Relative.Contains(TEXT(":")) || Relative.StartsWith(TEXT("/")))
	{
		return false;
	}
	if (!FPaths::IsRelative(Relative))
	{
		return false;
	}
	for (const TCHAR C : Relative)
	{
		if (C < 0x20) { return false; }
	}
	return Relative.EndsWith(TEXT(".geojson"), ESearchCase::IgnoreCase);
}

bool FTARoadsImport::ResolveStoredPath(const FString& BaseDir, const FString& Relative, FString& OutFullPath)
{
	OutFullPath.Reset();
	if (BaseDir.IsEmpty() || !IsSafeRelativePath(Relative))
	{
		return false;
	}
	FString Base = FPaths::ConvertRelativePathToFull(BaseDir);
	FPaths::NormalizeDirectoryName(Base);
	FString Full = FPaths::ConvertRelativePathToFull(Base / Relative);
	FPaths::NormalizeFilename(Full);
	if (!Full.StartsWith(Base + TEXT("/"), ESearchCase::IgnoreCase))
	{
		return false;
	}
	OutFullPath = Full;
	return true;
}

bool FTARoadsImport::CopyIntoProject(const FString& Source, const FString& BaseDir, const FGuid& ProjectId, FString& OutRelative, FString& OutError)
{
	OutRelative.Reset();
	OutError.Reset();
	if (!ProjectId.IsValid())
	{
		OutError = TEXT("The project has no id yet.");
		return false;
	}
	const FString Relative = GetRelativeStoredPath(ProjectId);
	FString Dest;
	if (!ResolveStoredPath(BaseDir, Relative, Dest))
	{
		OutError = TEXT("The project folder is not usable.");
		return false;
	}
	FString FullSource = FPaths::ConvertRelativePathToFull(Source);
	FPaths::NormalizeFilename(FullSource);
	if (!FullSource.Equals(Dest, ESearchCase::IgnoreCase))
	{
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Dest), true);
		if (IFileManager::Get().Copy(*Dest, *FullSource, true, true) != COPY_OK)
		{
			OutError = TEXT("The file could not be copied into the project folder.");
			return false;
		}
	}
	OutRelative = Relative;
	return true;
}
