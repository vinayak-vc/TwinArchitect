#include "Models/TAModelSpecCompiler.h"
#include "Algo/Reverse.h"

namespace TAModelCompilerPrivate
{
	static FVector3f F(const FVector& V)
	{
		return FVector3f(static_cast<float>(V.X), static_cast<float>(V.Y), static_cast<float>(V.Z));
	}

	/** Rotation (about X, then Y, then Z) and a translation. */
	struct FXf
	{
		FQuat Q = FQuat::Identity;
		FVector At = FVector::ZeroVector;
		FVector Point(const FVector& P) const { return Q.RotateVector(P) + At; }
		FVector Rot(const FVector& V) const { return Q.RotateVector(V); }
	};

	struct FBuilder
	{
		struct FPrim
		{
			TArray<FVector3f> P;
			TArray<FVector3f> N;
			TArray<uint32> I;
		};
		TArray<FPrim> Prims;
		int32 Tris = 0;
		int32 MaxTris = 0;
		bool bOverflow = false;
		FVector Min = FVector(DBL_MAX, DBL_MAX, DBL_MAX);
		FVector Max = FVector(-DBL_MAX, -DBL_MAX, -DBL_MAX);

		/** One triangle with per-vertex normals. Wound so (B-A)x(C-A) agrees with the normals; degenerate ones are dropped. */
		void Tri(int32 M, FVector A, FVector B, FVector C, FVector Na, FVector Nb, FVector Nc)
		{
			if (bOverflow)
			{
				return;
			}
			const FVector G = (B - A) ^ (C - A);
			if (G.SizeSquared() < 1e-14)
			{
				return;
			}
			if ((G | (Na + Nb + Nc)) < 0.0)
			{
				Swap(B, C);
				Swap(Nb, Nc);
			}
			if (Tris >= MaxTris)
			{
				bOverflow = true;
				return;
			}
			FPrim& Pr = Prims[M];
			const uint32 Base = static_cast<uint32>(Pr.P.Num());
			Pr.P.Add(F(A));
			Pr.P.Add(F(B));
			Pr.P.Add(F(C));
			Pr.N.Add(F(Na.GetSafeNormal()));
			Pr.N.Add(F(Nb.GetSafeNormal()));
			Pr.N.Add(F(Nc.GetSafeNormal()));
			Pr.I.Add(Base);
			Pr.I.Add(Base + 1);
			Pr.I.Add(Base + 2);
			++Tris;
			for (const FVector* V : { &A, &B, &C })
			{
				Min = Min.ComponentMin(*V);
				Max = Max.ComponentMax(*V);
			}
		}

		void Quad(int32 M, const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& N)
		{
			Tri(M, A, B, C, N, N, N);
			Tri(M, A, C, D, N, N, N);
		}

		/** Extrudes a convex polygon (x, z) from Y0 to Y1. Flat shaded, with caps. */
		void Prism(int32 M, const TArray<FVector2D>& Poly, double Y0, double Y1, const FXf& Xf)
		{
			const int32 N = Poly.Num();
			if (N < 3)
			{
				return;
			}
			double Cx = 0.0;
			double Cz = 0.0;
			for (const FVector2D& P : Poly)
			{
				Cx += P.X;
				Cz += P.Y;
			}
			Cx /= N;
			Cz /= N;
			for (int32 i = 0; i < N && !bOverflow; ++i)
			{
				const FVector2D P0 = Poly[i];
				const FVector2D P1 = Poly[(i + 1) % N];
				const FVector A(P0.X, Y0, P0.Y);
				const FVector B(P1.X, Y0, P1.Y);
				const FVector C(P1.X, Y1, P1.Y);
				const FVector D(P0.X, Y1, P0.Y);
				const FVector Mid((P0.X + P1.X) * 0.5 - Cx, 0.0, (P0.Y + P1.Y) * 0.5 - Cz);
				FVector Nrm = ((B - A) ^ (D - A)).GetSafeNormal();
				if ((Nrm | Mid) < 0.0)
				{
					Nrm = -Nrm;
				}
				Quad(M, Xf.Point(A), Xf.Point(B), Xf.Point(C), Xf.Point(D), Xf.Rot(Nrm));
			}
			for (int32 Cap = 0; Cap < 2; ++Cap)
			{
				const double Y = Cap == 0 ? Y1 : Y0;
				const FVector Nrm = Xf.Rot(FVector(0.0, Cap == 0 ? 1.0 : -1.0, 0.0));
				for (int32 i = 0; i < N && !bOverflow; ++i)
				{
					const FVector2D P0 = Poly[i];
					const FVector2D P1 = Poly[(i + 1) % N];
					Tri(M, Xf.Point(FVector(Cx, Y, Cz)), Xf.Point(FVector(P0.X, Y, P0.Y)), Xf.Point(FVector(P1.X, Y, P1.Y)), Nrm, Nrm, Nrm);
				}
			}
		}

		/**
		 * Surface of revolution about the Y axis. Profile = (radius, y) listed bottom to top so its normals point outward:
		 * bottom centre -> out -> up -> in to the top centre.
		 */
		void Lathe(int32 M, const TArray<FVector2D>& Prof, int32 Segs, const FXf& Xf, double SmoothDeg)
		{
			const int32 N = Prof.Num();
			if (N < 2 || Segs < 3)
			{
				return;
			}
			TArray<FVector2D> SegN;
			for (int32 i = 0; i < N - 1; ++i)
			{
				const FVector2D V(Prof[i + 1].Y - Prof[i].Y, -(Prof[i + 1].X - Prof[i].X)); // (radial, y)
				SegN.Add(V.GetSafeNormal());
			}
			const double CosLimit = FMath::Cos(FMath::DegreesToRadians(SmoothDeg));
			auto Ring = [&](double R, double Y, const FVector2D& Nrm, int32 K, FVector& OutP, FVector& OutN)
			{
				const double Th = 2.0 * PI * K / Segs;
				const double C = FMath::Cos(Th);
				const double S = FMath::Sin(Th);
				OutP = Xf.Point(FVector(R * C, Y, R * S));
				OutN = Xf.Rot(FVector(Nrm.X * C, Nrm.Y, Nrm.X * S));
			};
			for (int32 i = 0; i < N - 1 && !bOverflow; ++i)
			{
				FVector2D N0 = SegN[i];
				FVector2D N1 = SegN[i];
				if (i > 0 && FVector2D::DotProduct(SegN[i - 1], SegN[i]) > CosLimit)
				{
					N0 = (SegN[i - 1] + SegN[i]).GetSafeNormal();
				}
				if (i < N - 2 && FVector2D::DotProduct(SegN[i], SegN[i + 1]) > CosLimit)
				{
					N1 = (SegN[i] + SegN[i + 1]).GetSafeNormal();
				}
				const double R0 = Prof[i].X, Y0 = Prof[i].Y, R1 = Prof[i + 1].X, Y1 = Prof[i + 1].Y;
				for (int32 K = 0; K < Segs && !bOverflow; ++K)
				{
					FVector P00, Q00, P01, Q01, P10, Q10, P11, Q11;
					Ring(R0, Y0, N0, K, P00, Q00);
					Ring(R0, Y0, N0, K + 1, P01, Q01);
					Ring(R1, Y1, N1, K, P10, Q10);
					Ring(R1, Y1, N1, K + 1, P11, Q11);
					if (R0 > 1e-9)
					{
						Tri(M, P00, P01, P11, Q00, Q01, Q11);
					}
					if (R1 > 1e-9)
					{
						Tri(M, P00, P11, P10, Q00, Q11, Q10);
					}
				}
			}
		}
	};

	static void PutU32(TArray<uint8>& B, uint32 V)
	{
		B.Add(static_cast<uint8>(V & 0xFF));
		B.Add(static_cast<uint8>((V >> 8) & 0xFF));
		B.Add(static_cast<uint8>((V >> 16) & 0xFF));
		B.Add(static_cast<uint8>((V >> 24) & 0xFF));
	}

	static void Pad4(TArray<uint8>& B, uint8 Fill)
	{
		while (B.Num() % 4 != 0)
		{
			B.Add(Fill);
		}
	}

	/** A JSON-safe name: no quotes, backslashes or control characters; never empty. */
	static FString SafeName(const FString& In, const TCHAR* Fallback)
	{
		FString Out;
		for (const TCHAR C : In)
		{
			if (C >= 32 && C < 127 && C != TEXT('"') && C != TEXT('\\'))
			{
				Out.AppendChar(C);
			}
		}
		Out = Out.TrimStartAndEnd();
		if (Out.Len() > 40)
		{
			Out.LeftInline(40);
		}
		return Out.IsEmpty() ? FString(Fallback) : Out;
	}
}

FTAModelCompileResult FTAModelSpecCompiler::Compile(const FTAModelSpec& Spec, const FTAModelSpecLimits& L)
{
	using namespace TAModelCompilerPrivate;
	FTAModelCompileResult R;
	if (Spec.Parts.Num() == 0)
	{
		R.Error = TEXT("The model has no parts");
		return R;
	}
	if (Spec.Parts.Num() > L.MaxParts)
	{
		R.Error = FString::Printf(TEXT("Too many parts (%d, the limit is %d)"), Spec.Parts.Num(), L.MaxParts);
		return R;
	}
	if (Spec.Materials.Num() > L.MaxMaterials)
	{
		R.Error = FString::Printf(TEXT("Too many materials (%d, the limit is %d)"), Spec.Materials.Num(), L.MaxMaterials);
		return R;
	}

	TArray<FTAModelMaterialSpec> Materials = Spec.Materials;
	if (Materials.Num() == 0)
	{
		Materials.Add(FTAModelMaterialSpec());
	}

	FBuilder B;
	B.MaxTris = L.MaxTriangles;
	B.Prims.SetNum(Materials.Num());

	for (const FTAModelPart& Part : Spec.Parts)
	{
		if (B.bOverflow)
		{
			break;
		}
		const int32 M = (Part.Material >= 0 && Part.Material < Materials.Num()) ? Part.Material : 0;
		FXf Xf;
		Xf.Q = FQuat(FVector::ZAxisVector, FMath::DegreesToRadians(Part.RotDeg.Z)) * FQuat(FVector::YAxisVector, FMath::DegreesToRadians(Part.RotDeg.Y))
			* FQuat(FVector::XAxisVector, FMath::DegreesToRadians(Part.RotDeg.X));
		Xf.At = Part.Pos;
		const int32 Segs = FMath::Clamp(Part.Segments, 6, L.MaxSides);

		switch (Part.Shape)
		{
		case ETAPartShape::Box:
		{
			const double Hx = Part.Size.X * 0.5;
			const double Hz = Part.Size.Z * 0.5;
			B.Prism(M, { FVector2D(-Hx, -Hz), FVector2D(Hx, -Hz), FVector2D(Hx, Hz), FVector2D(-Hx, Hz) }, 0.0, Part.Size.Y, Xf);
			break;
		}
		case ETAPartShape::Prism:
		{
			const int32 Sides = FMath::Clamp(Part.Sides, 3, L.MaxSides);
			TArray<FVector2D> Poly;
			for (int32 k = 0; k < Sides; ++k)
			{
				const double A = 2.0 * PI * k / Sides;
				Poly.Add(FVector2D(Part.Radius * FMath::Cos(A), Part.Radius * FMath::Sin(A)));
			}
			B.Prism(M, Poly, 0.0, Part.Height, Xf);
			break;
		}
		case ETAPartShape::Cylinder:
			B.Lathe(M, { FVector2D(0.0, 0.0), FVector2D(Part.Radius, 0.0), FVector2D(Part.Radius, Part.Height), FVector2D(0.0, Part.Height) }, Segs, Xf, 40.0);
			break;
		case ETAPartShape::Cone:
		{
			TArray<FVector2D> Prof = { FVector2D(0.0, 0.0), FVector2D(Part.Radius, 0.0), FVector2D(Part.RadiusTop, Part.Height) };
			if (Part.RadiusTop > 1e-9)
			{
				Prof.Add(FVector2D(0.0, Part.Height));
			}
			B.Lathe(M, Prof, Segs, Xf, 40.0);
			break;
		}
		case ETAPartShape::Dome:
		{
			constexpr int32 Rings = 6;
			TArray<FVector2D> Prof = { FVector2D(0.0, 0.0), FVector2D(Part.Radius, 0.0) };
			for (int32 i = 1; i <= Rings; ++i)
			{
				const double A = (PI * 0.5) * i / Rings;
				Prof.Add(FVector2D(Part.Radius * FMath::Cos(A), Part.Height * FMath::Sin(A)));
			}
			B.Lathe(M, Prof, Segs, Xf, 60.0);
			break;
		}
		case ETAPartShape::Lathe:
		{
			TArray<FVector2D> Prof = Part.Profile;
			if (Prof.Num() >= 2 && Prof[0].Y > Prof.Last().Y)
			{
				Algo::Reverse(Prof); // listed top to bottom: the normals would point inward
			}
			B.Lathe(M, Prof, Segs, Xf, 40.0);
			break;
		}
		}
	}

	if (B.bOverflow)
	{
		R.Error = FString::Printf(TEXT("The model is too detailed (more than %d triangles): use fewer parts or fewer segments"), L.MaxTriangles);
		return R;
	}
	if (B.Tris == 0)
	{
		R.Error = TEXT("The model has no visible geometry (check the sizes and radii)");
		return R;
	}
	const FVector Size = B.Max - B.Min;
	if (Size.X > L.MaxExtentM + 0.01 || Size.Y > L.MaxExtentM + 0.01 || Size.Z > L.MaxExtentM + 0.01)
	{
		R.Error = FString::Printf(TEXT("The model is %.0f x %.0f x %.0f m, the limit is %.0f m per side"), Size.X, Size.Y, Size.Z, L.MaxExtentM);
		return R;
	}

	// ---- write the .glb ----
	TArray<uint8> Bin;
	FString Views, Accessors, Primitives, MaterialsJson;
	int32 ViewCount = 0;
	int32 AccessorCount = 0;
	auto AddView = [&](const void* Data, int32 Bytes, int32 Target)
	{
		Views += FString::Printf(TEXT("%s{\"buffer\":0,\"byteOffset\":%d,\"byteLength\":%d,\"target\":%d}"), Views.IsEmpty() ? TEXT("") : TEXT(","),
			Bin.Num(), Bytes, Target);
		Bin.Append(static_cast<const uint8*>(Data), Bytes);
		Pad4(Bin, 0);
		return ViewCount++;
	};

	TArray<int32> Remap;
	Remap.Init(INDEX_NONE, Materials.Num());
	int32 UsedCount = 0;
	for (int32 M = 0; M < Materials.Num(); ++M)
	{
		const FBuilder::FPrim& Pr = B.Prims[M];
		if (Pr.I.Num() == 0)
		{
			continue;
		}
		Remap[M] = UsedCount++;
		const int32 Pv = AddView(Pr.P.GetData(), Pr.P.Num() * 12, 34962);
		const int32 Nv = AddView(Pr.N.GetData(), Pr.N.Num() * 12, 34962);
		const int32 Iv = AddView(Pr.I.GetData(), Pr.I.Num() * 4, 34963);
		FVector3f Lo(FLT_MAX, FLT_MAX, FLT_MAX), Hi(-FLT_MAX, -FLT_MAX, -FLT_MAX);
		for (const FVector3f& P : Pr.P)
		{
			Lo = Lo.ComponentMin(P);
			Hi = Hi.ComponentMax(P);
		}
		const int32 Base = AccessorCount;
		const FString Comma = Accessors.IsEmpty() ? FString() : FString(TEXT(","));
		Accessors += FString::Printf(TEXT("%s{\"bufferView\":%d,\"componentType\":5126,\"count\":%d,\"type\":\"VEC3\",\"min\":[%.9g,%.9g,%.9g],\"max\":[%.9g,%.9g,%.9g]},"),
			*Comma, Pv, Pr.P.Num(), Lo.X, Lo.Y, Lo.Z, Hi.X, Hi.Y, Hi.Z);
		Accessors += FString::Printf(TEXT("{\"bufferView\":%d,\"componentType\":5126,\"count\":%d,\"type\":\"VEC3\"},"), Nv, Pr.N.Num());
		Accessors += FString::Printf(TEXT("{\"bufferView\":%d,\"componentType\":5125,\"count\":%d,\"type\":\"SCALAR\"}"), Iv, Pr.I.Num());
		AccessorCount += 3;
		Primitives += FString::Printf(TEXT("%s{\"attributes\":{\"POSITION\":%d,\"NORMAL\":%d},\"indices\":%d,\"material\":%d,\"mode\":4}"),
			Primitives.IsEmpty() ? TEXT("") : TEXT(","), Base, Base + 1, Base + 2, Remap[M]);

		const FLinearColor& C = Materials[M].Colour;
		MaterialsJson += FString::Printf(
			TEXT("%s{\"name\":\"%s\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[%.6f,%.6f,%.6f,1],\"metallicFactor\":0,\"roughnessFactor\":0.85}}"),
			MaterialsJson.IsEmpty() ? TEXT("") : TEXT(","), *SafeName(Materials[M].Name, TEXT("Material")), FMath::Clamp(C.R, 0.f, 1.f),
			FMath::Clamp(C.G, 0.f, 1.f), FMath::Clamp(C.B, 0.f, 1.f));
	}

	const FString Name = SafeName(Spec.Name, TEXT("AI model"));
	const FString Json = FString::Printf(
		TEXT("{\"asset\":{\"version\":\"2.0\",\"generator\":\"TwinArchitect ModelSpecCompiler\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
			 "\"nodes\":[{\"mesh\":0,\"name\":\"%s\"}],\"meshes\":[{\"name\":\"%s\",\"primitives\":[%s]}],\"materials\":[%s],"
			 "\"accessors\":[%s],\"bufferViews\":[%s],\"buffers\":[{\"byteLength\":%d}]}"),
		*Name, *Name, *Primitives, *MaterialsJson, *Accessors, *Views, Bin.Num());

	FTCHARToUTF8 Utf8(*Json);
	TArray<uint8> JsonBytes;
	JsonBytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	Pad4(JsonBytes, 0x20);
	Pad4(Bin, 0);

	const uint32 Total = 12 + 8 + JsonBytes.Num() + 8 + Bin.Num();
	R.Glb.Reserve(Total);
	PutU32(R.Glb, 0x46546C67u); // "glTF"
	PutU32(R.Glb, 2u);
	PutU32(R.Glb, Total);
	PutU32(R.Glb, static_cast<uint32>(JsonBytes.Num()));
	PutU32(R.Glb, 0x4E4F534Au); // JSON
	R.Glb.Append(JsonBytes);
	PutU32(R.Glb, static_cast<uint32>(Bin.Num()));
	PutU32(R.Glb, 0x004E4942u); // BIN
	R.Glb.Append(Bin);

	R.bOk = true;
	R.Triangles = B.Tris;
	R.SizeM = Size;
	return R;
}
