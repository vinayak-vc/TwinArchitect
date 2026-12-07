#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Core/TAProjectTypes.h"
#include "Components/TATerrainField.h"
#include "TAComponentService.generated.h"

class ATAComponentActor;
class ATAModelActor;
class ATAPointComponentLayer;
class UTAProjectSubsystem;
class UTAElevationService;

/**
 * Placed components in the scene (BT-40, card 35; lines BT-41 / card 36; points BT-42 / card 37; card 39 builds on it).
 *
 * The project (UTAProjectSubsystem::GetProject().Components) is the single source of truth. Every edit goes
 * through the project; this service reconciles the scene to it on each Components / Location / load change:
 * one ATAComponentActor per component, spawned, updated or destroyed as needed. Save / load and undo
 * therefore only need the project data.
 *
 * Draw tool hookup (AG, BT-9): ATAPlayerController::HandleDrawFinished -> CreateFromDraw(SelectedType, Vertices).
 */
UCLASS()
class TWINARCHITECT_API UTAComponentService : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	/**
	 * Creates a component from a finished drawing: auto-named ("Building 1"), default colour / height, stored in
	 * the project (which spawns its actor), plus the card's toast. Area types need a valid polygon (3+ points).
	 * Line types (Road / Waterway / Pedestrian) need 2+ points and get their default width.
	 * Point types (Trees / Vehicles / POI / Street Light, card 37) take one point (extra points are ignored);
	 * a vehicle faces camera-right by default.
	 * Returns an invalid FGuid for an unsupported type or a degenerate shape.
	 */
	FGuid CreateFromDraw(ETAComponentType Type, const TArray<FTAGeoPoint>& Points, bool bShowToast = true);

	// ---- 3D models (BT-52) ----
	/** A placed model keeps its real size unless that is unusable on a city map: its largest side is brought into this range. */
	static constexpr float MinPlacedExtentM = 3.f;
	static constexpr float MaxPlacedExtentM = 300.f;
	static constexpr float MinModelScale = 0.01f;
	static constexpr float MaxModelScale = 1000.f;

	/** Scale a freshly placed model gets: 1 when its largest side is 3-300 m, else the factor that brings it to the nearer limit. */
	static float SuggestPlacementScale(const FVector& SizeM);

	/**
	 * Places a library model at a geo point (one click = one placement). Named "<model name> N", scaled by
	 * SuggestPlacementScale, stored in the project like any component (so save / load / undo / the tools just work).
	 * Invalid FGuid for an unknown library id or an out-of-range point.
	 */
	FGuid CreateModelFromDraw(const FString& ModelId, const FTAGeoPoint& Point, bool bShowToast = true);

	/** Model scale (clamped MinModelScale..MaxModelScale). False for an unknown id or a non-model component. */
	bool SetComponentScale(const FGuid& Id, float Scale);

	ATAModelActor* FindModelActor(const FGuid& Id) const;
	int32 GetModelActorCount() const;

	/**
	 * Many placements in a row (console bulk place, future paste / multi-place): the scene is reconciled once in
	 * EndBatch instead of after every component. Calls nest.
	 */
	void BeginBatch();
	void EndBatch();

	// Row controls (card 38). Each edits the project; the scene follows. Return false for an unknown Id.
	bool SetComponentHeight(const FGuid& Id, float HeightM);
	/** Line types only (card 36): clamped to the type's range. */
	bool SetComponentWidth(const FGuid& Id, float WidthM);
	bool SetComponentOpacity(const FGuid& Id, float Opacity);
	bool SetComponentColour(const FGuid& Id, const FLinearColor& Colour);
	bool SetComponentVisible(const FGuid& Id, bool bVisible);
	/** Point types only (card 39 rotate): wrapped to [0, 360). */
	bool SetComponentYaw(const FGuid& Id, float YawDeg);
	bool RenameComponent(const FGuid& Id, const FString& NewName);
	bool RemoveComponent(const FGuid& Id);

	ATAComponentActor* FindActor(const FGuid& Id) const;
	/** Area and line actors (point components live in the point layer). */
	int32 GetActorCount() const;
	/** Instanced point components (card 37); null until the first one is placed. */
	ATAPointComponentLayer* GetPointLayer() const { return PointLayer; }
	/** Placement for a picked point instance (card 39): component + instance item -> component id. */
	bool FindPointComponentId(const UPrimitiveComponent* HitComponent, int32 Item, FGuid& OutId) const;
	/** Any component (area / line actor or point instance) hit by a trace -> its id. */
	bool FindComponentIdFromHit(const FHitResult& Hit, FGuid& OutId) const;

	/** Draws one component highlighted (card 39 selection); invalid id = none. Survives rebuilds. */
	void SetHighlightedId(const FGuid& Id);
	const FGuid& GetHighlightedId() const { return HighlightedId; }
	/** World bounds of a component's scene representation (Focus). */
	bool GetComponentBounds(const FGuid& Id, FBox& OutBounds) const;

	/** Our own scene actors (components, point layer, AI building): ignored when tracing for the ground. */
	TArray<const AActor*> GetGroundIgnoreActors() const;

	/** Rebuilds the scene from the project. bForceRebuild remeshes everything (location change, load). */
	void Reconcile(bool bForceRebuild = false);

	/**
	 * Tests only: replaces GeoToWorld (no ArcGIS map in headless tests). Pass an empty function to restore it.
	 */
	void SetGeoToWorldOverrideForTest(TFunction<FVector(const FTAGeoPoint&)> InOverride);

private:
	UTAProjectSubsystem* GetProjectSubsystem();
	void HandleProjectChanged(ETAChangeKind Kind);
	bool ProjectPoint(const FTAGeoPoint& Point, FVector& OutWorld) const;
	/** Which ground wins where ArcGIS elevation and the terrain collision disagree. */
	enum class EGroundKind : uint8
	{
		/** Areas, lines: a collision hit more than 8 m above the elevation is a building roof, not ground. */
		Terrain,
		/** Points, models: whatever is highest under the point (a click on a roof stays on the roof). */
		Surface
	};

	/** Highest terrain / 3D-tile collision under (X, Y), searching 500 m above to 2 km below Reference.Z, ignoring our own actors. */
	bool TraceGroundZ(const FVector& Reference, const TArray<const AActor*>& Ignore, double& OutZ) const;

	/**
	 * World Z (cm) of the ground at a point: ArcGIS elevation (UTAElevationService, known anywhere, even where the camera
	 * is not looking) combined with the terrain collision (exact near the camera, but it changes with the tile LOD).
	 * False when neither is available; the caller then keeps the altitude of the picked point.
	 * An elevation more than 20 m above the collision is distrusted (a datum / unit mismatch would otherwise float everything).
	 */
	bool SampleGroundZ(const FTAGeoPoint& Geo, double ReferenceZ, double WorldX, double WorldY, EGroundKind Kind,
		const TArray<const AActor*>& Ignore, double& OutZ) const;

	/** The elevation service's revision (0 without one): cached ground heights are valid for one revision only. */
	uint32 GetElevationRevision() const;
	void HandleElevationChanged();
public:
	/** While suspended, elevation updates do not re-place the components (each re-place costs ~200 ms with 576 components: a hitch every time new terrain arrived during a flight). Resuming re-places once if anything changed. */
	void SetElevationReconcileSuspended(bool bSuspended);
private:
	bool bElevationSuspended = false;
	bool bElevationPending = false;
	void ScheduleElevationCatchUp();
	FTimerHandle ElevationCatchUpHandle;
	double LastElevationReconcile = 0.0;

	/** Tells the map where the user's buildings stand, so the city's own buildings under them can be hidden. */
	void PublishBuildingFootprints() const;
	static bool IsSupportedType(ETAComponentType Type);
	bool CanProject() const;
	void ScheduleRetry();
	bool ModifyComponent(const FGuid& Id, TFunctionRef<void(FTAPlacedComponent&)> Edit);
	ATAComponentActor* SyncActor(const FTAPlacedComponent& Data, bool bForceRebuild);
	/** bForceRebuild re-reads the model from the library (load, location change); otherwise an actor that already shows it is only updated. */
	ATAModelActor* SyncModel(const FTAPlacedComponent& Data, bool bForceRebuild);
	/** World position of a point component on the ground; cached per component until its point moves or a force rebuild. */
	bool PlacePoint(const FTAPlacedComponent& Data, FVector& OutWorld);

	UPROPERTY(Transient)
	TMap<FGuid, TObjectPtr<ATAComponentActor>> Actors;

	UPROPERTY(Transient)
	TMap<FGuid, TObjectPtr<ATAModelActor>> ModelActors;

	UPROPERTY(Transient)
	TObjectPtr<ATAPointComponentLayer> PointLayer;

	struct FPointGroundCache
	{
		FTAGeoPoint Geo;
		FVector World = FVector::ZeroVector;
		uint32 ElevationRevision = 0;
	};
	TMap<FGuid, FPointGroundCache> PointGroundCache;

	/** The placement of an area / line component (origin, local points, ground grid), valid for these points and this elevation revision. */
	struct FPlacementCache
	{
		uint32 PointsHash = 0;
		uint32 ElevationRevision = 0;
		FVector Origin = FVector::ZeroVector;
		TArray<FVector> LocalPointsM;
		FTATerrainField Field;
		bool bField = false;
	};
	TMap<FGuid, FPlacementCache> PlacementCache;
	FDelegateHandle ElevationChangedHandle;
	TWeakObjectPtr<UTAElevationService> BoundElevation;
	mutable bool bWarnedElevationMismatch = false;
	FGuid HighlightedId;
	int32 BatchDepth = 0;
	bool bBatchDirty = false;

	TWeakObjectPtr<UTAProjectSubsystem> BoundProject;
	FDelegateHandle ProjectChangedHandle;
	TFunction<FVector(const FTAGeoPoint&)> GeoToWorldOverride;
	FTimerHandle RetryHandle;
	bool bRetryForceRebuild = false;
};
