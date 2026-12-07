#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Elevation/ArcGISElevationMonitor.h"
#include "TAElevationService.generated.h"

DECLARE_MULTICAST_DELEGATE(FTAOnElevationChanged);

/**
 * Thread-safe mailbox: the ArcGIS SDK reports an elevation through a callback, this keeps the value until the game
 * thread collects it. (The SDK's own UArcGISLocationComponent uses the same callback; a mailbox keeps this class
 * correct even if a callback ever arrives from another thread.)
 */
struct FTAElevationInbox
{
	void Push(const FIntPoint& Key, double AltM)
	{
		FScopeLock Guard(&Lock);
		Items.Emplace(Key, AltM);
	}
	void Drain(TArray<TPair<FIntPoint, double>>& Out)
	{
		FScopeLock Guard(&Lock);
		Out = MoveTemp(Items);
		Items.Reset();
	}

private:
	FCriticalSection Lock;
	TArray<TPair<FIntPoint, double>> Items;
};

/**
 * Ground elevation from ArcGIS (BT-52 follow-up: garden, plaza and models went underground).
 *
 * The map's own elevation source (World Elevation 3D) is the one thing that knows the ground height at ANY point, whatever
 * the camera is looking at: terrain collision only exists near the camera and changes with the tile LOD. This service watches
 * points through the SDK's elevation monitors (UArcGISElevationProvider::RegisterMonitor with RelativeToGround and offset 0,
 * the call UArcGISLocationComponent makes for "On the ground" placement): the position the monitor reports has the ground
 * elevation as its Z, in the same WGS84 height the rest of the app uses (FTAGeoPoint::Alt), so no datum conversion is needed.
 *
 * The watched points form a lattice (LatticeDegrees, ~22 m: the resolution class of the elevation data anyway), shared by every
 * component, and a height anywhere is the bilinear blend of the four lattice nodes around it. So a thousand models and areas
 * cost a few thousand monitors, not one per vertex, and neighbours reuse each other's nodes.
 *
 * Values arrive asynchronously, and improve as finer terrain tiles load. OnElevationChanged fires (at most every half a second)
 * when any watched value changed, so the scene re-snaps. Until a value is known, TryGetGroundAlt is false and callers keep
 * their old behaviour (terrain collision, else the picked altitude): nothing gets worse than before.
 *
 * ta.elevation.monitors 0 turns the monitors off (a safety valve); ta.elev prints the status.
 */
UCLASS()
class TWINARCHITECT_API UTAElevationService : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/**
	 * The watched lattice's spacing (degrees, ~22 m north-south, ~20 m east-west). The ground is a smooth surface at this scale; the
	 * terrain collision refines it near the camera (UTAComponentService::SampleGroundZ takes both).
	 */
	static constexpr double LatticeDegrees = 2.0e-4;
	/** No more monitors than this are ever registered (callers fall back to terrain collision beyond it). */
	static constexpr int32 MaxMonitors = 6000;
	/** A watched value must move by this much (metres) to count as a change. */
	static constexpr double ChangeThresholdM = 0.05;

	/** The lattice node nearest to a point. */
	static FIntPoint MakeKey(double Lat, double Lon);
	/** The lattice node's own position. */
	static void KeyToLatLon(const FIntPoint& Key, double& OutLat, double& OutLon);

	/**
	 * Starts watching the four lattice nodes around a point (idempotent) and returns whether its elevation is already known.
	 * Bad coordinates return false. Registers monitors on first use when the ArcGIS map is ready; none are created in a world
	 * without one.
	 */
	bool Request(double Lat, double Lon);

	/**
	 * The known ground elevation (WGS84 metres, the same height as FTAGeoPoint::Alt) at a point: the bilinear blend of the four
	 * lattice nodes around it, known once all four have a value. Does not start watching.
	 */
	bool TryGetGroundAlt(double Lat, double Lon, double& OutAltM) const;

	int32 GetMonitorCount() const { return Monitors.Num(); }
	int32 GetKnownCount() const { return Known.Num(); }
	/** Increments whenever any known value changed by ChangeThresholdM or a new value arrived. */
	uint32 GetRevision() const { return Revision; }

	/** Collects delivered values; true if any changed. The ticker calls this every half second. */
	bool ProcessPending();
	/** ProcessPending, then OnElevationChanged if the revision moved since the last broadcast. */
	void BroadcastIfChanged();

	/** "Elevation: 120 monitors, 96 known, revision 41, ArcGIS provider yes" */
	FString DescribeStatus() const;

	FTAOnElevationChanged OnElevationChanged;

	// ---- Tests / diagnostics ----
	/** Replaces ArcGIS with a function (lat, lon -> altitude); return false for "unknown here". Pass an empty function to restore. */
	void SetElevationFunctionForTest(TFunction<bool(double, double, double&)> InFunction);
	/** Behaves as if ArcGIS had delivered this value for the lattice node nearest to the point. */
	void SetValueForTest(double Lat, double Lon, double AltM);
	/** Tests: bumps the revision (as a changed terrain function would) so listeners re-snap. */
	void NotifyChangedForTest();

private:
	bool HandleTick(float DeltaSeconds);
	bool TryRegisterMonitor(const FIntPoint& Key);
	/** The lattice cell around a point: its lower-left node and the position inside it (0..1). False for a bad point. */
	static bool LocateCell(double Lat, double Lon, FIntPoint& OutBase, double& OutFracLat, double& OutFracLon);
	void ReleaseMonitors();

	TMap<FIntPoint, double> Known;
	TMap<FIntPoint, TStrongObjectPtr<UArcGISElevationMonitor>> Monitors;
	TSharedRef<FTAElevationInbox, ESPMode::ThreadSafe> Inbox = MakeShared<FTAElevationInbox, ESPMode::ThreadSafe>();
	TFunction<bool(double, double, double&)> ElevationFunction;
	FTSTicker::FDelegateHandle TickHandle;
	uint32 Revision = 0;
	uint32 BroadcastRevision = 0;
	bool bProviderFailed = false;
};
