#include "Geo/TAMapActor.h"
#include "Core/TALog.h"
#include "EngineUtils.h"
#include "Geo/TAGeoSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Core/TAProjectSubsystem.h"
#include "Core/TASecretStore.h"
#include "Core/TASettingsSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"

#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Elevation/ArcGISImageElevationSource.h"
#include "ArcGISMapsSDK/API/GameEngine/Layers/ArcGISOGC3DTilesLayer.h"
#include "ArcGISMapsSDK/API/Unreal/ArcGISDictionary.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Geometry/ArcGISGeometryEngine.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Geometry/ArcGISPoint.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Geometry/ArcGISPolygon.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Geometry/ArcGISPolygonBuilder.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Geometry/ArcGISPolygonCollection.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Layers/ArcGISIntegratedMeshLayer.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Layers/ArcGISOGC3DTilesLayer.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Layers/ArcGISSpatialFeatureFilter.h"
#include "Materials/MaterialInterface.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Geometry/ArcGISSpatialReference.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Layers/ArcGIS3DObjectSceneLayer.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Layers/Base/ArcGISLayer.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Layers/Base/ArcGISLayerCollection.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Map/ArcGISBasemap.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Map/ArcGISMap.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Map/ArcGISMapElevation.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Map/ArcGISMapType.h"
#include "ArcGISMapsSDK/Components/ArcGISMapComponent.h"

ATAMapActor::ATAMapActor()
{
	PrimaryActorTick.bCanEverTick = false;
}

void ATAMapActor::BeginPlay()
{
	Super::BeginPlay();
	InitializeArcGISMap();
}

void ATAMapActor::InitializeArcGISMap()
{
	UArcGISMapComponent* MapComp = GetMapComponent();
	if (!MapComp)
	{
		return;
	}

	UGameInstance* GI = GetGameInstance();
	if (!GI)
	{
		return;
	}

	UTASecretStore* SecretStore = GI->GetSubsystem<UTASecretStore>();
	const FString ApiKey = SecretStore ? SecretStore->Get(ETASecretId::ArcGisApiKey) : FString();
	if (ApiKey.IsEmpty())
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("ArcGIS API key missing — add it in Settings"));
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 15.f, FColor::Red, TEXT("ArcGIS API key missing — add it in Settings"));
		}
		return;
	}

	FTAGeoPoint OriginLocation = { 25.3060, 51.5216, 0.0 };
	if (UTAProjectSubsystem* ProjectSub = GI->GetSubsystem<UTAProjectSubsystem>())
	{
		OriginLocation = ProjectSub->GetProject().Location;
	}

	UArcGISSpatialReference* WGS84 = UArcGISSpatialReference::WGS84();
	UArcGISPoint* OriginPoint = UArcGISPoint::CreateArcGISPointWithXYZSpatialReference(
		OriginLocation.Lon, OriginLocation.Lat, OriginLocation.Alt, WGS84);
	MapComp->SetOriginPosition(OriginPoint);
	MapComp->SetMapType(EArcGISMapType::Local);

	UArcGISMap* Map = UArcGISMap::CreateArcGISMapWithMapType(EArcGISMapType::Local);

	// Satellite imagery basemap
	UArcGISBasemap* Basemap = UArcGISBasemap::CreateArcGISBasemapWithBasemapStyle(
		EArcGISBasemapStyle::ArcGISImagery, ApiKey);
	Map->SetBasemap(Basemap);

	// World elevation
	UArcGISImageElevationSource* ElevationSource = UArcGISImageElevationSource::CreateArcGISImageElevationSourceWithName(
		TEXT("https://elevation3d.arcgis.com/arcgis/rest/services/WorldElevation3D/Terrain3D/ImageServer"),
		TEXT("Terrain 3D"),
		ApiKey);
	UArcGISMapElevation* MapElevation = UArcGISMapElevation::CreateArcGISMapElevationWithElevationSource(ElevationSource);
	Map->SetElevation(MapElevation);

	// 3D buildings scene layer (Esri Open 3D Buildings)
	UArcGIS3DObjectSceneLayer* BuildingsLayer = UArcGIS3DObjectSceneLayer::CreateArcGIS3DObjectSceneLayerWithProperties(
		GetBuildingsServiceUrl(),
		TEXT("Buildings3D"),
		1.0f,
		true,
		ApiKey);
	if (BuildingsLayer)
	{
		Map->GetLayers()->Add(BuildingsLayer);
		NamedLayers.Add(TEXT("Buildings3D"), BuildingsLayer);
		OsmBuildingsLayer = BuildingsLayer;
	}

	MapComp->SetAreMeshCollidersEnabled(true);
	MapComp->SetMap(Map);
	UE_LOG(LogTwinArchitect, Log, TEXT("ArcGIS map initialized at %.4f, %.4f"), OriginLocation.Lat, OriginLocation.Lon);

	// The optional extra 3D city layer (Settings > Map) follows the saved settings, now and whenever they change.
	if (UTASettingsSubsystem* SettingsSub = GI->GetSubsystem<UTASettingsSubsystem>())
	{
		BoundSettings = SettingsSub;
		SettingsChangedHandle = SettingsSub->OnSettingsChanged.AddUObject(this, &ATAMapActor::HandleSettingsChanged);
	}
	ApplyCityLayerFromSettings();
}

void ATAMapActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UTASettingsSubsystem* SettingsSub = BoundSettings.Get())
	{
		SettingsSub->OnSettingsChanged.Remove(SettingsChangedHandle);
	}
	SettingsChangedHandle.Reset();
	BoundSettings.Reset();
	Super::EndPlay(EndPlayReason);
}

void ATAMapActor::HandleSettingsChanged()
{
	ApplyCityLayerFromSettings();
}

bool ATAMapActor::CityLayerCoversBuildings(ETACityLayerKind Kind)
{
	return Kind == ETACityLayerKind::GooglePhotorealistic || Kind == ETACityLayerKind::Tiles3D || Kind == ETACityLayerKind::IntegratedMesh;
}

void ATAMapActor::ApplyCityLayerFromSettings()
{
	UGameInstance* GI = GetGameInstance();
	const UTASettingsSubsystem* SettingsSub = GI ? GI->GetSubsystem<UTASettingsSubsystem>() : nullptr;
	if (!SettingsSub)
	{
		return;
	}
	const FTASettingsData& Settings = SettingsSub->GetSettings();
	const UTASecretStore* Secrets = GI->GetSubsystem<UTASecretStore>();
	const FString Key = Secrets ? Secrets->Get(ETASecretId::CityLayerKey) : FString();
	const FString Url = UTASettingsSubsystem::ResolveCityLayerUrl(Settings);

	// Google's tiles are not loaded without the user's key (no anonymous requests to a billed service); other kinds can be public.
	const bool bWanted = Settings.CityLayerKind != ETACityLayerKind::None && !Url.IsEmpty()
		&& (Settings.CityLayerKind != ETACityLayerKind::GooglePhotorealistic || !Key.IsEmpty());
	const ETACityLayerKind Kind = bWanted ? Settings.CityLayerKind : ETACityLayerKind::None;
	const uint32 KeyHash = GetTypeHash(Key);
	if (static_cast<uint8>(Kind) == AppliedCityKind && Url == AppliedCityUrl && KeyHash == AppliedCityKeyHash)
	{
		return;
	}
	if (ApplyCityLayer(Kind, Url, Key) || Kind == ETACityLayerKind::None)
	{
		AppliedCityKind = static_cast<uint8>(Kind);
		AppliedCityUrl = Url;
		AppliedCityKeyHash = KeyHash;
	}
	else if (Settings.CityLayerKind == ETACityLayerKind::GooglePhotorealistic && Key.IsEmpty())
	{
		UE_LOG(LogTwinArchitect, Log, TEXT("3D city layer: Google Photorealistic 3D Tiles is selected but no key is saved yet; not loading."));
	}
}

void ATAMapActor::RefreshBuildingsVisibility()
{
	if (OsmBuildingsLayer)
	{
		OsmBuildingsLayer->SetIsVisible(bBuildingsRequested && !bCityCoversBuildings);
	}
}

bool ATAMapActor::ApplyCityLayer(ETACityLayerKind Kind, const FString& Url, const FString& Key)
{
	UArcGISMapComponent* MapComp = GetMapComponent();
	UArcGISMap* Map = MapComp ? MapComp->GetMap() : nullptr;
	UArcGISLayerCollection* LayerList = Map ? Map->GetLayers() : nullptr;
	if (!LayerList)
	{
		return false;
	}
	try
	{
		if (CityLayer)
		{
			const int64 Index = LayerList->IndexOf(CityLayer);
			if (Index != UArcGISLayerCollection::Npos())
			{
				LayerList->Remove(Index);
			}
			CityLayer = nullptr;
		}
		bCityCoversBuildings = false;

		if (Kind != ETACityLayerKind::None && !Url.IsEmpty())
		{
			UArcGISLayer* NewLayer = nullptr;
			switch (Kind)
			{
			case ETACityLayerKind::GooglePhotorealistic:
			case ETACityLayerKind::Tiles3D:
			{
				UArcGISOGC3DTilesLayer* Tiles = UArcGISOGC3DTilesLayer::CreateArcGISOGC3DTilesLayerWithProperties(
					Url, TEXT("CityLayer"), 1.0f, true, FString());
				if (Tiles)
				{
					// The SDK needs a material for glTF tile content before it loads; use its own scene material.
					if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/ArcGISMapsSDK/Materials/SceneNode.SceneNode")))
					{
						Tiles->SetMaterialReference(Material);
					}
					else
					{
						UE_LOG(LogTwinArchitect, Warning, TEXT("3D city layer: /ArcGISMapsSDK/Materials/SceneNode is missing; the tiles may not draw."));
					}
					if (!Key.IsEmpty())
					{
						// The SDK's own way to send a key with every tile request of a 3D Tiles service (a "key" query parameter).
						const TSharedPtr<Esri::GameEngine::Layers::ArcGISOGC3DTilesLayer> Native =
							StaticCastSharedPtr<Esri::GameEngine::Layers::ArcGISOGC3DTilesLayer>(Tiles->APIObject);
						if (Native.IsValid())
						{
							Esri::Unreal::ArcGISDictionary<FString, FString> Parameters;
							Parameters.Insert(TEXT("key"), Key);
							Native->SetCustomParameters(Parameters);
						}
					}
				}
				NewLayer = Tiles;
				break;
			}
			case ETACityLayerKind::SceneLayer:
				NewLayer = UArcGIS3DObjectSceneLayer::CreateArcGIS3DObjectSceneLayerWithProperties(Url, TEXT("CityLayer"), 1.0f, true, Key);
				break;
			case ETACityLayerKind::IntegratedMesh:
				NewLayer = UArcGISIntegratedMeshLayer::CreateArcGISIntegratedMeshLayerWithProperties(Url, TEXT("CityLayer"), 1.0f, true, Key);
				break;
			default:
				break;
			}
			if (NewLayer)
			{
				LayerList->Add(NewLayer);
				CityLayer = NewLayer;
				bCityCoversBuildings = CityLayerCoversBuildings(Kind);
				UE_LOG(LogTwinArchitect, Log, TEXT("3D city layer added (%s)."), *UTASettingsSubsystem::CityLayerKindToIni(Kind));
			}
		}
	}
	catch (...)
	{
		// A bad URL or service must never take the map down: the base map stays as it was.
		UE_LOG(LogTwinArchitect, Warning, TEXT("3D city layer: the ArcGIS SDK refused the layer; the map is unchanged."));
		CityLayer = nullptr;
		bCityCoversBuildings = false;
	}
	RefreshBuildingsVisibility();
	return CityLayer != nullptr;
}

// BT-128: the spatial feature filter is unproven against the live Esri layer (the owner saw the city's buildings disappear after it was
// introduced). It is OFF by default: every building of the city is shown. `ta.buildings hideunder on` turns it on to test.
static TAutoConsoleVariable<int32> CVarHideBuildingsUnderFootprints(
	TEXT("ta.buildings.hideunder"), 0,
	TEXT("1 = hide the Esri OSM buildings under placed Buildings / the AI tower (experimental), 0 = show every city building (default)."),
	ECVF_Default);

bool ATAMapActor::IsHideUnderFootprintsEnabled()
{
	return CVarHideBuildingsUnderFootprints.GetValueOnGameThread() != 0;
}

bool ATAMapActor::AreCityBuildingsVisible() const
{
	return OsmBuildingsLayer && OsmBuildingsLayer->GetIsVisible();
}

FString ATAMapActor::DescribeBuildings() const
{
	if (!OsmBuildingsLayer)
	{
		return TEXT("City buildings: the Esri OSM 3D buildings layer does not exist (the map is still starting, or it failed to create).");
	}
	FString Out = FString::Printf(TEXT("City buildings: layer present, visible=%d, opacity=%.2f, requested by Layers panel=%d, hidden by a photoreal city layer=%d."),
		OsmBuildingsLayer->GetIsVisible() ? 1 : 0, OsmBuildingsLayer->GetOpacity(), bBuildingsRequested ? 1 : 0, bCityCoversBuildings ? 1 : 0);
	Out += FString::Printf(TEXT(" Feature filter: %s, %d footprint(s) hidden, hide-under switch (ta.buildings.hideunder)=%d."),
		OsmBuildingsLayer->GetFeatureFilter() ? TEXT("SET") : TEXT("none"), HiddenFootprintCount, IsHideUnderFootprintsEnabled() ? 1 : 0);
	Out += TEXT(" If the city looks flat: try `ta.buildings filter off`, then `ta.buildings show`. The OSM layer only has 3D shapes where OpenStreetMap has building heights.");
	return Out;
}

bool ATAMapActor::SetHiddenBuildingFootprints(const TArray<TArray<FTAGeoPoint>>& Footprints)
{
	if (!OsmBuildingsLayer)
	{
		return false;
	}
	if (!IsHideUnderFootprintsEnabled())
	{
		try
		{
			OsmBuildingsLayer->SetFeatureFilter(nullptr);
		}
		catch (...)
		{
		}
		HiddenFootprintCount = 0;
		return true;
	}
	try
	{
		UArcGISPolygonCollection* Polygons = UArcGISPolygonCollection::CreateArcGISPolygonCollection();
		UArcGISSpatialReference* WGS84 = UArcGISSpatialReference::WGS84();
		constexpr int32 MaxFootprints = 200;
		for (const TArray<FTAGeoPoint>& Ring : Footprints)
		{
			if (Ring.Num() < 3 || Polygons->GetSize() >= MaxFootprints)
			{
				continue;
			}
			// Esri polygons have clockwise exterior rings (x = lon, y = lat): reverse a counter-clockwise one.
			double TwiceArea = 0.0;
			for (int32 i = 0; i < Ring.Num(); ++i)
			{
				const FTAGeoPoint& A = Ring[i];
				const FTAGeoPoint& B = Ring[(i + 1) % Ring.Num()];
				TwiceArea += A.Lon * B.Lat - B.Lon * A.Lat;
			}
			UArcGISPolygonBuilder* Builder = UArcGISPolygonBuilder::CreateArcGISPolygonBuilderFromSpatialReference(WGS84);
			for (int32 i = 0; i < Ring.Num(); ++i)
			{
				const FTAGeoPoint& P = TwiceArea > 0.0 ? Ring[Ring.Num() - 1 - i] : Ring[i];
				Builder->AddPointXY(P.Lon, P.Lat);
			}
			UArcGISGeometry* Geometry = UArcGISGeometryEngine::Simplify(Builder->ToGeometry());
			if (UArcGISPolygon* Polygon = Cast<UArcGISPolygon>(Geometry))
			{
				Polygons->Add(Polygon);
			}
		}
		HiddenFootprintCount = static_cast<int32>(Polygons->GetSize());
		if (HiddenFootprintCount == 0)
		{
			OsmBuildingsLayer->SetFeatureFilter(nullptr); // nothing to hide: all the city's buildings show
			return true;
		}
		OsmBuildingsLayer->SetFeatureFilter(UArcGISSpatialFeatureFilter::CreateArcGISSpatialFeatureFilter(
			Polygons, EArcGISSpatialFeatureFilterSpatialRelationship::Disjoint));
	}
	catch (...)
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Hiding city buildings under the footprints failed; the city's buildings are shown unchanged."));
		HiddenFootprintCount = 0;
	}
	return true;
}

UArcGISLayer* ATAMapActor::GetNamedLayer(FName LayerName) const
{
	if (const TObjectPtr<UArcGISLayer>* Found = NamedLayers.Find(LayerName))
	{
		return Found->Get();
	}
	return nullptr;
}

void ATAMapActor::SetNamedLayerVisible(FName LayerName, bool bVisible)
{
	if (LayerName == TEXT("Buildings3D"))
	{
		// The toggle says what the user wants; a photoreal city layer that draws the buildings itself overrides it.
		bBuildingsRequested = bVisible;
		RefreshBuildingsVisibility();
		return;
	}
	if (UArcGISLayer* Layer = GetNamedLayer(LayerName))
	{
		Layer->SetIsVisible(bVisible);
	}
}

// ta.buildings [show|hide|filter on|filter off|hideunder on|hideunder off]: status and switches for the city's 3D buildings (BT-128).
static FAutoConsoleCommandWithWorldAndArgs GTABuildingsCmd(
	TEXT("ta.buildings"),
	TEXT("City 3D buildings. ta.buildings = status. show / hide = the layer. filter off|on (or hideunder off|on) = hide the buildings under placed footprints."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		ATAMapActor* Map = nullptr;
		if (World)
		{
			for (TActorIterator<ATAMapActor> It(World); It; ++It)
			{
				Map = *It;
				break;
			}
		}
		if (!Map)
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("ta.buildings: there is no map in this world"));
			return;
		}
		if (Args.Num() >= 1)
		{
			const FString Cmd = Args[0].ToLower();
			const FString Value = Args.Num() >= 2 ? Args[1].ToLower() : FString();
			if (Cmd == TEXT("show") || Cmd == TEXT("hide"))
			{
				Map->SetNamedLayerVisible(TEXT("Buildings3D"), Cmd == TEXT("show"));
			}
			else if ((Cmd == TEXT("filter") || Cmd == TEXT("hideunder")) && (Value == TEXT("on") || Value == TEXT("off")))
			{
				if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("ta.buildings.hideunder")))
				{
					Var->Set(Value == TEXT("on") ? 1 : 0);
				}
				if (UTAGeoSubsystem* Geo = World->GetSubsystem<UTAGeoSubsystem>())
				{
					Geo->FlushHiddenFootprints(); // re-applies (or clears) the filter now
				}
			}
			else
			{
				UE_LOG(LogTwinArchitect, Log, TEXT("ta.buildings: use show | hide | filter on | filter off"));
			}
		}
		UE_LOG(LogTwinArchitect, Log, TEXT("%s"), *Map->DescribeBuildings());
	}));
