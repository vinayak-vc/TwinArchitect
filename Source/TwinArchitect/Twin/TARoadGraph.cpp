#include "Twin/TARoadGraph.h"
#include "Math/RandomStream.h"
#include "Twin/TAFloodModel.h"

namespace
{
	/** A vertex position rounded to ~1 m: two roads that share a vertex (or nearly) share a key. */
	FIntPoint Key(const FTAGeoPoint& P)
	{
		return FIntPoint(FMath::RoundToInt(P.Lon * 1.0e5), FMath::RoundToInt(P.Lat * 1.0e5));
	}

	bool IsMajorClass(ETATwinRoadClass C)
	{
		return C == ETATwinRoadClass::Motorway || C == ETATwinRoadClass::Trunk || C == ETATwinRoadClass::Primary || C == ETATwinRoadClass::Secondary;
	}
}

float FTARoadGraph::DefaultSpeedKph(ETATwinRoadClass Class)
{
	switch (Class)
	{
	case ETATwinRoadClass::Motorway: return 100.f;
	case ETATwinRoadClass::Trunk: return 80.f;
	case ETATwinRoadClass::Primary: return 60.f;
	case ETATwinRoadClass::Secondary: return 50.f;
	case ETATwinRoadClass::Tertiary: return 40.f;
	case ETATwinRoadClass::Local: return 30.f;
	case ETATwinRoadClass::Service: return 20.f;
	}
	return 30.f;
}

double FTARoadGraph::LinkSeconds(const FTARoadLink& Link)
{
	const double MetresPerSec = FMath::Max(5.0, Link.SpeedKph) / 3.6;
	return Link.LengthM / MetresPerSec;
}

bool FTARoadGraph::Build(const FTATwinDataset& Data, FString& Error)
{
	Nodes.Reset();
	Links.Reset();
	MajorNodes.Reset();
	if (Data.Roads.Num() == 0)
	{
		Error = TEXT("There are no roads to build a graph from");
		return false;
	}

	// 1. Which vertices are nodes: shared by two or more roads, or a road's end.
	TMap<FIntPoint, int32> UseCount;
	for (const FTATwinRoad& R : Data.Roads)
	{
		for (int32 i = 0; i < R.Points.Num(); ++i)
		{
			const FIntPoint K = Key(R.Points[i]);
			int32& Count = UseCount.FindOrAdd(K);
			Count += (i == 0 || i == R.Points.Num() - 1) ? 2 : 1; // an end counts as a junction
		}
	}
	TMap<FIntPoint, int32> NodeOfKey;
	auto NodeFor = [&](const FTAGeoPoint& P) -> int32
	{
		const FIntPoint K = Key(P);
		if (const int32* Found = NodeOfKey.Find(K))
		{
			return *Found;
		}
		FTARoadNode Node;
		Node.Point = P;
		const int32 Index = Nodes.Add(MoveTemp(Node));
		NodeOfKey.Add(K, Index);
		return Index;
	};

	// 2. Cut every road into links between nodes.
	for (int32 RoadIndex = 0; RoadIndex < Data.Roads.Num(); ++RoadIndex)
	{
		const FTATwinRoad& R = Data.Roads[RoadIndex];
		int32 Start = 0;
		for (int32 i = 1; i < R.Points.Num(); ++i)
		{
			const bool bCut = i == R.Points.Num() - 1 || UseCount.FindRef(Key(R.Points[i])) >= 2;
			if (!bCut)
			{
				continue;
			}
			if (Links.Num() >= MaxLinks)
			{
				Error = FString::Printf(TEXT("Too many links (the limit is %d)"), MaxLinks);
				return false;
			}
			FTARoadLink L;
			for (int32 k = Start; k <= i; ++k)
			{
				L.Points.Add(R.Points[k]);
			}
			L.FromNode = NodeFor(L.Points[0]);
			L.ToNode = NodeFor(L.Points.Last());
			Start = i;
			if (L.FromNode == L.ToNode && L.Points.Num() < 3)
			{
				continue; // a zero-length loop
			}
			L.RoadIndex = RoadIndex;
			L.Class = R.Class;
			L.LengthM = FTATwinData::PolylineLengthM(L.Points);
			L.SpeedKph = R.MaxSpeedKph > 0.f ? R.MaxSpeedKph : DefaultSpeedKph(R.Class);
			L.bOneWay = R.bOneWay;
			L.bBridge = R.bBridge;
			L.bTunnel = R.bTunnel;
			L.Name = R.Name;
			if (L.LengthM <= 0.0)
			{
				continue;
			}
			const int32 LinkIndex = Links.Add(MoveTemp(L));
			Nodes[Links[LinkIndex].FromNode].OutLinks.Add(LinkIndex);
			if (!Links[LinkIndex].bOneWay)
			{
				Nodes[Links[LinkIndex].ToNode].OutLinks.Add(LinkIndex);
			}
			if (IsMajorClass(R.Class))
			{
				MajorNodes.AddUnique(Links[LinkIndex].FromNode);
				MajorNodes.AddUnique(Links[LinkIndex].ToNode);
			}
		}
	}
	if (Links.Num() == 0)
	{
		Error = TEXT("The roads gave no usable links");
		return false;
	}
	return true;
}

int32 FTARoadGraph::NearestNode(const FTAGeoPoint& Point, double MaxDistM) const
{
	int32 Best = INDEX_NONE;
	double BestDist = MaxDistM;
	for (int32 i = 0; i < Nodes.Num(); ++i)
	{
		const double D = FTATwinData::DistanceM(Nodes[i].Point, Point);
		if (D <= BestDist)
		{
			BestDist = D;
			Best = i;
		}
	}
	return Best;
}

TArray<int32> FTARoadGraph::ShortestPath(int32 FromNode, int32 ToNode, const TSet<int32>& ClosedLinks, double* OutCostSec) const
{
	TArray<int32> Path;
	if (OutCostSec) { *OutCostSec = 0.0; }
	if (!Nodes.IsValidIndex(FromNode) || !Nodes.IsValidIndex(ToNode) || FromNode == ToNode)
	{
		return Path;
	}
	// A* on travel time; the heuristic is the straight-line time at the fastest speed (never over-estimates).
	constexpr double MaxSpeedMps = 100.0 / 3.6;
	struct FEntry { double F; int32 Node; };
	TArray<FEntry> Heap;
	TArray<double> Cost;
	TArray<int32> CameBy;
	Cost.Init(TNumericLimits<double>::Max(), Nodes.Num());
	CameBy.Init(INDEX_NONE, Nodes.Num());
	auto Less = [](const FEntry& A, const FEntry& B) { return A.F < B.F; };
	Cost[FromNode] = 0.0;
	Heap.HeapPush(FEntry{ FTATwinData::DistanceM(Nodes[FromNode].Point, Nodes[ToNode].Point) / MaxSpeedMps, FromNode }, Less);
	int32 Expansions = 0;
	while (Heap.Num() > 0 && Expansions < MaxExpansions)
	{
		FEntry Current;
		Heap.HeapPop(Current, Less);
		if (Current.Node == ToNode)
		{
			break;
		}
		++Expansions;
		const double Here = Cost[Current.Node];
		if (Current.F > Here + FTATwinData::DistanceM(Nodes[Current.Node].Point, Nodes[ToNode].Point) / MaxSpeedMps + 1e-6)
		{
			continue; // a stale entry
		}
		for (const int32 LinkIndex : Nodes[Current.Node].OutLinks)
		{
			if (ClosedLinks.Contains(LinkIndex))
			{
				continue;
			}
			const FTARoadLink& L = Links[LinkIndex];
			const int32 Other = L.FromNode == Current.Node ? L.ToNode : L.FromNode;
			const double NewCost = Here + LinkSeconds(L);
			if (NewCost < Cost[Other])
			{
				Cost[Other] = NewCost;
				CameBy[Other] = LinkIndex;
				Heap.HeapPush(FEntry{ NewCost + FTATwinData::DistanceM(Nodes[Other].Point, Nodes[ToNode].Point) / MaxSpeedMps, Other }, Less);
			}
		}
	}
	if (CameBy[ToNode] == INDEX_NONE)
	{
		return Path; // no route
	}
	for (int32 Node = ToNode; Node != FromNode;)
	{
		const int32 LinkIndex = CameBy[Node];
		Path.Add(LinkIndex);
		const FTARoadLink& L = Links[LinkIndex];
		Node = L.ToNode == Node ? L.FromNode : L.ToNode;
	}
	Algo::Reverse(Path);
	if (OutCostSec) { *OutCostSec = Cost[ToNode]; }
	return Path;
}

TSet<int32> FTARoadGraph::ClosedLinksForFlood(const FTAFloodModel& Model, float ClosureDepthM) const
{
	TSet<int32> Closed;
	if (!Model.IsReady())
	{
		return Closed;
	}
	for (int32 i = 0; i < Links.Num(); ++i)
	{
		const FTARoadLink& L = Links[i];
		if (L.bBridge)
		{
			continue;
		}
		for (const FTAGeoPoint& P : L.Points)
		{
			if (Model.DepthAt(P.Lat, P.Lon) >= ClosureDepthM)
			{
				Closed.Add(i);
				break;
			}
		}
	}
	return Closed;
}

int32 FTARoadGraph::LargestComponentSize() const
{
	TArray<int32> Component;
	Component.Init(INDEX_NONE, Nodes.Num());
	int32 Largest = 0;
	for (int32 Start = 0; Start < Nodes.Num(); ++Start)
	{
		if (Component[Start] != INDEX_NONE)
		{
			continue;
		}
		int32 Size = 0;
		TArray<int32> Stack;
		Stack.Add(Start);
		Component[Start] = Start;
		while (Stack.Num() > 0)
		{
			const int32 N = Stack.Pop(EAllowShrinking::No);
			++Size;
			for (const int32 LinkIndex : Nodes[N].OutLinks)
			{
				const FTARoadLink& L = Links[LinkIndex];
				for (const int32 Other : { L.FromNode, L.ToNode })
				{
					if (Component[Other] == INDEX_NONE)
					{
						Component[Other] = Start;
						Stack.Add(Other);
					}
				}
			}
		}
		Largest = FMath::Max(Largest, Size);
	}
	return Largest;
}

FTARerouteStats FTARoadGraph::Reroute(const TSet<int32>& ClosedLinks, int32 Pairs, int32 Seed) const
{
	FTARerouteStats Out;
	if (MajorNodes.Num() < 2 || Pairs <= 0)
	{
		return Out;
	}
	FRandomStream Rand(Seed);
	const TSet<int32> None;
	double Extra = 0.0;
	for (int32 i = 0; i < FMath::Min(Pairs, 2000); ++i)
	{
		const int32 A = MajorNodes[Rand.RandRange(0, MajorNodes.Num() - 1)];
		const int32 B = MajorNodes[Rand.RandRange(0, MajorNodes.Num() - 1)];
		if (A == B)
		{
			continue;
		}
		double Base = 0.0, With = 0.0;
		const TArray<int32> BasePath = ShortestPath(A, B, None, &Base);
		if (BasePath.Num() == 0)
		{
			continue; // not a trip at all (the network never connected these)
		}
		++Out.Pairs;
		const TArray<int32> ClosedPath = ShortestPath(A, B, ClosedLinks, &With);
		if (ClosedPath.Num() == 0)
		{
			++Out.Cut;
		}
		else if (With > Base + 1.0)
		{
			++Out.Rerouted;
			Extra += With - Base;
		}
		else
		{
			++Out.Unaffected;
		}
	}
	Out.AverageExtraSec = Out.Rerouted > 0 ? Extra / Out.Rerouted : 0.0;
	return Out;
}

TArray<FTADetour> FTARoadGraph::SampleDetours(const TSet<int32>& ClosedLinks, int32 Pairs, int32 Seed, int32 MaxOut) const
{
	TArray<FTADetour> Out;
	if (MajorNodes.Num() < 2 || Pairs <= 0 || MaxOut <= 0 || ClosedLinks.Num() == 0)
	{
		return Out;
	}
	FRandomStream Rand(Seed);
	const TSet<int32> None;
	for (int32 i = 0; i < FMath::Min(Pairs, 2000) && Out.Num() < MaxOut; ++i)
	{
		const int32 A = MajorNodes[Rand.RandRange(0, MajorNodes.Num() - 1)];
		const int32 B = MajorNodes[Rand.RandRange(0, MajorNodes.Num() - 1)];
		if (A == B)
		{
			continue;
		}
		double Base = 0.0, With = 0.0;
		const TArray<int32> BasePath = ShortestPath(A, B, None, &Base);
		if (BasePath.Num() == 0)
		{
			continue;
		}
		const TArray<int32> ClosedPath = ShortestPath(A, B, ClosedLinks, &With);
		if (ClosedPath.Num() > 0 && With > Base + 1.0)
		{
			FTADetour D;
			D.FromNode = A;
			D.ToNode = B;
			D.NormalLinks = BasePath;
			D.DetourLinks = ClosedPath;
			D.ExtraSec = With - Base;
			Out.Add(MoveTemp(D));
		}
	}
	return Out;
}
