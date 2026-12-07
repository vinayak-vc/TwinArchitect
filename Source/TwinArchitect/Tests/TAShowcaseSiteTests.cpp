#include "Misc/AutomationTest.h"
#include "Demo/TADemoLand.h"
#include "Demo/TADemoPreset.h"

// Where may a showcase tower stand? The demo district (OpenStreetMap) says which points are sea, which are inside a real building and which are on a road.
// FindSites scans the district and logs the best free plots; the ShowcaseSites test checks that every site the showcase scripts use is really free land.

namespace TAShowcaseSiteTestsPrivate
{
	constexpr double M = 111320.0;
	static FVector2D ToLocal(double Lat, double Lon) { return FVector2D((Lon - FTADemoPreset::CentreLon) * M * FMath::Cos(FMath::DegreesToRadians(FTADemoPreset::CentreLat)), (Lat - FTADemoPreset::CentreLat) * M); }
	static void ToGeo(const FVector2D& P, double& Lat, double& Lon) { Lat = FTADemoPreset::CentreLat + P.Y / M; Lon = FTADemoPreset::CentreLon + P.X / (M * FMath::Cos(FMath::DegreesToRadians(FTADemoPreset::CentreLat))); }

	/** A 60 m wide tower needs: 100 m from any building, 30 m from a road edge, 90 m from the shore. */
	static constexpr double BuildingClear = 100.0, RoadClear = 30.0, CoastClear = 90.0;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAShowcaseFindSitesTest, "TwinArchitect.Showcase.FindSites", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAShowcaseFindSitesTest::RunTest(const FString& Parameters)
{
	using namespace TAShowcaseSiteTestsPrivate;
	const TSharedPtr<const FTADemoLand> Land = FTADemoLand::GetShared();
	if (!TestTrue(TEXT("the district file loads"), Land.IsValid())) { return false; }
	struct FSite { FVector2D P; double Coast; double Bld; double Road; };
	TArray<FSite> Sites;
	for (double X = -1500.0; X <= 1500.0; X += 20.0)
	{
		for (double Y = -1500.0; Y <= 1500.0; Y += 20.0)
		{
			const FVector2D P(X, Y);
			if (!Land->IsFree(P, BuildingClear, RoadClear, CoastClear)) { continue; }
			Sites.Add({ P, Land->DistanceToCoast(P), Land->DistanceToBuilding(P, 400.0), Land->DistanceToRoadEdge(P, 400.0) });
		}
	}
	// the nicest first: close to the water (waterfront look) but clear of it, and well clear of buildings
	Sites.Sort([](const FSite& A, const FSite& B) { return (FMath::Abs(A.Coast - 160.0) - A.Bld * 0.3) < (FMath::Abs(B.Coast - 160.0) - B.Bld * 0.3); });
	AddInfo(FString::Printf(TEXT("free plots found: %d"), Sites.Num()));
	for (int32 I = 0; I < FMath::Min(12, Sites.Num()); ++I)
	{
		double Lat, Lon; ToGeo(Sites[I].P, Lat, Lon);
		AddInfo(FString::Printf(TEXT("site %d: %.5f, %.5f  coast %.0f m, building %.0f m, road edge %.0f m"), I, Lat, Lon, Sites[I].Coast, Sites[I].Bld, Sites[I].Road));
	}
	const FVector2D Old = ToLocal(25.3060, 51.5216);
	AddInfo(FString::Printf(TEXT("the old site 25.3060, 51.5216: sea=%d coast %.0f m building %.0f m road %.0f m"), Land->IsSea(Old) ? 1 : 0, Land->DistanceToCoast(Old), Land->DistanceToBuilding(Old, 400.0), Land->DistanceToRoadEdge(Old, 400.0)));
	TestTrue(TEXT("there is free land in the district"), Sites.Num() > 0);
	return true;
}
