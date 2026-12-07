#include "Twin/TAMeshBuilding.h"
#include "Chaos/TriangleMeshImplicitObject.h"
#include "Components/PrimitiveComponent.h"
#include "HAL/PlatformTime.h"
#include "PhysicsEngine/BodySetup.h"

namespace TAMeshBuildingPrivate
{
	static constexpr double WeldCm = 2.0;

	struct FUnionFind
	{
		TArray<int32> Parent;
		explicit FUnionFind(int32 N) { Parent.SetNumUninitialized(N); for (int32 i = 0; i < N; ++i) { Parent[i] = i; } }
		int32 Find(int32 X) { while (Parent[X] != X) { Parent[X] = Parent[Parent[X]]; X = Parent[X]; } return X; }
		void Union(int32 A, int32 B) { A = Find(A); B = Find(B); if (A != B) { Parent[B] = A; } }
	};
}

bool FTAMeshBuilding::BuildPieces(const TArray<FVector>& Verts, const TArray<FIntVector>& Tris, FTAMeshPieces& Out)
{
	using namespace TAMeshBuildingPrivate;
	Out = FTAMeshPieces();
	if (Verts.Num() == 0 || Tris.Num() == 0) { return false; }
	// weld: vertices within WeldCm of each other (on a grid) are one
	TMap<FIntVector, int32> Grid;
	Grid.Reserve(Verts.Num());
	TArray<int32> Rep;
	Rep.SetNumUninitialized(Verts.Num());
	for (int32 i = 0; i < Verts.Num(); ++i)
	{
		const FIntVector Cell(FMath::RoundToInt(Verts[i].X / WeldCm), FMath::RoundToInt(Verts[i].Y / WeldCm), FMath::RoundToInt(Verts[i].Z / WeldCm));
		if (const int32* Found = Grid.Find(Cell)) { Rep[i] = *Found; }
		else { Grid.Add(Cell, i); Rep[i] = i; }
	}
	FUnionFind UF(Verts.Num());
	for (const FIntVector& T : Tris)
	{
		if (!Verts.IsValidIndex(T.X) || !Verts.IsValidIndex(T.Y) || !Verts.IsValidIndex(T.Z)) { continue; }
		UF.Union(Rep[T.X], Rep[T.Y]);
		UF.Union(Rep[T.X], Rep[T.Z]);
	}
	TMap<int32, int32> PieceOfRoot;
	Out.TriPiece.SetNumUninitialized(Tris.Num());
	for (int32 t = 0; t < Tris.Num(); ++t)
	{
		const FIntVector& T = Tris[t];
		if (!Verts.IsValidIndex(T.X)) { Out.TriPiece[t] = INDEX_NONE; continue; }
		const int32 Root = UF.Find(Rep[T.X]);
		int32* P = PieceOfRoot.Find(Root);
		if (!P)
		{
			P = &PieceOfRoot.Add(Root, Out.PieceTris.Num());
			Out.PieceTris.AddDefaulted();
			Out.PieceBounds.Add(FBox(ForceInit));
		}
		Out.TriPiece[t] = *P;
		Out.PieceTris[*P].Add(t);
		FBox& B = Out.PieceBounds[*P];
		B += Verts[T.X]; B += Verts[T.Y]; B += Verts[T.Z];
	}
	return Out.Num() > 0;
}

TArray<FVector2D> FTAMeshBuilding::ConvexHull(TArray<FVector2D> P)
{
	if (P.Num() < 3) { return P; }
	P.Sort([](const FVector2D& A, const FVector2D& B) { return A.X < B.X || (A.X == B.X && A.Y < B.Y); });
	auto Cross = [](const FVector2D& O, const FVector2D& A, const FVector2D& B) { return (A.X - O.X) * (B.Y - O.Y) - (A.Y - O.Y) * (B.X - O.X); };
	TArray<FVector2D> H;
	H.SetNum(P.Num() * 2);
	int32 K = 0;
	for (int32 i = 0; i < P.Num(); ++i)
	{
		while (K >= 2 && Cross(H[K - 2], H[K - 1], P[i]) <= 0.0) { --K; }
		H[K++] = P[i];
	}
	for (int32 i = P.Num() - 2, T = K + 1; i >= 0; --i)
	{
		while (K >= T && Cross(H[K - 2], H[K - 1], P[i]) <= 0.0) { --K; }
		H[K++] = P[i];
	}
	H.SetNum(K - 1);
	return H;
}

double FTAMeshBuilding::PolygonArea(const TArray<FVector2D>& Poly)
{
	double A = 0.0;
	for (int32 i = 0; i < Poly.Num(); ++i) { const FVector2D& P = Poly[i]; const FVector2D& Q = Poly[(i + 1) % Poly.Num()]; A += P.X * Q.Y - Q.X * P.Y; }
	return FMath::Abs(A) * 0.5;
}

bool FTAMeshBuilding::LooksLikeBuilding(const FBox& B)
{
	if (!B.IsValid) { return false; }
	const FVector S = B.GetSize();
	const double HeightM = S.Z / 100.0, WidthM = FMath::Max(S.X, S.Y) / 100.0;
	if (HeightM < 3.0 || HeightM > 800.0 || WidthM > 600.0 || WidthM < 2.0) { return false; }
	return HeightM >= 8.0 || HeightM * 5.0 >= WidthM; // a flat plate of terrain is wide and low
}

bool FTAMeshBuilding::ShapeAt(const TArray<FVector>& Verts, const TArray<FIntVector>& Tris, const FTAMeshPieces& Pieces, const FVector& Point, FTAMeshBuildingShape& Out, double MaxDistCm)
{
	Out = FTAMeshBuildingShape();
	int32 BestPiece = INDEX_NONE;
	double BestDist = MaxDistCm;
	for (int32 p = 0; p < Pieces.Num(); ++p)
	{
		if (!Pieces.PieceBounds[p].ExpandBy(MaxDistCm).IsInside(Point)) { continue; }
		for (const int32 t : Pieces.PieceTris[p])
		{
			const FIntVector& T = Tris[t];
			const FVector C = FMath::ClosestPointOnTriangleToPoint(Point, Verts[T.X], Verts[T.Y], Verts[T.Z]);
			const double D = FVector::Dist(C, Point);
			if (D < BestDist) { BestDist = D; BestPiece = p; }
		}
	}
	if (BestPiece == INDEX_NONE) { return false; }
	const FBox& B = Pieces.PieceBounds[BestPiece];
	if (!LooksLikeBuilding(B)) { return false; }
	TArray<FVector2D> Pts;
	TSet<int32> Seen;
	for (const int32 t : Pieces.PieceTris[BestPiece])
	{
		const FIntVector& T = Tris[t];
		for (const int32 V : { T.X, T.Y, T.Z }) { if (!Seen.Contains(V)) { Seen.Add(V); Pts.Add(FVector2D(Verts[V].X, Verts[V].Y)); } }
	}
	const TArray<FVector2D> Hull = ConvexHull(Pts);
	if (Hull.Num() < 3) { return false; }
	Out.RingWorldCm.Reserve(Hull.Num());
	for (const FVector2D& H : Hull) { Out.RingWorldCm.Add(FVector(H.X, H.Y, B.Min.Z)); }
	Out.BoundsCm = B;
	Out.CentreCm = FVector((B.Min.X + B.Max.X) * 0.5, (B.Min.Y + B.Max.Y) * 0.5, B.Min.Z);
	Out.HeightM = static_cast<float>(B.GetSize().Z / 100.0);
	Out.AreaM2 = static_cast<float>(PolygonArea(Hull) / 10000.0);
	Out.TriangleCount = Pieces.PieceTris[BestPiece].Num();
	Out.Key = FString::Printf(TEXT("mesh|%lld|%lld|%d"), static_cast<int64>(FMath::RoundToDouble(Out.CentreCm.X / 100.0)), static_cast<int64>(FMath::RoundToDouble(Out.CentreCm.Y / 100.0)), FMath::RoundToInt(Out.HeightM));
	Out.bValid = true;
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// The tiles
// ---------------------------------------------------------------------------------------------------------------------

bool FTAMeshBuildingCache::Gather(const UPrimitiveComponent* Comp, TArray<FVector>& OutVerts, TArray<FIntVector>& OutTris)
{
	UBodySetup* Body = const_cast<UPrimitiveComponent*>(Comp)->GetBodySetup();
	if (!Body || Body->TriMeshGeometries.Num() == 0) { return false; }
	for (const Chaos::FTriangleMeshImplicitObjectPtr& Ptr : Body->TriMeshGeometries)
	{
		const Chaos::FTriangleMeshImplicitObject* Tri = Ptr.GetReference();
		if (!Tri) { continue; }
		const auto& Particles = Tri->Particles();
		const int32 Base = OutVerts.Num();
		for (uint32 i = 0; i < Particles.Size(); ++i)
		{
			const auto& X = Particles.GetX(i);
			OutVerts.Add(FVector(X.X, X.Y, X.Z));
		}
		const Chaos::FTrimeshIndexBuffer& E = Tri->Elements();
		if (E.RequiresLargeIndices())
		{
			for (const auto& T : E.GetLargeIndexBuffer()) { OutTris.Add(FIntVector(Base + T[0], Base + T[1], Base + T[2])); }
		}
		else
		{
			for (const auto& T : E.GetSmallIndexBuffer()) { OutTris.Add(FIntVector(Base + T[0], Base + T[1], Base + T[2])); }
		}
	}
	return OutVerts.Num() > 0 && OutTris.Num() > 0;
}

TSharedPtr<FTAMeshBuildingCache::FEntry> FTAMeshBuildingCache::FindOrCreate(const UPrimitiveComponent* Comp)
{
	const double Now = FPlatformTime::Seconds();
	for (int32 i = Entries.Num() - 1; i >= 0; --i) { if (!Entries[i]->Comp.IsValid()) { Entries.RemoveAtSwap(i); } }
	for (const TSharedPtr<FEntry>& E : Entries) { if (E->Comp.Get() == Comp) { E->LastUsed = Now; return E; } }
	TSharedPtr<FEntry> E = MakeShared<FEntry>();
	E->Comp = Comp;
	E->LastUsed = Now;
	const double T0 = FPlatformTime::Seconds();
	if (Gather(Comp, E->Verts, E->Tris)) { FTAMeshBuilding::BuildPieces(E->Verts, E->Tris, E->Pieces); }
	else { E->bFailed = true; }
	LastPrepareMs = (FPlatformTime::Seconds() - T0) * 1000.0;
	if (Entries.Num() >= 24)
	{
		int32 Oldest = 0;
		for (int32 i = 1; i < Entries.Num(); ++i) { if (Entries[i]->LastUsed < Entries[Oldest]->LastUsed) { Oldest = i; } }
		Entries.RemoveAtSwap(Oldest);
	}
	Entries.Add(E);
	return E;
}

bool FTAMeshBuildingCache::Resolve(const FHitResult& Hit, FTAMeshBuildingShape& Out)
{
	Out = FTAMeshBuildingShape();
	LastReason.Reset();
	const UPrimitiveComponent* Comp = Hit.GetComponent();
	if (!Comp) { LastReason = TEXT("the ray hit no component"); return false; }
	TSharedPtr<FEntry> E = FindOrCreate(Comp);
	if (!E.IsValid() || E->bFailed)
	{
		// The collision mesh may not be cooked yet: forget the failure so the next hover tries again.
		if (E.IsValid() && E->bFailed) { Entries.Remove(E); }
		LastReason = FString::Printf(TEXT("no readable collision mesh on %s (mesh colliders off, or not cooked yet)"), *Comp->GetClass()->GetName());
		return false;
	}
	const FTransform& Xf = Comp->GetComponentTransform();
	const FVector LocalPoint = Xf.InverseTransformPosition(Hit.ImpactPoint);
	FTAMeshBuildingShape Local;
	bool bFound = FTAMeshBuilding::ShapeAt(E->Verts, E->Tris, E->Pieces, LocalPoint, Local);
	if (!bFound)
	{
		// Some collision meshes are cooked mirrored in X (the mesh component asks for a "negative X" trimesh): try the mirrored point, then mirror the shape back.
		const FVector Mirrored(-LocalPoint.X, LocalPoint.Y, LocalPoint.Z);
		if (FTAMeshBuilding::ShapeAt(E->Verts, E->Tris, E->Pieces, Mirrored, Local))
		{
			bFound = true;
			FBox B(ForceInit);
			for (FVector& P : Local.RingWorldCm) { P.X = -P.X; }
			Algo::Reverse(Local.RingWorldCm); // mirroring flips the winding
			B += FVector(-Local.BoundsCm.Min.X, Local.BoundsCm.Min.Y, Local.BoundsCm.Min.Z);
			B += FVector(-Local.BoundsCm.Max.X, Local.BoundsCm.Max.Y, Local.BoundsCm.Max.Z);
			Local.BoundsCm = B;
			Local.CentreCm.X = -Local.CentreCm.X;
		}
	}
	if (!bFound) { LastReason = FString::Printf(TEXT("no building-like piece near the hit (%d pieces, %d triangles in this tile)"), E->Pieces.Num(), E->Tris.Num()); return false; }
	// Back to the world. (The map's tiles are not rotated or scaled in a way that matters for a footprint: the transform is applied to every point.)
	Out = Local;
	Out.RingWorldCm.Reset();
	FBox WorldBounds(ForceInit);
	for (const FVector& P : Local.RingWorldCm) { Out.RingWorldCm.Add(Xf.TransformPosition(P)); }
	for (const FVector& C : { Local.BoundsCm.Min, Local.BoundsCm.Max, FVector(Local.BoundsCm.Min.X, Local.BoundsCm.Min.Y, Local.BoundsCm.Max.Z), FVector(Local.BoundsCm.Max.X, Local.BoundsCm.Max.Y, Local.BoundsCm.Min.Z) }) { WorldBounds += Xf.TransformPosition(C); }
	Out.BoundsCm = WorldBounds;
	Out.CentreCm = Xf.TransformPosition(Local.CentreCm);
	Out.HeightM = static_cast<float>(WorldBounds.GetSize().Z / 100.0);
	return true;
}
