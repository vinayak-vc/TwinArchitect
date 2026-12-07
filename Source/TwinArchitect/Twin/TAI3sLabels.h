#pragma once

#include "CoreMinimal.h"
#include "Core/TAProjectTypes.h"

/**
 * Esri's "Open 3D Labels" scene layer (the building / place names the ArcGIS Scene Viewer floats over the 3D buildings), read directly
 * from the public service as the camera flies: nothing is downloaded up front or stored. The engine plugin cannot draw this kind of
 * layer (a point scene layer), so the app reads its small binary nodes itself:
 *  - a node page lists the tree: for each node its bounds (centre in degrees, half sizes in metres), its children and its resources;
 *  - a node's geometry is a Draco point cloud (position + feature index), its attribute f_0 the label texts.
 * This file is the pure part (no network, no world): reading those three formats and choosing which nodes the camera needs.
 */
struct TWINARCHITECT_API FTAI3sLabels
{
	static constexpr int32 NodesPerPage = 84;
	/** Layer address (public, no key). */
	static const TCHAR* GetLayerUrl() { return TEXT("https://basemaps3d.arcgis.com/arcgis/rest/services/Open3D_DarkLabels_v1/SceneServer/layers/0"); }

	struct FNode
	{
		int32 Index = -1;
		/** Bounds centre: longitude, latitude (degrees) and height (m). */
		double CentreLon = 0.0, CentreLat = 0.0, CentreAltM = 0.0;
		/** Half sizes in metres. */
		double HalfSizeM[3] = { 0.0, 0.0, 0.0 };
		TArray<int32> Children;
		bool bHasMesh = false;
		int32 GeometryResource = -1;
		int32 AttributeResource = -1;
		int32 VertexCount = 0;
		/** Depth in the tree (0 = root): shallower nodes hold the more important labels (the layer is thinned by importance). */
		int32 Level = 0;
		/** The size of a sphere around the node (metres): the longest half size. */
		double RadiusM() const { return FMath::Max3(HalfSizeM[0], HalfSizeM[1], HalfSizeM[2]); }
	};

	struct FLabel
	{
		FString Text;
		FTAGeoPoint Point; // Alt = metres above the scene surface (the layer is "relative to scene")
		int32 Level = 0;
	};

	/** Reads one node page's JSON. False (Error says why) when it is not a node page. Level is filled from the parent levels given in KnownLevels (root = 0). */
	static bool ParseNodePage(const FString& Json, TArray<FNode>& Out, FString& Error);
	/** The page that holds a node. */
	static int32 PageOf(int32 NodeIndex) { return NodeIndex < 0 ? 0 : NodeIndex / NodesPerPage; }

	/**
	 * Reads the label attribute (f_0): UInt32 count, UInt32 byte total, UInt32 byte length per label, then the UTF-8 texts (each ends with a
	 * zero byte). Refuses a buffer whose sizes do not add up. Texts are cleaned (control characters out, spaces collapsed, at most 80 characters).
	 */
	static bool ParseLabelAttribute(const TArray<uint8>& Bytes, int32 ExpectedCount, TArray<FString>& Out, FString& Error);

	/** Reads the Draco point cloud of a node: one position per label (offsets from the node centre in METRES: east, north, up; checked against real positions) and the feature index of each point. */
	static bool DecodeGeometry(const TArray<uint8>& Bytes, TArray<FVector3f>& OutOffsets, TArray<int32>& OutFeature, FString& Error);

	/** A label's place: the node centre plus the decoded offset (metres east / north / up). Rejects anything that is not a place on Earth. */
	static bool ToGeo(const FNode& Node, const FVector3f& Offset, FTAGeoPoint& Out);

	/**
	 * Whether the camera needs the node's children instead of the node itself: the camera is within Factor times the node's radius of it
	 * (so a node is refined as you fly toward it, like the layer's own level-of-detail switching).
	 */
	static bool ShouldRefine(const FNode& Node, double CamLat, double CamLon, double CamAltM, double Factor = 2.5);
	/** Flat-earth distance in metres from a point to a node's centre (3D, with the camera height). */
	static double DistanceToNodeM(const FNode& Node, double CamLat, double CamLon, double CamAltM);
	/** False for a node so far away that nothing in it can be in range of the camera. */
	static bool IsNodeRelevant(const FNode& Node, double CamLat, double CamLon, double CamAltM, double MaxRangeM);

	/** What the camera needs from the tree: the nodes whose labels to show, and what to fetch first. */
	struct FCut
	{
		TArray<int32> Selected;   // nodes to show (nearest first, at most MaxSelected)
		TArray<int32> NeedPages;  // node pages that are not loaded yet
		TArray<int32> NeedNodes;  // nodes in range whose labels are not loaded yet
	};
	/**
	 * Walks down from the root: a node out of range is skipped; a node is replaced by its children once the camera is near it AND all the
	 * children in range have their labels (until then the parent's labels stay: no gap while you fly in). Levels records each node's depth.
	 * Lookup returns a node or null (page not loaded); HasLabels says whether a node's labels are loaded.
	 */
	static FCut SelectCut(TFunctionRef<const FNode*(int32)> Lookup, TFunctionRef<bool(int32)> HasLabels, TMap<int32, int32>& Levels,
		double CamLat, double CamLon, double CamAltM, double RangeM, int32 MaxSelected);
};
