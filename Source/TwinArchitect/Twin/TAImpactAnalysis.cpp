#include "Twin/TAImpactAnalysis.h"
#include "Twin/TAFloodModel.h"

ETAFloodClass FTAImpactAnalysis::ClassifyDepth(float DepthM)
{
	if (DepthM < 0.05f) { return ETAFloodClass::None; }
	if (DepthM < 0.30f) { return ETAFloodClass::Minor; }
	if (DepthM < 1.00f) { return ETAFloodClass::Moderate; }
	return ETAFloodClass::Severe;
}

const TCHAR* FTAImpactAnalysis::ClassLabel(ETAFloodClass Class)
{
	switch (Class)
	{
	case ETAFloodClass::None: return TEXT("Dry");
	case ETAFloodClass::Minor: return TEXT("Minor (< 30 cm)");
	case ETAFloodClass::Moderate: return TEXT("Moderate (30 cm - 1 m)");
	case ETAFloodClass::Severe: return TEXT("Severe (> 1 m)");
	}
	return TEXT("");
}

FTAFloodImpact FTAImpactAnalysis::Analyse(const FTATwinDataset& Data, const FTAFloodModel& Model, float RoadClosureDepthM)
{
	FTAFloodImpact Out;
	Out.BuildingsTotal = Data.Buildings.Num();
	Out.RoadsTotalM = Data.TotalRoadLengthM();
	Out.FacilitiesTotal = Data.Facilities.Num();
	if (!Model.IsReady())
	{
		Out.BuildingsByClass[0] = Out.BuildingsTotal;
		return Out;
	}

	// Buildings: the deepest water at the centroid or any corner of the footprint.
	TArray<TPair<float, FString>> Worst;
	for (const FTATwinBuilding& B : Data.Buildings)
	{
		float Depth = Model.DepthAt(B.Centroid.Lat, B.Centroid.Lon);
		for (const FTAGeoPoint& P : B.Footprint)
		{
			Depth = FMath::Max(Depth, Model.DepthAt(P.Lat, P.Lon));
		}
		const ETAFloodClass Class = ClassifyDepth(Depth);
		++Out.BuildingsByClass[static_cast<int32>(Class)];
		if (Class != ETAFloodClass::None)
		{
			++Out.BuildingsAffected;
			Worst.Add(TPair<float, FString>(Depth, B.Id));
		}
		Out.MaxBuildingDepthM = FMath::Max(Out.MaxBuildingDepthM, Depth);
	}
	Worst.Sort([](const TPair<float, FString>& A, const TPair<float, FString>& B) { return A.Key > B.Key; });
	for (int32 i = 0; i < FMath::Min(10, Worst.Num()); ++i)
	{
		Out.WorstBuildingIds.Add(Worst[i].Value);
	}

	// Roads: an edge is closed when either end is under water deeper than the limit. Bridges stay open (the water goes under).
	for (const FTATwinRoad& R : Data.Roads)
	{
		if (R.bBridge)
		{
			continue;
		}
		bool bAnyClosed = false;
		for (int32 i = 1; i < R.Points.Num(); ++i)
		{
			const float A = Model.DepthAt(R.Points[i - 1].Lat, R.Points[i - 1].Lon);
			const float B = Model.DepthAt(R.Points[i].Lat, R.Points[i].Lon);
			if (A >= RoadClosureDepthM || B >= RoadClosureDepthM)
			{
				const double Length = FTATwinData::DistanceM(R.Points[i - 1], R.Points[i]);
				Out.RoadsClosedM += Length;
				Out.ClosedByClass.FindOrAdd(R.Class) += Length;
				bAnyClosed = true;
			}
		}
		Out.RoadSegmentsClosed += bAnyClosed ? 1 : 0;
	}

	// Facilities.
	for (const FTATwinFacility& F : Data.Facilities)
	{
		if (Model.DepthAt(F.Point.Lat, F.Point.Lon) >= FacilityFloodedDepthM)
		{
			Out.FloodedFacilityIds.Add(F.Id);
			Out.FloodedFacilityNames.Add(F.Name);
		}
	}
	return Out;
}
