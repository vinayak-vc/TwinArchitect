#include "Geo/TAGeoSubsystem.h"
#include "ArcGISMapsSDK/API/Unreal/ArcGISException.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Geometry/ArcGISGeometryEngine.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Geometry/ArcGISSpatialReference.h"
#include "UI/TAToastSubsystem.h"
#include "Geo/TAGeoJsonLoader.h"
#include "Misc/Paths.h"
#include "Geo/TAMapActor.h"
#include "Geo/TACityLayersActor.h"
#include "TimerManager.h"
#include "Core/TALog.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Components/InputComponent.h"

#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Geometry/ArcGISPoint.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Geometry/ArcGISSpatialReference.h"
#include "ArcGISMapsSDK/Components/ArcGISMapComponent.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Elevation/ArcGISElevationProvider.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/View/ArcGISView.h"
#include "Geo/TAElevationService.h"
#include "Misc/Crc.h"

void UTAGeoSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	// BT-12: load the four city layers off the game thread; the callback stores them and builds the meshes.
	for (const ETALayer Layer : { ETALayer::RoadNetwork, ETALayer::TrafficSignals, ETALayer::StreetLights, ETALayer::PowerGrid })
	{
		TWeakObjectPtr<UTAGeoSubsystem> WeakThis(this);
		UTAGeoJsonLoader::LoadLayerAsync(FPaths::ProjectContentDir() / TEXT("Data/Layers") / GetLayerFileName(Layer),
			[WeakThis, Layer](bool bOk, TArray<FTAGeoJsonFeature> Features, FString Error)
			{
				if (UTAGeoSubsystem* Self = WeakThis.Get())
				{
					Self->HandleLayerLoaded(Layer, bOk, Features, Error);
				}
			});
	}

	LayerVisibility.Add(ETALayer::Satellite, true);
	LayerVisibility.Add(ETALayer::Buildings3D, true);
	LayerVisibility.Add(ETALayer::Landmarks, true);
	LayerVisibility.Add(ETALayer::RoadNetwork, false);
	LayerVisibility.Add(ETALayer::TrafficSignals, false);
	LayerVisibility.Add(ETALayer::StreetLights, false);
	LayerVisibility.Add(ETALayer::PowerGrid, false);
	LayerVisibility.Add(ETALayer::MyComponents, true);
	LayerVisibility.Add(ETALayer::UploadedRoads, true);

	// BT-48: the saved project is the source of truth for layer toggles and road colour.
	if (UGameInstance* GI = InWorld.GetGameInstance())
	{
		if (UTAProjectSubsystem* ProjectSub = GI->GetSubsystem<UTAProjectSubsystem>())
		{
			ApplyLayerState(ProjectSub->GetProject().Layers);
			ProjectSub->OnProjectChanged.AddUObject(this, &UTAGeoSubsystem::HandleProjectChanged);
			SyncUploadedRoads(); // BT-47: the open project's uploaded roads, if any
		}
	}

	if (APlayerController* PC = InWorld.GetFirstPlayerController())
	{
		if (PC->InputComponent)
		{
			PC->InputComponent->BindKey(EKeys::F9, IE_Pressed, this, &UTAGeoSubsystem::OnDebugPickKeyPressed);
		}
	}
}

ATAMapActor* UTAGeoSubsystem::FindMapActor() const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	for (TActorIterator<ATAMapActor> It(World); It; ++It)
	{
		return *It;
	}
	return nullptr;
}

UArcGISMapComponent* UTAGeoSubsystem::GetMapComponent() const
{
	ATAMapActor* MapActor = FindMapActor();
	return MapActor ? MapActor->GetMapComponent() : nullptr;
}

int32 UTAGeoSubsystem::ClassifyHit(const FHitResult& Hit)
{
	UPrimitiveComponent* Comp = Hit.GetComponent();
	UArcGISMapComponent* MapComp = GetMapComponent();
	if (!Comp || !MapComp || Hit.FaceIndex < 0) { return 0; }
	for (auto It = HitClassCache.CreateIterator(); It; ++It) { if (!It.Key().IsValid()) { It.RemoveCurrent(); } }
	if (const int32* Known = HitClassCache.Find(Comp)) { return *Known; }
	// The SDK throws when the tile has no layer of its own (terrain and imagery tiles are not layers): that crashed the editor on a hover. A tile that
	// throws is "unknown" (0): the shape of the mesh decides then (a terrain tile is wide and flat, a building is not). Kept per tile either way.
	int32 Result = 0;
	try
	{
		const FArcGISRaycastHit RH = MapComp->GetArcGISRaycastHit(Hit);
		if (RH.Layer)
		{
			const FString Name = RH.Layer->GetName();
			Result = Name.Equals(TEXT("Buildings3D"), ESearchCase::IgnoreCase) ? 1 : 2;
		}
		else { Result = 0; }
	}
	catch (const Esri::Unreal::ArcGISException&) { Result = 0; }
	catch (const std::exception&) { Result = 0; }
	catch (...) { Result = 0; }
	HitClassCache.Add(Comp, Result);
	return Result;
}

bool UTAGeoSubsystem::SetMeshColliders(bool bOn)
{
	UArcGISMapComponent* MapComp = GetMapComponent();
	if (!MapComp) { return true; }
	const bool bWas = MapComp->GetAreMeshCollidersEnabled();
	if (bWas != bOn) { MapComp->SetAreMeshCollidersEnabled(bOn); }
	return bWas;
}

bool UTAGeoSubsystem::IsMapReady() const
{
	UArcGISMapComponent* MapComp = GetMapComponent();
	return MapComp && MapComp->HasSpatialReference();
}

void UTAGeoSubsystem::SetHiddenBuildingFootprints(const TArray<TArray<FTAGeoPoint>>& Footprints)
{
	SetFootprintSource(ComponentsFootprintSource(), Footprints);
}

TArray<TArray<FTAGeoPoint>> UTAGeoSubsystem::GetSourceFootprints(FName Source) const
{
	const TArray<TArray<FTAGeoPoint>>* Found = FootprintSources.Find(Source);
	return Found ? *Found : TArray<TArray<FTAGeoPoint>>();
}

void UTAGeoSubsystem::SetFootprintSource(FName Source, const TArray<TArray<FTAGeoPoint>>& SourceFootprints)
{
	if (SourceFootprints.Num() == 0)
	{
		FootprintSources.Remove(Source);
	}
	else
	{
		FootprintSources.Add(Source, SourceFootprints);
	}

	// The union, in a stable order (sources sorted by name) so the same input always hashes the same.
	TArray<FName> Names;
	FootprintSources.GetKeys(Names);
	Names.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
	TArray<TArray<FTAGeoPoint>> Footprints;
	for (const FName& Name : Names)
	{
		Footprints.Append(FootprintSources[Name]);
	}

	uint32 Hash = 0;
	for (const TArray<FTAGeoPoint>& Ring : Footprints)
	{
		const int32 Count = Ring.Num();
		Hash = FCrc::MemCrc32(&Count, sizeof(Count), Hash);
		for (const FTAGeoPoint& P : Ring)
		{
			const double Values[2] = { P.Lat, P.Lon };
			Hash = FCrc::MemCrc32(Values, sizeof(Values), Hash);
		}
	}
	if (Hash == RequestedFootprintsHash && Footprints.Num() == RequestedFootprints.Num())
	{
		return;
	}
	RequestedFootprints = Footprints;
	RequestedFootprintsHash = Hash;

	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld())
	{
		FlushHiddenFootprints();
		return;
	}
	World->GetTimerManager().SetTimer(FootprintTimer,
		FTimerDelegate::CreateUObject(this, &UTAGeoSubsystem::FlushHiddenFootprints), 0.5f, false);
}

void UTAGeoSubsystem::FlushHiddenFootprints()
{
	UWorld* World = GetWorld();
	if (World)
	{
		World->GetTimerManager().ClearTimer(FootprintTimer);
	}
	ATAMapActor* MapActor = FindMapActor();
	if (MapActor && MapActor->SetHiddenBuildingFootprints(RequestedFootprints))
	{
		return;
	}
	// The map (or its buildings layer) is not there yet: try again in a second, as long as there is something to hide.
	if (World && World->IsGameWorld() && RequestedFootprints.Num() > 0)
	{
		World->GetTimerManager().SetTimer(FootprintTimer,
			FTimerDelegate::CreateUObject(this, &UTAGeoSubsystem::FlushHiddenFootprints), 1.0f, false);
	}
}

UArcGISElevationProvider* UTAGeoSubsystem::GetElevationProvider() const
{
	UArcGISMapComponent* MapComp = GetMapComponent();
	UArcGISView* View = MapComp ? MapComp->GetView() : nullptr;
	return View ? View->GetElevationProvider() : nullptr;
}

FVector UTAGeoSubsystem::GeoToWorld(const FTAGeoPoint& GeoPoint) const
{
	if (GeoToWorldOverride)
	{
		return GeoToWorldOverride(GeoPoint);
	}
	UArcGISMapComponent* MapComp = GetMapComponent();
	// Without a spatial reference the plugin returns an uninitialised FVector() (garbage/NaN).
	if (!MapComp || !MapComp->HasSpatialReference())
	{
		return FVector::ZeroVector;
	}

	UArcGISSpatialReference* WGS84 = UArcGISSpatialReference::WGS84();
	UArcGISPoint* Point = UArcGISPoint::CreateArcGISPointWithXYZSpatialReference(
		GeoPoint.Lon, GeoPoint.Lat, GeoPoint.Alt, WGS84);
	return MapComp->TransformPointToEnginePosition(Point);
}

FTAGeoPoint UTAGeoSubsystem::WorldToGeo(const FVector& WorldPos) const
{
	UArcGISMapComponent* MapComp = GetMapComponent();
	if (!MapComp)
	{
		return FTAGeoPoint();
	}

	UArcGISPoint* Point = MapComp->TransformEnginePositionToPoint(WorldPos);
	if (!Point)
	{
		return FTAGeoPoint();
	}

	UArcGISGeometry* Projected = UArcGISGeometryEngine::Project(Point, UArcGISSpatialReference::WGS84());
	UArcGISPoint* Wgs84Point = Cast<UArcGISPoint>(Projected);
	if (!Wgs84Point)
	{
		static bool bLoggedOnce = false;
		if (!bLoggedOnce)
		{
			bLoggedOnce = true;
			UE_LOG(LogTwinArchitect, Warning, TEXT("WorldToGeo: failed to project point to WGS84"));
		}
		return FTAGeoPoint();
	}

	FTAGeoPoint Out;
	Out.Lon = Wgs84Point->GetX();
	Out.Lat = Wgs84Point->GetY();
	Out.Alt = Wgs84Point->GetZ();
	if (!IsValidLatLon(Out.Lat, Out.Lon))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("WorldToGeo: out-of-range lat/lon (%.4f, %.4f)"), Out.Lat, Out.Lon);
		return FTAGeoPoint();
	}
	return Out;
}

bool UTAGeoSubsystem::PickGeo(const FVector2D& ScreenPos, FTAGeoPoint& OutGeo, FHitResult& OutHit) const
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC)
	{
		return false;
	}

	FVector RayOrigin, RayDir;
	if (!PC->DeprojectScreenPositionToWorld(ScreenPos.X, ScreenPos.Y, RayOrigin, RayDir))
	{
		return false;
	}

	const FVector RayEnd = RayOrigin + RayDir * 10000000.0; // 100 km
	FCollisionQueryParams Params(SCENE_QUERY_STAT(TAPickGeo), true);
	if (!World->LineTraceSingleByChannel(OutHit, RayOrigin, RayEnd, ECC_Visibility, Params))
	{
		return false;
	}

	OutGeo = WorldToGeo(OutHit.Location);
	if (!IsValidLatLon(OutGeo.Lat, OutGeo.Lon) || (FMath::IsNearlyZero(OutGeo.Lat) && FMath::IsNearlyZero(OutGeo.Lon)))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("PickGeo: invalid lat/lon (%.4f, %.4f)"), OutGeo.Lat, OutGeo.Lon);
		return false;
	}
	return true;
}

bool UTAGeoSubsystem::TraceTerrainAlt(double Lat, double Lon, double& OutAltM) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	const FVector Top = GeoToWorld({ Lat, Lon, 5000.0 });
	const FVector Bottom = Top - FVector::UpVector * 1000000.0; // 10 km down
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(TAGetTerrainHeight), true);
	if (World->LineTraceSingleByChannel(Hit, Top, Bottom, ECC_Visibility, Params))
	{
		OutAltM = WorldToGeo(Hit.Location).Alt;
		return true;
	}
	return false;
}

double UTAGeoSubsystem::GetTerrainHeight(double Lat, double Lon) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0;
	}

	// ArcGIS's own elevation first: it is known at any point, whatever the camera sees (collision only exists near it).
	double DemAlt = 0.0;
	bool bDem = false;
	if (UTAElevationService* Elevation = World->GetSubsystem<UTAElevationService>())
	{
		Elevation->Request(Lat, Lon); // starts watching; the value arrives within a moment
		bDem = Elevation->TryGetGroundAlt(Lat, Lon, DemAlt);
	}

	double TraceAlt = 0.0;
	const bool bTrace = TraceTerrainAlt(Lat, Lon, TraceAlt);

	if (bDem && bTrace)
	{
		// The visible terrain mesh can sit a little above the elevation data (tile LOD): take the higher so nothing ends up
		// under it. A hit far above the ground is a building roof: not terrain.
		constexpr double RoofMarginM = 8.0;
		return TraceAlt <= DemAlt + RoofMarginM ? FMath::Max(DemAlt, TraceAlt) : DemAlt;
	}
	if (bDem)
	{
		return DemAlt;
	}
	return bTrace ? TraceAlt : 0.0;
}

void UTAGeoSubsystem::SetOrigin(const FTAGeoPoint& NewOrigin)
{
	if (UArcGISMapComponent* MapComp = GetMapComponent())
	{
		UArcGISSpatialReference* WGS84 = UArcGISSpatialReference::WGS84();
		UArcGISPoint* OriginPoint = UArcGISPoint::CreateArcGISPointWithXYZSpatialReference(
			NewOrigin.Lon, NewOrigin.Lat, NewOrigin.Alt, WGS84);
		MapComp->SetOriginPosition(OriginPoint);
	}

	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UTAProjectSubsystem* ProjectSub = GI->GetSubsystem<UTAProjectSubsystem>())
			{
				ProjectSub->SetLocation(NewOrigin);
			}
		}
	}
	// BT-12: a new origin moves every world position - rebuild the city layers.
	TryBuildCityLayers();
}

void UTAGeoSubsystem::SetLayerVisible(ETALayer Layer, bool bVisible)
{
	LayerVisibility.Add(Layer, bVisible);

	if (ATAMapActor* MapActor = FindMapActor())
	{
		if (Layer == ETALayer::Buildings3D)
		{
			MapActor->SetNamedLayerVisible(TEXT("Buildings3D"), bVisible && !bSurroundingsHidden);
		}
		else if (Layer == ETALayer::Landmarks)
		{
			MapActor->SetNamedLayerVisible(TEXT("Landmarks"), bVisible && !bSurroundingsHidden);
		}
	}

	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UTAProjectSubsystem* ProjectSub = GI->GetSubsystem<UTAProjectSubsystem>())
			{
				// BT-48: every saved layer is written (was Satellite / Buildings3D only).
				FTALayerState Layers = ProjectSub->GetProject().Layers;
				if (GetLayerFromState(Layers, Layer) != bVisible && Layer != ETALayer::Landmarks)
				{
					SetLayerInState(Layers, Layer, bVisible);
					ProjectSub->SetLayers(Layers);
				}
			}
		}
	}

	OnLayersChanged.Broadcast(Layer, bVisible);
}

void UTAGeoSubsystem::SetSurroundingsHidden(bool bHidden)
{
	if (bSurroundingsHidden == bHidden)
	{
		return;
	}
	bSurroundingsHidden = bHidden;

	// The Layers-panel state (LayerVisibility) is never changed by this override, so showing again restores
	// whatever the toggles say NOW, including a toggle flipped while hidden (BT-38).
	if (ATAMapActor* MapActor = FindMapActor())
	{
		MapActor->SetNamedLayerVisible(TEXT("Buildings3D"), !bHidden && IsLayerVisible(ETALayer::Buildings3D));
		MapActor->SetNamedLayerVisible(TEXT("Landmarks"), !bHidden && IsLayerVisible(ETALayer::Landmarks));
	}
}

bool UTAGeoSubsystem::IsLayerVisible(ETALayer Layer) const
{
	if (const bool* Found = LayerVisibility.Find(Layer))
	{
		return *Found;
	}
	return false;
}

void UTAGeoSubsystem::OnDebugPickKeyPressed()
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC)
	{
		return;
	}

	float MouseX = 0.f, MouseY = 0.f;
	if (!PC->GetMousePosition(MouseX, MouseY))
	{
		return;
	}

	FTAGeoPoint Geo;
	FHitResult Hit;
	UTAToastSubsystem* Toast = World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UTAToastSubsystem>() : nullptr;
	if (PickGeo(FVector2D(MouseX, MouseY), Geo, Hit))
	{
		const FString Msg = FString::Printf(TEXT("Lat %.4f, Lon %.4f, Alt %.0f m"), Geo.Lat, Geo.Lon, Geo.Alt);
		UE_LOG(LogTwinArchitect, Log, TEXT("F9 PickGeo -> %s"), *Msg);
		if (Toast)
		{
			Toast->Show(Msg);
		}
	}
	else
	{
		const FString Msg = IsMapReady() ? TEXT("No ground under cursor") : TEXT("Map not loaded yet");
		UE_LOG(LogTwinArchitect, Log, TEXT("F9 PickGeo -> %s"), *Msg);
		if (Toast)
		{
			Toast->Show(Msg, ETAToastKind::Warning);
		}
	}
}

TArray<FLinearColor> UTAGeoSubsystem::GetRoadColorSwatches()
{
	return {
		FLinearColor(0.96f, 0.62f, 0.04f, 1.f), // Amber
		FLinearColor(0.24f, 0.56f, 0.88f, 1.f), // Blue
		FLinearColor(0.18f, 0.72f, 0.58f, 1.f), // Emerald
		FLinearColor(0.88f, 0.36f, 0.44f, 1.f), // Coral
		FLinearColor(0.95f, 0.95f, 0.95f, 1.f)  // White
	};
}

void UTAGeoSubsystem::SetRoadColor(const FLinearColor& Color)
{
	CurrentRoadColor = Color;
	// BT-48: the road colour is saved with the project.
	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UTAProjectSubsystem* ProjectSub = GI->GetSubsystem<UTAProjectSubsystem>())
			{
				FTALayerState Layers = ProjectSub->GetProject().Layers;
				if (!Layers.RoadColour.Equals(Color, 0.0001f))
				{
					Layers.RoadColour = Color;
					ProjectSub->SetLayers(Layers);
				}
			}
		}
	}
	OnLayersChanged.Broadcast(ETALayer::RoadNetwork, IsLayerVisible(ETALayer::RoadNetwork));
}

bool UTAGeoSubsystem::GetLayerFromState(const FTALayerState& State, ETALayer Layer)
{
	switch (Layer)
	{
	case ETALayer::Satellite:      return State.bSatellite;
	case ETALayer::Buildings3D:    return State.bBuildings3D;
	case ETALayer::Landmarks:      return true;
	case ETALayer::RoadNetwork:    return State.bRoadNetwork;
	case ETALayer::TrafficSignals: return State.bTrafficSignals;
	case ETALayer::StreetLights:   return State.bStreetLights;
	case ETALayer::PowerGrid:      return State.bPowerGrid;
	case ETALayer::MyComponents:   return State.bMyComponents;
	case ETALayer::UploadedRoads:  return State.bUploadedRoads;
	default:                       return false;
	}
}

void UTAGeoSubsystem::SetLayerInState(FTALayerState& State, ETALayer Layer, bool bVisible)
{
	switch (Layer)
	{
	case ETALayer::Satellite:      State.bSatellite = bVisible; break;
	case ETALayer::Buildings3D:    State.bBuildings3D = bVisible; break;
	case ETALayer::RoadNetwork:    State.bRoadNetwork = bVisible; break;
	case ETALayer::TrafficSignals: State.bTrafficSignals = bVisible; break;
	case ETALayer::StreetLights:   State.bStreetLights = bVisible; break;
	case ETALayer::PowerGrid:      State.bPowerGrid = bVisible; break;
	case ETALayer::MyComponents:   State.bMyComponents = bVisible; break;
	case ETALayer::UploadedRoads:  State.bUploadedRoads = bVisible; break;
	default: break; // Landmarks is not saved
	}
}

void UTAGeoSubsystem::ApplyLayerState(const FTALayerState& State)
{
	static const ETALayer Saved[] = { ETALayer::Satellite, ETALayer::Buildings3D, ETALayer::RoadNetwork, ETALayer::TrafficSignals,
		ETALayer::StreetLights, ETALayer::PowerGrid, ETALayer::MyComponents, ETALayer::UploadedRoads };
	for (const ETALayer Layer : Saved)
	{
		const bool bVisible = GetLayerFromState(State, Layer);
		const bool* Old = LayerVisibility.Find(Layer);
		LayerVisibility.Add(Layer, bVisible);
		if (!Old || *Old != bVisible)
		{
			OnLayersChanged.Broadcast(Layer, bVisible);
		}
	}
	if (ATAMapActor* MapActor = FindMapActor())
	{
		MapActor->SetNamedLayerVisible(TEXT("Buildings3D"), IsLayerVisible(ETALayer::Buildings3D) && !bSurroundingsHidden);
	}
	if (!CurrentRoadColor.Equals(State.RoadColour, 0.0001f))
	{
		CurrentRoadColor = State.RoadColour;
		OnLayersChanged.Broadcast(ETALayer::RoadNetwork, IsLayerVisible(ETALayer::RoadNetwork));
	}
}

void UTAGeoSubsystem::HandleProjectChanged(ETAChangeKind Kind)
{
	if (Kind != ETAChangeKind::Layers && Kind != ETAChangeKind::ProjectLoaded)
	{
		return;
	}
	UWorld* World = GetWorld();
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	if (UTAProjectSubsystem* ProjectSub = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr)
	{
		ApplyLayerState(ProjectSub->GetProject().Layers);
		SyncUploadedRoads();
	}
}

void UTAGeoSubsystem::Deinitialize()
{
	++UploadedRoadsGeneration; // a roads import still in flight is dropped
	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UTAProjectSubsystem* ProjectSub = GI->GetSubsystem<UTAProjectSubsystem>())
			{
				ProjectSub->OnProjectChanged.RemoveAll(this);
			}
		}
	}
	Super::Deinitialize();
}

// ---------------------------------------------------------------- BT-12: city layers

FString UTAGeoSubsystem::GetLayerFileName(ETALayer Layer)
{
	switch (Layer)
	{
	case ETALayer::RoadNetwork:    return TEXT("roads.geojson");
	case ETALayer::TrafficSignals: return TEXT("signals.geojson");
	case ETALayer::StreetLights:   return TEXT("streetlights.geojson");
	case ETALayer::PowerGrid:      return TEXT("powergrid.geojson");
	default:                       return FString();
	}
}

void UTAGeoSubsystem::HandleLayerLoaded(ETALayer Layer, bool bSuccess, const TArray<FTAGeoJsonFeature>& Features, const FString& Error)
{
	const FString LayerName = Layer == ETALayer::UploadedRoads ? FString(TEXT("uploaded roads")) : GetLayerFileName(Layer);
	if (!bSuccess)
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("City layer %s failed to load: %s"), *LayerName, *Error);
		return;
	}
	LayerFeatures.Add(Layer, Features);
	UE_LOG(LogTwinArchitect, Log, TEXT("City layer %s loaded: %d features"), *LayerName, Features.Num());
	TryBuildCityLayers();
}

int32 UTAGeoSubsystem::GetLayerFeatureCount(ETALayer Layer) const
{
	const TArray<FTAGeoJsonFeature>* Found = LayerFeatures.Find(Layer);
	return Found ? Found->Num() : 0;
}

bool UTAGeoSubsystem::TryBuildCityLayers()
{
	UWorld* World = GetWorld();
	if (!World || LayerFeatures.Num() == 0)
	{
		return false;
	}
	if (!IsMapReady())
	{
		// GeoToWorld is zero until the map has a spatial reference: retry once a second.
		if (!World->GetTimerManager().IsTimerActive(CityLayersRetry))
		{
			TWeakObjectPtr<UTAGeoSubsystem> WeakThis(this);
			World->GetTimerManager().SetTimer(CityLayersRetry, FTimerDelegate::CreateWeakLambda(this, [WeakThis]()
			{
				if (UTAGeoSubsystem* Self = WeakThis.Get())
				{
					Self->TryBuildCityLayers();
				}
			}), 1.0f, false);
		}
		return false;
	}

	ATACityLayersActor* Actor = CityLayers.Get();
	if (!Actor)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Actor = World->SpawnActor<ATACityLayersActor>(ATACityLayersActor::StaticClass(), FTransform::Identity, Params);
		CityLayers = Actor;
	}
	if (!Actor)
	{
		return false;
	}
	// BT-47: an uploaded layer can hold 200,000 points. GeoToWorld() looks the map actor up (an actor iteration) and the
	// WGS84 reference up on every call, so resolve both once here and convert with the same transform.
	UArcGISMapComponent* MapComp = GetMapComponent();
	UArcGISSpatialReference* WGS84 = UArcGISSpatialReference::WGS84();
	const auto ConvertPoint = [MapComp, WGS84](const FTAGeoPoint& P) -> FVector
	{
		UArcGISPoint* Point = UArcGISPoint::CreateArcGISPointWithXYZSpatialReference(P.Lon, P.Lat, P.Alt, WGS84);
		return MapComp->TransformPointToEnginePosition(Point);
	};
	for (const TPair<ETALayer, TArray<FTAGeoJsonFeature>>& Pair : LayerFeatures)
	{
		Actor->BuildLayer(Pair.Key, Pair.Value, ConvertPoint);
	}
	Actor->BindToGeo(this);
	return true;
}

// ---------------------------------------------------------------- BT-47: uploaded roads

UTAProjectSubsystem* UTAGeoSubsystem::GetProjectSub() const
{
	const UWorld* World = GetWorld();
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
}

void UTAGeoSubsystem::ShowToast(const FString& Message, uint8 Kind) const
{
	const UWorld* World = GetWorld();
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	if (UTAToastSubsystem* Toast = GI ? GI->GetSubsystem<UTAToastSubsystem>() : nullptr)
	{
		Toast->Show(Message, static_cast<ETAToastKind>(Kind), Kind == static_cast<uint8>(ETAToastKind::Info) ? 3.0f : 6.0f);
	}
}

void UTAGeoSubsystem::ImportUploadedRoads(const FString& SourcePath)
{
	if (!GetProjectSub())
	{
		ShowToast(TEXT("Open or create a project before uploading roads."), static_cast<uint8>(ETAToastKind::Error));
		return;
	}
	const uint32 Generation = ++UploadedRoadsGeneration;
	ShowToast(TEXT("Reading roads file..."), static_cast<uint8>(ETAToastKind::Info));

	TWeakObjectPtr<UTAGeoSubsystem> WeakThis(this);
	FTARoadsImport::ImportAsync(SourcePath, [WeakThis, Generation, SourcePath](FTARoadsImportResult Result)
	{
		UTAGeoSubsystem* Self = WeakThis.Get();
		if (!Self || Self->UploadedRoadsGeneration != Generation)
		{
			return; // the world went away, or a newer upload / project load superseded this one
		}
		Self->FinishUploadedRoadsImport(SourcePath, MoveTemp(Result));
	});
}

void UTAGeoSubsystem::FinishUploadedRoadsImport(const FString& SourcePath, FTARoadsImportResult&& Result)
{
	if (!Result.IsOk())
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Roads upload refused: %s"), *Result.Error);
		ShowToast(Result.Error, static_cast<uint8>(ETAToastKind::Error));
		return;
	}
	UTAProjectSubsystem* ProjectSub = GetProjectSub();
	if (!ProjectSub)
	{
		return;
	}

	FString Relative, CopyError;
	if (!FTARoadsImport::CopyIntoProject(SourcePath, UTAProjectSubsystem::GetProjectsDir(), ProjectSub->GetProject().ProjectId, Relative, CopyError))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Roads upload could not be stored: %s"), *CopyError);
		ShowToast(CopyError, static_cast<uint8>(ETAToastKind::Error));
		return;
	}

	// We already hold the parsed lines: mark this path as loaded so the Layers broadcast below does not read the file again.
	LoadedUploadedRoadsPath = Relative;
	ProjectSub->SetUploadedRoadsPath(Relative);
	HandleLayerLoaded(ETALayer::UploadedRoads, true, Result.Lines, FString());
	SetLayerVisible(ETALayer::UploadedRoads, true);

	ShowToast(FTARoadsImport::Summarize(Result),
		static_cast<uint8>(Result.HasWarnings() ? ETAToastKind::Warning : ETAToastKind::Success));
}

void UTAGeoSubsystem::ClearUploadedRoads()
{
	LayerFeatures.Remove(ETALayer::UploadedRoads);
	if (ATACityLayersActor* Actor = CityLayers.Get())
	{
		Actor->ClearLayer(ETALayer::UploadedRoads);
	}
}

void UTAGeoSubsystem::SyncUploadedRoads()
{
	const UTAProjectSubsystem* ProjectSub = GetProjectSub();
	if (!ProjectSub)
	{
		return;
	}
	const FString Relative = ProjectSub->GetProject().UploadedRoadsPath;
	if (Relative == LoadedUploadedRoadsPath)
	{
		return;
	}
	LoadedUploadedRoadsPath = Relative;
	const uint32 Generation = ++UploadedRoadsGeneration;

	if (Relative.IsEmpty())
	{
		ClearUploadedRoads();
		return;
	}

	FString FullPath;
	if (!FTARoadsImport::ResolveStoredPath(UTAProjectSubsystem::GetProjectsDir(), Relative, FullPath) || !FPaths::FileExists(FullPath))
	{
		ClearUploadedRoads();
		UE_LOG(LogTwinArchitect, Warning, TEXT("Uploaded roads file for this project is missing or its path is not usable"));
		ShowToast(TEXT("This project's uploaded roads file is missing. Upload it again."), static_cast<uint8>(ETAToastKind::Warning));
		return;
	}

	TWeakObjectPtr<UTAGeoSubsystem> WeakThis(this);
	FTARoadsImport::ImportAsync(FullPath, [WeakThis, Generation](FTARoadsImportResult Result)
	{
		UTAGeoSubsystem* Self = WeakThis.Get();
		if (!Self || Self->UploadedRoadsGeneration != Generation)
		{
			return;
		}
		if (!Result.IsOk())
		{
			Self->ClearUploadedRoads();
			Self->ShowToast(FString::Printf(TEXT("Could not restore the uploaded roads: %s"), *Result.Error), static_cast<uint8>(ETAToastKind::Warning));
			return;
		}
		Self->HandleLayerLoaded(ETALayer::UploadedRoads, true, Result.Lines, FString());
		if (Result.bTruncated)
		{
			Self->ShowToast(FTARoadsImport::Summarize(Result), static_cast<uint8>(ETAToastKind::Warning));
		}
	});
}
