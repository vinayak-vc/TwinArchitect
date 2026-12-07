#include "Twin/TABuildingIntel.h"

namespace TAIntelPrivate
{
	static const TCHAR* const UseKeys[8] = { TEXT("residential"), TEXT("commercial"), TEXT("industrial"), TEXT("civic"), TEXT("education"), TEXT("health"), TEXT("religious"), TEXT("other") };
	static const TCHAR* const UseLabels[8] = { TEXT("Residential"), TEXT("Commercial"), TEXT("Industrial"), TEXT("Civic"), TEXT("Education"), TEXT("Health"), TEXT("Religious"), TEXT("Other / untagged") };
	static const FLinearColor UseColours[8] = {
		FLinearColor(0.95f, 0.78f, 0.30f, 1.f), FLinearColor(0.20f, 0.60f, 0.95f, 1.f), FLinearColor(0.65f, 0.45f, 0.85f, 1.f), FLinearColor(0.30f, 0.80f, 0.60f, 1.f),
		FLinearColor(0.95f, 0.55f, 0.25f, 1.f), FLinearColor(0.90f, 0.30f, 0.35f, 1.f), FLinearColor(0.60f, 0.85f, 0.35f, 1.f), FLinearColor(0.50f, 0.56f, 0.66f, 1.f) };

	/** Five-step ramp, light to dark. */
	static const FLinearColor Ramp[5] = {
		FLinearColor(0.70f, 0.88f, 0.98f, 1.f), FLinearColor(0.40f, 0.72f, 0.95f, 1.f), FLinearColor(0.20f, 0.52f, 0.90f, 1.f),
		FLinearColor(0.35f, 0.32f, 0.80f, 1.f), FLinearColor(0.55f, 0.15f, 0.65f, 1.f) };

	static double FootprintAreaM2(const FTATwinBuilding& B)
	{
		return B.FootprintAreaM2 > 0.0 ? B.FootprintAreaM2 : FTATwinData::RingAreaM2(B.Footprint);
	}
}

const FTAIntelGroupModel* FTAIntelModel::Find(ETAIntelGroup G) const
{
	return Groups.FindByPredicate([G](const FTAIntelGroupModel& M) { return M.Group == G; });
}

bool FTABuildingIntel::IsSynthetic(ETAIntelGroup G)
{
	return G == ETAIntelGroup::ApprovalStatus || G == ETAIntelGroup::MasterPlanZone || G == ETAIntelGroup::Bim;
}

int32 FTABuildingIntel::SyntheticBucket(ETAIntelGroup G, const FString& BuildingId)
{
	// FNV-1a over the id and a per-group salt: stable across runs and machines.
	uint32 H = 2166136261u ^ (static_cast<uint32>(G) * 16777619u);
	for (const TCHAR Ch : BuildingId) { H = (H ^ static_cast<uint32>(Ch)) * 16777619u; }
	H ^= H >> 15; H *= 2246822519u; H ^= H >> 13;
	const int32 Roll = static_cast<int32>(H % 100u);
	switch (G)
	{
	case ETAIntelGroup::ApprovalStatus: return Roll < 60 ? 0 : (Roll < 80 ? 1 : (Roll < 95 ? 2 : 3)); // Approved 60, Pending 20, Under review 15, Rejected 5
	case ETAIntelGroup::MasterPlanZone: return Roll / 25;                                              // four equal zones
	case ETAIntelGroup::Bim: return Roll < 41 ? 0 : 1;                                                  // 41 % have BIM
	default: return 0;
	}
}

const TCHAR* FTABuildingIntel::GroupTitle(ETAIntelGroup G)
{
	switch (G)
	{
	case ETAIntelGroup::ApprovalStatus: return TEXT("Approval status");
	case ETAIntelGroup::MasterPlanZone: return TEXT("Master plan zone");
	case ETAIntelGroup::Bim: return TEXT("BIM model");
	case ETAIntelGroup::LandUse: return TEXT("Land use");
	case ETAIntelGroup::HeightBand: return TEXT("Height band");
	case ETAIntelGroup::FloorBand: return TEXT("Floors");
	case ETAIntelGroup::FootprintBand: return TEXT("Footprint area");
	case ETAIntelGroup::HeightSource: return TEXT("Height source");
	}
	return TEXT("");
}

FString FTABuildingIntel::LandUseLabel(const FString& Use)
{
	for (int32 i = 0; i < 8; ++i)
	{
		if (Use.Equals(TAIntelPrivate::UseKeys[i], ESearchCase::IgnoreCase)) { return TAIntelPrivate::UseLabels[i]; }
	}
	return TAIntelPrivate::UseLabels[7];
}

int32 FTABuildingIntel::BucketOf(ETAIntelGroup G, const FTATwinBuilding& B)
{
	using namespace TAIntelPrivate;
	switch (G)
	{
	case ETAIntelGroup::LandUse:
		for (int32 i = 0; i < 7; ++i) { if (B.Use.Equals(UseKeys[i], ESearchCase::IgnoreCase)) { return i; } }
		return 7;
	case ETAIntelGroup::HeightBand:
		return B.HeightM < 6.f ? 0 : (B.HeightM < 12.f ? 1 : (B.HeightM < 30.f ? 2 : (B.HeightM < 60.f ? 3 : 4)));
	case ETAIntelGroup::FloorBand:
		return B.Levels <= 1 ? 0 : (B.Levels == 2 ? 1 : (B.Levels <= 5 ? 2 : (B.Levels <= 14 ? 3 : 4)));
	case ETAIntelGroup::FootprintBand:
	{
		const double A = FootprintAreaM2(B);
		return A < 100.0 ? 0 : (A < 300.0 ? 1 : (A < 1000.0 ? 2 : (A < 3000.0 ? 3 : 4)));
	}
	case ETAIntelGroup::HeightSource:
		return B.bHeightEstimated ? 1 : 0;
	case ETAIntelGroup::ApprovalStatus:
	case ETAIntelGroup::MasterPlanZone:
	case ETAIntelGroup::Bim:
		return SyntheticBucket(G, B.Id);
	}
	return 0;
}

TArray<FTAIntelBucket> FTABuildingIntel::Legend(ETAIntelGroup G)
{
	using namespace TAIntelPrivate;
	TArray<FTAIntelBucket> L;
	switch (G)
	{
	case ETAIntelGroup::LandUse:
		for (int32 i = 0; i < 8; ++i) { L.Add({ UseLabels[i], UseColours[i], 0 }); }
		break;
	case ETAIntelGroup::HeightBand:
	{
		const TCHAR* Names[5] = { TEXT("Under 6 m"), TEXT("6-12 m"), TEXT("12-30 m"), TEXT("30-60 m"), TEXT("Over 60 m") };
		for (int32 i = 0; i < 5; ++i) { L.Add({ Names[i], Ramp[i], 0 }); }
		break;
	}
	case ETAIntelGroup::FloorBand:
	{
		const TCHAR* Names[5] = { TEXT("1 floor"), TEXT("2 floors"), TEXT("3-5 floors"), TEXT("6-14 floors"), TEXT("15+ floors") };
		for (int32 i = 0; i < 5; ++i) { L.Add({ Names[i], Ramp[i], 0 }); }
		break;
	}
	case ETAIntelGroup::FootprintBand:
	{
		const TCHAR* Names[5] = { TEXT("Under 100 m2"), TEXT("100-300 m2"), TEXT("300-1,000 m2"), TEXT("1,000-3,000 m2"), TEXT("Over 3,000 m2") };
		for (int32 i = 0; i < 5; ++i) { L.Add({ Names[i], Ramp[i], 0 }); }
		break;
	}
	case ETAIntelGroup::ApprovalStatus:
		L.Add({ TEXT("Approved"), FLinearColor(0.20f, 0.70f, 0.40f, 1.f), 0 });
		L.Add({ TEXT("Pending"), FLinearColor(0.91f, 0.64f, 0.24f, 1.f), 0 });
		L.Add({ TEXT("Under review"), FLinearColor(0.20f, 0.60f, 0.95f, 1.f), 0 });
		L.Add({ TEXT("Rejected"), FLinearColor(0.78f, 0.13f, 0.23f, 1.f), 0 });
		break;
	case ETAIntelGroup::MasterPlanZone:
		L.Add({ TEXT("Zone A"), FLinearColor(0.95f, 0.78f, 0.30f, 1.f), 0 });
		L.Add({ TEXT("Zone B"), FLinearColor(0.20f, 0.60f, 0.95f, 1.f), 0 });
		L.Add({ TEXT("Zone C"), FLinearColor(0.65f, 0.45f, 0.85f, 1.f), 0 });
		L.Add({ TEXT("Zone D"), FLinearColor(0.30f, 0.80f, 0.60f, 1.f), 0 });
		break;
	case ETAIntelGroup::Bim:
		L.Add({ TEXT("Has BIM"), FLinearColor(0.20f, 0.60f, 0.95f, 1.f), 0 });
		L.Add({ TEXT("No BIM"), FLinearColor(0.50f, 0.56f, 0.66f, 1.f), 0 });
		break;
	case ETAIntelGroup::HeightSource:
		L.Add({ TEXT("Height from the data"), FLinearColor(0.20f, 0.70f, 0.40f, 1.f), 0 });
		L.Add({ TEXT("Height estimated"), FLinearColor(0.91f, 0.64f, 0.24f, 1.f), 0 });
		break;
	}
	return L;
}

FLinearColor FTABuildingIntel::ColourOf(ETAIntelGroup G, const FTATwinBuilding& B)
{
	const TArray<FTAIntelBucket> L = Legend(G);
	const int32 I = BucketOf(G, B);
	return L.IsValidIndex(I) ? L[I].Colour : FLinearColor::White;
}

FTAIntelModel FTABuildingIntel::Build(const FTATwinDataset& Data)
{
	FTAIntelModel M;
	M.BuildingCount = Data.Buildings.Num();
	M.FacilityCount = Data.Facilities.Num();
	for (int32 g = 0; g < GroupCount; ++g)
	{
		FTAIntelGroupModel GM;
		GM.Group = static_cast<ETAIntelGroup>(g);
		GM.Title = GroupTitle(GM.Group);
		GM.bSynthetic = IsSynthetic(GM.Group);
		GM.Buckets = Legend(GM.Group);
		M.Groups.Add(MoveTemp(GM));
	}
	double SumHeight = 0.0;
	int32 Measured = 0;
	for (const FTATwinBuilding& B : Data.Buildings)
	{
		for (FTAIntelGroupModel& GM : M.Groups)
		{
			++GM.Buckets[BucketOf(GM.Group, B)].Count;
			// Height band, floors and the source all rest on the estimate when the height was not in the data.
			if (B.bHeightEstimated && (GM.Group == ETAIntelGroup::HeightBand || GM.Group == ETAIntelGroup::FloorBand || GM.Group == ETAIntelGroup::HeightSource))
			{
				++GM.EstimatedCount;
			}
		}
		SumHeight += B.HeightM;
		if (!B.bHeightEstimated) { ++Measured; }
		if (!B.Name.IsEmpty()) { ++M.NamedCount; }
	}
	if (M.BuildingCount > 0)
	{
		M.AverageHeightM = static_cast<float>(SumHeight / M.BuildingCount);
		if (const FTAIntelGroupModel* Bim = M.Find(ETAIntelGroup::Bim)) { M.BimShare = static_cast<float>(Bim->Buckets[0].Count) / M.BuildingCount; }
		M.MeasuredHeightShare = static_cast<float>(Measured) / M.BuildingCount;
	}
	for (const FTATwinFacility& F : Data.Facilities)
	{
		M.Facilities.Add({ F.Id, F.Name, FTATwinData::FacilityKindLabel(F.Kind), F.Point });
	}
	M.Facilities.Sort([](const FTAIntelFacilityRow& A, const FTAIntelFacilityRow& B) { return A.TypeLabel != B.TypeLabel ? A.TypeLabel < B.TypeLabel : A.Name < B.Name; });
	return M;
}

TArray<int32> FTABuildingIntel::MatchingIndices(const FTATwinDataset& Data, const TArray<FTAIntelSelection>& Selections)
{
	TArray<int32> Out;
	if (Selections.Num() == 0)
	{
		return Out;
	}
	for (int32 i = 0; i < Data.Buildings.Num(); ++i)
	{
		for (const FTAIntelSelection& S : Selections)
		{
			if (BucketOf(S.Group, Data.Buildings[i]) == S.Bucket) { Out.Add(i); break; }
		}
	}
	return Out;
}

TArray<FTAIntelInfoLine> FTABuildingIntel::InfoFor(const FTATwinBuilding& B)
{
	TArray<FTAIntelInfoLine> L;
	const FString Est = B.bHeightEstimated ? TEXT("EST") : FString();
	L.Add({ TEXT("ID"), B.Id, FString() });
	L.Add({ TEXT("Name"), B.Name.IsEmpty() ? FString(TEXT("(no name in the data)")) : B.Name, FString() });
	L.Add({ TEXT("Land use"), LandUseLabel(B.Use), FString() });
	L.Add({ TEXT("Height"), FString::Printf(TEXT("%s%.0f m"), B.bHeightEstimated ? TEXT("≈") : TEXT(""), B.HeightM), Est });
	L.Add({ TEXT("Floors"), FString::Printf(TEXT("%d"), B.Levels), Est });
	L.Add({ TEXT("Footprint"), FString::Printf(TEXT("%.0f m2"), TAIntelPrivate::FootprintAreaM2(B)), FString() });
	// Synthetic demo values: flagged SYN so nobody takes them for real.
	for (const ETAIntelGroup G : { ETAIntelGroup::ApprovalStatus, ETAIntelGroup::MasterPlanZone, ETAIntelGroup::Bim })
	{
		const TArray<FTAIntelBucket> Leg = Legend(G);
		L.Add({ GroupTitle(G), Leg[BucketOf(G, B)].Label, TEXT("SYN") });
	}
	return L;
}
