#include "Twin/TATwinData.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Geo/TAGeoSubsystem.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace TATwinDataPrivate
{
	constexpr double MetresPerDegree = 111320.0;

	static bool ReadCoordinate(const TSharedPtr<FJsonValue>& V, FTAGeoPoint& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Pair = nullptr;
		double Lon = 0.0, Lat = 0.0;
		if (!V.IsValid() || !V->TryGetArray(Pair) || Pair->Num() < 2 || !(*Pair)[0]->TryGetNumber(Lon) || !(*Pair)[1]->TryGetNumber(Lat))
		{
			return false;
		}
		if (!UTAGeoSubsystem::IsValidLatLon(Lat, Lon))
		{
			return false;
		}
		Out = FTAGeoPoint{ Lat, Lon, 0.0 };
		return true;
	}

	static bool ReadCoordinates(const TSharedPtr<FJsonValue>& V, TArray<FTAGeoPoint>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!V.IsValid() || !V->TryGetArray(Arr))
		{
			return false;
		}
		Out.Reset();
		for (const TSharedPtr<FJsonValue>& C : *Arr)
		{
			FTAGeoPoint P;
			if (!ReadCoordinate(C, P))
			{
				return false;
			}
			Out.Add(P);
		}
		return true;
	}

	/** The FeatureCollection's feature array, or an error. */
	static bool Features(const FString& Json, TArray<TSharedPtr<FJsonValue>>& OutFeatures, FString& Error)
	{
		if (Json.Len() > FTATwinData::MaxFileBytes)
		{
			Error = TEXT("The data file is too large");
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
		{
			Error = TEXT("The data file is not valid JSON");
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Root->TryGetArrayField(TEXT("features"), Arr))
		{
			Error = TEXT("The data file has no \"features\" array");
			return false;
		}
		if (Arr->Num() > FTATwinData::MaxFeaturesPerFile)
		{
			Error = FString::Printf(TEXT("Too many features (%d, the limit is %d)"), Arr->Num(), FTATwinData::MaxFeaturesPerFile);
			return false;
		}
		OutFeatures = *Arr;
		return true;
	}

	static FString CleanText(const FString& In, int32 MaxLen)
	{
		FString Out;
		for (const TCHAR C : In)
		{
			if (C >= 32 && C != 127)
			{
				Out.AppendChar(C);
			}
		}
		Out = Out.TrimStartAndEnd();
		if (Out.Len() > MaxLen)
		{
			Out.LeftInline(MaxLen);
		}
		return Out;
	}

	static FString ReadFile(const FString& Path, bool& bExists)
	{
		bExists = IFileManager::Get().FileExists(*Path);
		FString Text;
		if (bExists && IFileManager::Get().FileSize(*Path) <= FTATwinData::MaxFileBytes)
		{
			FFileHelper::LoadFileToString(Text, *Path);
		}
		return Text;
	}
}

// ---------------------------------------------------------------------------------------------
// Geometry helpers
// ---------------------------------------------------------------------------------------------

double FTATwinData::DistanceM(const FTAGeoPoint& A, const FTAGeoPoint& B)
{
	using namespace TATwinDataPrivate;
	const double MeanLat = FMath::DegreesToRadians((A.Lat + B.Lat) * 0.5);
	const double North = (B.Lat - A.Lat) * MetresPerDegree;
	const double East = (B.Lon - A.Lon) * MetresPerDegree * FMath::Cos(MeanLat);
	return FMath::Sqrt(North * North + East * East);
}

double FTATwinData::RingAreaM2(const TArray<FTAGeoPoint>& Ring)
{
	using namespace TATwinDataPrivate;
	if (Ring.Num() < 3)
	{
		return 0.0;
	}
	const double Lat0 = Ring[0].Lat;
	const double CosLat = FMath::Cos(FMath::DegreesToRadians(Lat0));
	double Twice = 0.0;
	for (int32 i = 0; i < Ring.Num(); ++i)
	{
		const FTAGeoPoint& A = Ring[i];
		const FTAGeoPoint& B = Ring[(i + 1) % Ring.Num()];
		const double Ax = (A.Lon - Ring[0].Lon) * MetresPerDegree * CosLat;
		const double Ay = (A.Lat - Lat0) * MetresPerDegree;
		const double Bx = (B.Lon - Ring[0].Lon) * MetresPerDegree * CosLat;
		const double By = (B.Lat - Lat0) * MetresPerDegree;
		Twice += Ax * By - Bx * Ay;
	}
	return FMath::Abs(Twice) * 0.5;
}

double FTATwinData::PolylineLengthM(const TArray<FTAGeoPoint>& Points)
{
	double Length = 0.0;
	for (int32 i = 1; i < Points.Num(); ++i)
	{
		Length += DistanceM(Points[i - 1], Points[i]);
	}
	return Length;
}

bool FTATwinData::RingContains(const TArray<FTAGeoPoint>& Ring, const FTAGeoPoint& Point)
{
	bool bInside = false;
	for (int32 i = 0, j = Ring.Num() - 1; i < Ring.Num(); j = i++)
	{
		const FTAGeoPoint& A = Ring[i];
		const FTAGeoPoint& B = Ring[j];
		if (((A.Lat > Point.Lat) != (B.Lat > Point.Lat))
			&& (Point.Lon < (B.Lon - A.Lon) * (Point.Lat - A.Lat) / (B.Lat - A.Lat) + A.Lon))
		{
			bInside = !bInside;
		}
	}
	return bInside;
}

// ---------------------------------------------------------------------------------------------
// Names
// ---------------------------------------------------------------------------------------------

bool FTATwinData::FacilityKindFromString(const FString& S, ETATwinFacilityKind& Out)
{
	static const TPair<const TCHAR*, ETATwinFacilityKind> Map[] = {
		{ TEXT("hospital"), ETATwinFacilityKind::Hospital }, { TEXT("clinic"), ETATwinFacilityKind::Clinic },
		{ TEXT("school"), ETATwinFacilityKind::School }, { TEXT("university"), ETATwinFacilityKind::University },
		{ TEXT("fire_station"), ETATwinFacilityKind::FireStation }, { TEXT("police"), ETATwinFacilityKind::Police },
		{ TEXT("pumping_station"), ETATwinFacilityKind::PumpingStation }, { TEXT("substation"), ETATwinFacilityKind::Substation },
	};
	for (const auto& E : Map)
	{
		if (S == E.Key)
		{
			Out = E.Value;
			return true;
		}
	}
	return false;
}

bool FTATwinData::RoadClassFromString(const FString& S, ETATwinRoadClass& Out)
{
	static const TPair<const TCHAR*, ETATwinRoadClass> Map[] = {
		{ TEXT("motorway"), ETATwinRoadClass::Motorway }, { TEXT("trunk"), ETATwinRoadClass::Trunk }, { TEXT("primary"), ETATwinRoadClass::Primary },
		{ TEXT("secondary"), ETATwinRoadClass::Secondary }, { TEXT("tertiary"), ETATwinRoadClass::Tertiary }, { TEXT("local"), ETATwinRoadClass::Local },
		{ TEXT("service"), ETATwinRoadClass::Service },
	};
	for (const auto& E : Map)
	{
		if (S == E.Key)
		{
			Out = E.Value;
			return true;
		}
	}
	return false;
}

const TCHAR* FTATwinData::FacilityKindLabel(ETATwinFacilityKind Kind)
{
	switch (Kind)
	{
	case ETATwinFacilityKind::Hospital: return TEXT("Hospital");
	case ETATwinFacilityKind::Clinic: return TEXT("Clinic");
	case ETATwinFacilityKind::School: return TEXT("School");
	case ETATwinFacilityKind::University: return TEXT("University");
	case ETATwinFacilityKind::FireStation: return TEXT("Fire / Civil Defense station");
	case ETATwinFacilityKind::Police: return TEXT("Police station");
	case ETATwinFacilityKind::PumpingStation: return TEXT("Pumping station");
	case ETATwinFacilityKind::Substation: return TEXT("Power substation");
	}
	return TEXT("Facility");
}

const TCHAR* FTATwinData::RoadClassLabel(ETATwinRoadClass Class)
{
	switch (Class)
	{
	case ETATwinRoadClass::Motorway: return TEXT("Motorway");
	case ETATwinRoadClass::Trunk: return TEXT("Trunk road");
	case ETATwinRoadClass::Primary: return TEXT("Primary road");
	case ETATwinRoadClass::Secondary: return TEXT("Secondary road");
	case ETATwinRoadClass::Tertiary: return TEXT("Tertiary road");
	case ETATwinRoadClass::Local: return TEXT("Local street");
	case ETATwinRoadClass::Service: return TEXT("Service road");
	}
	return TEXT("Road");
}

// ---------------------------------------------------------------------------------------------
// Parsing
// ---------------------------------------------------------------------------------------------

bool FTATwinData::ParseBuildings(const FString& Json, TArray<FTATwinBuilding>& Out, FString& Error)
{
	using namespace TATwinDataPrivate;
	Out.Reset();
	TArray<TSharedPtr<FJsonValue>> Features;
	if (!TATwinDataPrivate::Features(Json, Features, Error))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& F : Features)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		const TSharedPtr<FJsonObject>* Props = nullptr;
		const TSharedPtr<FJsonObject>* Geom = nullptr;
		if (!F->TryGetObject(Obj) || !(*Obj)->TryGetObjectField(TEXT("properties"), Props) || !(*Obj)->TryGetObjectField(TEXT("geometry"), Geom))
		{
			continue;
		}
		FString Type;
		const TArray<TSharedPtr<FJsonValue>>* Rings = nullptr;
		if (!(*Geom)->TryGetStringField(TEXT("type"), Type) || Type != TEXT("Polygon") || !(*Geom)->TryGetArrayField(TEXT("coordinates"), Rings) || Rings->Num() == 0)
		{
			continue;
		}
		FTATwinBuilding B;
		if (!ReadCoordinates((*Rings)[0], B.Footprint) || B.Footprint.Num() < 4)
		{
			continue; // a ring that is missing points or has an impossible coordinate is skipped, never repaired
		}
		B.Footprint.Pop(); // the file repeats the first point at the end
		(*Props)->TryGetStringField(TEXT("id"), B.Id);
		FString Name, Use;
		(*Props)->TryGetStringField(TEXT("name"), Name);
		(*Props)->TryGetStringField(TEXT("use"), Use);
		B.Name = CleanText(Name, 80);
		B.Use = CleanText(Use, 24);
		double V = 0.0;
		if ((*Props)->TryGetNumberField(TEXT("levels"), V) && FMath::IsFinite(V)) { B.Levels = FMath::Clamp(static_cast<int32>(V), 1, 200); }
		if ((*Props)->TryGetNumberField(TEXT("heightM"), V) && FMath::IsFinite(V)) { B.HeightM = static_cast<float>(FMath::Clamp(V, 1.0, 1000.0)); }
		(*Props)->TryGetBoolField(TEXT("heightEstimated"), B.bHeightEstimated);
		double Lat = 0.0, Lon = 0.0;
		for (const FTAGeoPoint& P : B.Footprint)
		{
			Lat += P.Lat;
			Lon += P.Lon;
		}
		B.Centroid = FTAGeoPoint{ Lat / B.Footprint.Num(), Lon / B.Footprint.Num(), 0.0 };
		B.FootprintAreaM2 = RingAreaM2(B.Footprint);
		Out.Add(MoveTemp(B));
	}
	return true;
}

bool FTATwinData::ParseRoads(const FString& Json, TArray<FTATwinRoad>& Out, FString& Error)
{
	using namespace TATwinDataPrivate;
	Out.Reset();
	TArray<TSharedPtr<FJsonValue>> Features;
	if (!TATwinDataPrivate::Features(Json, Features, Error))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& F : Features)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		const TSharedPtr<FJsonObject>* Props = nullptr;
		const TSharedPtr<FJsonObject>* Geom = nullptr;
		if (!F->TryGetObject(Obj) || !(*Obj)->TryGetObjectField(TEXT("properties"), Props) || !(*Obj)->TryGetObjectField(TEXT("geometry"), Geom))
		{
			continue;
		}
		FString Type, ClassName;
		if (!(*Geom)->TryGetStringField(TEXT("type"), Type) || Type != TEXT("LineString") || !(*Props)->TryGetStringField(TEXT("class"), ClassName))
		{
			continue;
		}
		FTATwinRoad R;
		if (!RoadClassFromString(ClassName, R.Class))
		{
			continue;
		}
		const TArray<TSharedPtr<FJsonValue>>* Coords = nullptr;
		if (!(*Geom)->TryGetArrayField(TEXT("coordinates"), Coords))
		{
			continue;
		}
		TArray<FTAGeoPoint> Points;
		if (!ReadCoordinates(MakeShared<FJsonValueArray>(*Coords), Points) || Points.Num() < 2)
		{
			continue;
		}
		R.Points = MoveTemp(Points);
		(*Props)->TryGetStringField(TEXT("id"), R.Id);
		FString Name;
		(*Props)->TryGetStringField(TEXT("name"), Name);
		R.Name = CleanText(Name, 80);
		(*Props)->TryGetBoolField(TEXT("oneway"), R.bOneWay);
		(*Props)->TryGetBoolField(TEXT("bridge"), R.bBridge);
		(*Props)->TryGetBoolField(TEXT("tunnel"), R.bTunnel);
		double V = 0.0;
		if ((*Props)->TryGetNumberField(TEXT("maxspeed"), V) && FMath::IsFinite(V)) { R.MaxSpeedKph = static_cast<float>(FMath::Clamp(V, 0.0, 200.0)); }
		if ((*Props)->TryGetNumberField(TEXT("lanes"), V) && FMath::IsFinite(V)) { R.Lanes = FMath::Clamp(static_cast<int32>(V), 0, 12); }
		R.LengthM = PolylineLengthM(R.Points);
		Out.Add(MoveTemp(R));
	}
	return true;
}

bool FTATwinData::ParseFacilities(const FString& Json, TArray<FTATwinFacility>& Out, FString& Error)
{
	using namespace TATwinDataPrivate;
	Out.Reset();
	TArray<TSharedPtr<FJsonValue>> Features;
	if (!TATwinDataPrivate::Features(Json, Features, Error))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& F : Features)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		const TSharedPtr<FJsonObject>* Props = nullptr;
		const TSharedPtr<FJsonObject>* Geom = nullptr;
		if (!F->TryGetObject(Obj) || !(*Obj)->TryGetObjectField(TEXT("properties"), Props) || !(*Obj)->TryGetObjectField(TEXT("geometry"), Geom))
		{
			continue;
		}
		FString KindName;
		FTATwinFacility Facility;
		const TArray<TSharedPtr<FJsonValue>>* Coord = nullptr;
		if (!(*Props)->TryGetStringField(TEXT("kind"), KindName) || !FacilityKindFromString(KindName, Facility.Kind) || !(*Geom)->TryGetArrayField(TEXT("coordinates"), Coord)
			|| !ReadCoordinate(MakeShared<FJsonValueArray>(*Coord), Facility.Point))
		{
			continue;
		}
		(*Props)->TryGetStringField(TEXT("id"), Facility.Id);
		FString Name;
		(*Props)->TryGetStringField(TEXT("name"), Name);
		Facility.Name = CleanText(Name, 100);
		Out.Add(MoveTemp(Facility));
	}
	return true;
}

bool FTATwinData::ParseManifest(const FString& Json, FTATwinManifest& Out)
{
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		return false;
	}
	Root->TryGetStringField(TEXT("area"), Out.Area);
	Root->TryGetStringField(TEXT("source"), Out.Source);
	Root->TryGetStringField(TEXT("licence"), Out.Licence);
	Root->TryGetStringField(TEXT("fetchedUtc"), Out.FetchedUtc);
	const TSharedPtr<FJsonObject>* Box = nullptr;
	if (Root->TryGetObjectField(TEXT("bbox"), Box))
	{
		(*Box)->TryGetNumberField(TEXT("south"), Out.South);
		(*Box)->TryGetNumberField(TEXT("west"), Out.West);
		(*Box)->TryGetNumberField(TEXT("north"), Out.North);
		(*Box)->TryGetNumberField(TEXT("east"), Out.East);
	}
	return true;
}

FString FTATwinData::GetDefaultDir()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Data") / TEXT("Twin"));
}

bool FTATwinData::LoadArea(const FString& Dir, const FString& Area, FTATwinDataset& Out, FString& Error)
{
	using namespace TATwinDataPrivate;
	Out = FTATwinDataset();
	// An area is a plain name: it can never walk out of the folder.
	for (const TCHAR C : Area)
	{
		if (!(FChar::IsAlnum(C) || C == TEXT('_') || C == TEXT('-')))
		{
			Error = TEXT("The area name may only contain letters, digits, - and _");
			return false;
		}
	}
	if (Area.IsEmpty())
	{
		Error = TEXT("No area name");
		return false;
	}
	bool bExists = false;
	const FString Buildings = ReadFile(Dir / (Area + TEXT("_buildings.geojson")), bExists);
	const bool bHaveBuildings = bExists;
	const FString Roads = ReadFile(Dir / (Area + TEXT("_roads.geojson")), bExists);
	const bool bHaveRoads = bExists;
	const FString Facilities = ReadFile(Dir / (Area + TEXT("_facilities.geojson")), bExists);
	const bool bHaveFacilities = bExists;
	if (!bHaveBuildings && !bHaveRoads && !bHaveFacilities)
	{
		Error = FString::Printf(TEXT("No twin data for '%s' in %s (run Tools/FetchTwinData.py)"), *Area, *Dir);
		return false;
	}
	if ((bHaveBuildings && !ParseBuildings(Buildings, Out.Buildings, Error)) || (bHaveRoads && !ParseRoads(Roads, Out.Roads, Error))
		|| (bHaveFacilities && !ParseFacilities(Facilities, Out.Facilities, Error)))
	{
		return false;
	}
	const FString Manifest = ReadFile(Dir / (Area + TEXT("_manifest.json")), bExists);
	if (bExists)
	{
		ParseManifest(Manifest, Out.Manifest);
	}
	if (Out.Manifest.Area.IsEmpty())
	{
		Out.Manifest.Area = Area;
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Dataset queries
// ---------------------------------------------------------------------------------------------

int32 FTATwinDataset::CountEstimatedHeights() const
{
	int32 N = 0;
	for (const FTATwinBuilding& B : Buildings)
	{
		N += B.bHeightEstimated ? 1 : 0;
	}
	return N;
}

double FTATwinDataset::TotalRoadLengthM() const
{
	double L = 0.0;
	for (const FTATwinRoad& R : Roads)
	{
		L += R.LengthM;
	}
	return L;
}

TMap<ETATwinRoadClass, double> FTATwinDataset::RoadLengthByClass() const
{
	TMap<ETATwinRoadClass, double> Out;
	for (const FTATwinRoad& R : Roads)
	{
		Out.FindOrAdd(R.Class) += R.LengthM;
	}
	return Out;
}

const FTATwinBuilding* FTATwinDataset::FindBuilding(const FString& Id) const
{
	return Buildings.FindByPredicate([&Id](const FTATwinBuilding& B) { return B.Id == Id; });
}

const FTATwinFacility* FTATwinDataset::FindFacility(const FString& Id) const
{
	return Facilities.FindByPredicate([&Id](const FTATwinFacility& F) { return F.Id == Id; });
}

int32 FTATwinDataset::FindBuildingAt(const FTAGeoPoint& Point) const
{
	for (int32 i = 0; i < Buildings.Num(); ++i)
	{
		// Cheap reject by the centroid distance before the exact test.
		if (FTATwinData::DistanceM(Buildings[i].Centroid, Point) < 400.0 && FTATwinData::RingContains(Buildings[i].Footprint, Point))
		{
			return i;
		}
	}
	return INDEX_NONE;
}

const FTATwinFacility* FTATwinDataset::FindNearestFacility(const FTAGeoPoint& Point, double& OutDistanceM) const
{
	const FTATwinFacility* Best = nullptr;
	OutDistanceM = 0.0;
	for (const FTATwinFacility& F : Facilities)
	{
		const double D = FTATwinData::DistanceM(F.Point, Point);
		if (!Best || D < OutDistanceM)
		{
			Best = &F;
			OutDistanceM = D;
		}
	}
	return Best;
}
