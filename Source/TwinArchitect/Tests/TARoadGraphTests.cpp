#include "Misc/AutomationTest.h"
#include "HAL/PlatformTime.h"
#include "Twin/TAFloodModel.h"
#include "Twin/TARoadGraph.h"
#include "Twin/TATwinData.h"

// G3 routing graph (BT-67) and rerouting (BT-79): graph build, shortest paths with closures, one-way roads, the real West Bay network.

namespace TARoadGraphTestsPrivate
{
	static const FTAGeoPoint Origin{ 25.30, 51.50, 0.0 };

	static FTAGeoPoint Pt(double EastM, double NorthM)
	{
		const double Cos = FMath::Cos(FMath::DegreesToRadians(Origin.Lat));
		return FTAGeoPoint{ Origin.Lat + NorthM / 111320.0, Origin.Lon + EastM / (111320.0 * Cos), 0.0 };
	}

	/** A 4 x 4 lattice of primary roads, 100 m apart: 8 roads of 4 points each. */
	static FTATwinDataset MakeGrid()
	{
		FTATwinDataset Set;
		for (int32 i = 0; i < 4; ++i)
		{
			FTATwinRoad H;
			H.Id = FString::Printf(TEXT("h%d"), i);
			H.Class = ETATwinRoadClass::Primary;
			FTATwinRoad V = H;
			V.Id = FString::Printf(TEXT("v%d"), i);
			for (int32 k = 0; k < 4; ++k)
			{
				H.Points.Add(Pt(k * 100.0, i * 100.0));
				V.Points.Add(Pt(i * 100.0, k * 100.0));
			}
			Set.Roads.Add(H);
			Set.Roads.Add(V);
		}
		return Set;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTARoadGraphTest, "TwinArchitect.Twin.RoadGraph",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTARoadGraphTest::RunTest(const FString& Parameters)
{
	using namespace TARoadGraphTestsPrivate;
	FString Error;
	const TSet<int32> None;

	FTARoadGraph Empty;
	TestFalse(TEXT("no roads, no graph"), Empty.Build(FTATwinDataset(), Error));

	FTARoadGraph G;
	if (!TestTrue(TEXT("the lattice builds"), G.Build(MakeGrid(), Error))) { AddError(Error); return false; }
	TestEqual(TEXT("16 junctions"), G.GetNodeCount(), 16);
	TestEqual(TEXT("24 links (8 roads x 3)"), G.GetLinkCount(), 24);
	TestEqual(TEXT("all one network"), G.LargestComponentSize(), 16);
	TestTrue(TEXT("a link is ~100 m at the primary-road speed"), FMath::Abs(G.GetLink(0).LengthM - 100.0) < 1.5 && G.GetLink(0).SpeedKph == 60.f);

	const int32 Corner = G.NearestNode(Pt(0, 0), 30.0);
	const int32 Opposite = G.NearestNode(Pt(300, 300), 30.0);
	TestTrue(TEXT("nearest node found"), Corner != INDEX_NONE && Opposite != INDEX_NONE && Corner != Opposite);
	TestEqual(TEXT("nothing near a far point"), G.NearestNode(Pt(5000, 5000), 100.0), static_cast<int32>(INDEX_NONE));

	double Cost = 0.0;
	const TArray<int32> Path = G.ShortestPath(Corner, Opposite, None, &Cost);
	TestEqual(TEXT("corner to corner is 6 links"), Path.Num(), 6);
	TestTrue(*FString::Printf(TEXT("600 m at 60 km/h = 36 s (was %.1f)"), Cost), FMath::Abs(Cost - 36.0) < 1.0);
	TestEqual(TEXT("same node = no path"), G.ShortestPath(Corner, Corner, None).Num(), 0);
	TestEqual(TEXT("invalid node = no path"), G.ShortestPath(Corner, 999, None).Num(), 0);

	// Close the middle link of a straight route: the detour is longer and never uses the closed link.
	const int32 West = G.NearestNode(Pt(0, 100), 30.0);
	const int32 East = G.NearestNode(Pt(300, 100), 30.0);
	double Direct = 0.0;
	const TArray<int32> Straight = G.ShortestPath(West, East, None, &Direct);
	if (!TestEqual(TEXT("straight is 3 links"), Straight.Num(), 3)) { return false; }
	const int32 MiddleLink = Straight[1];
	TSet<int32> Closed;
	Closed.Add(MiddleLink);
	double Detour = 0.0;
	const TArray<int32> Around = G.ShortestPath(West, East, Closed, &Detour);
	TestTrue(TEXT("there is a way round"), Around.Num() > 0);
	TestFalse(TEXT("it avoids the closed link"), Around.Contains(MiddleLink));
	TestTrue(*FString::Printf(TEXT("and takes longer (%.1f s vs %.1f s)"), Detour, Direct), Detour > Direct + 1.0);

	// Cut a junction off completely.
	TSet<int32> CutOff;
	for (const int32 L : G.GetNode(Corner).OutLinks) { CutOff.Add(L); }
	TestEqual(TEXT("a junction with every link closed is unreachable"), G.ShortestPath(Corner, Opposite, CutOff).Num(), 0);

	// Rerouting statistics: nothing closed = nothing changes; the closed junction cuts trips.
	const FTARerouteStats Calm = G.Reroute(None, 50, 7);
	TestTrue(TEXT("trips were sampled"), Calm.Pairs > 20);
	TestEqual(TEXT("with no closures nothing is rerouted or cut"), Calm.Rerouted + Calm.Cut, 0);
	const FTARerouteStats Hit = G.Reroute(CutOff, 50, 7);
	TestEqual(TEXT("the books balance"), Hit.Pairs, Hit.Unaffected + Hit.Rerouted + Hit.Cut);
	TestTrue(TEXT("closing a corner cuts the trips that start or end there"), Hit.Cut > 0);
	TestEqual(TEXT("the same seed samples the same trips"), G.Reroute(CutOff, 50, 7).Cut, Hit.Cut);

	// One-way: A -> B only.
	FTATwinDataset OneWay;
	FTATwinRoad R;
	R.Id = TEXT("ow");
	R.Class = ETATwinRoadClass::Secondary;
	R.bOneWay = true;
	R.Points = { Pt(0, 0), Pt(200, 0) };
	OneWay.Roads.Add(R);
	FTARoadGraph O;
	TestTrue(TEXT("a one-way road builds"), O.Build(OneWay, Error));
	const int32 A = O.NearestNode(Pt(0, 0), 20.0);
	const int32 B = O.NearestNode(Pt(200, 0), 20.0);
	TestEqual(TEXT("A to B works"), O.ShortestPath(A, B, None).Num(), 1);
	TestEqual(TEXT("B to A is against the one-way"), O.ShortestPath(B, A, None).Num(), 0);

	// Speeds and times.
	TestTrue(TEXT("motorways are faster than local streets"), FTARoadGraph::DefaultSpeedKph(ETATwinRoadClass::Motorway) > FTARoadGraph::DefaultSpeedKph(ETATwinRoadClass::Local));
	FTARoadLink Link;
	Link.LengthM = 360.0;
	Link.SpeedKph = 36.f;
	TestTrue(TEXT("360 m at 36 km/h = 36 s"), FMath::IsNearlyEqual(FTARoadGraph::LinkSeconds(Link), 36.0, 1e-6));

	// A flood closes the links it covers.
	FTAFloodModel M;
	TArray<float> Ground;
	Ground.Init(5.f, 40 * 40);
	TestTrue(TEXT("flood grid"), M.Init(40, 40, 10.f, Origin, Ground, Error));
	for (int32 Y = 0; Y < 40; ++Y) { for (int32 X = 0; X < 40; ++X) { M.AddWater(X, Y, X < 15 ? 0.6f : 0.f); } }
	const TSet<int32> Flooded = G.ClosedLinksForFlood(M);
	TestTrue(TEXT("the links in the flooded west are closed, the east ones are not"), Flooded.Num() > 0 && Flooded.Num() < G.GetLinkCount());
	TestEqual(TEXT("no flood, no closures"), G.ClosedLinksForFlood(FTAFloodModel()).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTARoadGraphRealTest, "TwinArchitect.Twin.RoadGraphOnRealWestBay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTARoadGraphRealTest::RunTest(const FString& Parameters)
{
	FTATwinDataset Set;
	FString Error;
	if (!TestTrue(TEXT("the real data loads"), FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), Set, Error))) { AddError(Error); return false; }

	FTARoadGraph G;
	const double Start = FPlatformTime::Seconds();
	if (!TestTrue(TEXT("the real network builds"), G.Build(Set, Error))) { AddError(Error); return false; }
	const double Seconds = FPlatformTime::Seconds() - Start;
	TestTrue(*FString::Printf(TEXT("thousands of links (%d) and junctions (%d)"), G.GetLinkCount(), G.GetNodeCount()), G.GetLinkCount() > 5000 && G.GetNodeCount() > 3000);
	TestTrue(*FString::Printf(TEXT("builds in under 5 s (took %.2f s)"), Seconds), Seconds < 5.0);
	const int32 Largest = G.LargestComponentSize();
	TestTrue(*FString::Printf(TEXT("most junctions are in one connected network (%d of %d)"), Largest, G.GetNodeCount()), Largest * 2 > G.GetNodeCount());

	const TSet<int32> None;
	const double QueryStart = FPlatformTime::Seconds();
	const FTARerouteStats Calm = G.Reroute(None, 100, 11);
	const double QuerySeconds = FPlatformTime::Seconds() - QueryStart;
	TestTrue(*FString::Printf(TEXT("100 trips are routed in under 10 s (took %.2f s, %d trips)"), QuerySeconds, Calm.Pairs), Calm.Pairs > 30 && QuerySeconds < 10.0);
	TestEqual(TEXT("with no closures nothing changes"), Calm.Rerouted + Calm.Cut, 0);

	// Close every link within 700 m of the project location: trips that need those links reroute or are cut.
	TSet<int32> Closed;
	const FTAGeoPoint Centre{ 25.3060, 51.5216, 0.0 };
	for (int32 i = 0; i < G.GetLinkCount(); ++i)
	{
		for (const FTAGeoPoint& P : G.GetLink(i).Points)
		{
			if (FTATwinData::DistanceM(P, Centre) < 700.0) { Closed.Add(i); break; }
		}
	}
	const FTARerouteStats Hit = G.Reroute(Closed, 100, 11);
	TestEqual(TEXT("the books balance"), Hit.Pairs, Hit.Unaffected + Hit.Rerouted + Hit.Cut);
	TestTrue(TEXT("closing the centre never makes trips shorter"), Hit.AverageExtraSec >= 0.0);
	AddInfo(FString::Printf(TEXT("West Bay roads: %d links, %d junctions; closing %d links near the centre: %d trips unaffected, %d rerouted (+%.0f s on average), %d cut"),
		G.GetLinkCount(), G.GetNodeCount(), Closed.Num(), Hit.Unaffected, Hit.Rerouted, Hit.AverageExtraSec, Hit.Cut));
	return true;
}
