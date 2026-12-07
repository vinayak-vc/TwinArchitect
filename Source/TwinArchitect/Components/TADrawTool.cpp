#include "Components/TADrawTool.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"

// BT-9: "ta.draw" lives in Camera/TAPlayerController.cpp (the stub that used to sit here shadowed it).

ETADrawMode UTADrawTool::GetDrawModeForType(ETAComponentType Type)
{
	switch (Type)
	{
	case ETAComponentType::Building:
	case ETAComponentType::GardenPark:
	case ETAComponentType::Plaza:
		return ETADrawMode::Polygon;
	case ETAComponentType::Road:
	case ETAComponentType::Waterway:
	case ETAComponentType::Pedestrian:
		return ETADrawMode::Polyline;
	case ETAComponentType::Trees:
	case ETAComponentType::Vehicles:
	case ETAComponentType::PoiSigns:
	case ETAComponentType::StreetLight:
	default:
		return ETADrawMode::Point;
	}
}

namespace
{
	double Cross2D(const FTAGeoPoint& A, const FTAGeoPoint& B, const FTAGeoPoint& C)
	{
		return (B.Lon - A.Lon) * (C.Lat - A.Lat) - (B.Lat - A.Lat) * (C.Lon - A.Lon);
	}

	bool SegmentsIntersect2D(const FTAGeoPoint& A, const FTAGeoPoint& B, const FTAGeoPoint& C, const FTAGeoPoint& D)
	{
		const double D1 = Cross2D(C, D, A);
		const double D2 = Cross2D(C, D, B);
		const double D3 = Cross2D(A, B, C);
		const double D4 = Cross2D(A, B, D);
		return ((D1 > 0.0 && D2 < 0.0) || (D1 < 0.0 && D2 > 0.0))
			&& ((D3 > 0.0 && D4 < 0.0) || (D3 < 0.0 && D4 > 0.0));
	}
}

void UTADrawTool::BeginDraw(ETADrawMode InMode)
{
	bActive = true;
	Mode = InMode;
	Vertices.Reset();
	WorldVertices.Reset();
}

bool UTADrawTool::WouldSelfIntersect(const TArray<FTAGeoPoint>& Points, const FTAGeoPoint& Candidate)
{
	const int32 N = Points.Num();
	if (N < 3)
	{
		return false;
	}
	const FTAGeoPoint& Last = Points.Last();
	// Check new segment (Last -> Candidate) against all non-adjacent existing segments
	for (int32 i = 0; i < N - 2; ++i)
	{
		if (SegmentsIntersect2D(Points[i], Points[i + 1], Last, Candidate))
		{
			return true;
		}
	}
	return false;
}

bool UTADrawTool::AddVertex(const FTAGeoPoint& GeoPoint, const FVector& WorldPos)
{
	if (!bActive)
	{
		return false;
	}
	if (!WorldVertices.IsEmpty() && !WorldPos.IsZero() && FVector::DistSquared(WorldVertices.Last(), WorldPos) < 2500.f)
	{
		return true;
	}
	if (Mode == ETADrawMode::Polygon && WouldSelfIntersect(Vertices, GeoPoint))
	{
		return false;
	}
	Vertices.Add(GeoPoint);
	WorldVertices.Add(WorldPos);
	if (Mode == ETADrawMode::Point)
	{
		return FinishDraw();
	}
	return true;
}

bool UTADrawTool::UndoLastVertex()
{
	if (!bActive || Vertices.IsEmpty())
	{
		return false;
	}
	Vertices.Pop();
	if (!WorldVertices.IsEmpty())
	{
		WorldVertices.Pop();
	}
	return true;
}

bool UTADrawTool::FinishDraw()
{
	if (!bActive)
	{
		return false;
	}
	const int32 MinVerts = (Mode == ETADrawMode::Polygon) ? 3 : (Mode == ETADrawMode::Polyline ? 2 : 1);
	if (Vertices.Num() < MinVerts)
	{
		return false;
	}
	if (Mode == ETADrawMode::Polygon && Vertices.Num() >= 4)
	{
		// Check closing segment (Last -> First) against non-adjacent edges
		const int32 N = Vertices.Num();
		for (int32 i = 1; i < N - 2; ++i)
		{
			if (SegmentsIntersect2D(Vertices[i], Vertices[i + 1], Vertices.Last(), Vertices[0]))
			{
				return false;
			}
		}
	}
	bActive = false;
	OnDrawFinished.Broadcast(Mode, Vertices);
	return true;
}

void UTADrawTool::CancelDraw()
{
	bActive = false;
	Vertices.Reset();
	WorldVertices.Reset();
}

float UTADrawTool::ScreenScaledSize(double DistanceCm, float Factor, float MinCm, float MaxCm)
{
	const double D = FMath::IsFinite(DistanceCm) ? FMath::Max(0.0, DistanceCm) : 0.0;
	return FMath::Clamp(static_cast<float>(D * Factor), MinCm, FMath::Max(MinCm, MaxCm));
}

void UTADrawTool::DrawWorldPreview(UWorld* World, const FVector* HoverWorldPos) const
{
	if (!bActive || !World || WorldVertices.IsEmpty())
	{
		return;
	}
	// Visible from any height: drawn in the foreground (not hidden by the terrain or the 3D buildings) and sized from the camera distance.
	FVector CameraLocation = WorldVertices[0];
	if (const APlayerController* PC = World->GetFirstPlayerController())
	{
		if (PC->PlayerCameraManager) { CameraLocation = PC->PlayerCameraManager->GetCameraLocation(); }
	}
	constexpr uint8 Foreground = SDPG_Foreground;
	const FColor LineColor(255, 196, 40);
	const FColor DotColor(255, 255, 255);
	const FColor FirstColor(60, 220, 120); // the first point is green: a polygon closes there
	auto Dot = [&](const FVector& P, const FColor& C)
	{
		const float R = ScreenScaledSize(FVector::Dist(CameraLocation, P), 0.006, 35.f, 4000.f);
		DrawDebugSphere(World, P, R, 12, C, false, -1.0f, Foreground, R * 0.25f);
	};
	auto Line = [&](const FVector& A, const FVector& B, float Thickness)
	{
		const float T = ScreenScaledSize(FVector::Dist(CameraLocation, (A + B) * 0.5), Thickness, 4.f, 600.f);
		DrawDebugLine(World, A, B, LineColor, false, -1.0f, Foreground, T);
	};
	for (int32 i = 0; i < WorldVertices.Num(); ++i)
	{
		Dot(WorldVertices[i], i == 0 ? FirstColor : DotColor);
		if (i > 0) { Line(WorldVertices[i - 1], WorldVertices[i], 0.004f); }
	}
	if (HoverWorldPos)
	{
		Line(WorldVertices.Last(), *HoverWorldPos, 0.003f);
		if (Mode == ETADrawMode::Polygon && WorldVertices.Num() >= 2) { Line(*HoverWorldPos, WorldVertices[0], 0.003f); }
		Dot(*HoverWorldPos, LineColor);
	}
}
