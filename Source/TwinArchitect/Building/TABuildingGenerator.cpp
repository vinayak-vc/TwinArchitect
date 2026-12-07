#include "Building/TABuildingGenerator.h"
#include "Building/TAFootprintLibrary.h"
#include "Math/Vector2D.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"

namespace
{
	// Extrude a 2D CCW polygon (metres) from Z0 to Z1 (metres) into Mesh (converted to UE cm).
	// MaterialID: 0 = slab, 1 = glass/facade (mullions rendered via material lines for 60fps perf).
	void AppendExtrudedPrism(
		UE::Geometry::FDynamicMesh3& Mesh,
		const TArray<FVector2D>& PolyM,
		float Z0M,
		float Z1M,
		int32 MaterialID)
	{
		const int32 N = PolyM.Num();
		if (N < 3)
		{
			return;
		}

		UE::Geometry::FDynamicMeshMaterialAttribute* MatAttr = Mesh.HasAttributes() ? Mesh.Attributes()->GetMaterialID() : nullptr;

		TArray<int32> BotVerts;
		TArray<int32> TopVerts;
		BotVerts.Reserve(N);
		TopVerts.Reserve(N);

		for (int32 i = 0; i < N; ++i)
		{
			const double X = PolyM[i].X * 100.0;
			const double Y = PolyM[i].Y * 100.0;
			BotVerts.Add(Mesh.AppendVertex(FVector3d(X, Y, Z0M * 100.0)));
			TopVerts.Add(Mesh.AppendVertex(FVector3d(X, Y, Z1M * 100.0)));
		}

		auto AddTri = [&](int32 A, int32 B, int32 C)
		{
			const int32 Tid = Mesh.AppendTriangle(A, B, C);
			if (MatAttr && Tid >= 0)
			{
				MatAttr->SetValue(Tid, MaterialID);
			}
		};

		// Side quads
		for (int32 i = 0; i < N; ++i)
		{
			const int32 Next = (i + 1) % N;
			AddTri(BotVerts[i], BotVerts[Next], TopVerts[Next]);
			AddTri(BotVerts[i], TopVerts[Next], TopVerts[i]);
		}

		// Fan caps (valid for convex/star-shaped footprints)
		for (int32 i = 1; i < N - 1; ++i)
		{
			AddTri(TopVerts[0], TopVerts[i], TopVerts[i + 1]);
			AddTri(BotVerts[0], BotVerts[i + 1], BotVerts[i]);
		}
	}
}

FTABuildingMeshData UTABuildingGenerator::Generate(const FTABuildingSpec& Spec, uint32 Seed)
{
	FTABuildingMeshData Result;
	const float SlabH = 0.4f;
	const float GlassH = FMath::Max(0.2f, Spec.FloorHeight - SlabH);

	const float MinDim = FMath::Min(Spec.FootprintWidth, Spec.FootprintDepth);
	const TArray<FVector2D> BaseRect = UTAFootprintLibrary::Rect(Spec.FootprintWidth, Spec.FootprintDepth);
	const TArray<FVector2D> BaseRound = UTAFootprintLibrary::Ellipse(MinDim, MinDim, FMath::Max(24, Spec.CrystalFacets));
	const TArray<FVector2D> BaseOval = UTAFootprintLibrary::Ellipse(Spec.FootprintWidth, Spec.FootprintDepth, 32);
	const TArray<FVector2D> PodiumPoly = UTAFootprintLibrary::Rect(
		Spec.FootprintWidth * Spec.PodiumScale,
		Spec.FootprintDepth * Spec.PodiumScale);

	auto TransformPoly = [](const TArray<FVector2D>& Poly, float Scale, float RotDeg, const FVector2D& Offset = FVector2D(0.0, 0.0)) -> TArray<FVector2D>
	{
		const float Rad = FMath::DegreesToRadians(RotDeg);
		const float CosA = FMath::Cos(Rad);
		const float SinA = FMath::Sin(Rad);
		TArray<FVector2D> Out;
		Out.Reserve(Poly.Num());
		for (const FVector2D& P : Poly)
		{
			const FVector2D S = P * Scale;
			Out.Add(FVector2D(S.X * CosA - S.Y * SinA, S.X * SinA + S.Y * CosA) + Offset);
		}
		return Out;
	};

	const TArray<FVector2D> BaseCrystal = UTAFootprintLibrary::RegularPolygon(FMath::Clamp(Spec.CrystalFacets, 5, 64), MinDim * 0.5f);

	auto AddFloorMesh = [&](int32 FloorIdx, int32 TowerIdx, const TArray<FVector2D>& Footprint)
	{
		FTAFloorMeshData Floor;
		Floor.FloorIndex = FloorIdx;
		Floor.TowerIndex = TowerIdx;
		Floor.BaseZ = FloorIdx * Spec.FloorHeight;
		Floor.Height = Spec.FloorHeight;
		Floor.Footprint = Footprint;

		Floor.Mesh.EnableAttributes();
		Floor.Mesh.Attributes()->EnableMaterialID();

		AppendExtrudedPrism(Floor.Mesh, Floor.Footprint, Floor.BaseZ, Floor.BaseZ + SlabH, 0);
		const TArray<FVector2D> GlassPoly = UTAFootprintLibrary::Inset(Floor.Footprint, 0.15f);
		AppendExtrudedPrism(Floor.Mesh, GlassPoly, Floor.BaseZ + SlabH, Floor.BaseZ + Spec.FloorHeight, 1);

		Result.Floors.Add(MoveTemp(Floor));
	};

	if (Spec.Form == ETABuildingForm::Twin)
	{
		const float SharedW = Spec.FootprintWidth * 2.f + Spec.TowerSpacing;
		const TArray<FVector2D> SharedPodium = UTAFootprintLibrary::Rect(SharedW * Spec.PodiumScale, Spec.FootprintDepth * Spec.PodiumScale);
		const int32 TowerBFloors = GetTowerFloorCount(Spec, 1);
		const float OffsetX = (Spec.FootprintWidth + Spec.TowerSpacing) * 0.5f;

		for (int32 i = 0; i < Spec.Floors; ++i)
		{
			if (i < Spec.PodiumFloors)
			{
				AddFloorMesh(i, 0, UTAFootprintLibrary::Inset(SharedPodium, i * 1.0f));
			}
			else
			{
				AddFloorMesh(i, 0, TransformPoly(BaseRect, 1.f, 0.f, FVector2D(-OffsetX, 0.f)));
				if (i < TowerBFloors)
				{
					AddFloorMesh(i, 1, TransformPoly(BaseRect, 1.f, 0.f, FVector2D(OffsetX, -0.25f * Spec.FootprintDepth)));
				}
			}
		}

		FRandomStream Rng(static_cast<int32>(Seed));
		for (int32 gIdx = 0; gIdx < Spec.SkyGardenFloors.Num(); ++gIdx)
		{
			const int32 GFloor = Spec.SkyGardenFloors[gIdx];
			const bool bTowerB = (gIdx % 2 == 1) && (GFloor < TowerBFloors);
			const float TX = bTowerB ? OffsetX : -OffsetX;
			const float TY = bTowerB ? (-0.25f * Spec.FootprintDepth) : 0.f;
			const float GZ = GFloor * Spec.FloorHeight;

			FTAExtraMeshData Garden;
			Garden.FloorIndex = GFloor;
			Garden.Tag = TEXT("SkyGarden");
			Garden.Mesh.EnableAttributes();
			Garden.Mesh.Attributes()->EnableMaterialID();
			const TArray<FVector2D> SlabPoly = TransformPoly(UTAFootprintLibrary::Rect(Spec.FootprintWidth + 1.5f, 4.f), 1.f, 0.f, FVector2D(TX, TY + Spec.FootprintDepth * 0.5f + 1.5f));
			AppendExtrudedPrism(Garden.Mesh, SlabPoly, GZ, GZ + 0.35f, 0);
			Result.Extras.Add(MoveTemp(Garden));

			for (int32 t = 0; t < 3; ++t)
			{
				FTATreeInstanceData Tree;
				Tree.FloorIndex = GFloor;
				Tree.LocationCm = FVector((TX - 6.f + t * 6.f) * 100.f, (TY + Spec.FootprintDepth * 0.5f + 1.5f) * 100.f, (GZ + 0.35f) * 100.f);
				Tree.Scale = Rng.FRandRange(0.85f, 1.2f);
				Result.Trees.Add(Tree);
			}
		}

		if (Spec.bHelipad)
		{
			FTAExtraMeshData Helipad;
			Helipad.FloorIndex = Spec.Floors - 1;
			Helipad.Tag = TEXT("Helipad");
			Helipad.Mesh.EnableAttributes();
			Helipad.Mesh.Attributes()->EnableMaterialID();
			const float RoofZ = Spec.Floors * Spec.FloorHeight;
			const TArray<FVector2D> PadPoly = TransformPoly(UTAFootprintLibrary::Rect(12.f, 12.f), 1.f, 0.f, FVector2D(-OffsetX, 0.f));
			AppendExtrudedPrism(Helipad.Mesh, PadPoly, RoofZ, RoofZ + 0.3f, 0);
			Result.Extras.Add(MoveTemp(Helipad));
		}

		// Tower B plant box
		{
			FTAExtraMeshData PlantBox;
			PlantBox.FloorIndex = TowerBFloors - 1;
			PlantBox.Tag = TEXT("PlantBox");
			PlantBox.Mesh.EnableAttributes();
			PlantBox.Mesh.Attributes()->EnableMaterialID();
			const float RoofZB = TowerBFloors * Spec.FloorHeight;
			const TArray<FVector2D> BoxPoly = TransformPoly(UTAFootprintLibrary::Rect(8.f, 6.f), 1.f, 0.f, FVector2D(OffsetX, -0.25f * Spec.FootprintDepth));
			AppendExtrudedPrism(PlantBox.Mesh, BoxPoly, RoofZB, RoofZB + 1.8f, 0);
			Result.Extras.Add(MoveTemp(PlantBox));
		}

		// Lobby canopy
		{
			FTAExtraMeshData Canopy;
			Canopy.FloorIndex = 0;
			Canopy.Tag = TEXT("LobbyCanopy");
			Canopy.Mesh.EnableAttributes();
			Canopy.Mesh.Attributes()->EnableMaterialID();
			const TArray<FVector2D> CanopyPoly = TransformPoly(UTAFootprintLibrary::Rect(14.f, 4.f), 1.f, 0.f, FVector2D(0.f, -Spec.FootprintDepth * Spec.PodiumScale * 0.5f - 2.f));
			AppendExtrudedPrism(Canopy.Mesh, CanopyPoly, 4.0f, 4.35f, 0);
			Result.Extras.Add(MoveTemp(Canopy));
		}

		Result.TotalHeightM = Spec.Floors * Spec.FloorHeight;
		return Result;
	}

	Result.Floors.Reserve(Spec.Floors);
	for (int32 i = 0; i < Spec.Floors; ++i)
	{
		TArray<FVector2D> Footprint;
		if (i < Spec.PodiumFloors)
		{
			Footprint = UTAFootprintLibrary::Inset(PodiumPoly, i * 1.0f);
		}
		else
		{
			const float T = (Spec.Floors > 1) ? static_cast<float>(i) / static_cast<float>(Spec.Floors - 1) : 0.f;
			switch (Spec.Form)
			{
			case ETABuildingForm::Taper:
				Footprint = TransformPoly(BaseRect, FMath::Lerp(1.f, Spec.TaperRatio, T), 0.f);
				break;
			case ETABuildingForm::Twist:
				Footprint = TransformPoly(BaseRect, 1.f, Spec.TwistDegrees * T);
				break;
			case ETABuildingForm::Setback:
			{
				const int32 Steps = i / FMath::Max(1, Spec.SetbackEvery);
				const float MaxInset = MinDim * 0.35f;
				Footprint = UTAFootprintLibrary::Inset(BaseRect, FMath::Min(Spec.SetbackStep * Steps, MaxInset));
				break;
			}
			case ETABuildingForm::Round:
				Footprint = BaseRound;
				break;
			case ETABuildingForm::Oval:
				Footprint = BaseOval;
				break;
			case ETABuildingForm::Crystal:
			{
				const int32 Band = i / 3;
				const float Rot = (Band % 2 == 1) ? (180.f / FMath::Max(5, Spec.CrystalFacets)) : 0.f;
				const float SpireScale = (T > 0.85f) ? FMath::Lerp(1.f, 0.35f, (T - 0.85f) / 0.15f) : 1.f;
				Footprint = TransformPoly(BaseCrystal, SpireScale, Rot);
				break;
			}
			case ETABuildingForm::Bulge:
			{
				const float Scale = 1.f + Spec.BulgeAmount * FMath::Sin(PI * T);
				Footprint = TransformPoly(BaseRect, Scale, 0.f);
				break;
			}
			case ETABuildingForm::Lean:
			{
				const float OffsetX = FMath::Tan(FMath::DegreesToRadians(Spec.LeanDegrees)) * (i * Spec.FloorHeight);
				Footprint = TransformPoly(BaseRect, 1.f, 0.f, FVector2D(OffsetX, 0.f));
				break;
			}
			case ETABuildingForm::Podium:
				Footprint = TransformPoly(BaseRect, 0.6f, 0.f);
				break;
			case ETABuildingForm::Box:
			default:
				Footprint = BaseRect;
				break;
			}
		}
		AddFloorMesh(i, 0, Footprint);
	}

	Result.TotalHeightM = Spec.Floors * Spec.FloorHeight;
	return Result;
}

int32 UTABuildingGenerator::GetTowerCount(const FTABuildingSpec& Spec)
{
	return Spec.Form == ETABuildingForm::Twin ? 2 : 1;
}

int32 UTABuildingGenerator::GetTowerFloorCount(const FTABuildingSpec& Spec, int32 TowerIndex)
{
	if (TowerIndex < 0 || TowerIndex >= GetTowerCount(Spec))
	{
		return 0;
	}
	const int32 Floors = FMath::Max(0, Spec.Floors);
	if (Spec.Form == ETABuildingForm::Twin && TowerIndex == 1)
	{
		// Tower B stops two storeys short of tower A but always rises above the podium. Capped at Floors:
		// Generate only adds tower-B plates for floor indices below Floors, so a larger number would never be built.
		return FMath::Min(Floors, FMath::Max(Spec.Floors - 2, Spec.PodiumFloors + 1));
	}
	return Floors;
}
