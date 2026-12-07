#include "Components/TAComponentService.h"
#include "Components/TAComponentActor.h"
#include "Components/TAComponentMeshBuilder.h"
#include "Components/TAPointComponentLayer.h"
#include "Components/TAPointComponentParts.h"
#include "Models/TAModelActor.h"
#include "Models/TAModelLibrary.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Core/TALog.h"
#include "Core/TAProjectSubsystem.h"
#include "Building/TABuildingActor.h"
#include "EngineUtils.h"
#include "Geo/TAElevationService.h"
#include "Geo/TAGeoSubsystem.h"
#include "UI/TAToastSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Crc.h"
#include "TimerManager.h"

namespace TAComponentServicePrivate
{
	/** While the ArcGIS map has no spatial reference, GeoToWorld returns zero; retry until it is ready. */
	static constexpr float MapRetrySeconds = 0.5f;

	static FString GetAddedToast(ETAComponentType Type)
	{
		switch (Type)
		{
		case ETAComponentType::Building:   return TEXT("Added building — tune it under \"Placed components\".");
		case ETAComponentType::GardenPark: return TEXT("Added garden — tune it under \"Placed components\".");
		case ETAComponentType::Plaza:      return TEXT("Added plaza — tune it under \"Placed components\".");
		case ETAComponentType::Road:       return TEXT("Added road — tune it under \"Placed components\".");
		case ETAComponentType::Waterway:   return TEXT("Added waterway — tune it under \"Placed components\".");
		case ETAComponentType::Pedestrian: return TEXT("Added path — tune it under \"Placed components\".");
		case ETAComponentType::Trees:      return TEXT("Added tree — tune it under \"Placed components\".");
		case ETAComponentType::Vehicles:   return TEXT("Added vehicle — tune it under \"Placed components\".");
		case ETAComponentType::PoiSigns:   return TEXT("Added POI — rename it under \"Placed components\" to change its label.");
		case ETAComponentType::StreetLight: return TEXT("Added street light — it lights up at night.");
		default:                           return TEXT("Added component — tune it under \"Placed components\".");
		}
	}
}

// PIE check before the draw tool is wired (BT-9): ta.comp building|garden|plaza [sizeM]
// Places a square of the given size (default 40 m) next to the project's build site.
static FAutoConsoleCommandWithWorldAndArgs GTACompCmd(
	TEXT("ta.comp"),
	TEXT("Add a component next to the build site: ta.comp building|garden|plaza [sizeM] | road|water|path [lengthM] | tree|vehicle|poi|light [count]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		UTAComponentService* Service = World ? World->GetSubsystem<UTAComponentService>() : nullptr;
		UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
		UTAProjectSubsystem* Project = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
		if (!Service || !Project)
		{
			return;
		}
		const FString Kind = Args.Num() > 0 ? Args[0].ToLower() : TEXT("building");
		ETAComponentType Type = ETAComponentType::Building;
		double OffsetM = 80.0;
		if (Kind == TEXT("garden") || Kind == TEXT("park"))
		{
			Type = ETAComponentType::GardenPark;
			OffsetM = 160.0;
		}
		else if (Kind == TEXT("plaza"))
		{
			Type = ETAComponentType::Plaza;
			OffsetM = 240.0;
		}
		else if (Kind == TEXT("road") || Kind == TEXT("water") || Kind == TEXT("waterway") || Kind == TEXT("path"))
		{
			Type = Kind == TEXT("road") ? ETAComponentType::Road
				: (Kind == TEXT("path") ? ETAComponentType::Pedestrian : ETAComponentType::Waterway);
			// An L-shaped line south of the tower with one bend, one slot per type.
			const FTAGeoPoint LineSite = Project->GetBuildSite();
			const double LatM = 110540.0;
			const double LonM = 111320.0 * FMath::Cos(FMath::DegreesToRadians(LineSite.Lat));
			const double Slot = Type == ETAComponentType::Road ? 60.0 : (Type == ETAComponentType::Waterway ? 100.0 : 140.0);
			const double LenM = Args.Num() > 1 ? FMath::Clamp(FCString::Atod(*Args[1]), 10.0, 2000.0) : 200.0;
			const double LatA = LineSite.Lat - Slot / LatM;
			const double LonA = LineSite.Lon - 100.0 / LonM;
			Service->CreateFromDraw(Type, {
				{ LatA, LonA, LineSite.Alt },
				{ LatA, LonA + LenM / LonM, LineSite.Alt },
				{ LatA - LenM * 0.5 / LatM, LonA + LenM * 1.3 / LonM, LineSite.Alt } });
			return;
		}
		else if (Kind == TEXT("tree") || Kind == TEXT("vehicle") || Kind == TEXT("car") || Kind == TEXT("poi") || Kind == TEXT("light"))
		{
			Type = Kind == TEXT("tree") ? ETAComponentType::Trees
				: (Kind == TEXT("poi") ? ETAComponentType::PoiSigns
				: (Kind == TEXT("light") ? ETAComponentType::StreetLight : ETAComponentType::Vehicles));
			// A grid north of the tower, one band per type, 12 m spacing (ta.comp tree 200 / light 50 for the perf check).
			const FTAGeoPoint PtSite = Project->GetBuildSite();
			const double LatM = 110540.0;
			const double LonM = 111320.0 * FMath::Cos(FMath::DegreesToRadians(PtSite.Lat));
			const double Band = Type == ETAComponentType::Trees ? 80.0
				: (Type == ETAComponentType::StreetLight ? 300.0 : (Type == ETAComponentType::Vehicles ? 400.0 : 460.0));
			const int32 Count = Args.Num() > 1 ? FMath::Clamp(FCString::Atoi(*Args[1]), 1, 1000) : 1;
			const int32 Cols = 20;
			const double Spacing = 12.0;
			Service->BeginBatch();
			for (int32 i = 0; i < Count; ++i)
			{
				const double NorthM = Band + (i / Cols) * Spacing;
				const double EastM = -114.0 + (i % Cols) * Spacing;
				Service->CreateFromDraw(Type, { { PtSite.Lat + NorthM / LatM, PtSite.Lon + EastM / LonM, PtSite.Alt } },
					/*bShowToast=*/i == 0);
			}
			Service->EndBatch();
			return;
		}
		const double SizeM = Args.Num() > 1 ? FMath::Clamp(FCString::Atod(*Args[1]), 5.0, 500.0) : 40.0;
		const FTAGeoPoint Site = Project->GetBuildSite();
		const double MPerDegLat = 110540.0;
		const double MPerDegLon = 111320.0 * FMath::Cos(FMath::DegreesToRadians(Site.Lat));
		const double Lat0 = Site.Lat;
		const double Lon0 = Site.Lon + OffsetM / MPerDegLon; // east of the tower, one slot per type
		const double DLat = SizeM / MPerDegLat;
		const double DLon = SizeM / MPerDegLon;
		Service->CreateFromDraw(Type, {
			{ Lat0, Lon0, Site.Alt }, { Lat0, Lon0 + DLon, Site.Alt },
			{ Lat0 + DLat, Lon0 + DLon, Site.Alt }, { Lat0 + DLat, Lon0, Site.Alt } });
	}));

void UTAComponentService::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UTAElevationService>();
	Super::Initialize(Collection);
	// New ground data (ArcGIS elevation arriving, or refining as finer tiles load) re-places what is on the map.
	if (UWorld* World = GetWorld())
	{
		if (UTAElevationService* Elevation = World->GetSubsystem<UTAElevationService>())
		{
			BoundElevation = Elevation;
			ElevationChangedHandle = Elevation->OnElevationChanged.AddUObject(this, &UTAComponentService::HandleElevationChanged);
		}
	}
}

void UTAComponentService::Deinitialize()
{
	if (UTAProjectSubsystem* Project = BoundProject.Get())
	{
		Project->OnProjectChanged.Remove(ProjectChangedHandle);
	}
	ProjectChangedHandle.Reset();
	BoundProject.Reset();
	if (UTAElevationService* Elevation = BoundElevation.Get())
	{
		Elevation->OnElevationChanged.Remove(ElevationChangedHandle);
	}
	ElevationChangedHandle.Reset();
	BoundElevation.Reset();
	PlacementCache.Reset();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RetryHandle);
	}
	// The actors are transient and go with the world; only drop the references here.
	Actors.Reset();
	ModelActors.Reset();
	PointLayer = nullptr;
	PointGroundCache.Reset();
	Super::Deinitialize();
}

void UTAComponentService::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	GetProjectSubsystem();
	Reconcile(true);
}

UTAProjectSubsystem* UTAComponentService::GetProjectSubsystem()
{
	if (UTAProjectSubsystem* Bound = BoundProject.Get())
	{
		return Bound;
	}
	// Bound lazily: in tests the game instance is attached after the world (and its subsystems) exist.
	UWorld* World = GetWorld();
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	UTAProjectSubsystem* Project = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
	if (Project)
	{
		BoundProject = Project;
		ProjectChangedHandle = Project->OnProjectChanged.AddUObject(this, &UTAComponentService::HandleProjectChanged);
	}
	return Project;
}

void UTAComponentService::HandleProjectChanged(ETAChangeKind Kind)
{
	if (BatchDepth > 0 && (Kind == ETAChangeKind::Components || Kind == ETAChangeKind::Location || Kind == ETAChangeKind::ProjectLoaded))
	{
		bBatchDirty = true;
		return;
	}
	switch (Kind)
	{
	case ETAChangeKind::Components:
		Reconcile(false);
		break;
	case ETAChangeKind::Location:
	case ETAChangeKind::ProjectLoaded:
		// The geo -> world mapping may have moved: re-place everything.
		Reconcile(true);
		break;
	default:
		break;
	}
}

void UTAComponentService::SetGeoToWorldOverrideForTest(TFunction<FVector(const FTAGeoPoint&)> InOverride)
{
	GeoToWorldOverride = MoveTemp(InOverride);
}

bool UTAComponentService::CanProject() const
{
	if (GeoToWorldOverride)
	{
		return true;
	}
	const UWorld* World = GetWorld();
	const UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	return Geo && Geo->IsMapReady();
}

bool UTAComponentService::ProjectPoint(const FTAGeoPoint& Point, FVector& OutWorld) const
{
	if (GeoToWorldOverride)
	{
		OutWorld = GeoToWorldOverride(Point);
		return true;
	}
	const UWorld* World = GetWorld();
	const UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	if (!Geo || !Geo->IsMapReady())
	{
		return false;
	}
	OutWorld = Geo->GeoToWorld(Point);
	return true;
}

void UTAComponentService::ScheduleRetry()
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld())
	{
		return;
	}
	bRetryForceRebuild = true;
	if (!World->GetTimerManager().IsTimerActive(RetryHandle))
	{
		World->GetTimerManager().SetTimer(RetryHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			Reconcile(bRetryForceRebuild);
		}), TAComponentServicePrivate::MapRetrySeconds, false);
	}
}

void UTAComponentService::PublishBuildingFootprints() const
{
	const UWorld* World = GetWorld();
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	const UTAProjectSubsystem* Project = BoundProject.Get();
	if (!Geo || !Project)
	{
		return;
	}
	// Visible Buildings only, with a real outline: a hidden or degenerate one hides nothing.
	TArray<TArray<FTAGeoPoint>> Rings;
	for (const FTAPlacedComponent& C : Project->GetProject().Components)
	{
		if (C.Type != ETAComponentType::Building || !C.bVisible || C.Points.Num() < 3)
		{
			continue;
		}
		bool bValid = true;
		for (const FTAGeoPoint& P : C.Points)
		{
			bValid &= UTAGeoSubsystem::IsValidLatLon(P.Lat, P.Lon);
		}
		if (bValid)
		{
			Rings.Add(C.Points);
		}
	}
	Geo->SetHiddenBuildingFootprints(Rings);
}

uint32 UTAComponentService::GetElevationRevision() const
{
	const UTAElevationService* Elevation = BoundElevation.Get();
	return Elevation ? Elevation->GetRevision() : 0u;
}

void UTAComponentService::HandleElevationChanged()
{
	// Cached placements and ground heights carry the revision they were made with, so this re-places what moved. It is a heavy pass (a line
	// trace per component), so it is held back while suspended (cinematics) and at most one runs every 3 seconds.
	const double Now = FPlatformTime::Seconds();
	const bool bRunning = GetWorld() && GetWorld()->IsGameWorld(); // the debounce is for a running game (tests change the terrain twice in a row and expect two re-places)
	if (bElevationSuspended || (bRunning && Now - LastElevationReconcile < 3.0))
	{
		bElevationPending = true;
		if (!bElevationSuspended) { ScheduleElevationCatchUp(); }
		return;
	}
	LastElevationReconcile = Now;
	bElevationPending = false;
	Reconcile(false);
}

void UTAComponentService::ScheduleElevationCatchUp()
{
	UWorld* World = GetWorld();
	if (!World || World->GetTimerManager().IsTimerActive(ElevationCatchUpHandle)) { return; }
	World->GetTimerManager().SetTimer(ElevationCatchUpHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		if (bElevationPending && !bElevationSuspended) { HandleElevationChanged(); }
	}), 3.1f, false);
}

void UTAComponentService::SetElevationReconcileSuspended(bool bSuspended)
{
	bElevationSuspended = bSuspended;
	if (!bSuspended && bElevationPending)
	{
		bElevationPending = false;
		LastElevationReconcile = FPlatformTime::Seconds();
		Reconcile(false);
	}
}

bool UTAComponentService::TraceGroundZ(const FVector& Reference, const TArray<const AActor*>& Ignore, double& OutZ) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	// From 500 m above to 2 km below the reference: covers Doha's terrain and the 3D tiles.
	const FVector Start = Reference + FVector(0, 0, 50000.0);
	const FVector End = Reference - FVector(0, 0, 200000.0);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(TAComponentGround), true);
	Params.AddIgnoredActors(Ignore);
	FHitResult Hit;
	if (World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params))
	{
		OutZ = Hit.Location.Z;
		return true;
	}
	return false;
}

bool UTAComponentService::SampleGroundZ(const FTAGeoPoint& Geo, double ReferenceZ, double WorldX, double WorldY, EGroundKind Kind,
	const TArray<const AActor*>& Ignore, double& OutZ) const
{
	double DemZ = 0.0;
	bool bDem = false;
	if (const UWorld* World = GetWorld())
	{
		if (UTAElevationService* Elevation = World->GetSubsystem<UTAElevationService>())
		{
			Elevation->Request(Geo.Lat, Geo.Lon); // starts watching on first use
			double Alt = 0.0;
			FVector Projected;
			if (Elevation->TryGetGroundAlt(Geo.Lat, Geo.Lon, Alt) && ProjectPoint({ Geo.Lat, Geo.Lon, Alt }, Projected))
			{
				DemZ = Projected.Z;
				bDem = FMath::IsFinite(DemZ);
			}
		}
	}
	double TraceZ = 0.0;
	const bool bTrace = TraceGroundZ(FVector(WorldX, WorldY, ReferenceZ), Ignore, TraceZ);

	if (bDem && bTrace)
	{
		constexpr double RoofMarginCm = 800.0;   // a hit this far above the elevation is a roof, not ground
		constexpr double MismatchCm = 2000.0;    // an elevation this far above what is rendered cannot be right
		if (DemZ > TraceZ + MismatchCm)
		{
			if (!bWarnedElevationMismatch)
			{
				bWarnedElevationMismatch = true;
				UE_LOG(LogTwinArchitect, Warning, TEXT("Elevation: ArcGIS elevation is %.0f m above the rendered terrain here; ignoring the elevation data (run ta.elev to compare)."),
					(DemZ - TraceZ) / 100.0);
			}
			OutZ = TraceZ;
			return true;
		}
		if (Kind == EGroundKind::Terrain && TraceZ > DemZ + RoofMarginCm)
		{
			OutZ = DemZ;
			return true;
		}
		OutZ = FMath::Max(DemZ, TraceZ); // never below either: the rendered mesh can sit a little above the elevation data
		return true;
	}
	if (bDem)
	{
		OutZ = DemZ;
		return true;
	}
	if (bTrace)
	{
		OutZ = TraceZ;
		return true;
	}
	return false;
}

ATAComponentActor* UTAComponentService::SyncActor(const FTAPlacedComponent& Data, bool bForceRebuild)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	const bool bLine = FTAComponentMeshBuilder::IsLineType(Data.Type);

	// Geo -> world for the drawn vertices. A hand-edited project file can hold NaN or out-of-range coordinates: such a
	// component is simply not drawn (it stays in the project), instead of feeding NaN into the meshing.
	TArray<FVector> WorldPts;
	WorldPts.Reserve(Data.Points.Num());
	for (const FTAGeoPoint& P : Data.Points)
	{
		FVector W;
		if (!UTAGeoSubsystem::IsValidLatLon(P.Lat, P.Lon) || !FMath::IsFinite(P.Alt) || !ProjectPoint(P, W)
			|| !FMath::IsFinite(W.X) || !FMath::IsFinite(W.Y) || !FMath::IsFinite(W.Z))
		{
			return nullptr;
		}
		WorldPts.Add(W);
	}
	if (WorldPts.Num() == 0)
	{
		return nullptr;
	}

	// The placement (origin, local points, ground grid) changes only with the points or the elevation data: cache it, so an
	// unrelated project change does not re-sample hundreds of ground points per component.
	uint32 PointsHash = 0;
	for (const FTAGeoPoint& P : Data.Points)
	{
		const double Values[3] = { P.Lat, P.Lon, P.Alt };
		PointsHash = FCrc::MemCrc32(Values, sizeof(Values), PointsHash);
	}
	const uint32 Revision = GetElevationRevision();
	FPlacementCache* Cached = PlacementCache.Find(Data.Id);
	if (!Cached || bForceRebuild || Cached->PointsHash != PointsHash || Cached->ElevationRevision != Revision)
	{
		FPlacementCache Fresh;
		Fresh.PointsHash = PointsHash;
		Fresh.ElevationRevision = Revision;

		const TArray<const AActor*> Ignore = GetGroundIgnoreActors();
		const FTAGeoFrame Frame = FTAGeoFrame::Make(Data.Points[0],
			[this](const FTAGeoPoint& P, FVector& W) { return ProjectPoint(P, W); });

		// Lines are resampled every ~5 m and each sample is dropped onto the ground (card 36).
		TArray<FVector> Pts = WorldPts;
		if (bLine)
		{
			TArray<FVector> InM;
			InM.Reserve(WorldPts.Num());
			for (const FVector& W : WorldPts)
			{
				InM.Add(W / 100.0);
			}
			const TArray<FVector> Resampled = FTAComponentMeshBuilder::ResamplePolyline(InM, FTAComponentMeshBuilder::LineSampleStepM);
			Pts.Reset(Resampled.Num());
			for (const FVector& M : Resampled)
			{
				FVector W = M * 100.0;
				double GroundZ = 0.0;
				if (SampleGroundZ(Frame.At(W.X, W.Y), W.Z, W.X, W.Y, EGroundKind::Terrain, Ignore, GroundZ))
				{
					W.Z = GroundZ;
				}
				Pts.Add(W);
			}
		}

		FVector Origin = FVector::ZeroVector;
		double MinZ = TNumericLimits<double>::Max();
		for (const FVector& W : Pts)
		{
			Origin += W;
			MinZ = FMath::Min(MinZ, W.Z);
		}
		Origin /= static_cast<double>(Pts.Num());
		Origin.Z = MinZ;

		// Areas: sample the ground on a grid under the outline, so a garden / plaza can follow it and a building can start
		// at the lowest ground (before, they sat flat at the lowest drawn vertex and the terrain between rose through them).
		if (!bLine)
		{
			FVector2D BMin(TNumericLimits<double>::Max(), TNumericLimits<double>::Max());
			FVector2D BMax(-TNumericLimits<double>::Max(), -TNumericLimits<double>::Max());
			for (const FVector& W : Pts)
			{
				const FVector2D L((W.X - Origin.X) / 100.0, (W.Y - Origin.Y) / 100.0);
				BMin = FVector2D(FMath::Min(BMin.X, L.X), FMath::Min(BMin.Y, L.Y));
				BMax = FVector2D(FMath::Max(BMax.X, L.X), FMath::Max(BMax.Y, L.Y));
			}
			const double BoundsArea = (BMax.X - BMin.X) * (BMax.Y - BMin.Y);
			FTATerrainField Field = FTATerrainField::MakeGrid(BMin, BMax, FMath::Sqrt(FMath::Max(BoundsArea, 1.0) / 200.0));

			TArray<double> NodeZ;
			TArray<bool> NodeKnown;
			NodeZ.Init(0.0, Field.NodeCount());
			NodeKnown.Init(false, Field.NodeCount());
			int32 KnownCount = 0;
			double MinGround = TNumericLimits<double>::Max();
			for (int32 Y = 0; Y < Field.NumY; ++Y)
			{
				for (int32 X = 0; X < Field.NumX; ++X)
				{
					const FVector2D L = Field.NodePosition(X, Y);
					const double Wx = Origin.X + L.X * 100.0;
					const double Wy = Origin.Y + L.Y * 100.0;
					double GroundZ = 0.0;
					if (SampleGroundZ(Frame.At(Wx, Wy), Origin.Z, Wx, Wy, EGroundKind::Terrain, Ignore, GroundZ))
					{
						const int32 Index = Field.NodeIndex(X, Y);
						NodeZ[Index] = GroundZ;
						NodeKnown[Index] = true;
						++KnownCount;
						MinGround = FMath::Min(MinGround, GroundZ);
					}
				}
			}
			for (const FVector& W : Pts) // the drawn corners count for the lowest ground too
			{
				double GroundZ = 0.0;
				if (SampleGroundZ(Frame.At(W.X, W.Y), Origin.Z, W.X, W.Y, EGroundKind::Terrain, Ignore, GroundZ))
				{
					MinGround = FMath::Min(MinGround, GroundZ);
				}
			}

			// Use the grid once most of it is known; a partly loaded one would make a lumpy mesh that then jumps.
			if (KnownCount > 0 && KnownCount * 10 >= Field.NodeCount() * 6)
			{
				double Sum = 0.0;
				for (int32 i = 0; i < NodeZ.Num(); ++i)
				{
					Sum += NodeKnown[i] ? NodeZ[i] : 0.0;
				}
				const double Mean = Sum / KnownCount;
				Origin.Z = MinGround;
				for (int32 i = 0; i < NodeZ.Num(); ++i)
				{
					Field.Heights[i] = static_cast<float>(((NodeKnown[i] ? NodeZ[i] : Mean) - Origin.Z) / 100.0);
				}
				Fresh.Field = MoveTemp(Field);
				Fresh.bField = true;
			}
		}

		Fresh.Origin = Origin;
		Fresh.LocalPointsM.Reserve(Pts.Num());
		for (const FVector& W : Pts)
		{
			// Only lines use the local Z (their ground heights); an area's outline is flat.
			Fresh.LocalPointsM.Add(FVector((W.X - Origin.X) / 100.0, (W.Y - Origin.Y) / 100.0, bLine ? (W.Z - Origin.Z) / 100.0 : 0.0));
		}
		Cached = &PlacementCache.Add(Data.Id, MoveTemp(Fresh));
	}

	const FVector Origin = Cached->Origin;
	const TArray<FVector>& LocalPointsM = Cached->LocalPointsM;

	TObjectPtr<ATAComponentActor>* Found = Actors.Find(Data.Id);
	ATAComponentActor* Actor = Found ? Found->Get() : nullptr;
	if (!IsValid(Actor))
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.ObjectFlags |= RF_Transient;
		Actor = World->SpawnActor<ATAComponentActor>(ATAComponentActor::StaticClass(), FTransform(Origin), Params);
		if (!Actor)
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("Component actor spawn failed for %s"), *Data.Name);
			return nullptr;
		}
		Actors.Add(Data.Id, Actor);
		bForceRebuild = true;
	}
	else if (!Actor->GetActorLocation().Equals(Origin, 1.0))
	{
		Actor->SetActorLocation(Origin);
	}
	Actor->ApplyComponent(Data, LocalPointsM, Cached->bField ? &Cached->Field : nullptr, bForceRebuild);
	Actor->SetSelected(HighlightedId.IsValid() && Data.Id == HighlightedId);
	return Actor;
}

void UTAComponentService::Reconcile(bool bForceRebuild)
{
	UTAProjectSubsystem* Project = GetProjectSubsystem();
	if (!Project)
	{
		return;
	}
	if (!CanProject())
	{
		// Keep what exists; place everything once the map is ready.
		ScheduleRetry();
		return;
	}
	bRetryForceRebuild = false;
	if (bForceRebuild)
	{
		PointGroundCache.Reset();
		PlacementCache.Reset();
	}

	TSet<FGuid> Live;
	TSet<FGuid> LivePoints;
	TSet<FGuid> LiveModels;
	TArray<FTAPointPlacement> Points;
	for (const FTAPlacedComponent& Data : Project->GetProject().Components)
	{
		if (!IsSupportedType(Data.Type))
		{
			continue;
		}
		if (Data.Type == ETAComponentType::Model)
		{
			// BT-52: one actor per model placement (the library caches the parsed mesh, the actor holds its own copy).
			LiveModels.Add(Data.Id);
			LivePoints.Add(Data.Id); // keeps its ground-height cache entry
			SyncModel(Data, bForceRebuild);
			continue;
		}
		if (FTAPointComponentParts::IsPointType(Data.Type))
		{
			// Points are instanced in one layer (card 37), not one actor each.
			FTAPointPlacement P;
			P.Data = Data;
			if (PlacePoint(Data, P.WorldLocation))
			{
				LivePoints.Add(Data.Id);
				Points.Add(MoveTemp(P));
			}
			continue;
		}
		Live.Add(Data.Id);
		SyncActor(Data, bForceRebuild);
	}

	for (auto It = PointGroundCache.CreateIterator(); It; ++It)
	{
		if (!LivePoints.Contains(It.Key()))
		{
			It.RemoveCurrent();
		}
	}
	if (Points.Num() > 0 || IsValid(PointLayer))
	{
		if (!IsValid(PointLayer))
		{
			if (UWorld* World = GetWorld())
			{
				FActorSpawnParameters Params;
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				Params.ObjectFlags |= RF_Transient;
				PointLayer = World->SpawnActor<ATAPointComponentLayer>(ATAPointComponentLayer::StaticClass(), FTransform::Identity, Params);
				if (PointLayer)
				{
					PointLayer->SetSelectedId(HighlightedId);
				}
			}
		}
		if (IsValid(PointLayer))
		{
			PointLayer->Rebuild(Points);
		}
	}

	for (auto It = PlacementCache.CreateIterator(); It; ++It)
	{
		if (!Live.Contains(It.Key()))
		{
			It.RemoveCurrent();
		}
	}
	PublishBuildingFootprints();
	for (auto It = Actors.CreateIterator(); It; ++It)
	{
		if (!Live.Contains(It.Key()) || !IsValid(It.Value()))
		{
			if (IsValid(It.Value()))
			{
				It.Value()->Destroy();
			}
			It.RemoveCurrent();
		}
	}
	for (auto It = ModelActors.CreateIterator(); It; ++It)
	{
		if (!LiveModels.Contains(It.Key()) || !IsValid(It.Value()))
		{
			if (IsValid(It.Value()))
			{
				It.Value()->Destroy();
			}
			It.RemoveCurrent();
		}
	}
}

ATAModelActor* UTAComponentService::SyncModel(const FTAPlacedComponent& Data, bool bForceRebuild)
{
	UWorld* World = GetWorld();
	FVector Ground;
	if (!World || !PlacePoint(Data, Ground))
	{
		// No usable position (e.g. the point was edited to NaN): drop a stale actor instead of leaving it where it was.
		if (TObjectPtr<ATAModelActor>* Stale = ModelActors.Find(Data.Id))
		{
			if (IsValid(Stale->Get()))
			{
				(*Stale)->Destroy();
			}
			ModelActors.Remove(Data.Id);
		}
		return nullptr;
	}

	TObjectPtr<ATAModelActor>* Found = ModelActors.Find(Data.Id);
	ATAModelActor* Actor = Found ? Found->Get() : nullptr;

	// A placement edit (move, yaw, scale, colour ...) on an actor that already shows its model must not touch the library:
	// the library keeps only 4 parsed models, so reloading here would re-parse files on every project change.
	if (IsValid(Actor) && !bForceRebuild && Actor->IsShowingModel(Data.ModelId))
	{
		if (!Actor->GetActorLocation().Equals(Ground, 1.0))
		{
			Actor->SetActorLocation(Ground);
		}
		Actor->UpdatePlacement(Data);
		Actor->SetSelected(HighlightedId.IsValid() && Data.Id == HighlightedId);
		return Actor;
	}

	// A missing or unreadable model gives a null mesh: the actor then shows the red placeholder.
	TSharedPtr<const FTAGltfModel> Model;
	if (UGameInstance* GI = World->GetGameInstance())
	{
		if (UTAModelLibrary* Library = GI->GetSubsystem<UTAModelLibrary>())
		{
			Model = Library->LoadModel(Data.ModelId);
		}
	}
	if (!IsValid(Actor))
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.ObjectFlags |= RF_Transient;
		Actor = World->SpawnActor<ATAModelActor>(ATAModelActor::StaticClass(), FTransform(Ground), Params);
		if (!Actor)
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("Model actor spawn failed for %s"), *Data.Name);
			return nullptr;
		}
		ModelActors.Add(Data.Id, Actor);
	}
	else if (!Actor->GetActorLocation().Equals(Ground, 1.0))
	{
		Actor->SetActorLocation(Ground);
	}
	Actor->ApplyPlacement(Data, Model);
	Actor->SetSelected(HighlightedId.IsValid() && Data.Id == HighlightedId);
	return Actor;
}

float UTAComponentService::SuggestPlacementScale(const FVector& SizeM)
{
	const double Extent = FMath::Max3(SizeM.X, SizeM.Y, SizeM.Z);
	if (!(Extent > 0.0) || !FMath::IsFinite(Extent))
	{
		return 1.f;
	}
	double Scale = 1.0;
	if (Extent < MinPlacedExtentM)
	{
		Scale = MinPlacedExtentM / Extent;
	}
	else if (Extent > MaxPlacedExtentM)
	{
		Scale = MaxPlacedExtentM / Extent;
	}
	return static_cast<float>(FMath::Clamp(Scale, static_cast<double>(MinModelScale), static_cast<double>(MaxModelScale)));
}

FGuid UTAComponentService::CreateModelFromDraw(const FString& ModelId, const FTAGeoPoint& Point, bool bShowToast)
{
	UTAProjectSubsystem* Project = GetProjectSubsystem();
	UWorld* World = GetWorld();
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	UTAModelLibrary* Library = GI ? GI->GetSubsystem<UTAModelLibrary>() : nullptr;
	const FTAModelEntry* Entry = Library ? Library->Find(ModelId) : nullptr;
	if (!Project || !Entry)
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("CreateModelFromDraw: the model is not in the library."));
		return FGuid();
	}
	if (!UTAGeoSubsystem::IsValidLatLon(Point.Lat, Point.Lon))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("CreateModelFromDraw: rejected an out-of-range point."));
		return FGuid();
	}

	// "<Model name> N", N one above the highest existing number for that name.
	const FString Prefix = Entry->Name + TEXT(" ");
	int32 Highest = 0;
	for (const FTAPlacedComponent& Item : Project->GetProject().Components)
	{
		if (Item.Type == ETAComponentType::Model && Item.Name.StartsWith(Prefix))
		{
			const FString Suffix = Item.Name.RightChop(Prefix.Len());
			if (Suffix.IsNumeric())
			{
				Highest = FMath::Max(Highest, FCString::Atoi(*Suffix));
			}
		}
	}

	FTAPlacedComponent Data;
	Data.Id = FGuid::NewGuid();
	Data.Type = ETAComponentType::Model;
	Data.Name = FString::Printf(TEXT("%s %d"), *Entry->Name, Highest + 1).Left(64);
	Data.Points = { Point };
	Data.ModelId = ModelId;
	Data.Scale = SuggestPlacementScale(Entry->SizeM);
	Data.Height = 0.f;
	Data.Width = 0.f;
	Data.Colour = FLinearColor::White;
	Data.Opacity = 1.f;
	Data.bVisible = true;
	Project->AddComponent(Data); // -> HandleProjectChanged(Components) -> actor spawned

	UE_LOG(LogTwinArchitect, Log, TEXT("Model placed: %s (scale %.2f)"), *Data.Name, Data.Scale);
	if (bShowToast)
	{
		if (UTAToastSubsystem* Toasts = GI->GetSubsystem<UTAToastSubsystem>())
		{
			Toasts->Show(FString::Printf(TEXT("Placed %s — move, rotate or scale it under \"Placed components\"."), *Data.Name), ETAToastKind::Success);
		}
	}
	return Data.Id;
}

bool UTAComponentService::SetComponentScale(const FGuid& Id, float Scale)
{
	bool bIsModel = false;
	const bool bOk = ModifyComponent(Id, [Scale, &bIsModel](FTAPlacedComponent& C)
	{
		bIsModel = (C.Type == ETAComponentType::Model);
		if (bIsModel && FMath::IsFinite(Scale))
		{
			C.Scale = FMath::Clamp(Scale, MinModelScale, MaxModelScale);
		}
	});
	return bOk && bIsModel;
}

ATAModelActor* UTAComponentService::FindModelActor(const FGuid& Id) const
{
	const TObjectPtr<ATAModelActor>* Found = ModelActors.Find(Id);
	return (Found && IsValid(*Found)) ? Found->Get() : nullptr;
}

int32 UTAComponentService::GetModelActorCount() const
{
	int32 Count = 0;
	for (const TPair<FGuid, TObjectPtr<ATAModelActor>>& Pair : ModelActors)
	{
		Count += IsValid(Pair.Value) ? 1 : 0;
	}
	return Count;
}

void UTAComponentService::BeginBatch()
{
	++BatchDepth;
}

void UTAComponentService::EndBatch()
{
	if (BatchDepth <= 0)
	{
		return;
	}
	if (--BatchDepth == 0 && bBatchDirty)
	{
		bBatchDirty = false;
		Reconcile(false);
	}
}

TArray<const AActor*> UTAComponentService::GetGroundIgnoreActors() const
{
	TArray<const AActor*> Ignore;
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<ATAComponentActor> It(World); It; ++It) { Ignore.Add(*It); }
		for (TActorIterator<ATABuildingActor> It(World); It; ++It) { Ignore.Add(*It); }
		for (TActorIterator<ATAPointComponentLayer> It(World); It; ++It) { Ignore.Add(*It); }
		for (TActorIterator<ATAModelActor> It(World); It; ++It) { Ignore.Add(*It); }
	}
	return Ignore;
}

bool UTAComponentService::PlacePoint(const FTAPlacedComponent& Data, FVector& OutWorld)
{
	if (Data.Points.Num() == 0)
	{
		return false;
	}
	const FTAGeoPoint& Geo = Data.Points[0];
	// A hand-edited project file can hold NaN or out-of-range coordinates: such a component is simply not drawn.
	if (!UTAGeoSubsystem::IsValidLatLon(Geo.Lat, Geo.Lon) || !FMath::IsFinite(Geo.Alt))
	{
		return false;
	}
	const uint32 Revision = GetElevationRevision();
	if (const FPointGroundCache* Cached = PointGroundCache.Find(Data.Id))
	{
		if (Cached->Geo.Lat == Geo.Lat && Cached->Geo.Lon == Geo.Lon && Cached->Geo.Alt == Geo.Alt && Cached->ElevationRevision == Revision)
		{
			OutWorld = Cached->World;
			return true;
		}
	}
	if (!ProjectPoint(Geo, OutWorld))
	{
		return false;
	}
	// The ground under the point: ArcGIS elevation and terrain collision, never below either. Without either, the altitude of
	// the picked point stays.
	double GroundZ = 0.0;
	if (SampleGroundZ(Geo, OutWorld.Z, OutWorld.X, OutWorld.Y, EGroundKind::Surface, GetGroundIgnoreActors(), GroundZ))
	{
		OutWorld.Z = GroundZ;
	}
	FPointGroundCache Entry;
	Entry.Geo = Geo;
	Entry.World = OutWorld;
	Entry.ElevationRevision = Revision;
	PointGroundCache.Add(Data.Id, Entry);
	return true;
}

bool UTAComponentService::FindComponentIdFromHit(const FHitResult& Hit, FGuid& OutId) const
{
	if (const ATAComponentActor* Actor = Cast<ATAComponentActor>(Hit.GetActor()))
	{
		OutId = Actor->GetComponentId();
		return OutId.IsValid();
	}
	if (const ATAModelActor* ModelActor = Cast<ATAModelActor>(Hit.GetActor()))
	{
		OutId = ModelActor->GetComponentId();
		return OutId.IsValid();
	}
	return FindPointComponentId(Hit.GetComponent(), Hit.Item, OutId);
}

void UTAComponentService::SetHighlightedId(const FGuid& Id)
{
	HighlightedId = Id;
	for (const TPair<FGuid, TObjectPtr<ATAComponentActor>>& Pair : Actors)
	{
		if (IsValid(Pair.Value))
		{
			Pair.Value->SetSelected(Id.IsValid() && Pair.Key == Id);
		}
	}
	for (const TPair<FGuid, TObjectPtr<ATAModelActor>>& Pair : ModelActors)
	{
		if (IsValid(Pair.Value))
		{
			Pair.Value->SetSelected(Id.IsValid() && Pair.Key == Id);
		}
	}
	if (IsValid(PointLayer))
	{
		PointLayer->SetSelectedId(Id);
	}
}

bool UTAComponentService::GetComponentBounds(const FGuid& Id, FBox& OutBounds) const
{
	if (const ATAComponentActor* Actor = FindActor(Id))
	{
		OutBounds = Actor->GetComponentsBoundingBox(true);
		return OutBounds.IsValid != 0;
	}
	if (const ATAModelActor* ModelActor = FindModelActor(Id))
	{
		OutBounds = ModelActor->GetComponentsBoundingBox(true);
		return OutBounds.IsValid != 0;
	}
	return IsValid(PointLayer) && PointLayer->GetPlacementBounds(Id, OutBounds);
}

bool UTAComponentService::FindPointComponentId(const UPrimitiveComponent* HitComponent, int32 Item, FGuid& OutId) const
{
	return IsValid(PointLayer) && PointLayer->FindComponentId(HitComponent, Item, OutId);
}

FGuid UTAComponentService::CreateFromDraw(ETAComponentType Type, const TArray<FTAGeoPoint>& Points, bool bShowToast)
{
	UTAProjectSubsystem* Project = GetProjectSubsystem();
	if (!Project)
	{
		return FGuid();
	}
	if (Type == ETAComponentType::Model)
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("CreateFromDraw: a model needs a library id - use CreateModelFromDraw."));
		return FGuid();
	}
	if (!IsSupportedType(Type))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("CreateFromDraw: %s is not supported yet (card 37)."),
			*FTAComponentMeshBuilder::GetNamePrefix(Type));
		return FGuid();
	}
	const bool bLine = FTAComponentMeshBuilder::IsLineType(Type);
	const bool bPoint = FTAPointComponentParts::IsPointType(Type);
	const int32 MinPoints = bPoint ? 1 : (bLine ? 2 : 3);
	if (Points.Num() < MinPoints)
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("CreateFromDraw: %s needs at least %d points (got %d)."),
			bPoint ? TEXT("a point") : (bLine ? TEXT("a line") : TEXT("an area")), MinPoints, Points.Num());
		return FGuid();
	}
	for (const FTAGeoPoint& P : Points)
	{
		if (!UTAGeoSubsystem::IsValidLatLon(P.Lat, P.Lon))
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("CreateFromDraw: rejected an out-of-range vertex."));
			return FGuid();
		}
	}

	FTAPlacedComponent Data;
	Data.Id = FGuid::NewGuid();
	Data.Type = Type;
	Data.Name = FTAComponentMeshBuilder::MakeAutoName(Type, Project->GetProject().Components);
	Data.Points = bPoint ? TArray<FTAGeoPoint>{ Points[0] } : Points; // one click = one placement
	Data.Height = Type == ETAComponentType::Building ? FTAComponentMeshBuilder::DefaultBuildingHeightM : 0.f;
	Data.Width = FTAComponentMeshBuilder::GetDefaultWidth(Type);
	Data.Colour = FTAComponentMeshBuilder::GetDefaultColour(Type);
	if (Type == ETAComponentType::Vehicles)
	{
		// Card 37: a seeded body colour, parked along camera-right (the vehicle's +X points to the screen's right).
		Data.Colour = FTAPointComponentParts::GetVehicleColour(FTAComponentMeshBuilder::SeedFromGuid(Data.Id));
		const UWorld* World = GetWorld();
		const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (PC && PC->PlayerCameraManager)
		{
			Data.YawDeg = FMath::Fmod(PC->PlayerCameraManager->GetCameraRotation().Yaw + 90.f + 360.f, 360.f);
		}
	}
	Data.Opacity = 1.f;
	Data.bVisible = true;
	Project->AddComponent(Data); // -> HandleProjectChanged(Components) -> actor spawned

	UE_LOG(LogTwinArchitect, Log, TEXT("Component added: %s (%d points)"), *Data.Name, Data.Points.Num());
	if (UWorld* World = bShowToast ? GetWorld() : nullptr)
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UTAToastSubsystem* Toasts = GI->GetSubsystem<UTAToastSubsystem>())
			{
				Toasts->Show(TAComponentServicePrivate::GetAddedToast(Type), ETAToastKind::Success);
			}
		}
	}
	return Data.Id;
}

bool UTAComponentService::ModifyComponent(const FGuid& Id, TFunctionRef<void(FTAPlacedComponent&)> Edit)
{
	UTAProjectSubsystem* Project = GetProjectSubsystem();
	if (!Project)
	{
		return false;
	}
	const FTAPlacedComponent* Existing = Project->GetProject().Components.FindByPredicate(
		[&Id](const FTAPlacedComponent& Item) { return Item.Id == Id; });
	if (!Existing)
	{
		return false;
	}
	FTAPlacedComponent Copy = *Existing;
	Edit(Copy);
	return Project->UpdateComponent(Copy);
}

bool UTAComponentService::SetComponentHeight(const FGuid& Id, float HeightM)
{
	return ModifyComponent(Id, [HeightM](FTAPlacedComponent& C)
	{
		C.Height = FTAComponentMeshBuilder::ClampBuildingHeight(HeightM);
	});
}

bool UTAComponentService::SetComponentWidth(const FGuid& Id, float WidthM)
{
	bool bIsLine = false;
	const bool bOk = ModifyComponent(Id, [WidthM, &bIsLine](FTAPlacedComponent& C)
	{
		bIsLine = FTAComponentMeshBuilder::IsLineType(C.Type);
		if (bIsLine)
		{
			C.Width = FTAComponentMeshBuilder::ClampWidth(C.Type, WidthM);
		}
	});
	return bOk && bIsLine;
}

bool UTAComponentService::IsSupportedType(ETAComponentType Type)
{
	return FTAComponentMeshBuilder::IsAreaType(Type) || FTAComponentMeshBuilder::IsLineType(Type)
		|| FTAPointComponentParts::IsPointType(Type) || Type == ETAComponentType::Model;
}

bool UTAComponentService::SetComponentYaw(const FGuid& Id, float YawDeg)
{
	bool bIsPoint = false;
	const bool bOk = ModifyComponent(Id, [YawDeg, &bIsPoint](FTAPlacedComponent& C)
	{
		bIsPoint = FTAPointComponentParts::IsPointType(C.Type) || C.Type == ETAComponentType::Model; // a model turns like a point
		if (bIsPoint)
		{
			C.YawDeg = FMath::Fmod(FMath::Fmod(YawDeg, 360.f) + 360.f, 360.f);
		}
	});
	return bOk && bIsPoint;
}

bool UTAComponentService::SetComponentOpacity(const FGuid& Id, float Opacity)
{
	return ModifyComponent(Id, [Opacity](FTAPlacedComponent& C) { C.Opacity = FMath::Clamp(Opacity, 0.f, 1.f); });
}

bool UTAComponentService::SetComponentColour(const FGuid& Id, const FLinearColor& Colour)
{
	return ModifyComponent(Id, [&Colour](FTAPlacedComponent& C) { C.Colour = Colour; });
}

bool UTAComponentService::SetComponentVisible(const FGuid& Id, bool bVisible)
{
	return ModifyComponent(Id, [bVisible](FTAPlacedComponent& C) { C.bVisible = bVisible; });
}

bool UTAComponentService::RenameComponent(const FGuid& Id, const FString& NewName)
{
	const FString Trimmed = NewName.TrimStartAndEnd().Left(64);
	if (Trimmed.IsEmpty())
	{
		return false;
	}
	return ModifyComponent(Id, [&Trimmed](FTAPlacedComponent& C) { C.Name = Trimmed; });
}

bool UTAComponentService::RemoveComponent(const FGuid& Id)
{
	UTAProjectSubsystem* Project = GetProjectSubsystem();
	return Project && Project->RemoveComponent(Id);
}

ATAComponentActor* UTAComponentService::FindActor(const FGuid& Id) const
{
	const TObjectPtr<ATAComponentActor>* Found = Actors.Find(Id);
	return (Found && IsValid(*Found)) ? Found->Get() : nullptr;
}

int32 UTAComponentService::GetActorCount() const
{
	int32 Count = 0;
	for (const TPair<FGuid, TObjectPtr<ATAComponentActor>>& Pair : Actors)
	{
		Count += IsValid(Pair.Value) ? 1 : 0;
	}
	return Count;
}
