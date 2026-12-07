#include "Twin/TAFocusActor.h"
#include "Building/TAFloorPlanOverlay.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/TAComponentMeshBuilder.h"
#include "DynamicMesh/DynamicMesh3.h"

namespace TAFocusPrivate
{
	/** A box from Z0 to Z1 around an edge A-B (metres in, centimetres out). Horizontal edges and vertical posts both use it. */
	static void AppendEdge(UE::Geometry::FDynamicMesh3& Mesh, const FVector& A, const FVector& B, float ThicknessM)
	{
		const FVector Mid = (A + B) * 0.5;
		FVector2D Fwd(B.X - A.X, B.Y - A.Y);
		const float LenXY = static_cast<float>(Fwd.Size());
		const float Half = ThicknessM * 0.5f;
		FVector Corners[8];
		if (LenXY < 0.01f)
		{
			// A vertical post.
			const float Z0 = static_cast<float>(FMath::Min(A.Z, B.Z));
			const float Z1 = static_cast<float>(FMath::Max(A.Z, B.Z));
			int32 K = 0;
			for (int32 Z = 0; Z < 2; ++Z)
			{
				for (const FVector2D& S : { FVector2D(-1, -1), FVector2D(1, -1), FVector2D(1, 1), FVector2D(-1, 1) })
				{
					Corners[K++] = FVector(A.X + S.X * Half, A.Y + S.Y * Half, Z == 0 ? Z0 : Z1) * 100.0;
				}
			}
		}
		else
		{
			Fwd /= LenXY;
			const FVector2D Right(-Fwd.Y, Fwd.X);
			const float HalfLen = LenXY * 0.5f;
			int32 K = 0;
			for (int32 Z = 0; Z < 2; ++Z)
			{
				for (const FVector2D& S : { FVector2D(-1, -1), FVector2D(1, -1), FVector2D(1, 1), FVector2D(-1, 1) })
				{
					const FVector2D Off = Fwd * (S.X * HalfLen) + Right * (S.Y * Half);
					// An edge between points at different heights keeps both ends: interpolate Z along the edge.
					const double Zline = Mid.Z + (S.X * 0.5 * (B.Z - A.Z));
					Corners[K++] = FVector(Mid.X + Off.X, Mid.Y + Off.Y, Zline + (Z == 0 ? -Half : Half)) * 100.0;
				}
			}
		}
		int32 V[8];
		for (int32 i = 0; i < 8; ++i) { V[i] = Mesh.AppendVertex(FVector3d(Corners[i])); }
		const int32 Tris[12][3] = { { 4, 5, 6 }, { 4, 6, 7 }, { 0, 2, 1 }, { 0, 3, 2 }, { 0, 1, 5 }, { 0, 5, 4 },
			{ 1, 2, 6 }, { 1, 6, 5 }, { 2, 3, 7 }, { 2, 7, 6 }, { 3, 0, 4 }, { 3, 4, 7 } };
		for (const int32* T : Tris) { Mesh.AppendTriangle(V[T[0]], V[T[1]], V[T[2]]); }
	}
}

ATAFocusActor::ATAFocusActor()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

float ATAFocusActor::PulseWidthFactor(float SecondsSinceStart)
{
	if (SecondsSinceStart < 0.f || SecondsSinceStart >= PulseSeconds)
	{
		return 1.f;
	}
	// 1 -> 2 -> 1 with a smooth sine.
	return 1.f + FMath::Sin(SecondsSinceStart / PulseSeconds * PI);
}

UDynamicMeshComponent* ATAFocusActor::MakeMesh(const TCHAR* Name, const FLinearColor& Colour)
{
	UDynamicMeshComponent* Comp = NewObject<UDynamicMeshComponent>(this, Name);
	Comp->SetupAttachment(RootComponent);
	Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Comp->SetCastShadow(false);
	if (UMaterialInterface* Mat = ATAFloorPlanOverlay::GetRoomTileMaterial())
	{
		Comp->SetMaterial(0, Mat);
	}
	Comp->SetCustomPrimitiveDataVector4(ATAFloorPlanOverlay::ColorDataIndex, FVector4(Colour.R, Colour.G, Colour.B, 1.f));
	Comp->SetCustomPrimitiveDataFloat(ATAFloorPlanOverlay::HoveredDataIndex, 0.f);
	Comp->RegisterComponent();
	return Comp;
}

void ATAFocusActor::Clear()
{
	bShowing = bLineMode = bMarkerMode = false;
	LinePoints.Reset();
	for (UDynamicMeshComponent* C : { EdgesMesh.Get(), FootprintMesh.Get(), LineMesh.Get(), MarkerMesh.Get() })
	{
		if (C) { C->SetMesh(UE::Geometry::FDynamicMesh3()); }
	}
}

void ATAFocusActor::ShowVolume(const TArray<FVector2D>& RingM, float Z0M, float Z1M, const FLinearColor& FootprintColour)
{
	Clear();
	if (RingM.Num() < 3)
	{
		return;
	}
	if (!EdgesMesh)
	{
		FootprintMesh = MakeMesh(TEXT("FocusFootprint"), FootprintColour);
		EdgesMesh = MakeMesh(TEXT("FocusEdges"), FocusColour());
	}
	FootprintMesh->SetCustomPrimitiveDataVector4(ATAFloorPlanOverlay::ColorDataIndex, FVector4(FootprintColour.R, FootprintColour.G, FootprintColour.B, 1.f));
	UE::Geometry::FDynamicMesh3 Edges;
	UE::Geometry::FDynamicMesh3 Foot;
	for (int32 i = 0; i < RingM.Num(); ++i)
	{
		const FVector2D& P = RingM[i];
		const FVector2D& Q = RingM[(i + 1) % RingM.Num()];
		TAFocusPrivate::AppendEdge(Edges, FVector(P.X, P.Y, Z0M), FVector(Q.X, Q.Y, Z0M), EdgeThicknessM);
		TAFocusPrivate::AppendEdge(Edges, FVector(P.X, P.Y, Z1M), FVector(Q.X, Q.Y, Z1M), EdgeThicknessM);
		TAFocusPrivate::AppendEdge(Edges, FVector(P.X, P.Y, Z0M), FVector(P.X, P.Y, Z1M), EdgeThicknessM);
	}
	FTAComponentMeshBuilder::AppendExtrudedPolygon(Foot, RingM, Z0M, Z0M + 0.5f, 0);
	EdgesMesh->SetMesh(MoveTemp(Edges));
	FootprintMesh->SetMesh(MoveTemp(Foot));
	bShowing = true;
}

void ATAFocusActor::RebuildLine(float WidthM)
{
	UE::Geometry::FDynamicMesh3 Mesh;
	FTAComponentMeshBuilder::AppendStrip(Mesh, LinePoints, -WidthM * 0.5f, WidthM * 0.5f, 0.8f, 0);
	LineMesh->SetMesh(MoveTemp(Mesh));
}

void ATAFocusActor::ShowLine(const TArray<FVector>& PointsM)
{
	Clear();
	if (PointsM.Num() < 2)
	{
		return;
	}
	if (!LineMesh)
	{
		LineMesh = MakeMesh(TEXT("FocusLine"), FocusColour());
	}
	LinePoints = PointsM;
	Clock = 0.f;
	bLineMode = true;
	bShowing = true;
	RebuildLine(LineWidthM);
}

void ATAFocusActor::ShowMarker(const FVector& CentreM)
{
	Clear();
	if (!MarkerMesh)
	{
		MarkerMesh = MakeMesh(TEXT("FocusMarker"), FocusColour());
	}
	MarkerCentre = CentreM;
	Clock = 0.f;
	bMarkerMode = true;
	bShowing = true;
	UE::Geometry::FDynamicMesh3 Mesh;
	TAFocusPrivate::AppendEdge(Mesh, FVector::ZeroVector, FVector(0, 0, 40.0), 3.f); // a 40 m pole, built at its own origin so the pulse scales about its foot
	MarkerMesh->SetMesh(MoveTemp(Mesh));
	MarkerMesh->SetRelativeLocation(CentreM * 100.0);
}

void ATAFocusActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bShowing)
	{
		return;
	}
	const float Before = Clock;
	Clock += DeltaSeconds;
	if (bLineMode && LineMesh && Before < PulseSeconds + 0.05f)
	{
		RebuildLine(LineWidthM * PulseWidthFactor(Clock)); // the last call (factor 1) settles it at the normal width
	}
	else if (bMarkerMode && MarkerMesh)
	{
		const float S = 1.f + 0.4f * FMath::Sin(Clock * 4.f);
		MarkerMesh->SetRelativeScale3D(FVector(S, S, 1.f));
	}
}
