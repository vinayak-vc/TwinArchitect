#pragma once

#include "CoreMinimal.h"
#include "ArcGISMapsSDK/Actors/ArcGISMapActor.h"
#include "Core/TAProjectTypes.h"
#include "TAMapActor.generated.h"

class UArcGISMapComponent;
class UArcGISLayer;
class UArcGIS3DObjectSceneLayer;
enum class ETACityLayerKind : uint8;

/**
 * Owns the ArcGISMapComponent in L_TwinArchitect, configures Doha West Bay
 * with satellite imagery, world elevation, and 3D buildings scene layer,
 * and keeps named layer handles for toggle cards.
 */
UCLASS()
class TWINARCHITECT_API ATAMapActor : public AArcGISMapActor
{
	GENERATED_BODY()

public:
	ATAMapActor();

	/**
	 * The 3D buildings scene layer: Esri's "Open 3D Buildings" (Overture + OpenStreetMap, white boxes with height; public, no key).
	 * The old "OpenStreetMap_3D_Buildings_v1" service was retired (the server answers 404), which is why no 3D buildings showed.
	 */
	static const TCHAR* GetBuildingsServiceUrl() { return TEXT("https://basemaps3d.arcgis.com/arcgis/rest/services/Open3D_Buildings_v1/SceneServer"); }

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Geo")
	UArcGISLayer* GetNamedLayer(FName LayerName) const;

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Geo")
	void SetNamedLayerVisible(FName LayerName, bool bVisible);

	/**
	 * Hides the Esri OpenStreetMap buildings that overlap any of these footprints (WGS84 rings), so a Building the user draws
	 * (or any structure) never stands inside the city's own building. Empty shows them all again.
	 * Uses the layer's spatial feature filter (Disjoint: only features fully outside the polygons stay).
	 * False when the buildings layer does not exist yet (the map is still starting): the caller tries again.
	 */
	bool SetHiddenBuildingFootprints(const TArray<TArray<FTAGeoPoint>>& Footprints);
	int32 GetHiddenFootprintCount() const { return HiddenFootprintCount; }

	/** Console `ta.buildings` (BT-128): one block of text saying why the city's 3D buildings are or are not shown. */
	FString DescribeBuildings() const;
	/** True when the Esri OSM building layer exists and is currently visible. */
	bool AreCityBuildingsVisible() const;
	/** The `ta.buildings.hideunder` switch: 0 (default) never filters the city's buildings; 1 hides those under placed footprints. */
	static bool IsHideUnderFootprintsEnabled();

	/**
	 * Adds, replaces or removes the optional extra 3D city layer (Settings > Map). Kind None removes it. The key is used for the
	 * requests only and never logged or stored here. True when a layer is now shown.
	 */
	bool ApplyCityLayer(ETACityLayerKind Kind, const FString& Url, const FString& Key);
	bool HasCityLayer() const { return CityLayer != nullptr; }

	/** True for kinds that draw the buildings themselves (photoreal tiles, integrated mesh): the OSM extrusions would double them. */
	static bool CityLayerCoversBuildings(ETACityLayerKind Kind);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void InitializeArcGISMap();
	/** Reads the saved city layer settings and key and applies them when they changed. */
	void ApplyCityLayerFromSettings();
	void HandleSettingsChanged();
	void RefreshBuildingsVisibility();

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UArcGISLayer>> NamedLayers;

	UPROPERTY(Transient)
	TObjectPtr<UArcGIS3DObjectSceneLayer> OsmBuildingsLayer;

	UPROPERTY(Transient)
	TObjectPtr<UArcGISLayer> CityLayer;

	TWeakObjectPtr<class UTASettingsSubsystem> BoundSettings;
	FDelegateHandle SettingsChangedHandle;
	int32 HiddenFootprintCount = 0;
	/** The OSM buildings as the layer toggles want them (the city layer can still hide them when it draws buildings itself). */
	bool bBuildingsRequested = true;
	bool bCityCoversBuildings = false;
	/** What the city layer was last built from, so an unrelated settings change does not rebuild it. */
	uint8 AppliedCityKind = 0;
	FString AppliedCityUrl;
	uint32 AppliedCityKeyHash = 0;
};
