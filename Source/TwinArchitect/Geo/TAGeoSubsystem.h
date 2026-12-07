#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Core/TAProjectTypes.h"
#include "Geo/TAGeoJsonLoader.h"
#include "Geo/TARoadsImport.h"
#include "TAGeoSubsystem.generated.h"

class ATAMapActor;
class UArcGISMapComponent;
class UTAProjectSubsystem;

UENUM(BlueprintType)
enum class ETALayer : uint8
{
	Satellite,
	Buildings3D,
	Landmarks,
	RoadNetwork,
	TrafficSignals,
	StreetLights,
	PowerGrid,
	MyComponents,
	/** BT-47: the user's uploaded road lines (own toggle row under Road network). */
	UploadedRoads
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FTAOnLayersChanged, ETALayer, bool);

/**
 * World subsystem wrapping ATAMapActor / UArcGISMapComponent for geo<->world
 * conversions, terrain picking, origin re-centring, and layer visibility.
 */
UCLASS()
class TWINARCHITECT_API UTAGeoSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Geo")
	FVector GeoToWorld(const FTAGeoPoint& GeoPoint) const;

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Geo")
	static bool IsValidLatLon(double Lat, double Lon)
	{
		// IsFinite first: the build uses fast-math, where a NaN can slip through the range comparisons.
		return FMath::IsFinite(Lat) && FMath::IsFinite(Lon) && FMath::Abs(Lat) <= 90.0 && FMath::Abs(Lon) <= 180.0;
	}

	FTAGeoPoint WorldToGeo(const FVector& WorldPos) const;

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Geo")
	bool PickGeo(const FVector2D& ScreenPos, FTAGeoPoint& OutGeo, FHitResult& OutHit) const;

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Geo")
	static TArray<FLinearColor> GetRoadColorSwatches();

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Geo")
	void SetRoadColor(const FLinearColor& Color);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Geo")
	FLinearColor GetRoadColor() const { return CurrentRoadColor; }

private:
	FLinearColor CurrentRoadColor = FLinearColor(0.96f, 0.62f, 0.04f, 1.f);

public:

	/**
	 * Ground height (WGS84 metres) at a point: ArcGIS elevation (known anywhere) combined with the terrain collision (exact near
	 * the camera). 0 when neither is available.
	 */
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Geo")
	double GetTerrainHeight(double Lat, double Lon) const;

	/** Only the terrain collision under a point (false where there is none, e.g. away from the camera). */
	bool TraceTerrainAlt(double Lat, double Lon, double& OutAltM) const;

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Geo")
	void SetOrigin(const FTAGeoPoint& NewOrigin);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Geo")
	void SetLayerVisible(ETALayer Layer, bool bVisible);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Geo")
	bool IsLayerVisible(ETALayer Layer) const;

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Geo")
	void SetSurroundingsHidden(bool bHidden);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Geo")
	bool AreSurroundingsHidden() const { return bSurroundingsHidden; }

	/** True once the ArcGIS map has a spatial reference, i.e. GeoToWorld/WorldToGeo give real values. */
	bool IsMapReady() const;
	/** Turns the map tiles' mesh colliders on / off; returns the state it had. Off, no collision is cooked for streamed tiles (a big cost while flying), but nothing can be picked by a trace. */
	bool SetMeshColliders(bool bOn);
	/** What the map layer of a (complex) trace hit is: 1 = the 3D buildings layer, 2 = another layer (terrain, imagery), 0 = unknown. The answer is kept per tile (asking the SDK waits for a frame). */
	int32 ClassifyHit(const FHitResult& Hit);

	/** The ArcGIS view's elevation provider (null until the map has a view). Used by UTAElevationService. */
	class UArcGISElevationProvider* GetElevationProvider() const;

	/**
	 * The footprints of the user's Building components. The city's own (Esri OpenStreetMap) buildings under them are hidden, so
	 * the two never overlap. Cheap to call often: identical input does nothing, and a change is applied after a short pause
	 * (a move drag changes the footprint every frame). Retried until the map exists.
	 */
	void SetHiddenBuildingFootprints(const TArray<TArray<FTAGeoPoint>>& Footprints);
	/**
	 * Same, for one named source: the Building components ("Components", what SetHiddenBuildingFootprints writes) and the AI
	 * tower ("Tower") each own their rings, and the city hides the union. An empty list removes the source.
	 */
	void SetFootprintSource(FName Source, const TArray<TArray<FTAGeoPoint>>& Footprints);
	/** Every source's rings together (what the map is asked to hide). */
	const TArray<TArray<FTAGeoPoint>>& GetRequestedFootprints() const { return RequestedFootprints; }
	/** Tests: a stand-in for the ArcGIS map's lat/lon -> engine mapping (GeoToWorld uses it when set). Pass nullptr to restore. */
	void SetGeoToWorldOverrideForTest(TFunction<FVector(const FTAGeoPoint&)> InOverride) { GeoToWorldOverride = MoveTemp(InOverride); }
	/** Only the rings one source asked for. */
	TArray<TArray<FTAGeoPoint>> GetSourceFootprints(FName Source) const;
	static FName ComponentsFootprintSource() { return FName(TEXT("Components")); }
	static FName TowerFootprintSource() { return FName(TEXT("Tower")); }
	/** Applies the pending footprints to the map now (tests; the timer calls it in the game). */
	void FlushHiddenFootprints();

	FTAOnLayersChanged OnLayersChanged;

	/** BT-48: read / write one layer flag of the saved project layer state (Landmarks is not saved: always true). */
	static bool GetLayerFromState(const FTALayerState& State, ETALayer Layer);
	static void SetLayerInState(FTALayerState& State, ETALayer Layer, bool bVisible);

	/** BT-48: applies saved layer state (New / Load) to the map and road colour without writing the project back. */
	void ApplyLayerState(const FTALayerState& State);

	/** BT-12: stores a loaded GeoJSON layer (LoadLayerAsync callback) and (re)builds the city-layer meshes. */
	void HandleLayerLoaded(ETALayer Layer, bool bSuccess, const TArray<struct FTAGeoJsonFeature>& Features, const FString& Error);
	int32 GetLayerFeatureCount(ETALayer Layer) const;
	/** Builds the meshes once the map has a spatial reference (retries every second until then). True when built. */
	bool TryBuildCityLayers();
	class ATACityLayersActor* GetCityLayersActor() const { return CityLayers.Get(); }
	/** "roads.geojson" etc. for the four city layers; empty for other layers. */
	static FString GetLayerFileName(ETALayer Layer);
	virtual void Deinitialize() override;

	/**
	 * BT-47: imports a roads GeoJSON the user picked. Parses off the game thread, then copies the file into the project
	 * (Saved/Projects/<id>/roads.geojson), stores the relative path, draws the layer and shows one toast with the outcome.
	 * A refused or malformed file shows an error toast and changes nothing.
	 */
	void ImportUploadedRoads(const FString& SourcePath);
	/** Loads / clears the uploaded roads to match the open project's UploadedRoadsPath. Cheap when nothing changed. */
	void SyncUploadedRoads();
	/** True once the open project has an uploaded roads file and its lines are loaded for drawing. */
	bool HasUploadedRoadsLoaded() const { return GetLayerFeatureCount(ETALayer::UploadedRoads) > 0; }

private:
	TFunction<FVector(const FTAGeoPoint&)> GeoToWorldOverride;
	TMap<FName, TArray<TArray<FTAGeoPoint>>> FootprintSources;
	TArray<TArray<FTAGeoPoint>> RequestedFootprints;
	uint32 RequestedFootprintsHash = 0;
	FTimerHandle FootprintTimer;

	void FinishUploadedRoadsImport(const FString& SourcePath, FTARoadsImportResult&& Result);
	void ClearUploadedRoads();
	UTAProjectSubsystem* GetProjectSub() const;
	void ShowToast(const FString& Message, uint8 Kind) const;
	void HandleProjectChanged(ETAChangeKind Kind);
	ATAMapActor* FindMapActor() const;
	UArcGISMapComponent* GetMapComponent() const;
	TMap<TWeakObjectPtr<UPrimitiveComponent>, int32> HitClassCache;
	void OnDebugPickKeyPressed();

	TMap<ETALayer, bool> LayerVisibility;
	TMap<ETALayer, TArray<struct FTAGeoJsonFeature>> LayerFeatures;
	TWeakObjectPtr<class ATACityLayersActor> CityLayers;
	FTimerHandle CityLayersRetry;
	/** BT-47: the relative path whose lines are loaded (or being loaded); a stale async result is dropped by Generation. */
	FString LoadedUploadedRoadsPath;
	uint32 UploadedRoadsGeneration = 0;
	bool bSurroundingsHidden = false;
	bool bSavedBuildings3D = true;
	bool bSavedLandmarks = true;
};
