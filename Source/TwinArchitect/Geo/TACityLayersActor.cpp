#include "Geo/TACityLayersActor.h"
#include "Building/TAFloorPlanOverlay.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/TAComponentMeshBuilder.h"
#include "Core/TALog.h"
#include "DynamicMesh/DynamicMesh3.h"

namespace TACityLayersUtil
{
	static constexpr float RoadRaiseM = 0.15f;   // above the terrain to avoid z-fighting
	static constexpr float UploadedRoadExtraRaiseM = 0.1f;
	static constexpr float PowerRaiseM = 12.f;   // overhead lines

	/** Axis-aligned box (centimetres) appended to Mesh. Returns triangles added. */
	static int32 AppendBox(UE::Geometry::FDynamicMesh3& Mesh, const FVector& Min, const FVector& Max)
	{
		const int32 V[8] = {
			Mesh.AppendVertex(FVector3d(Min.X, Min.Y, Min.Z)), Mesh.AppendVertex(FVector3d(Max.X, Min.Y, Min.Z)),
			Mesh.AppendVertex(FVector3d(Max.X, Max.Y, Min.Z)), Mesh.AppendVertex(FVector3d(Min.X, Max.Y, Min.Z)),
			Mesh.AppendVertex(FVector3d(Min.X, Min.Y, Max.Z)), Mesh.AppendVertex(FVector3d(Max.X, Min.Y, Max.Z)),
			Mesh.AppendVertex(FVector3d(Max.X, Max.Y, Max.Z)), Mesh.AppendVertex(FVector3d(Min.X, Max.Y, Max.Z)) };
		const int32 Tris[12][3] = {
			{ 4, 5, 6 }, { 4, 6, 7 },   // top
			{ 0, 2, 1 }, { 0, 3, 2 },   // bottom
			{ 0, 1, 5 }, { 0, 5, 4 }, { 1, 2, 6 }, { 1, 6, 5 },
			{ 2, 3, 7 }, { 2, 7, 6 }, { 3, 0, 4 }, { 3, 4, 7 } };
		int32 Added = 0;
		for (const int32* T : Tris)
		{
			if (Mesh.AppendTriangle(V[T[0]], V[T[1]], V[T[2]]) >= 0) { ++Added; }
		}
		return Added;
	}
}

ATACityLayersActor::ATACityLayersActor()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

FLinearColor ATACityLayersActor::GetLayerColor(ETALayer Layer)
{
	switch (Layer)
	{
	case ETALayer::RoadNetwork:
	case ETALayer::UploadedRoads:  return UTAGeoSubsystem::GetRoadColorSwatches()[0];
	case ETALayer::TrafficSignals: return FLinearColor(0.86f, 0.15f, 0.15f, 1.f);
	case ETALayer::StreetLights:   return FLinearColor(1.0f, 0.86f, 0.45f, 1.f);
	case ETALayer::PowerGrid:      return FLinearColor(0.55f, 0.36f, 0.96f, 1.f);
	default:                       return FLinearColor::White;
	}
}

UDynamicMeshComponent* ATACityLayersActor::GetLayerMesh(ETALayer Layer) const
{
	const TObjectPtr<UDynamicMeshComponent>* Found = LayerMeshes.Find(Layer);
	return Found ? Found->Get() : nullptr;
}

int32 ATACityLayersActor::GetTriangleCount(ETALayer Layer) const
{
	const UDynamicMeshComponent* Comp = GetLayerMesh(Layer);
	return Comp && Comp->GetMesh() ? Comp->GetMesh()->TriangleCount() : 0;
}

UDynamicMeshComponent* ATACityLayersActor::EnsureLayerMesh(ETALayer Layer)
{
	if (UDynamicMeshComponent* Existing = GetLayerMesh(Layer))
	{
		return Existing;
	}
	UDynamicMeshComponent* Comp = NewObject<UDynamicMeshComponent>(this);
	Comp->SetupAttachment(RootComponent);
	Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Comp->SetCastShadow(false);
	if (UMaterialInterface* Mat = ATAFloorPlanOverlay::GetRoomTileMaterial()) // shared CPD-coloured material (BT-35)
	{
		Comp->SetMaterial(0, Mat);
	}
	const FLinearColor C = GetLayerColor(Layer);
	Comp->SetCustomPrimitiveDataVector4(ATAFloorPlanOverlay::ColorDataIndex, FVector4(C.R, C.G, C.B, 1.f));
	Comp->SetCustomPrimitiveDataFloat(ATAFloorPlanOverlay::HoveredDataIndex, 0.f);
	Comp->RegisterComponent();
	LayerMeshes.Add(Layer, Comp);
	return Comp;
}

int32 ATACityLayersActor::BuildLayer(ETALayer Layer, const TArray<FTAGeoJsonFeature>& Features, TFunctionRef<FVector(const FTAGeoPoint&)> GeoToWorld)
{
	using namespace TACityLayersUtil;
	const FVector Origin = GetActorLocation();
	UE::Geometry::FDynamicMesh3 Mesh;
	int32 Tris = 0;

	for (const FTAGeoJsonFeature& F : Features)
	{
		// Local metres relative to the actor (AppendStrip takes metres and writes centimetres).
		TArray<FVector> PointsM;
		PointsM.Reserve(F.Points.Num());
		for (const FTAGeoPoint& P : F.Points)
		{
			const FVector W = GeoToWorld(P);
			if (W.ContainsNaN())
			{
				continue;
			}
			PointsM.Add((W - Origin) / 100.0);
		}

		if (F.GeometryType == TEXT("LineString") && PointsM.Num() >= 2)
		{
			const bool bPower = Layer == ETALayer::PowerGrid;
			const float HalfW = (bPower ? PowerWidthM : RoadWidthM) * 0.5f;
			// Uploaded roads sit a hair above the built-in network so overlapping lines do not z-fight.
			const float Raise = bPower ? PowerRaiseM : (Layer == ETALayer::UploadedRoads ? RoadRaiseM + UploadedRoadExtraRaiseM : RoadRaiseM);
			Tris += FTAComponentMeshBuilder::AppendStrip(Mesh, PointsM, -HalfW, HalfW, Raise, 0);
		}
		else if (F.GeometryType == TEXT("Point") && PointsM.Num() == 1)
		{
			// Post marker: lights are tall and thin, signals short and wide.
			const bool bLight = Layer == ETALayer::StreetLights;
			const double Half = MarkerSizeM * (bLight ? 0.25 : 0.5) * 100.0;
			const double Height = (bLight ? 8.0 : 4.0) * 100.0;
			const FVector C = PointsM[0] * 100.0;
			Tris += AppendBox(Mesh, FVector(C.X - Half, C.Y - Half, C.Z), FVector(C.X + Half, C.Y + Half, C.Z + Height));
		}
	}

	UDynamicMeshComponent* Comp = EnsureLayerMesh(Layer);
	Comp->SetMesh(MoveTemp(Mesh));
	UE_LOG(LogTwinArchitect, Log, TEXT("City layer %d: %d features -> %d triangles"), static_cast<int32>(Layer), Features.Num(), Tris);
	return Tris;
}

void ATACityLayersActor::ClearLayer(ETALayer Layer)
{
	if (UDynamicMeshComponent* Comp = GetLayerMesh(Layer))
	{
		Comp->SetMesh(UE::Geometry::FDynamicMesh3());
	}
}

void ATACityLayersActor::SetLayerShown(ETALayer Layer, bool bShown)
{
	if (UDynamicMeshComponent* Comp = GetLayerMesh(Layer))
	{
		Comp->SetVisibility(bShown);
	}
}

void ATACityLayersActor::SetRoadColor(const FLinearColor& Color)
{
	UDynamicMeshComponent* Comp = EnsureLayerMesh(ETALayer::RoadNetwork);
	Comp->SetCustomPrimitiveDataVector4(ATAFloorPlanOverlay::ColorDataIndex, FVector4(Color.R, Color.G, Color.B, 1.f));
	// BT-47: uploaded roads are drawn "with the current road colour" too (no mesh is created just to recolour it).
	if (UDynamicMeshComponent* Uploaded = GetLayerMesh(ETALayer::UploadedRoads))
	{
		Uploaded->SetCustomPrimitiveDataVector4(ATAFloorPlanOverlay::ColorDataIndex, FVector4(Color.R, Color.G, Color.B, 1.f));
	}
}

void ATACityLayersActor::BindToGeo(UTAGeoSubsystem* Geo)
{
	if (UTAGeoSubsystem* Old = BoundGeo.Get())
	{
		Old->OnLayersChanged.Remove(LayersChangedHandle);
	}
	LayersChangedHandle.Reset();
	BoundGeo = Geo;
	if (!Geo)
	{
		return;
	}
	LayersChangedHandle = Geo->OnLayersChanged.AddUObject(this, &ATACityLayersActor::HandleLayersChanged);
	for (const ETALayer L : { ETALayer::RoadNetwork, ETALayer::UploadedRoads, ETALayer::TrafficSignals, ETALayer::StreetLights, ETALayer::PowerGrid })
	{
		SetLayerShown(L, Geo->IsLayerVisible(L));
	}
	SetRoadColor(Geo->GetRoadColor());
}

void ATACityLayersActor::HandleLayersChanged(ETALayer Layer, bool bVisible)
{
	const UTAGeoSubsystem* Geo = BoundGeo.Get();
	SetLayerShown(Layer, Geo ? Geo->IsLayerVisible(Layer) : bVisible);
	if (Layer == ETALayer::RoadNetwork && Geo)
	{
		SetRoadColor(Geo->GetRoadColor());
	}
}

void ATACityLayersActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UTAGeoSubsystem* Geo = BoundGeo.Get())
	{
		Geo->OnLayersChanged.Remove(LayersChangedHandle);
	}
	Super::EndPlay(EndPlayReason);
}
