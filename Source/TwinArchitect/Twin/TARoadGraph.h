#pragma once

#include "CoreMinimal.h"
#include "Twin/TATwinData.h"

class FTAFloodModel;

/**
 * G3 routing graph (BT-67) and rerouting (BT-79): the real road network as a directed graph. Pure: no world, no ArcGIS.
 *
 * Nodes sit where two roads share a vertex or a road ends; each road is cut into links between nodes. A link has a length and a
 * travel time (the road's own speed limit, else a speed typical for its class). One-way roads give one direction. Shortest paths
 * can be asked to avoid a set of closed links (flooded roads), which is what rerouting is.
 */
struct TWINARCHITECT_API FTARoadLink
{
	int32 FromNode = INDEX_NONE;
	int32 ToNode = INDEX_NONE;
	/** Index of the source road in the dataset. */
	int32 RoadIndex = INDEX_NONE;
	ETATwinRoadClass Class = ETATwinRoadClass::Local;
	TArray<FTAGeoPoint> Points;
	double LengthM = 0.0;
	float SpeedKph = 30.f;
	bool bOneWay = false;
	bool bBridge = false;
	bool bTunnel = false;
	FString Name;
};

struct TWINARCHITECT_API FTARoadNode
{
	FTAGeoPoint Point;
	/** Indices of links that LEAVE this node (a two-way link appears at both its ends). */
	TArray<int32> OutLinks;
};

struct TWINARCHITECT_API FTARerouteStats
{
	int32 Pairs = 0;
	/** Trips whose best route did not change. */
	int32 Unaffected = 0;
	/** Trips that still work but need a longer route. */
	int32 Rerouted = 0;
	/** Trips with no route at all while the closures last. */
	int32 Cut = 0;
	double AverageExtraSec = 0.0;
};

/** One trip that must take a longer way round while links are closed (BT-79): drawn as a detour and driven by animated cars. */
struct TWINARCHITECT_API FTADetour
{
	int32 FromNode = INDEX_NONE;
	int32 ToNode = INDEX_NONE;
	TArray<int32> NormalLinks;
	TArray<int32> DetourLinks;
	double ExtraSec = 0.0;
};

class TWINARCHITECT_API FTARoadGraph
{
public:
	static constexpr int32 MaxLinks = 400000;
	static constexpr int32 MaxExpansions = 400000;

	/** Builds the graph from the dataset's roads. False (Error says why) when there are no roads or too many links. */
	bool Build(const FTATwinDataset& Data, FString& Error);

	int32 GetNodeCount() const { return Nodes.Num(); }
	int32 GetLinkCount() const { return Links.Num(); }
	const FTARoadNode& GetNode(int32 Index) const { return Nodes[Index]; }
	const FTARoadLink& GetLink(int32 Index) const { return Links[Index]; }

	/** The node nearest to a point within MaxDistM, or INDEX_NONE. */
	int32 NearestNode(const FTAGeoPoint& Point, double MaxDistM = 300.0) const;

	/** Typical speed for a road class when the road has no speed limit (km/h). */
	static float DefaultSpeedKph(ETATwinRoadClass Class);
	/** Seconds to drive a link at its speed. */
	static double LinkSeconds(const FTARoadLink& Link);

	/**
	 * Fastest route as link indices (empty when there is none, or From == To). Closed links are never used. OutCostSec gets the
	 * travel time of the route.
	 */
	TArray<int32> ShortestPath(int32 FromNode, int32 ToNode, const TSet<int32>& ClosedLinks, double* OutCostSec = nullptr) const;

	/** The links a flood closes: any link with a vertex where the water is at least ClosureDepthM deep (bridges stay open). */
	TSet<int32> ClosedLinksForFlood(const FTAFloodModel& Model, float ClosureDepthM = 0.30f) const;

	/** Size of the largest group of nodes that can reach each other (ignoring one-way rules): how well connected the network is. */
	int32 LargestComponentSize() const;

	/**
	 * Deterministic what-if: Pairs random trips between nodes of major roads (Seed picks them); how many are unaffected,
	 * longer, or cut by the closures.
	 */
	FTARerouteStats Reroute(const TSet<int32>& ClosedLinks, int32 Pairs, int32 Seed) const;

	/**
	 * Up to MaxOut of the trips (picked like Reroute, same Seed = same trips) whose best route changes but still exists, with the
	 * normal and the detour route. Looks at up to Pairs trips.
	 */
	TArray<FTADetour> SampleDetours(const TSet<int32>& ClosedLinks, int32 Pairs, int32 Seed, int32 MaxOut) const;

private:
	TArray<FTARoadNode> Nodes;
	TArray<FTARoadLink> Links;
	/** Nodes on major roads (motorway .. secondary): the trip ends. */
	TArray<int32> MajorNodes;
};
