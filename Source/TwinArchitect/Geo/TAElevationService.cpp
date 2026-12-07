#include "Geo/TAElevationService.h"

#include "Core/TALog.h"
#include "Engine/World.h"
#include "Geo/TAGeoSubsystem.h"
#include "HAL/IConsoleManager.h"

#include "ArcGISMapsSDK/API/GameEngine/Elevation/ArcGISElevationMonitor.h"
#include "ArcGISMapsSDK/API/GameEngine/Geometry/ArcGISPoint.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Elevation/ArcGISElevationMode.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Elevation/ArcGISElevationProvider.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Geometry/ArcGISPoint.h"
#include "ArcGISMapsSDK/BlueprintNodes/GameEngine/Geometry/ArcGISSpatialReference.h"

namespace TAElevationPrivate
{
	static TAutoConsoleVariable<int32> CVarMonitors(
		TEXT("ta.elevation.monitors"), 1,
		TEXT("1 = watch ground elevation with ArcGIS elevation monitors (default), 0 = off (terrain collision only)."),
		ECVF_Default);

	static constexpr float TickSeconds = 0.5f;
}

FIntPoint UTAElevationService::MakeKey(double Lat, double Lon)
{
	return FIntPoint(FMath::RoundToInt(Lat / LatticeDegrees), FMath::RoundToInt(Lon / LatticeDegrees));
}

void UTAElevationService::KeyToLatLon(const FIntPoint& Key, double& OutLat, double& OutLon)
{
	OutLat = Key.X * LatticeDegrees;
	OutLon = Key.Y * LatticeDegrees;
}

bool UTAElevationService::LocateCell(double Lat, double Lon, FIntPoint& OutBase, double& OutFracLat, double& OutFracLon)
{
	if (!UTAGeoSubsystem::IsValidLatLon(Lat, Lon))
	{
		return false;
	}
	const double ScaledLat = Lat / LatticeDegrees;
	const double ScaledLon = Lon / LatticeDegrees;
	const double BaseLat = FMath::FloorToDouble(ScaledLat);
	const double BaseLon = FMath::FloorToDouble(ScaledLon);
	OutFracLat = ScaledLat - BaseLat;
	OutFracLon = ScaledLon - BaseLon;
	// A point on a node (to within a micrometre) belongs to that node alone: float noise must not make it depend on a neighbour.
	constexpr double Snap = 1.0e-7;
	int32 BaseX = static_cast<int32>(BaseLat);
	int32 BaseY = static_cast<int32>(BaseLon);
	if (OutFracLat > 1.0 - Snap) { ++BaseX; OutFracLat = 0.0; } else if (OutFracLat < Snap) { OutFracLat = 0.0; }
	if (OutFracLon > 1.0 - Snap) { ++BaseY; OutFracLon = 0.0; } else if (OutFracLon < Snap) { OutFracLon = 0.0; }
	OutBase = FIntPoint(BaseX, BaseY);
	return true;
}

void UTAElevationService::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UTAElevationService::HandleTick), TAElevationPrivate::TickSeconds);
}

void UTAElevationService::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	TickHandle.Reset();
	ReleaseMonitors();
	Known.Reset();
	OnElevationChanged.Clear();
	Super::Deinitialize();
}

void UTAElevationService::ReleaseMonitors()
{
	// The SDK may call back into a monitor until its callback is cleared and it is unregistered (as UArcGISLocationComponent does).
	UWorld* World = GetWorld();
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	UArcGISElevationProvider* Provider = nullptr;
	try
	{
		Provider = Geo ? Geo->GetElevationProvider() : nullptr;
	}
	catch (...)
	{
		Provider = nullptr;
	}
	for (TPair<FIntPoint, TStrongObjectPtr<UArcGISElevationMonitor>>& Pair : Monitors)
	{
		UArcGISElevationMonitor* Monitor = Pair.Value.Get();
		if (!Monitor)
		{
			continue;
		}
		try
		{
			if (Monitor->APIObject)
			{
				Monitor->APIObject->SetPositionChanged(nullptr);
			}
			if (Provider)
			{
				Provider->UnregisterMonitor(Monitor);
			}
		}
		catch (...)
		{
			// The map is going away; nothing left to unregister from.
		}
	}
	Monitors.Reset();
}

bool UTAElevationService::HandleTick(float /*DeltaSeconds*/)
{
	BroadcastIfChanged();
	return true;
}

bool UTAElevationService::TryRegisterMonitor(const FIntPoint& Key)
{
	if (bProviderFailed || TAElevationPrivate::CVarMonitors.GetValueOnGameThread() == 0 || Monitors.Num() >= MaxMonitors)
	{
		return false;
	}
	UWorld* World = GetWorld();
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	if (!Geo || !Geo->IsMapReady())
	{
		return false;
	}
	try
	{
		UArcGISElevationProvider* Provider = Geo->GetElevationProvider();
		if (!Provider)
		{
			return false;
		}
		double Lat = 0.0;
		double Lon = 0.0;
		KeyToLatLon(Key, Lat, Lon);
		UArcGISPoint* Position = UArcGISPoint::CreateArcGISPointWithXYZSpatialReference(Lon, Lat, 0.0, UArcGISSpatialReference::WGS84());
		UArcGISElevationMonitor* Monitor = Position
			? UArcGISElevationMonitor::CreateArcGISElevationMonitor(Position, EArcGISElevationMode::RelativeToGround, 0.0)
			: nullptr;
		if (!Monitor || !Monitor->APIObject)
		{
			return false;
		}
		TSharedRef<FTAElevationInbox, ESPMode::ThreadSafe> Mailbox = Inbox;
		Monitor->APIObject->SetPositionChanged([Mailbox, Key](const Esri::GameEngine::Geometry::ArcGISPoint& Moved)
		{
			// In RelativeToGround mode with offset 0 the reported position is the ground: its Z is the elevation.
			const double Alt = Moved.GetZ();
			if (FMath::IsFinite(Alt))
			{
				Mailbox->Push(Key, Alt);
			}
		});
		Provider->RegisterMonitor(Monitor);
		Monitors.Add(Key, TStrongObjectPtr<UArcGISElevationMonitor>(Monitor));
		return true;
	}
	catch (...)
	{
		// Never take the app down for a missing elevation: callers keep using terrain collision.
		bProviderFailed = true;
		UE_LOG(LogTwinArchitect, Warning, TEXT("Elevation: the ArcGIS elevation provider failed; falling back to terrain collision only."));
		return false;
	}
}

bool UTAElevationService::Request(double Lat, double Lon)
{
	if (!UTAGeoSubsystem::IsValidLatLon(Lat, Lon))
	{
		return false;
	}
	if (ElevationFunction)
	{
		double Alt = 0.0;
		return ElevationFunction(Lat, Lon, Alt) && FMath::IsFinite(Alt);
	}
	FIntPoint Base;
	double FracLat = 0.0;
	double FracLon = 0.0;
	if (!LocateCell(Lat, Lon, Base, FracLat, FracLon))
	{
		return false;
	}
	bool bAllKnown = true;
	for (int32 Dy = 0; Dy <= 1; ++Dy)
	{
		for (int32 Dx = 0; Dx <= 1; ++Dx)
		{
			if ((Dx == 1 && FracLat == 0.0) || (Dy == 1 && FracLon == 0.0)) // Dx steps the latitude index, Dy the longitude
			{
				continue; // zero weight: this node does not matter here
			}
			const FIntPoint Key(Base.X + Dx, Base.Y + Dy);
			if (Known.Contains(Key))
			{
				continue;
			}
			bAllKnown = false;
			if (!Monitors.Contains(Key))
			{
				TryRegisterMonitor(Key);
			}
		}
	}
	return bAllKnown;
}

bool UTAElevationService::TryGetGroundAlt(double Lat, double Lon, double& OutAltM) const
{
	if (!UTAGeoSubsystem::IsValidLatLon(Lat, Lon))
	{
		return false;
	}
	if (ElevationFunction)
	{
		double Alt = 0.0;
		if (ElevationFunction(Lat, Lon, Alt) && FMath::IsFinite(Alt))
		{
			OutAltM = Alt;
			return true;
		}
		return false;
	}
	FIntPoint Base;
	double FracLat = 0.0;
	double FracLon = 0.0;
	if (!LocateCell(Lat, Lon, Base, FracLat, FracLon))
	{
		return false;
	}
	// Only nodes with weight are needed (a point on a node, or on a lattice line, needs fewer than four).
	auto NodeValue = [this, &Base](int32 Dx, int32 Dy, bool bNeeded, double& Out) -> bool
	{
		if (!bNeeded)
		{
			Out = 0.0;
			return true;
		}
		const double* Value = Known.Find(FIntPoint(Base.X + Dx, Base.Y + Dy));
		Out = Value ? *Value : 0.0;
		return Value != nullptr;
	};
	const bool bLat1 = FracLat > 0.0;
	const bool bLon1 = FracLon > 0.0;
	double H00, H10, H01, H11;
	if (!NodeValue(0, 0, true, H00) || !NodeValue(1, 0, bLat1, H10) || !NodeValue(0, 1, bLon1, H01) || !NodeValue(1, 1, bLat1 && bLon1, H11))
	{
		return false;
	}
	OutAltM = FMath::Lerp(FMath::Lerp(H00, H01, FracLon), FMath::Lerp(H10, H11, FracLon), FracLat);
	return true;
}

bool UTAElevationService::ProcessPending()
{
	TArray<TPair<FIntPoint, double>> Delivered;
	Inbox->Drain(Delivered);
	bool bChanged = false;
	for (const TPair<FIntPoint, double>& Item : Delivered)
	{
		const double* Old = Known.Find(Item.Key);
		if (!Old || FMath::Abs(*Old - Item.Value) >= ChangeThresholdM)
		{
			bChanged = true;
		}
		Known.Add(Item.Key, Item.Value);
	}
	if (bChanged)
	{
		++Revision;
	}
	return bChanged;
}

void UTAElevationService::BroadcastIfChanged()
{
	ProcessPending();
	if (BroadcastRevision != Revision)
	{
		BroadcastRevision = Revision;
		OnElevationChanged.Broadcast();
	}
}

FString UTAElevationService::DescribeStatus() const
{
	const UWorld* World = GetWorld();
	const UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	return FString::Printf(TEXT("Elevation: %d monitors (max %d), %d known, revision %u, map ready %s, monitors %s%s"),
		Monitors.Num(), MaxMonitors, Known.Num(), Revision,
		(Geo && Geo->IsMapReady()) ? TEXT("yes") : TEXT("no"),
		TAElevationPrivate::CVarMonitors.GetValueOnGameThread() != 0 ? TEXT("on") : TEXT("off"),
		bProviderFailed ? TEXT(", PROVIDER FAILED") : TEXT(""));
}

void UTAElevationService::SetElevationFunctionForTest(TFunction<bool(double, double, double&)> InFunction)
{
	ElevationFunction = MoveTemp(InFunction);
	++Revision;
}

void UTAElevationService::SetValueForTest(double Lat, double Lon, double AltM)
{
	Inbox->Push(MakeKey(Lat, Lon), AltM);
	ProcessPending();
}

void UTAElevationService::NotifyChangedForTest()
{
	++Revision;
	BroadcastIfChanged();
}

// ta.elev: the status of the elevation service, and the elevation at a point (default: the open project's location).
static FAutoConsoleCommandWithWorldAndArgs GTAElevCmd(
	TEXT("ta.elev"),
	TEXT("Elevation status. ta.elev [lat lon]: also asks ArcGIS for the ground elevation there and prints what is known (run it twice, a second apart)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		UTAElevationService* Service = World ? World->GetSubsystem<UTAElevationService>() : nullptr;
		if (!Service)
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("ta.elev: no elevation service in this world"));
			return;
		}
		UE_LOG(LogTwinArchitect, Log, TEXT("%s"), *Service->DescribeStatus());
		if (Args.Num() >= 2)
		{
			const double Lat = FCString::Atod(*Args[0]);
			const double Lon = FCString::Atod(*Args[1]);
			double Alt = 0.0;
			const bool bKnown = Service->Request(Lat, Lon) && Service->TryGetGroundAlt(Lat, Lon, Alt);
			if (bKnown)
			{
				UE_LOG(LogTwinArchitect, Log, TEXT("ta.elev %.6f %.6f -> ground %.2f m (WGS84 height)"), Lat, Lon, Alt);
			}
			else
			{
				UE_LOG(LogTwinArchitect, Log, TEXT("ta.elev %.6f %.6f -> not known yet (watching it: ask again in a second)"), Lat, Lon);
			}
			if (const UTAGeoSubsystem* Geo = World->GetSubsystem<UTAGeoSubsystem>())
			{
				double Collision = 0.0;
				if (Geo->TraceTerrainAlt(Lat, Lon, Collision))
				{
					// The two should agree to within a metre or two (terrain tile LOD). A constant offset of ~10 m or more
					// would mean a vertical datum mismatch.
					UE_LOG(LogTwinArchitect, Log, TEXT("ta.elev %.6f %.6f -> rendered terrain (collision) %.2f m%s"), Lat, Lon, Collision,
						bKnown ? *FString::Printf(TEXT(", ArcGIS minus collision = %+.2f m"), Alt - Collision) : TEXT(""));
				}
				else
				{
					UE_LOG(LogTwinArchitect, Log, TEXT("ta.elev %.6f %.6f -> no terrain collision here (point away from the camera)"), Lat, Lon);
				}
			}
		}
	}));
