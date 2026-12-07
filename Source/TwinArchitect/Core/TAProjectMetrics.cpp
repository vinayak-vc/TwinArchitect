#include "Core/TAProjectMetrics.h"
#include "Core/TATime.h"
#include "Building/TABuildingGenerator.h"
#include "Building/TAFloorPlanGenerator.h"
#include "Components/TAComponentMeshBuilder.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Serialization/JsonWriter.h"
#include "UI/TAPanelComponents.h"
#include "UObject/Class.h"

namespace
{
	// WGS84 ellipsoid.
	constexpr double WgsA = 6378137.0;
	constexpr double WgsE2 = 0.00669437999014;

	/** Metres per degree of latitude / longitude at LatDeg (meridional and prime-vertical radii of curvature). */
	void ScaleAt(double LatDeg, double& OutMPerDegLat, double& OutMPerDegLon)
	{
		const double Phi = FMath::DegreesToRadians(LatDeg);
		const double S = FMath::Sin(Phi);
		const double W2 = 1.0 - WgsE2 * S * S;
		const double W = FMath::Sqrt(W2);
		const double M = WgsA * (1.0 - WgsE2) / (W2 * W);
		const double N = WgsA / W;
		OutMPerDegLat = M * (PI / 180.0);
		OutMPerDegLon = N * FMath::Cos(Phi) * (PI / 180.0);
	}

	/** Longitude difference folded into [-180, 180] so a line over the antimeridian is short, not 358 degrees long. */
	double WrapDeltaLon(double DeltaDeg)
	{
		double D = FMath::Fmod(DeltaDeg, 360.0);
		if (D > 180.0)
		{
			D -= 360.0;
		}
		else if (D < -180.0)
		{
			D += 360.0;
		}
		return D;
	}

	TArray<FTAGeoPoint> ValidPoints(const TArray<FTAGeoPoint>& Points)
	{
		TArray<FTAGeoPoint> Out;
		Out.Reserve(Points.Num());
		for (const FTAGeoPoint& P : Points)
		{
			if (FTAProjectMetrics::IsValidGeoPoint(P))
			{
				Out.Add(P);
			}
		}
		return Out;
	}

	/** Writes through Path.tmp and a rename, so an interrupted write never leaves a truncated summary behind. */
	bool WriteTextAtomic(const FString& Path, const FString& Text, bool bUtf8Bom)
	{
		IFileManager& FM = IFileManager::Get();
		const FString Tmp = Path + TEXT(".tmp");
		const FFileHelper::EEncodingOptions Encoding = bUtf8Bom ? FFileHelper::EEncodingOptions::ForceUTF8
			: FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM;
		if (!FFileHelper::SaveStringToFile(Text, *Tmp, Encoding))
		{
			FM.Delete(*Tmp, false, true, true);
			return false;
		}
		if (!FM.Move(*Path, *Tmp, /*Replace*/ true, /*EvenIfReadOnly*/ false, /*Attributes*/ false, /*bDoNotRetryOrError*/ true))
		{
			FM.Delete(*Tmp, false, true, true);
			return false;
		}
		return true;
	}

	FString EnumName(const UEnum* Enum, int64 Value, const TCHAR* Fallback)
	{
		const FString Name = Enum ? Enum->GetNameStringByValue(Value) : FString();
		return Name.IsEmpty() ? FString(Fallback) : Name;
	}
}

// ---------------------------------------------------------------------------------------------
// Compute
// ---------------------------------------------------------------------------------------------

double FTAStructureMetrics::GetRoomAreaM2(ETARoomType Type) const
{
	for (const FTARoomTypeArea& Row : RoomAreas)
	{
		if (Row.Type == Type)
		{
			return Row.AreaM2;
		}
	}
	return 0.0;
}

int32 FTAComponentMetrics::GetCount(ETAComponentType Type) const
{
	const int32 Index = static_cast<int32>(Type);
	return (Index >= 0 && Index < TypeCount) ? CountByType[Index] : 0;
}

bool FTAProjectMetrics::IsValidGeoPoint(const FTAGeoPoint& Point)
{
	return FMath::IsFinite(Point.Lat) && FMath::IsFinite(Point.Lon)
		&& FMath::Abs(Point.Lat) <= 90.0 && FMath::Abs(Point.Lon) <= 180.0;
}

double FTAProjectMetrics::PolylineLengthM(const TArray<FTAGeoPoint>& Points)
{
	const TArray<FTAGeoPoint> Pts = ValidPoints(Points);
	double Total = 0.0;
	for (int32 i = 1; i < Pts.Num(); ++i)
	{
		double MLat = 0.0;
		double MLon = 0.0;
		ScaleAt((Pts[i - 1].Lat + Pts[i].Lat) * 0.5, MLat, MLon);
		const double DLat = Pts[i].Lat - Pts[i - 1].Lat;
		const double DLon = WrapDeltaLon(Pts[i].Lon - Pts[i - 1].Lon);
		Total += FMath::Sqrt(FMath::Square(DLat * MLat) + FMath::Square(DLon * MLon));
	}
	return Total;
}

double FTAProjectMetrics::PolygonAreaM2(const TArray<FTAGeoPoint>& Points)
{
	const TArray<FTAGeoPoint> Pts = ValidPoints(Points);
	if (Pts.Num() < 3)
	{
		return 0.0;
	}
	double MinLat = Pts[0].Lat;
	double MaxLat = Pts[0].Lat;
	for (const FTAGeoPoint& P : Pts)
	{
		MinLat = FMath::Min(MinLat, P.Lat);
		MaxLat = FMath::Max(MaxLat, P.Lat);
	}
	const double Lat0 = (MinLat + MaxLat) * 0.5;
	const double Lon0 = Pts[0].Lon;
	double MLat = 0.0;
	double MLon = 0.0;
	ScaleAt(Lat0, MLat, MLon);

	TArray<FVector2D> Local;
	Local.Reserve(Pts.Num());
	for (const FTAGeoPoint& P : Pts)
	{
		Local.Add(FVector2D(WrapDeltaLon(P.Lon - Lon0) * MLon, (P.Lat - Lat0) * MLat));
	}
	double Twice = 0.0;
	for (int32 i = 0; i < Local.Num(); ++i)
	{
		const FVector2D& A = Local[i];
		const FVector2D& B = Local[(i + 1) % Local.Num()];
		Twice += A.X * B.Y - B.X * A.Y;
	}
	return FMath::Abs(Twice) * 0.5;
}

int32 FTAProjectMetrics::ComponentFloors(float HeightM)
{
	// NaN would sail through FMath::Clamp and come out as the maximum, so it is treated as the minimum height.
	const float H = FMath::IsFinite(HeightM) ? FTAComponentMeshBuilder::ClampBuildingHeight(HeightM) : FTAComponentMeshBuilder::MinBuildingHeightM;
	return FMath::Max(1, FMath::FloorToInt(static_cast<double>(H) / ComponentFloorHeightM));
}

FTAProjectMetrics FTAProjectMetrics::Compute(const FTAProjectData& Project)
{
	FTAProjectMetrics M;
	M.ProjectName = Project.Name;

	// --- AI structure ---
	if (Project.AiStructure.IsSet())
	{
		const FTABuildingInstance& Inst = Project.AiStructure.GetValue();
		const FTABuildingSpec& Spec = Inst.Spec;
		FTAStructureMetrics& S = M.Structure;
		S.bHasStructure = true;
		S.Form = Spec.Form;
		S.TowerCount = UTABuildingGenerator::GetTowerCount(Spec);
		S.Floors = FMath::Clamp(Spec.Floors, 0, MaxFloorsPerTower);
		const double FloorHeight = FMath::IsFinite(Spec.FloorHeight) ? FMath::Max(0.f, Spec.FloorHeight) : 0.0;
		S.HeightM = S.Floors * FloorHeight;
		// Same fallback as UTAFloorPlanGenerator::Generate, so the numbers describe the plates the plan popup draws.
		S.FootprintWidthM = (Spec.FootprintWidth > 0.f) ? Spec.FootprintWidth : 36.0;
		S.FootprintDepthM = (Spec.FootprintDepth > 0.f) ? Spec.FootprintDepth : 36.0;
		S.FootprintAreaM2 = UTAFloorPlanGenerator::Generate(Spec, 0, 1, Inst.Id).GrossAreaM2;

		double AreaByType[static_cast<int32>(ETARoomType::Stair) + 1] = {};
		for (int32 Tower = 0; Tower < S.TowerCount; ++Tower)
		{
			const int32 Storeys = FMath::Min(UTABuildingGenerator::GetTowerFloorCount(Spec, Tower), MaxFloorsPerTower);
			for (int32 Floor = 1; Floor <= Storeys; ++Floor)
			{
				const FTAFloorPlan Plan = UTAFloorPlanGenerator::Generate(Spec, Tower, Floor, Inst.Id);
				S.GfaM2 += Plan.GrossAreaM2;
				S.CoreAreaM2 += UTAFloorPlanGenerator::GetCoreArea(Plan);
				for (const FTARoom& Room : Plan.Rooms)
				{
					const int32 TypeIndex = static_cast<int32>(Room.Type);
					if (TypeIndex >= 0 && TypeIndex < UE_ARRAY_COUNT(AreaByType))
					{
						AreaByType[TypeIndex] += Room.AreaM2;
					}
					S.RoomAreaTotalM2 += Room.AreaM2;
				}
				++S.FloorPlates;
			}
		}
		// A project file can carry an infinite or absurd size; the dashboard shows 0 rather than "inf" or "nan".
		auto Finite = [](double& V) { if (!FMath::IsFinite(V)) { V = 0.0; } };
		Finite(S.FootprintWidthM);
		Finite(S.FootprintDepthM);
		Finite(S.FootprintAreaM2);
		Finite(S.GfaM2);
		Finite(S.CoreAreaM2);
		Finite(S.RoomAreaTotalM2);
		for (double& V : AreaByType)
		{
			Finite(V);
		}
		S.CorePercent = S.GfaM2 > 0.0 ? (S.CoreAreaM2 / S.GfaM2) * 100.0 : 0.0;
		for (int32 i = 0; i < UE_ARRAY_COUNT(AreaByType); ++i)
		{
			if (AreaByType[i] > 0.0005)
			{
				FTARoomTypeArea Row;
				Row.Type = static_cast<ETARoomType>(i);
				Row.AreaM2 = AreaByType[i];
				S.RoomAreas.Add(Row);
			}
		}
		// Largest first; equal areas keep the enum order, so the list is a strict, repeatable order.
		S.RoomAreas.Sort([](const FTARoomTypeArea& A, const FTARoomTypeArea& B)
		{
			return A.AreaM2 > B.AreaM2 || (A.AreaM2 == B.AreaM2 && A.Type < B.Type);
		});
	}

	// --- Components ---
	FTAComponentMetrics& C = M.Components;
	double RoadLengthM = 0.0;
	for (const FTAPlacedComponent& Comp : Project.Components)
	{
		const int32 TypeIndex = static_cast<int32>(Comp.Type);
		if (TypeIndex < 0 || TypeIndex >= FTAComponentMetrics::TypeCount)
		{
			continue; // a project file can hold any byte; an unknown type is not counted
		}
		++C.CountByType[TypeIndex];
		++C.TotalCount;
		switch (Comp.Type)
		{
		case ETAComponentType::Road:
			RoadLengthM += PolylineLengthM(Comp.Points);
			break;
		case ETAComponentType::GardenPark:
		case ETAComponentType::Plaza:
			C.ParkPlazaAreaM2 += PolygonAreaM2(Comp.Points);
			break;
		case ETAComponentType::Building:
			C.ComponentGfaM2 += PolygonAreaM2(Comp.Points) * ComponentFloors(Comp.Height);
			break;
		default:
			break;
		}
	}
	C.RoadLengthKm = RoadLengthM / 1000.0;

	// --- Environment ---
	M.Environment.TimeOfDayHours = Project.Environment.TimeOfDayHours;
	M.Environment.TimeText = FormatTimeOfDay(Project.Environment.TimeOfDayHours);
	M.Environment.Weather = Project.Environment.Weather;
	M.Environment.WeatherName = EnumName(StaticEnum<ETAWeather>(), static_cast<int64>(Project.Environment.Weather), TEXT("Unknown"));
	return M;
}

// ---------------------------------------------------------------------------------------------
// Display text
// ---------------------------------------------------------------------------------------------

FString FTAProjectMetrics::FormatGrouped(int64 Value)
{
	const bool bNegative = Value < 0;
	// -(Value + 1) + 1 avoids the overflow of negating INT64_MIN.
	const uint64 Magnitude = bNegative ? static_cast<uint64>(-(Value + 1)) + 1 : static_cast<uint64>(Value);
	const FString Digits = FString::Printf(TEXT("%llu"), Magnitude);
	FString Out;
	for (int32 i = 0; i < Digits.Len(); ++i)
	{
		if (i > 0 && (Digits.Len() - i) % 3 == 0)
		{
			Out.AppendChar(TEXT(','));
		}
		Out.AppendChar(Digits[i]);
	}
	return bNegative ? TEXT("-") + Out : Out;
}

FString FTAProjectMetrics::FormatAreaM2(double AreaM2)
{
	const double Safe = FMath::IsFinite(AreaM2) ? FMath::Clamp(AreaM2, -1.0e15, 1.0e15) : 0.0;
	return FormatGrouped(FMath::RoundToInt64(Safe)) + TEXT(" m²");
}

FString FTAProjectMetrics::FormatLengthKm(double Km)
{
	return FString::Printf(TEXT("%.2f km"), FMath::IsFinite(Km) ? Km : 0.0);
}

FString FTAProjectMetrics::FormatHeightM(double HeightM)
{
	return FString::Printf(TEXT("%.1f m"), FMath::IsFinite(HeightM) ? HeightM : 0.0);
}

FString FTAProjectMetrics::FormatPercent(double Percent)
{
	return FString::Printf(TEXT("%.1f%%"), FMath::IsFinite(Percent) ? Percent : 0.0);
}

FString FTAProjectMetrics::FormatTimeOfDay(float Hours)
{
	const float Safe = FMath::IsFinite(Hours) ? FMath::Clamp(Hours, -100000.f, 100000.f) : 0.f;
	int32 Minutes = FMath::RoundToInt(Safe * 60.f);
	Minutes = ((Minutes % 1440) + 1440) % 1440;
	return FString::Printf(TEXT("%02d:%02d"), Minutes / 60, Minutes % 60);
}

FString FTAProjectMetrics::FormatNumber(double Value)
{
	FString S = FString::Printf(TEXT("%.2f"), FMath::IsFinite(Value) ? Value : 0.0);
	if (S.Contains(TEXT(".")))
	{
		while (S.EndsWith(TEXT("0")))
		{
			S.LeftChopInline(1);
		}
		if (S.EndsWith(TEXT(".")))
		{
			S.LeftChopInline(1);
		}
	}
	return S == TEXT("-0") ? FString(TEXT("0")) : S;
}

FString FTAProjectMetrics::GetComponentTypeLabel(ETAComponentType Type)
{
	return UTAPanelComponents::GetTypeLabel(Type);
}

// ---------------------------------------------------------------------------------------------
// Export
// ---------------------------------------------------------------------------------------------

FString FTAProjectMetrics::GetExportDir()
{
	return FPaths::ProjectSavedDir() / TEXT("Exports");
}

FString FTAProjectMetrics::SanitizeFileStem(const FString& ProjectName)
{
	FString Out;
	for (const TCHAR C : ProjectName)
	{
		// ASCII only: iswalnum() accepts letters from other scripts, which not every file system or tool round-trips.
		const bool bKeep = (C < 128 && FChar::IsAlnum(C)) || C == TEXT('-') || C == TEXT('_');
		Out.AppendChar(bKeep ? C : TEXT('_'));
		if (Out.Len() >= 64)
		{
			break;
		}
	}
	return Out.IsEmpty() ? FString(TEXT("Project")) : Out;
}

FString FTAProjectMetrics::GetExportPath(const FString& ProjectName, const TCHAR* Extension, const FString& DirOverride)
{
	const FString Dir = DirOverride.IsEmpty() ? GetExportDir() : DirOverride;
	return Dir / (TEXT("Summary_") + SanitizeFileStem(ProjectName) + TEXT(".") + Extension);
}

FString FTAProjectMetrics::CsvCell(const FString& Text)
{
	// One metric per line: line breaks and tabs inside a name become spaces.
	FString S = Text;
	for (int32 i = 0; i < S.Len(); ++i)
	{
		if (S[i] == TEXT('\r') || S[i] == TEXT('\n') || S[i] == TEXT('\t'))
		{
			S[i] = TEXT(' ');
		}
	}
	// Spreadsheet formula guard: a cell that starts with = + - or @ (after any spaces) would be run as a formula.
	int32 First = 0;
	while (First < S.Len() && S[First] == TEXT(' '))
	{
		++First;
	}
	if (First < S.Len() && (S[First] == TEXT('=') || S[First] == TEXT('+') || S[First] == TEXT('-') || S[First] == TEXT('@')))
	{
		S = TEXT("'") + S;
	}
	if (S.Contains(TEXT(",")) || S.Contains(TEXT("\"")))
	{
		S.ReplaceInline(TEXT("\""), TEXT("\"\""));
		S = TEXT("\"") + S + TEXT("\"");
	}
	return S;
}

FString FTAProjectMetrics::ToJson(const FDateTime& GeneratedUtc) const
{
	FString Out;
	const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> W =
		TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Out);
	const FTAStructureMetrics& S = Structure;

	W->WriteObjectStart();
	W->WriteValue(TEXT("schema"), 1);
	W->WriteValue(TEXT("project"), ProjectName);
	W->WriteValue(TEXT("generatedUtc"), GeneratedUtc.ToIso8601());

	W->WriteObjectStart(TEXT("structure"));
	W->WriteValue(TEXT("present"), S.bHasStructure);
	W->WriteValue(TEXT("form"), S.bHasStructure ? EnumName(StaticEnum<ETABuildingForm>(), static_cast<int64>(S.Form), TEXT("Unknown")) : FString());
	W->WriteValue(TEXT("towers"), S.TowerCount);
	W->WriteValue(TEXT("floors"), S.Floors);
	W->WriteValue(TEXT("floorPlates"), S.FloorPlates);
	W->WriteRawJSONValue(TEXT("heightM"), FormatNumber(S.HeightM));
	W->WriteRawJSONValue(TEXT("footprintWidthM"), FormatNumber(S.FootprintWidthM));
	W->WriteRawJSONValue(TEXT("footprintDepthM"), FormatNumber(S.FootprintDepthM));
	W->WriteRawJSONValue(TEXT("footprintAreaM2"), FormatNumber(S.FootprintAreaM2));
	W->WriteRawJSONValue(TEXT("gfaM2"), FormatNumber(S.GfaM2));
	W->WriteRawJSONValue(TEXT("coreAreaM2"), FormatNumber(S.CoreAreaM2));
	W->WriteRawJSONValue(TEXT("corePercent"), FormatNumber(S.CorePercent));
	W->WriteObjectStart(TEXT("roomAreasM2"));
	for (const FTARoomTypeArea& Row : S.RoomAreas)
	{
		W->WriteRawJSONValue(UTAFloorPlanGenerator::GetRoomTypeName(Row.Type), FormatNumber(Row.AreaM2));
	}
	W->WriteObjectEnd();
	W->WriteObjectEnd();

	W->WriteObjectStart(TEXT("components"));
	W->WriteValue(TEXT("total"), Components.TotalCount);
	W->WriteObjectStart(TEXT("countByType"));
	for (int32 i = 0; i < FTAComponentMetrics::TypeCount; ++i)
	{
		W->WriteValue(EnumName(StaticEnum<ETAComponentType>(), i, TEXT("Unknown")), Components.CountByType[i]);
	}
	W->WriteObjectEnd();
	W->WriteRawJSONValue(TEXT("roadLengthKm"), FormatNumber(Components.RoadLengthKm));
	W->WriteRawJSONValue(TEXT("parkPlazaAreaM2"), FormatNumber(Components.ParkPlazaAreaM2));
	W->WriteRawJSONValue(TEXT("componentGfaM2"), FormatNumber(Components.ComponentGfaM2));
	W->WriteObjectEnd();

	W->WriteObjectStart(TEXT("environment"));
	W->WriteValue(TEXT("timeOfDay"), Environment.TimeText);
	W->WriteValue(TEXT("weather"), Environment.WeatherName);
	W->WriteObjectEnd();

	W->WriteObjectEnd();
	W->Close();
	return Out;
}

FString FTAProjectMetrics::ToCsv(const FDateTime& GeneratedUtc) const
{
	FString Out;
	const TCHAR* Eol = TEXT("\r\n");
	// Text cells are escaped; the numbers come from FormatNumber and never contain a comma or quote.
	auto TextRow = [&Out, Eol](const TCHAR* Section, const FString& Metric, const FString& Value)
	{
		Out += CsvCell(Section) + TEXT(",") + CsvCell(Metric) + TEXT(",") + CsvCell(Value) + TEXT(",") + Eol;
	};
	auto NumRow = [&Out, Eol](const TCHAR* Section, const FString& Metric, double Value, const TCHAR* Unit)
	{
		Out += CsvCell(Section) + TEXT(",") + CsvCell(Metric) + TEXT(",") + FormatNumber(Value) + TEXT(",") + CsvCell(Unit) + Eol;
	};
	auto IntRow = [&Out, Eol](const TCHAR* Section, const FString& Metric, int32 Value)
	{
		Out += CsvCell(Section) + TEXT(",") + CsvCell(Metric) + TEXT(",") + FString::FromInt(Value) + TEXT(",") + Eol;
	};
	const FTAStructureMetrics& S = Structure;

	Out += TEXT("Section,Metric,Value,Unit");
	Out += Eol;
	TextRow(TEXT("Project"), TEXT("Name"), ProjectName);
	TextRow(TEXT("Project"), TEXT("Generated (IST)"), TATime::FormatIst(GeneratedUtc, TEXT("%Y-%m-%d %H:%M:%S")));

	TextRow(TEXT("Structure"), TEXT("Present"), S.bHasStructure ? TEXT("yes") : TEXT("no"));
	if (S.bHasStructure)
	{
		TextRow(TEXT("Structure"), TEXT("Form"), EnumName(StaticEnum<ETABuildingForm>(), static_cast<int64>(S.Form), TEXT("Unknown")));
		IntRow(TEXT("Structure"), TEXT("Towers"), S.TowerCount);
		IntRow(TEXT("Structure"), TEXT("Floors"), S.Floors);
		IntRow(TEXT("Structure"), TEXT("Floor plates"), S.FloorPlates);
		NumRow(TEXT("Structure"), TEXT("Height"), S.HeightM, TEXT("m"));
		NumRow(TEXT("Structure"), TEXT("Footprint width"), S.FootprintWidthM, TEXT("m"));
		NumRow(TEXT("Structure"), TEXT("Footprint depth"), S.FootprintDepthM, TEXT("m"));
		NumRow(TEXT("Structure"), TEXT("Footprint area (per tower)"), S.FootprintAreaM2, TEXT("m2"));
		NumRow(TEXT("Structure"), TEXT("Gross floor area"), S.GfaM2, TEXT("m2"));
		NumRow(TEXT("Structure"), TEXT("Core area"), S.CoreAreaM2, TEXT("m2"));
		NumRow(TEXT("Structure"), TEXT("Core share"), S.CorePercent, TEXT("%"));
		for (const FTARoomTypeArea& Row : S.RoomAreas)
		{
			NumRow(TEXT("Structure"), TEXT("Room area: ") + UTAFloorPlanGenerator::GetRoomTypeName(Row.Type), Row.AreaM2, TEXT("m2"));
		}
	}

	for (int32 i = 0; i < FTAComponentMetrics::TypeCount; ++i)
	{
		IntRow(TEXT("Components"), TEXT("Count: ") + GetComponentTypeLabel(static_cast<ETAComponentType>(i)), Components.CountByType[i]);
	}
	IntRow(TEXT("Components"), TEXT("Total components"), Components.TotalCount);
	NumRow(TEXT("Components"), TEXT("Road length"), Components.RoadLengthKm, TEXT("km"));
	NumRow(TEXT("Components"), TEXT("Park and plaza area"), Components.ParkPlazaAreaM2, TEXT("m2"));
	NumRow(TEXT("Components"), TEXT("Component gross floor area"), Components.ComponentGfaM2, TEXT("m2"));

	TextRow(TEXT("Environment"), TEXT("Time of day"), Environment.TimeText);
	TextRow(TEXT("Environment"), TEXT("Weather"), Environment.WeatherName);
	return Out;
}

bool FTAProjectMetrics::Export(const FDateTime& GeneratedUtc, FString& OutJsonPath, FString& OutCsvPath, FString& OutError,
	const FString& DirOverride) const
{
	OutJsonPath.Reset();
	OutCsvPath.Reset();
	OutError.Reset();
	const FString JsonPath = GetExportPath(ProjectName, TEXT("json"), DirOverride);
	const FString CsvPath = GetExportPath(ProjectName, TEXT("csv"), DirOverride);
	if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(JsonPath), /*Tree*/ true))
	{
		OutError = TEXT("Could not create the Saved/Exports folder");
		return false;
	}
	if (!WriteTextAtomic(JsonPath, ToJson(GeneratedUtc), /*bUtf8Bom*/ false))
	{
		OutError = TEXT("Could not write the JSON summary");
		return false;
	}
	// The BOM lets Excel read non-ASCII project names correctly.
	if (!WriteTextAtomic(CsvPath, ToCsv(GeneratedUtc), /*bUtf8Bom*/ true))
	{
		OutError = TEXT("Could not write the CSV summary");
		return false;
	}
	OutJsonPath = JsonPath;
	OutCsvPath = CsvPath;
	return true;
}
