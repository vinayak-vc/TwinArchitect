#include "Components/TAComponentMeshBuilder.h"
#include "Algo/Reverse.h"
#include "CompGeom/PolygonTriangulation.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "IndexTypes.h"
#include "Math/RandomStream.h"

using UE::Geometry::FDynamicMesh3;

bool FTAComponentMeshBuilder::IsAreaType(ETAComponentType Type)
{
	return Type == ETAComponentType::Building || Type == ETAComponentType::GardenPark || Type == ETAComponentType::Plaza;
}

bool FTAComponentMeshBuilder::IsLineType(ETAComponentType Type)
{
	return Type == ETAComponentType::Road || Type == ETAComponentType::Waterway || Type == ETAComponentType::Pedestrian;
}

float FTAComponentMeshBuilder::GetDefaultWidth(ETAComponentType Type)
{
	switch (Type)
	{
	case ETAComponentType::Road:       return 8.f;
	case ETAComponentType::Waterway:   return 12.f;
	case ETAComponentType::Pedestrian: return 3.f;
	default:                           return 0.f;
	}
}

float FTAComponentMeshBuilder::ClampWidth(ETAComponentType Type, float WidthM)
{
	switch (Type)
	{
	case ETAComponentType::Road:       return FMath::Clamp(WidthM, 4.f, 30.f);
	case ETAComponentType::Waterway:   return FMath::Clamp(WidthM, 4.f, 60.f);
	case ETAComponentType::Pedestrian: return FMath::Clamp(WidthM, 1.f, 8.f);
	default:                           return WidthM;
	}
}

TArray<FVector> FTAComponentMeshBuilder::CleanPolyline(const TArray<FVector>& PointsM)
{
	TArray<FVector> Out;
	Out.Reserve(PointsM.Num());
	for (const FVector& P : PointsM)
	{
		if (!P.ContainsNaN() && (Out.Num() == 0 || FVector2D::Distance(FVector2D(Out.Last()), FVector2D(P)) > 0.01))
		{
			Out.Add(P);
		}
	}
	return Out;
}

TArray<FVector> FTAComponentMeshBuilder::ResamplePolyline(const TArray<FVector>& PointsM, float StepM)
{
	const TArray<FVector> Clean = CleanPolyline(PointsM);
	if (Clean.Num() < 2 || StepM <= 0.f)
	{
		return Clean;
	}
	TArray<FVector> Out;
	Out.Add(Clean[0]);
	for (int32 i = 1; i < Clean.Num(); ++i)
	{
		const FVector& A = Clean[i - 1];
		const FVector& B = Clean[i];
		const double Len = FVector2D::Distance(FVector2D(A), FVector2D(B));
		const int32 Pieces = FMath::Max(1, FMath::CeilToInt(Len / StepM));
		for (int32 k = 1; k <= Pieces; ++k)
		{
			Out.Add(FMath::Lerp(A, B, static_cast<double>(k) / Pieces));
		}
	}
	return Out;
}

double FTAComponentMeshBuilder::PolylineLengthM(const TArray<FVector>& PointsM)
{
	double Len = 0.0;
	for (int32 i = 1; i < PointsM.Num(); ++i)
	{
		Len += FVector2D::Distance(FVector2D(PointsM[i - 1]), FVector2D(PointsM[i]));
	}
	return Len;
}

TArray<FVector> FTAComponentMeshBuilder::SubPolyline(const TArray<FVector>& PointsM, double FromM, double ToM)
{
	TArray<FVector> Out;
	if (PointsM.Num() < 2 || ToM <= FromM)
	{
		return Out;
	}
	double Walked = 0.0;
	for (int32 i = 1; i < PointsM.Num(); ++i)
	{
		const FVector& A = PointsM[i - 1];
		const FVector& B = PointsM[i];
		const double SegLen = FVector2D::Distance(FVector2D(A), FVector2D(B));
		if (SegLen <= KINDA_SMALL_NUMBER)
		{
			continue;
		}
		const double S0 = Walked;
		const double S1 = Walked + SegLen;
		Walked = S1;
		if (S1 < FromM)
		{
			continue;
		}
		if (S0 > ToM)
		{
			break;
		}
		if (Out.Num() == 0)
		{
			Out.Add(FMath::Lerp(A, B, FMath::Clamp((FromM - S0) / SegLen, 0.0, 1.0)));
		}
		if (S1 < ToM)
		{
			Out.Add(B);
		}
		else
		{
			Out.Add(FMath::Lerp(A, B, FMath::Clamp((ToM - S0) / SegLen, 0.0, 1.0)));
			break;
		}
	}
	return Out.Num() >= 2 ? Out : TArray<FVector>();
}

TArray<FVector2D> FTAComponentMeshBuilder::ComputeMitreOffsets(const TArray<FVector>& PointsM)
{
	const int32 N = PointsM.Num();
	TArray<FVector2D> Out;
	Out.SetNumZeroed(N);
	if (N < 2)
	{
		return Out;
	}
	auto LeftNormal = [&PointsM](int32 From, int32 To)
	{
		const FVector2D D = (FVector2D(PointsM[To]) - FVector2D(PointsM[From])).GetSafeNormal();
		return FVector2D(-D.Y, D.X);
	};
	for (int32 i = 0; i < N; ++i)
	{
		if (i == 0)
		{
			Out[i] = LeftNormal(0, 1);
			continue;
		}
		if (i == N - 1)
		{
			Out[i] = LeftNormal(N - 2, N - 1);
			continue;
		}
		const FVector2D N0 = LeftNormal(i - 1, i);
		const FVector2D N1 = LeftNormal(i, i + 1);
		FVector2D M = (N0 + N1).GetSafeNormal();
		if (M.IsNearlyZero())
		{
			// A full U-turn: no sensible mitre, keep the incoming side.
			Out[i] = N0;
			continue;
		}
		const double Cos = FVector2D::DotProduct(M, N0);
		const double Scale = FMath::Min(1.0 / FMath::Max(Cos, 1e-6), static_cast<double>(MaxMitreScale));
		Out[i] = M * Scale;
	}
	return Out;
}

int32 FTAComponentMeshBuilder::AppendStrip(FDynamicMesh3& Mesh, const TArray<FVector>& PointsM,
	float FromM, float ToM, float RaiseM, int32 MaterialID)
{
	const int32 N = PointsM.Num();
	if (N < 2 || ToM <= FromM)
	{
		return 0;
	}
	const TArray<FVector2D> Offsets = ComputeMitreOffsets(PointsM);
	UE::Geometry::FDynamicMeshMaterialAttribute* MatAttr = Mesh.HasAttributes() ? Mesh.Attributes()->GetMaterialID() : nullptr;

	TArray<int32> A;
	TArray<int32> B;
	A.Reserve(N);
	B.Reserve(N);
	for (int32 i = 0; i < N; ++i)
	{
		const FVector2D C(PointsM[i]);
		const double Z = (PointsM[i].Z + RaiseM) * 100.0;
		const FVector2D PA = C + Offsets[i] * FromM;
		const FVector2D PB = C + Offsets[i] * ToM;
		A.Add(Mesh.AppendVertex(FVector3d(PA.X * 100.0, PA.Y * 100.0, Z)));
		B.Add(Mesh.AppendVertex(FVector3d(PB.X * 100.0, PB.Y * 100.0, Z)));
	}
	int32 Added = 0;
	auto AddTri = [&](int32 V0, int32 V1, int32 V2)
	{
		const int32 Tid = Mesh.AppendTriangle(V0, V1, V2);
		if (Tid >= 0)
		{
			++Added;
			if (MatAttr)
			{
				MatAttr->SetValue(Tid, MaterialID);
			}
		}
	};
	// A (right edge) -> B (left edge) is counter-clockwise seen from above, the same winding as the area caps.
	for (int32 i = 0; i + 1 < N; ++i)
	{
		AddTri(A[i], A[i + 1], B[i + 1]);
		AddTri(A[i], B[i + 1], B[i]);
	}
	return Added;
}

int32 FTAComponentMeshBuilder::AppendMarks(FDynamicMesh3& Mesh, const TArray<FVector>& PointsM, float CentreM,
	float MarkWidthM, float MarkLengthM, float GapM, float RaiseM, int32 MaterialID)
{
	const double Total = PolylineLengthM(PointsM);
	const double Period = MarkLengthM + GapM;
	if (Total <= MarkLengthM || Period <= 0.0)
	{
		return 0;
	}
	// Centre the pattern so both ends get the same margin.
	const int32 Count = FMath::FloorToInt((Total + GapM) / Period);
	const double Start = (Total - (Count * Period - GapM)) * 0.5;
	int32 Marks = 0;
	for (int32 k = 0; k < Count; ++k)
	{
		const double S0 = Start + k * Period;
		const TArray<FVector> Piece = SubPolyline(PointsM, S0, S0 + MarkLengthM);
		if (Piece.Num() >= 2 && AppendStrip(Mesh, Piece, CentreM - MarkWidthM * 0.5f, CentreM + MarkWidthM * 0.5f, RaiseM, MaterialID) > 0)
		{
			++Marks;
		}
	}
	return Marks;
}

FDynamicMesh3 FTAComponentMeshBuilder::BuildLineMesh(ETAComponentType Type, const TArray<FVector>& InPointsM, float InWidthM)
{
	FDynamicMesh3 Mesh;
	Mesh.EnableAttributes();
	Mesh.Attributes()->EnableMaterialID();

	const TArray<FVector> Pts = CleanPolyline(InPointsM);
	if (!IsLineType(Type) || Pts.Num() < 2 || PolylineLengthM(Pts) < 0.5)
	{
		return Mesh;
	}
	const float W = ClampWidth(Type, InWidthM > 0.f ? InWidthM : GetDefaultWidth(Type));
	const float H = W * 0.5f;
	const float Base = LineGroundOffsetM;

	switch (Type)
	{
	case ETAComponentType::Road:
	{
		AppendStrip(Mesh, Pts, -H, H, Base, MaterialMain);
		AppendStrip(Mesh, Pts, -H, -H + RoadKerbWidthM, Base + RoadKerbRaiseM, MaterialBorder);
		AppendStrip(Mesh, Pts, H - RoadKerbWidthM, H, Base + RoadKerbRaiseM, MaterialBorder);
		AppendMarks(Mesh, Pts, 0.f, RoadDashWidthM, RoadDashLengthM, RoadDashGapM, Base + MarkingRaiseM, MaterialMarking);
		break;
	}
	case ETAComponentType::Waterway:
	{
		AppendStrip(Mesh, Pts, -H, H, Base, MaterialMain);
		AppendStrip(Mesh, Pts, -H - WaterBankWidthM, -H, Base + MarkingRaiseM, MaterialBorder);
		AppendStrip(Mesh, Pts, H, H + WaterBankWidthM, Base + MarkingRaiseM, MaterialBorder);
		break;
	}
	case ETAComponentType::Pedestrian:
	{
		AppendStrip(Mesh, Pts, -H, H, Base, MaterialMain);
		const float Edge = FMath::Max(0.f, H - 0.15f);
		AppendMarks(Mesh, Pts, -Edge, PathDotWidthM, PathDotLengthM, PathDotGapM, Base + MarkingRaiseM, MaterialBorder);
		AppendMarks(Mesh, Pts, Edge, PathDotWidthM, PathDotLengthM, PathDotGapM, Base + MarkingRaiseM, MaterialBorder);
		break;
	}
	default:
		break;
	}
	return Mesh;
}

FString FTAComponentMeshBuilder::GetNamePrefix(ETAComponentType Type)
{
	switch (Type)
	{
	case ETAComponentType::Building:    return TEXT("Building");
	case ETAComponentType::Road:        return TEXT("Road");
	case ETAComponentType::Waterway:    return TEXT("Waterway");
	case ETAComponentType::Pedestrian:  return TEXT("Path");
	case ETAComponentType::GardenPark:  return TEXT("Garden");
	case ETAComponentType::Plaza:       return TEXT("Plaza");
	case ETAComponentType::Trees:       return TEXT("Tree");
	case ETAComponentType::Vehicles:    return TEXT("Vehicle");
	case ETAComponentType::PoiSigns:    return TEXT("POI");
	case ETAComponentType::StreetLight: return TEXT("Street light");
	case ETAComponentType::Model:       return TEXT("Model");
	default:                            return TEXT("Component");
	}
}

FString FTAComponentMeshBuilder::MakeAutoName(ETAComponentType Type, const TArray<FTAPlacedComponent>& Existing)
{
	const FString Prefix = GetNamePrefix(Type);
	const FString PrefixSpace = Prefix + TEXT(" ");
	int32 Highest = 0;
	for (const FTAPlacedComponent& Item : Existing)
	{
		if (Item.Type != Type || !Item.Name.StartsWith(PrefixSpace))
		{
			continue;
		}
		const FString Suffix = Item.Name.RightChop(PrefixSpace.Len());
		if (Suffix.IsNumeric())
		{
			Highest = FMath::Max(Highest, FCString::Atoi(*Suffix));
		}
	}
	return FString::Printf(TEXT("%s %d"), *Prefix, Highest + 1);
}

FLinearColor FTAComponentMeshBuilder::GetDefaultColour(ETAComponentType Type)
{
	switch (Type)
	{
	case ETAComponentType::Building:   return FLinearColor::FromSRGBColor(FColor(0xC9, 0xA2, 0x27)); // #c9a227 (video)
	case ETAComponentType::GardenPark: return FLinearColor::FromSRGBColor(FColor(0x5E, 0x9E, 0x4A)); // grass green
	case ETAComponentType::Plaza:      return FLinearColor::FromSRGBColor(FColor(0xC8, 0xC2, 0xB6)); // light paving
	case ETAComponentType::Road:       return FLinearColor::FromSRGBColor(FColor(0x3A, 0x3D, 0x42)); // asphalt
	case ETAComponentType::Waterway:   return FLinearColor::FromSRGBColor(FColor(0x2F, 0x7F, 0xB8)); // water blue
	case ETAComponentType::Pedestrian: return FLinearColor::FromSRGBColor(FColor(0xD9, 0xD2, 0xC3)); // light paving
	case ETAComponentType::Trees:      return FLinearColor::FromSRGBColor(FColor(0x3E, 0x7D, 0x3A)); // canopy (garden trees)
	case ETAComponentType::Vehicles:   return FLinearColor::FromSRGBColor(FColor(0xE8, 0xE8, 0xE6)); // white body
	case ETAComponentType::PoiSigns:   return FLinearColor::FromSRGBColor(FColor(0xE0, 0x50, 0x3C)); // pin red
	case ETAComponentType::StreetLight: return FLinearColor::FromSRGBColor(FColor(0x5A, 0x5F, 0x66)); // pole grey
	default:                          return FLinearColor::FromSRGBColor(FColor(0xC9, 0xA2, 0x27));
	}
}

float FTAComponentMeshBuilder::ClampBuildingHeight(float HeightM)
{
	return FMath::Clamp(HeightM, MinBuildingHeightM, MaxBuildingHeightM);
}

double FTAComponentMeshBuilder::SignedAreaM2(const TArray<FVector2D>& PolyM)
{
	double Sum = 0.0;
	const int32 N = PolyM.Num();
	for (int32 i = 0; i < N; ++i)
	{
		const FVector2D& A = PolyM[i];
		const FVector2D& B = PolyM[(i + 1) % N];
		Sum += A.X * B.Y - B.X * A.Y;
	}
	return 0.5 * Sum;
}

void FTAComponentMeshBuilder::Sanitize(TArray<FVector2D>& PolyM)
{
	constexpr double MinEdgeM = 0.01;
	TArray<FVector2D> Clean;
	Clean.Reserve(PolyM.Num());
	for (const FVector2D& P : PolyM)
	{
		if (!FMath::IsFinite(P.X) || !FMath::IsFinite(P.Y))
		{
			continue;
		}
		if (Clean.Num() == 0 || FVector2D::Distance(Clean.Last(), P) > MinEdgeM)
		{
			Clean.Add(P);
		}
	}
	// The draw tool may repeat the first vertex to close the ring.
	while (Clean.Num() > 1 && FVector2D::Distance(Clean[0], Clean.Last()) <= MinEdgeM)
	{
		Clean.Pop();
	}
	if (SignedAreaM2(Clean) < 0.0)
	{
		Algo::Reverse(Clean);
	}
	PolyM = MoveTemp(Clean);
}

bool FTAComponentMeshBuilder::IsValidArea(const TArray<FVector2D>& PolyM)
{
	return PolyM.Num() >= 3 && FMath::Abs(SignedAreaM2(PolyM)) >= 1.0;
}

bool FTAComponentMeshBuilder::IsPointInPolygon(const FVector2D& P, const TArray<FVector2D>& PolyM)
{
	bool bInside = false;
	const int32 N = PolyM.Num();
	for (int32 i = 0, j = N - 1; i < N; j = i++)
	{
		const FVector2D& A = PolyM[i];
		const FVector2D& B = PolyM[j];
		if (((A.Y > P.Y) != (B.Y > P.Y)) && (P.X < (B.X - A.X) * (P.Y - A.Y) / (B.Y - A.Y) + A.X))
		{
			bInside = !bInside;
		}
	}
	return bInside;
}

namespace
{
	double TriArea2D(const FVector2D& A, const FVector2D& B, const FVector2D& C)
	{
		return 0.5 * ((B.X - A.X) * (C.Y - A.Y) - (C.X - A.X) * (B.Y - A.Y));
	}

	/** A cap is valid when its triangles exactly tile the polygon: areas add up and every centroid is inside. */
	bool IsValidCap(const TArray<FVector2D>& PolyM, const TArray<UE::Geometry::FIndex3i>& Tris)
	{
		if (Tris.Num() != PolyM.Num() - 2)
		{
			return false;
		}
		double Sum = 0.0;
		for (const UE::Geometry::FIndex3i& T : Tris)
		{
			const FVector2D& A = PolyM[T.A];
			const FVector2D& B = PolyM[T.B];
			const FVector2D& C = PolyM[T.C];
			Sum += FMath::Abs(TriArea2D(A, B, C));
			if (!FTAComponentMeshBuilder::IsPointInPolygon((A + B + C) / 3.0, PolyM))
			{
				return false;
			}
		}
		const double Area = FMath::Abs(FTAComponentMeshBuilder::SignedAreaM2(PolyM));
		return FMath::Abs(Sum - Area) <= FMath::Max(1e-3, Area * 1e-6);
	}
}

bool FTAComponentMeshBuilder::TriangulateCap(const TArray<FVector2D>& PolyM, TArray<UE::Geometry::FIndex3i>& OutTris)
{
	OutTris.Reset();
	// The engine's ear clipper expects a particular winding; try ours, then the reverse (indices mapped back).
	PolygonTriangulation::TriangulateSimplePolygon<double>(PolyM, OutTris, /*bOrientAsHoleFill=*/false);
	if (!IsValidCap(PolyM, OutTris))
	{
		const int32 N = PolyM.Num();
		TArray<FVector2D> Reversed = PolyM;
		Algo::Reverse(Reversed);
		TArray<UE::Geometry::FIndex3i> RevTris;
		PolygonTriangulation::TriangulateSimplePolygon<double>(Reversed, RevTris, /*bOrientAsHoleFill=*/false);
		OutTris.Reset();
		for (const UE::Geometry::FIndex3i& T : RevTris)
		{
			OutTris.Add(UE::Geometry::FIndex3i(N - 1 - T.A, N - 1 - T.B, N - 1 - T.C));
		}
		if (!IsValidCap(PolyM, OutTris))
		{
			OutTris.Reset();
			return false;
		}
	}
	// Make every triangle counter-clockwise, the winding the top cap uses (bottom cap flips it).
	for (UE::Geometry::FIndex3i& T : OutTris)
	{
		if (TriArea2D(PolyM[T.A], PolyM[T.B], PolyM[T.C]) < 0.0)
		{
			Swap(T.B, T.C);
		}
	}
	return true;
}

bool FTAComponentMeshBuilder::AppendExtrudedPolygon(FDynamicMesh3& Mesh, const TArray<FVector2D>& PolyM,
	float Z0M, float Z1M, int32 MaterialID)
{
	if (!IsValidArea(PolyM) || Z1M <= Z0M)
	{
		return false;
	}

	// Ear clipping handles the concave shapes users draw (L, U, ...); a fan cap would fold over itself.
	TArray<UE::Geometry::FIndex3i> CapTris;
	if (!TriangulateCap(PolyM, CapTris))
	{
		return false;
	}

	UE::Geometry::FDynamicMeshMaterialAttribute* MatAttr = Mesh.HasAttributes() ? Mesh.Attributes()->GetMaterialID() : nullptr;
	auto AddTri = [&Mesh, MatAttr, MaterialID](int32 A, int32 B, int32 C)
	{
		const int32 Tid = Mesh.AppendTriangle(A, B, C);
		if (MatAttr && Tid >= 0)
		{
			MatAttr->SetValue(Tid, MaterialID);
		}
	};

	const int32 N = PolyM.Num();
	TArray<int32> Bot;
	TArray<int32> Top;
	Bot.Reserve(N);
	Top.Reserve(N);
	for (const FVector2D& P : PolyM)
	{
		Bot.Add(Mesh.AppendVertex(FVector3d(P.X * 100.0, P.Y * 100.0, Z0M * 100.0)));
		Top.Add(Mesh.AppendVertex(FVector3d(P.X * 100.0, P.Y * 100.0, Z1M * 100.0)));
	}

	// Same winding conventions as UTABuildingGenerator (CCW input), which renders correctly in PIE.
	for (int32 i = 0; i < N; ++i)
	{
		const int32 Next = (i + 1) % N;
		AddTri(Bot[i], Bot[Next], Top[Next]);
		AddTri(Bot[i], Top[Next], Top[i]);
	}
	for (const UE::Geometry::FIndex3i& T : CapTris)
	{
		AddTri(Top[T.A], Top[T.B], Top[T.C]);
		AddTri(Bot[T.A], Bot[T.C], Bot[T.B]);
	}
	return true;
}

void FTAComponentMeshBuilder::AppendBorder(FDynamicMesh3& Mesh, const TArray<FVector2D>& PolyM,
	float Z0M, float Z1M, float WidthM, int32 MaterialID)
{
	const int32 N = PolyM.Num();
	for (int32 i = 0; i < N; ++i)
	{
		const FVector2D A = PolyM[i];
		const FVector2D B = PolyM[(i + 1) % N];
		const FVector2D Dir = (B - A).GetSafeNormal();
		if (Dir.IsNearlyZero())
		{
			continue;
		}
		// Left normal points inside for a counter-clockwise polygon.
		const FVector2D Inward(-Dir.Y, Dir.X);
		const FVector2D Inset = Inward * WidthM;
		TArray<FVector2D> Strip = { A, B, B + Inset, A + Inset };
		AppendExtrudedPolygon(Mesh, Strip, Z0M, Z1M, MaterialID);
	}
}

bool FTAComponentMeshBuilder::DrapeMesh(FDynamicMesh3& Mesh, const FTATerrainField& Field, float MaxEdgeM, float LiftM, int32 MaxTriangles)
{
	if (!Field.IsValid() || Mesh.TriangleCount() == 0)
	{
		return false;
	}
	const double MaxEdgeCm = FMath::Max(1.f, MaxEdgeM) * 100.0;
	const double MaxEdgeSq = MaxEdgeCm * MaxEdgeCm;

	// Midpoint splits: each pass halves every over-long edge, so a handful of passes reach any practical size.
	for (int32 Pass = 0; Pass < 12 && Mesh.TriangleCount() < MaxTriangles; ++Pass)
	{
		TArray<int32> LongEdges;
		for (const int32 Eid : Mesh.EdgeIndicesItr())
		{
			const UE::Geometry::FIndex2i Ends = Mesh.GetEdgeV(Eid);
			const FVector3d A = Mesh.GetVertex(Ends.A);
			const FVector3d B = Mesh.GetVertex(Ends.B);
			const double Dx = A.X - B.X;
			const double Dy = A.Y - B.Y;
			if (Dx * Dx + Dy * Dy > MaxEdgeSq)
			{
				LongEdges.Add(Eid);
			}
		}
		if (LongEdges.Num() == 0)
		{
			break;
		}
		for (const int32 Eid : LongEdges)
		{
			if (Mesh.TriangleCount() >= MaxTriangles)
			{
				break;
			}
			if (Mesh.IsEdge(Eid))
			{
				FDynamicMesh3::FEdgeSplitInfo SplitInfo;
				Mesh.SplitEdge(Eid, SplitInfo);
			}
		}
	}

	for (const int32 Vid : Mesh.VertexIndicesItr())
	{
		FVector3d P = Mesh.GetVertex(Vid);
		P.Z += (Field.Sample(P.X / 100.0, P.Y / 100.0) + LiftM) * 100.0;
		Mesh.SetVertex(Vid, P);
	}
	return true;
}

FDynamicMesh3 FTAComponentMeshBuilder::BuildAreaMesh(ETAComponentType Type, const TArray<FVector2D>& InPolyM, float HeightM,
	const FTATerrainField* Field)
{
	FDynamicMesh3 Mesh;
	Mesh.EnableAttributes();
	Mesh.Attributes()->EnableMaterialID();

	TArray<FVector2D> PolyM = InPolyM;
	Sanitize(PolyM);
	if (!IsValidArea(PolyM))
	{
		return Mesh;
	}

	// With a field the origin is the lowest ground, so the slabs start a skirt below it and are then draped on the terrain.
	const bool bField = Field && Field->IsValid();
	switch (Type)
	{
	case ETAComponentType::Building:
		// Flat base and roof: only a hidden foundation below the lowest ground, no draping.
		AppendExtrudedPolygon(Mesh, PolyM, bField ? -FoundationM : 0.f, ClampBuildingHeight(HeightM), MaterialMain);
		break;
	case ETAComponentType::GardenPark:
		AppendExtrudedPolygon(Mesh, PolyM, bField ? -SlabSkirtM : 0.f, GardenSlabM, MaterialMain);
		break;
	case ETAComponentType::Plaza:
		AppendExtrudedPolygon(Mesh, PolyM, bField ? -SlabSkirtM : 0.f, PlazaSlabM, MaterialMain);
		AppendBorder(Mesh, PolyM, 0.f, PlazaSlabM + PlazaBorderRaiseM, PlazaBorderWidthM, MaterialBorder);
		break;
	default:
		break;
	}
	if (bField && Type != ETAComponentType::Building)
	{
		DrapeMesh(Mesh, *Field, static_cast<float>(Field->Step), TerrainLiftM);
	}
	return Mesh;
}

float FTAComponentMeshBuilder::VisibleWidthM(float WidthM, float CameraDistanceM)
{
	const float Base = FMath::Max(MinLineVisibleWidthM, FMath::IsFinite(WidthM) ? WidthM : MinLineVisibleWidthM);
	const float FromDistance = FMath::IsFinite(CameraDistanceM) ? FMath::Max(0.f, CameraDistanceM) * LinePixelsAtDistance : 0.f;
	return FMath::Max(Base, FromDistance);
}

int32 FTAComponentMeshBuilder::ComputeGardenTreeCount(double AreaM2)
{
	if (AreaM2 <= 0.0)
	{
		return 0;
	}
	return FMath::Clamp(FMath::RoundToInt(AreaM2 / GardenTreeAreaPerTreeM2), 1, MaxTreesPerGarden);
}

TArray<FVector2D> FTAComponentMeshBuilder::ScatterPointsInPolygon(const TArray<FVector2D>& PolyM, int32 Count, int32 Seed)
{
	TArray<FVector2D> Out;
	if (Count <= 0 || PolyM.Num() < 3)
	{
		return Out;
	}
	FBox2D Bounds(ForceInit);
	for (const FVector2D& P : PolyM)
	{
		Bounds += P;
	}
	FRandomStream Rng(Seed);
	Out.Reserve(Count);
	// Bounded attempts: a thin sliver polygon gets fewer trees rather than an endless loop.
	const int32 MaxAttempts = Count * 30;
	for (int32 Attempt = 0; Attempt < MaxAttempts && Out.Num() < Count; ++Attempt)
	{
		const FVector2D P(Rng.FRandRange(Bounds.Min.X, Bounds.Max.X), Rng.FRandRange(Bounds.Min.Y, Bounds.Max.Y));
		if (IsPointInPolygon(P, PolyM))
		{
			Out.Add(P);
		}
	}
	return Out;
}

int32 FTAComponentMeshBuilder::SeedFromGuid(const FGuid& Id)
{
	return static_cast<int32>(GetTypeHash(Id) & 0x7fffffff);
}
