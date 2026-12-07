#include "Twin/TAFloodVisualActor.h"
#include "Building/TAFloorPlanOverlay.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/TAComponentMeshBuilder.h"
#include "Core/TALog.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Twin/TAFloodModel.h"
#include "Twin/TAImpactAnalysis.h"
#include "Twin/TASimDriver.h"

namespace TAFloodVisual
{
	/** Water colours by band (light blue, blue, deep blue). */
	static const FLinearColor WaterColors[3] = {
		FLinearColor(0.35f, 0.70f, 0.95f, 0.55f), FLinearColor(0.12f, 0.42f, 0.85f, 0.65f), FLinearColor(0.05f, 0.18f, 0.62f, 0.75f) };
	/** Building tint by class (minor, moderate, severe): amber #E8A33D, orange #E2603A, red #C8203A. */
	static const FLinearColor BuildingColors[3] = {
		FLinearColor(0.80f, 0.36f, 0.05f, 1.f), FLinearColor(0.76f, 0.12f, 0.04f, 1.f), FLinearColor(0.58f, 0.03f, 0.04f, 1.f) };
	static const FLinearColor ClosedRoadColor(0.85f, 0.05f, 0.12f, 1.f);
	static const FLinearColor DetourColor(1.0f, 0.62f, 0.10f, 1.f);
	static const FLinearColor CarColor(0.95f, 0.97f, 1.0f, 1.f);

	/** An oriented box (metres in, centimetres out): centre C (metres), heading Forward (unit, XY), half sizes in metres. */
	static int32 AppendOrientedBox(UE::Geometry::FDynamicMesh3& Mesh, const FVector& CentreM, const FVector2D& Forward, float HalfLenM, float HalfWidM, float HeightM)
	{
		const FVector2D Right(-Forward.Y, Forward.X);
		FVector Corners[8];
		int32 K = 0;
		for (int32 Z = 0; Z < 2; ++Z)
		{
			for (const FVector2D& Sgn : { FVector2D(-1, -1), FVector2D(1, -1), FVector2D(1, 1), FVector2D(-1, 1) })
			{
				const FVector2D Off = Forward * (Sgn.X * HalfLenM) + Right * (Sgn.Y * HalfWidM);
				Corners[K++] = FVector(CentreM.X + Off.X, CentreM.Y + Off.Y, CentreM.Z + (Z == 0 ? 0.0 : HeightM)) * 100.0;
			}
		}
		int32 V[8];
		for (int32 i = 0; i < 8; ++i)
		{
			V[i] = Mesh.AppendVertex(FVector3d(Corners[i]));
		}
		const int32 Tris[12][3] = { { 4, 5, 6 }, { 4, 6, 7 }, { 0, 2, 1 }, { 0, 3, 2 }, { 0, 1, 5 }, { 0, 5, 4 },
			{ 1, 2, 6 }, { 1, 6, 5 }, { 2, 3, 7 }, { 2, 7, 6 }, { 3, 0, 4 }, { 3, 4, 7 } };
		int32 Added = 0;
		for (const int32* T : Tris)
		{
			if (Mesh.AppendTriangle(V[T[0]], V[T[1]], V[T[2]]) >= 0) { ++Added; }
		}
		return Added;
	}
}

ATAFloodVisualActor::ATAFloodVisualActor()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

int32 ATAFloodVisualActor::WaterBandForDepth(float DepthM)
{
	return DepthM < 0.30f ? 0 : (DepthM < 1.0f ? 1 : 2);
}

int32 ATAFloodVisualActor::LocateOnRoute(const TArray<float>& CumulativeM, float DistanceM, float& OutAlongSegmentM)
{
	OutAlongSegmentM = 0.f;
	if (CumulativeM.Num() < 2)
	{
		return INDEX_NONE;
	}
	const float Total = CumulativeM.Last();
	if (!(Total > KINDA_SMALL_NUMBER))
	{
		return INDEX_NONE;
	}
	const float D = FMath::Fmod(FMath::Max(DistanceM, 0.f), Total);
	for (int32 i = 0; i + 1 < CumulativeM.Num(); ++i)
	{
		if (D <= CumulativeM[i + 1])
		{
			OutAlongSegmentM = D - CumulativeM[i];
			return i;
		}
	}
	OutAlongSegmentM = CumulativeM.Last() - CumulativeM[CumulativeM.Num() - 2];
	return CumulativeM.Num() - 2;
}

UDynamicMeshComponent* ATAFloodVisualActor::MakeMesh(const TCHAR* Name, const FLinearColor& Color, bool bCastShadow)
{
	UDynamicMeshComponent* Comp = NewObject<UDynamicMeshComponent>(this, Name);
	Comp->SetupAttachment(RootComponent);
	Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Comp->SetCastShadow(bCastShadow);
	if (UMaterialInterface* Mat = ATAFloorPlanOverlay::GetRoomTileMaterial())
	{
		Comp->SetMaterial(0, Mat);
	}
	SetMeshColor(Comp, Color);
	Comp->SetCustomPrimitiveDataFloat(ATAFloorPlanOverlay::HoveredDataIndex, 0.f);
	Comp->RegisterComponent();
	return Comp;
}

void ATAFloodVisualActor::SetMeshColor(UDynamicMeshComponent* Comp, const FLinearColor& Color) const
{
	Comp->SetCustomPrimitiveDataVector4(ATAFloorPlanOverlay::ColorDataIndex, FVector4(Color.R, Color.G, Color.B, Color.A)); // the alpha is the opacity of the shared translucent tile material
}

int32 ATAFloodVisualActor::UpdateFlood(const FTASimDriver& Driver, const FGeoToWorld& GeoToWorld, const FGroundAlt& GroundAlt, const TSet<FString>* BuildingFilter)
{
	using namespace TAFloodVisual;
	const FTAFloodModel& Model = Driver.GetModel();
	const FTATwinDataset* Data = Driver.GetData();
	if (!Model.IsReady() || !Data)
	{
		return 0;
	}
	if (WaterBands.Num() == 0)
	{
		for (int32 i = 0; i < 3; ++i)
		{
			WaterBands.Add(MakeMesh(*FString::Printf(TEXT("Water%d"), i), WaterColors[i]));
			BuildingBands.Add(MakeMesh(*FString::Printf(TEXT("FloodBuildings%d"), i), BuildingColors[i], /*bCastShadow=*/true));
		}
	}
	const FVector Origin = GetActorLocation();
	auto ToLocalM = [&](double Lat, double Lon, double AltM) -> FVector
	{
		const FVector W = GeoToWorld(FTAGeoPoint{ Lat, Lon, AltM });
		return (W - Origin) / 100.0;
	};

	// ---- Water: a flat quad per wet cell. ----
	UE::Geometry::FDynamicMesh3 Bands[3];
	WaterTriangles = 0;
	const float HalfCellCm = Model.GetCellM() * 50.f;
	const int32 Nx = Model.GetNx();
	const int32 Ny = Model.GetNy();
	for (int32 Y = 0; Y < Ny; ++Y)
	{
		for (int32 X = 0; X < Nx; ++X)
		{
			const float Depth = Driver.GetShownDepth(X, Y); // between two simulated minutes while playing: the water spreads smoothly
			if (!FTAFloodInterp::IsVisible(Depth) || Model.IsSea(X, Y))
			{
				continue;
			}
			const double Lat = Model.GetOrigin().Lat + (Y + 0.5) * Model.GetCellM() / 111320.0;
			const double Lon = Model.GetOrigin().Lon + (X + 0.5) * Model.GetCellM() / (111320.0 * FMath::Max(0.2, FMath::Cos(FMath::DegreesToRadians(Lat))));
			const FVector C = ToLocalM(Lat, Lon, GroundAlt(Lat, Lon) + Depth + WaterRaiseM) * 100.0;
			UE::Geometry::FDynamicMesh3& M = Bands[WaterBandForDepth(Depth)];
			const int32 A = M.AppendVertex(FVector3d(C.X - HalfCellCm, C.Y - HalfCellCm, C.Z));
			const int32 B = M.AppendVertex(FVector3d(C.X + HalfCellCm, C.Y - HalfCellCm, C.Z));
			const int32 Cc = M.AppendVertex(FVector3d(C.X + HalfCellCm, C.Y + HalfCellCm, C.Z));
			const int32 D = M.AppendVertex(FVector3d(C.X - HalfCellCm, C.Y + HalfCellCm, C.Z));
			M.AppendTriangle(A, B, Cc);
			M.AppendTriangle(A, Cc, D);
			WaterTriangles += 2;
		}
	}
	for (int32 i = 0; i < 3; ++i)
	{
		WaterBands[i]->SetMesh(MoveTemp(Bands[i]));
	}

	// ---- Buildings: tint the flooded ones. ----
	UE::Geometry::FDynamicMesh3 BMesh[3];
	BuildingTriangles = 0;
	BuildingsDrawn = 0;
	for (const FTATwinBuilding& B : Data->Buildings)
	{
		if (BuildingsDrawn >= MaxBuildingsDrawn || B.Footprint.Num() < 3 || (BuildingFilter && !BuildingFilter->Contains(B.Id)))
		{
			continue;
		}
		float Depth = Model.DepthAt(B.Centroid.Lat, B.Centroid.Lon);
		for (const FTAGeoPoint& P : B.Footprint)
		{
			Depth = FMath::Max(Depth, Model.DepthAt(P.Lat, P.Lon));
		}
		const ETAFloodClass Class = FTAImpactAnalysis::ClassifyDepth(Depth);
		if (Class == ETAFloodClass::None)
		{
			continue;
		}
		const double BaseAlt = GroundAlt(B.Centroid.Lat, B.Centroid.Lon);
		const FVector Centre = ToLocalM(B.Centroid.Lat, B.Centroid.Lon, BaseAlt);
		TArray<FVector2D> Ring;
		Ring.Reserve(B.Footprint.Num());
		for (const FTAGeoPoint& P : B.Footprint)
		{
			const FVector L = ToLocalM(P.Lat, P.Lon, BaseAlt);
			Ring.Add(FVector2D(L.X, L.Y));
		}
		const float Height = FMath::Max(B.HeightM, 3.f) + 0.4f;
		const int32 Before = BMesh[static_cast<int32>(Class) - 1].TriangleCount();
		if (FTAComponentMeshBuilder::AppendExtrudedPolygon(BMesh[static_cast<int32>(Class) - 1], Ring, static_cast<float>(Centre.Z), static_cast<float>(Centre.Z) + Height, 0))
		{
			BuildingTriangles += BMesh[static_cast<int32>(Class) - 1].TriangleCount() - Before;
			++BuildingsDrawn;
		}
	}
	for (int32 i = 0; i < 3; ++i)
	{
		BuildingBands[i]->SetMesh(MoveTemp(BMesh[i]));
	}
	return WaterTriangles;
}

int32 ATAFloodVisualActor::UpdateRoads(const FTASimDriver& Driver, const FGeoToWorld& GeoToWorld, const FGroundAlt& GroundAlt, const TSet<int32>* RoadEmphasis)
{
	using namespace TAFloodVisual;
	const FTARoadGraph& Graph = Driver.GetGraph();
	if (!ClosedRoadMesh)
	{
		ClosedRoadMesh = MakeMesh(TEXT("ClosedRoads"), ClosedRoadColor);
		DimRoadMesh = MakeMesh(TEXT("DimmedClosedRoads"), FLinearColor(ClosedRoadColor.R * 0.25f, ClosedRoadColor.G * 0.25f, ClosedRoadColor.B * 0.25f, 1.f));
		DetourMesh = MakeMesh(TEXT("Detours"), DetourColor);
		CarMesh = MakeMesh(TEXT("Cars"), CarColor, /*bCastShadow=*/true);
		CarMesh->SetVisibility(bCarsVisible);
	}
	const FVector Origin = GetActorLocation();
	auto LinkPointsM = [&](const FTARoadLink& L, bool bReverse, TArray<FVector>& Out)
	{
		const int32 N = L.Points.Num();
		for (int32 i = 0; i < N; ++i)
		{
			const FTAGeoPoint& P = L.Points[bReverse ? N - 1 - i : i];
			const FVector W = GeoToWorld(FTAGeoPoint{ P.Lat, P.Lon, GroundAlt(P.Lat, P.Lon) });
			if (!W.ContainsNaN())
			{
				Out.Add((W - Origin) / 100.0);
			}
		}
	};

	UE::Geometry::FDynamicMesh3 Closed;
	UE::Geometry::FDynamicMesh3 Dimmed;
	RoadTriangles = 0;
	int32 Drawn = 0;
	for (const int32 LinkIndex : Driver.GetClosedLinks())
	{
		if (Drawn++ >= 4000)
		{
			break;
		}
		TArray<FVector> Pts;
		LinkPointsM(Graph.GetLink(LinkIndex), false, Pts);
		if (Pts.Num() >= 2)
		{
			const bool bDim = RoadEmphasis && !RoadEmphasis->Contains(LinkIndex);
			RoadTriangles += FTAComponentMeshBuilder::AppendStrip(bDim ? Dimmed : Closed, Pts, -ClosedRoadWidthM * 0.5f, ClosedRoadWidthM * 0.5f, 0.35f, 0);
		}
	}
	ClosedRoadMesh->SetMesh(MoveTemp(Closed));
	DimRoadMesh->SetMesh(MoveTemp(Dimmed));

	UE::Geometry::FDynamicMesh3 Detour;
	CarRoutes.Reset();
	for (const FTADetour& D : Driver.GetDetours())
	{
		FCarRoute Route;
		int32 Cur = D.FromNode;
		for (const int32 LinkIndex : D.DetourLinks)
		{
			const FTARoadLink& L = Graph.GetLink(LinkIndex);
			const bool bReverse = L.FromNode != Cur;
			Cur = bReverse ? L.FromNode : L.ToNode;
			LinkPointsM(L, bReverse, Route.PointsM);
		}
		if (Route.PointsM.Num() >= 2)
		{
			RoadTriangles += FTAComponentMeshBuilder::AppendStrip(Detour, Route.PointsM, -DetourWidthM * 0.5f, DetourWidthM * 0.5f, 0.55f, 0);
			Route.CumulativeM.Add(0.f);
			for (int32 i = 1; i < Route.PointsM.Num(); ++i)
			{
				Route.CumulativeM.Add(Route.CumulativeM.Last() + static_cast<float>(FVector::Dist(Route.PointsM[i - 1], Route.PointsM[i])));
			}
			CarRoutes.Add(MoveTemp(Route));
		}
	}
	DetourMesh->SetMesh(MoveTemp(Detour));
	RebuildCars();
	return RoadTriangles;
}

void ATAFloodVisualActor::RebuildCars()
{
	using namespace TAFloodVisual;
	if (!CarMesh)
	{
		return;
	}
	UE::Geometry::FDynamicMesh3 Cars;
	if (bCarsVisible)
	{
		for (int32 R = 0; R < CarRoutes.Num(); ++R)
		{
			const FCarRoute& Route = CarRoutes[R];
			// Three cars per route, spaced along it so the detour always looks busy.
			for (int32 K = 0; K < 3; ++K)
			{
				const float Total = Route.CumulativeM.Last();
				const float Dist = CarClock * CarSpeedMps + Total * (K / 3.f) + R * 37.f;
				float Along = 0.f;
				const int32 Seg = LocateOnRoute(Route.CumulativeM, Dist, Along);
				if (Seg == INDEX_NONE)
				{
					continue;
				}
				const FVector& A = Route.PointsM[Seg];
				const FVector& B = Route.PointsM[Seg + 1];
				const float SegLen = FMath::Max(Route.CumulativeM[Seg + 1] - Route.CumulativeM[Seg], KINDA_SMALL_NUMBER);
				const FVector P = FMath::Lerp(A, B, FMath::Clamp(Along / SegLen, 0.f, 1.f));
				FVector2D Fwd(B.X - A.X, B.Y - A.Y);
				if (!Fwd.Normalize())
				{
					continue;
				}
				AppendOrientedBox(Cars, FVector(P.X, P.Y, P.Z + 0.8), Fwd, 2.4f, 1.0f, 1.6f);
			}
		}
	}
	CarMesh->SetMesh(MoveTemp(Cars));
}

void ATAFloodVisualActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (CarRoutes.Num() > 0 && bCarsVisible)
	{
		CarClock += DeltaSeconds;
		RebuildCars();
	}
}

void ATAFloodVisualActor::SetCarsVisible(bool bVisible)
{
	bCarsVisible = bVisible;
	if (CarMesh)
	{
		CarMesh->SetVisibility(bVisible);
	}
	RebuildCars();
}

void ATAFloodVisualActor::SetReroutesVisible(bool bVisible)
{
	bDetoursVisible = bVisible;
	if (DetourMesh) { DetourMesh->SetVisibility(bVisible); }
	SetCarsVisible(bVisible);
}

void ATAFloodVisualActor::ShowAll(bool bShow)
{
	TInlineComponentArray<UDynamicMeshComponent*> Comps;
	GetComponents(Comps);
	for (UDynamicMeshComponent* C : Comps)
	{
		C->SetVisibility(bShow && (C != CarMesh || bCarsVisible) && (C != DetourMesh || bDetoursVisible));
	}
	SetActorTickEnabled(bShow);
}

void ATAFloodVisualActor::ClearAll()
{
	TInlineComponentArray<UDynamicMeshComponent*> Comps;
	GetComponents(Comps);
	for (UDynamicMeshComponent* C : Comps)
	{
		C->SetMesh(UE::Geometry::FDynamicMesh3());
	}
	CarRoutes.Reset();
	WaterTriangles = BuildingTriangles = RoadTriangles = BuildingsDrawn = 0;
}
