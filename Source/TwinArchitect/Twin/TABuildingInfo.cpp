#include "Twin/TABuildingInfo.h"

double FTABuildingInfo::DistanceM(const FTAGeoPoint& A, const FTAGeoPoint& B)
{
	const double MeanLat = FMath::DegreesToRadians((A.Lat + B.Lat) * 0.5);
	const double Dy = (B.Lat - A.Lat) * 111320.0;
	const double Dx = (B.Lon - A.Lon) * 111320.0 * FMath::Cos(MeanLat);
	return FMath::Sqrt(Dx * Dx + Dy * Dy);
}

bool FTABuildingInfo::PointInRing(const TArray<FTAGeoPoint>& Ring, const FTAGeoPoint& P)
{
	if (Ring.Num() < 3) { return false; }
	bool bInside = false;
	for (int32 I = 0, J = Ring.Num() - 1; I < Ring.Num(); J = I++)
	{
		const FTAGeoPoint& A = Ring[I];
		const FTAGeoPoint& B = Ring[J];
		if (((A.Lat > P.Lat) != (B.Lat > P.Lat)) && (P.Lon < (B.Lon - A.Lon) * (P.Lat - A.Lat) / (B.Lat - A.Lat) + A.Lon)) { bInside = !bInside; }
	}
	return bInside;
}

bool FTABuildingInfo::Find(const FTATwinDataset& Data, const FTAGeoPoint& Point, double MaxM, FInfo& Out)
{
	const FTATwinBuilding* Best = nullptr;
	double BestD = MaxM;
	double BestArea = TNumericLimits<double>::Max();
	for (const FTATwinBuilding& B : Data.Buildings)
	{
		if (PointInRing(B.Footprint, Point))
		{
			// Several footprints can hold the point (a site polygon around a tower, a podium under it): the smallest one is the most specific building.
			const double Area = B.FootprintAreaM2 > 0.0 ? B.FootprintAreaM2 : 1.0e9;
			if (BestD > 0.0 || Area < BestArea) { Best = &B; BestD = 0.0; BestArea = Area; }
			continue;
		}
		if (BestD <= 0.0) { continue; }
		const double D = DistanceM(B.Centroid, Point);
		if (D < BestD) { BestD = D; Best = &B; }
	}
	if (!Best) { return false; }
	Out = FInfo();
	Out.bFromDataset = true;
	Out.Name = Best->Name;
	Out.Use = Best->Use;
	Out.Levels = Best->Levels;
	Out.HeightM = Best->HeightM;
	Out.bHeightEstimated = Best->bHeightEstimated;
	Out.FootprintAreaM2 = Best->FootprintAreaM2;
	Out.Where = Best->Centroid;
	Out.DistanceM = BestD;
	return true;
}

int32 FTABuildingInfo::FindIndexContaining(const FTATwinDataset& Data, const FTAGeoPoint& Point)
{
	int32 Best = INDEX_NONE;
	double BestArea = TNumericLimits<double>::Max();
	for (int32 i = 0; i < Data.Buildings.Num(); ++i)
	{
		const TArray<FTAGeoPoint>& Ring = Data.Buildings[i].Footprint;
		if (Ring.Num() < 3) { continue; }
		double MinLat = Ring[0].Lat, MaxLat = MinLat, MinLon = Ring[0].Lon, MaxLon = MinLon;
		for (const FTAGeoPoint& P : Ring) { MinLat = FMath::Min(MinLat, P.Lat); MaxLat = FMath::Max(MaxLat, P.Lat); MinLon = FMath::Min(MinLon, P.Lon); MaxLon = FMath::Max(MaxLon, P.Lon); }
		if (Point.Lat < MinLat || Point.Lat > MaxLat || Point.Lon < MinLon || Point.Lon > MaxLon) { continue; }
		if (!PointInRing(Ring, Point)) { continue; }
		const double Area = Data.Buildings[i].FootprintAreaM2 > 0.0 ? Data.Buildings[i].FootprintAreaM2 : 1.0e9;
		if (Best == INDEX_NONE || Area < BestArea) { Best = i; BestArea = Area; } // the smallest footprint is the most specific building
	}
	return Best;
}

FString FTABuildingInfo::Title(const FInfo& Info, const FString& LabelName, bool bFromDataset)
{
	if (bFromDataset && !Info.Name.TrimStartAndEnd().IsEmpty()) { return Info.Name.TrimStartAndEnd(); }
	if (!LabelName.TrimStartAndEnd().IsEmpty()) { return LabelName.TrimStartAndEnd(); }
	return bFromDataset ? TEXT("Building") : TEXT("Map location");
}

TArray<TPair<FString, FString>> FTABuildingInfo::BuildRows(const FInfo& Info, bool bHaveName)
{
	TArray<TPair<FString, FString>> Rows;
	if (Info.bFromDataset)
	{
		if (!Info.Use.IsEmpty()) { Rows.Emplace(TEXT("Use"), Info.Use.Replace(TEXT("_"), TEXT(" "))); }
		if (Info.Levels > 0) { Rows.Emplace(TEXT("Floors"), FString::FromInt(Info.Levels)); }
		if (Info.HeightM > 0.f) { Rows.Emplace(TEXT("Height"), FString::Printf(TEXT("%.0f m%s"), Info.HeightM, Info.bHeightEstimated ? TEXT(" (estimated)") : TEXT(""))); }
		if (Info.FootprintAreaM2 > 0.0) { Rows.Emplace(TEXT("Footprint"), FString::Printf(TEXT("%s m2"), *FText::AsNumber(FMath::RoundToInt(Info.FootprintAreaM2)).ToString())); }
		Rows.Emplace(TEXT("Location"), FString::Printf(TEXT("%.4f, %.4f"), Info.Where.Lat, Info.Where.Lon));
		Rows.Emplace(TEXT("Source"), TEXT("OpenStreetMap"));
		if (Info.bMeasured) { Rows.Emplace(TEXT("On the map"), FString::Printf(TEXT("%.0f m tall, %s m2 outline"), Info.MeasuredHeightM, *FText::AsNumber(FMath::RoundToInt(Info.MeasuredAreaM2)).ToString())); }
	}
	else if (Info.bMeasured)
	{
		Rows.Emplace(TEXT("Height"), FString::Printf(TEXT("%.0f m (measured on the map)"), Info.MeasuredHeightM));
		Rows.Emplace(TEXT("Footprint"), FString::Printf(TEXT("%s m2 (outline)"), *FText::AsNumber(FMath::RoundToInt(Info.MeasuredAreaM2)).ToString()));
		Rows.Emplace(TEXT("Location"), FString::Printf(TEXT("%.4f, %.4f"), Info.Where.Lat, Info.Where.Lon));
		Rows.Emplace(TEXT("Source"), TEXT("Esri 3D Buildings (measured from the map mesh)"));
		Rows.Emplace(TEXT("Details"), bHaveName ? TEXT("Use and floors come with the West Bay data.") : TEXT("No name or other facts for this building."));
	}
	else
	{
		Rows.Emplace(TEXT("Location"), FString::Printf(TEXT("%.4f, %.4f"), Info.Where.Lat, Info.Where.Lon));
		Rows.Emplace(TEXT("Details"), bHaveName ? TEXT("Only the name is known here. Heights and floors come with the West Bay twin data.") : TEXT("No building data for this spot."));
	}
	return Rows;
}
