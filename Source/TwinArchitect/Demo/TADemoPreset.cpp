#include "Demo/TADemoPreset.h"

#include "Components/TAComponentMeshBuilder.h"
#include "Core/TALog.h"
#include "Core/TAProjectSubsystem.h"
#include "Demo/TADemoLand.h"
#include "Geo/TAElevationService.h"
#include "Models/TAModelLibrary.h"

#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Math/RandomStream.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace TADemoPrivate
{
	// Library ids of the bundled models (lower-case letters and digits, see UTAModelLibrary::IsValidId).
	static const TCHAR* IdPalm = TEXT("demopalm");
	static const TCHAR* IdGhaf = TEXT("demoghaf");
	static const TCHAR* IdLamp = TEXT("demolamp");
	static const TCHAR* IdBench = TEXT("demobench");
	static const TCHAR* IdPavilion = TEXT("demopavilion");
	static const TCHAR* IdFountain = TEXT("demofountain");
	static const TCHAR* IdKiosk = TEXT("demokiosk");
	static const TCHAR* IdMosque = TEXT("demomosque");
	static const TCHAR* IdVilla = TEXT("demovilla");
	static const TCHAR* IdApartment = TEXT("demoapartment");
	static const TCHAR* IdTower = TEXT("demotower");
	static const TCHAR* IdTurbine = TEXT("demoturbine");
	static const TCHAR* IdSolar = TEXT("demosolar");
	static const TCHAR* IdBus = TEXT("demobus");
	static const TCHAR* IdWaterTower = TEXT("demowatertower");
	static const TCHAR* IdShelter = TEXT("demoshelter");

	static constexpr double MetresPerDegreeLat = 111320.0;

	/** Metres east / north of the map centre to lat / lon (a flat approximation: exact enough for a layout of a few tens of km). */
	struct FGeoFrame
	{
		double CosLat = FMath::Cos(FMath::DegreesToRadians(FTADemoPreset::CentreLat));
		FTAGeoPoint At(double East, double North) const
		{
			FTAGeoPoint P;
			P.Lat = FTADemoPreset::CentreLat + North / MetresPerDegreeLat;
			P.Lon = FTADemoPreset::CentreLon + East / (MetresPerDegreeLat * CosLat);
			P.Alt = 0.0;
			return P;
		}
	};

	/** The corners of a w x d rectangle centred on (Cx, Cy), turned by YawDeg, counter-clockwise (metres east / north). */
	static TArray<FVector2D> Rect(double Cx, double Cy, double W, double D, double YawDeg = 0.0)
	{
		const double C = FMath::Cos(FMath::DegreesToRadians(YawDeg));
		const double S = FMath::Sin(FMath::DegreesToRadians(YawDeg));
		const FVector2D Local[4] = { FVector2D(-W / 2, -D / 2), FVector2D(W / 2, -D / 2), FVector2D(W / 2, D / 2), FVector2D(-W / 2, D / 2) };
		TArray<FVector2D> Out;
		for (const FVector2D& L : Local)
		{
			Out.Add(FVector2D(Cx + L.X * C - L.Y * S, Cy + L.X * S + L.Y * C));
		}
		return Out;
	}

	class FBuilder
	{
	public:
		FTAProjectData Run();

	private:
		FTAGeoPoint P(double E, double N) const { return Frame.At(E, N); }
		FTAGeoPoint P(const FVector2D& V) const { return Frame.At(V.X, V.Y); }
		FGuid NextId() { return FGuid(0xDE30A000u, 0x20261204u, static_cast<uint32>(++Counter), 0x544Au); }
		FString NextName(const FString& Prefix)
		{
			int32& N = NameCounters.FindOrAdd(Prefix);
			return FString::Printf(TEXT("%s %d"), *Prefix, ++N);
		}
		FTAPlacedComponent& Add(ETAComponentType Type, const FString& Name);
		void Area(ETAComponentType Type, const FString& Name, const TArray<FVector2D>& Ring, float Height, const FLinearColor& Colour);
		void Line(ETAComponentType Type, const FString& Name, const TArray<FVector2D>& Points, float Width);
		void Point(ETAComponentType Type, const FString& Name, const FVector2D& At, float YawDeg = 0.f);
		void Model(const TCHAR* ModelId, const FString& Prefix, const FVector2D& At, float YawDeg = 0.f, float Scale = 1.f);
		FLinearColor BuildingColour(int32 Index) const;

		// ---- the real map ----
		bool Ok(const FVector2D& At, double BuildingClear, double RoadClear, double CoastClear) const { return Land->IsFree(At, BuildingClear, RoadClear, CoastClear); }
		/** True when nothing already placed is closer than Radius (and then nothing placed later is closer than Radius to it either: see Claim). */
		bool Spaced(const FVector2D& At, double Radius) const;
		void Claim(const FVector2D& At, double Radius);
		/** Walks a road and calls Fn about every Spacing metres (a little jitter, so it does not look stamped). */
		void Along(const FTADemoLand::FRoad& Road, double Spacing, double StartOffset, TFunctionRef<void(const FVector2D&, const FVector2D&)> Fn);
		static float Heading(const FVector2D& Tangent) { return static_cast<float>(FRotator::ClampAxis(FMath::RadiansToDegrees(FMath::Atan2(Tangent.X, Tangent.Y)))); }
		static FVector2D Left(const FVector2D& Tangent) { return FVector2D(-Tangent.Y, Tangent.X); }
		static bool IsMajor(const FString& C) { return C == TEXT("trunk") || C == TEXT("primary") || C == TEXT("secondary"); }
		static bool IsStreet(const FString& C) { return C == TEXT("primary") || C == TEXT("secondary") || C == TEXT("tertiary") || C == TEXT("local"); }
		bool FindFreeSpot(const FVector2D& Around, double SearchRadius, double BuildingClear, double RoadClear, double CoastClear, FVector2D& Out);
		/** A random free spot in the district (never the sea, a building or a road). */
		bool RandomFreeSpot(double BuildingClear, double RoadClear, double CoastClear, FVector2D& Out);
		bool RectOk(const FVector2D& Centre, double W, double D, double YawDeg, double BuildingClear, double RoadClear, double CoastClear) const;

		void RealParks();
		void MajorRoadBuildings();
		void Villas();
		void FreeSpotFeatures();
		void RoadFurniture();

		FGeoFrame Frame;
		FRandomStream Rng{ 20261204 };
		FTAProjectData Data;
		TSharedPtr<const FTADemoLand> Land;
		TArray<int32> RoadOrder;
		TMap<FIntPoint, TArray<TPair<FVector2D, float>>> Claimed;
		int32 Counter = 0;
		TMap<FString, int32> NameCounters;
		int32 BuildingColourIndex = 0;
	};

	FTAPlacedComponent& FBuilder::Add(ETAComponentType Type, const FString& Name)
	{
		FTAPlacedComponent& C = Data.Components.AddDefaulted_GetRef();
		C.Id = NextId();
		C.Type = Type;
		C.Name = Name;
		C.Colour = FTAComponentMeshBuilder::GetDefaultColour(Type);
		return C;
	}

	void FBuilder::Area(ETAComponentType Type, const FString& Name, const TArray<FVector2D>& Ring, float Height, const FLinearColor& Colour)
	{
		FTAPlacedComponent& C = Add(Type, Name);
		for (const FVector2D& V : Ring)
		{
			C.Points.Add(P(V.X, V.Y));
		}
		C.Height = Height;
		C.Colour = Colour;
	}

	void FBuilder::Line(ETAComponentType Type, const FString& Name, const TArray<FVector2D>& Points, float Width)
	{
		FTAPlacedComponent& C = Add(Type, Name);
		for (const FVector2D& V : Points)
		{
			C.Points.Add(P(V.X, V.Y));
		}
		C.Width = Width;
	}

	void FBuilder::Point(ETAComponentType Type, const FString& Name, const FVector2D& At, float YawDeg)
	{
		FTAPlacedComponent& C = Add(Type, Name);
		C.Points.Add(P(At));
		C.YawDeg = YawDeg;
	}

	void FBuilder::Model(const TCHAR* ModelId, const FString& Prefix, const FVector2D& At, float YawDeg, float Scale)
	{
		FTAPlacedComponent& C = Add(ETAComponentType::Model, NextName(Prefix));
		C.ModelId = ModelId;
		C.Points.Add(P(At));
		C.YawDeg = YawDeg;
		C.Scale = Scale;
	}

	FLinearColor FBuilder::BuildingColour(int32 Index) const
	{
		static const FColor Palette[] = {
			FColor(0xE8, 0xDC, 0xC0), FColor(0xF2, 0xF2, 0xEE), FColor(0xB8, 0xBD, 0xC4), FColor(0x6E, 0x97, 0xB3),
			FColor(0xC9, 0x8A, 0x6B), FColor(0xC9, 0xA2, 0x27), FColor(0x8C, 0x96, 0xA0) };
		return FLinearColor::FromSRGBColor(Palette[FMath::Abs(Index) % UE_ARRAY_COUNT(Palette)]);
	}

	// ---- placement helpers ----
	static constexpr double ClaimCell = 30.0;

	static FIntPoint CellOf(const FVector2D& At)
	{
		return FIntPoint(FMath::FloorToInt(At.X / ClaimCell), FMath::FloorToInt(At.Y / ClaimCell));
	}

	bool FBuilder::Spaced(const FVector2D& At, double Radius) const
	{
		const FIntPoint C = CellOf(At);
		const int32 Reach = FMath::CeilToInt((Radius + 60.0) / ClaimCell);
		for (int32 Dy = -Reach; Dy <= Reach; ++Dy)
		{
			for (int32 Dx = -Reach; Dx <= Reach; ++Dx)
			{
				if (const TArray<TPair<FVector2D, float>>* Cell = Claimed.Find(FIntPoint(C.X + Dx, C.Y + Dy)))
				{
					for (const TPair<FVector2D, float>& Other : *Cell)
					{
						if (FVector2D::Distance(At, Other.Key) < FMath::Max(Radius, static_cast<double>(Other.Value)))
						{
							return false;
						}
					}
				}
			}
		}
		return true;
	}

	void FBuilder::Claim(const FVector2D& At, double Radius)
	{
		Claimed.FindOrAdd(CellOf(At)).Add(TPair<FVector2D, float>(At, static_cast<float>(Radius)));
	}

	void FBuilder::Along(const FTADemoLand::FRoad& Road, double Spacing, double StartOffset, TFunctionRef<void(const FVector2D&, const FVector2D&)> Fn)
	{
		double Next = StartOffset;
		double Walked = 0.0;
		for (int32 I = 0; I + 1 < Road.Pts.Num(); ++I)
		{
			const FVector2D& A = Road.Pts[I];
			const FVector2D& B = Road.Pts[I + 1];
			const double Len = FVector2D::Distance(A, B);
			if (Len < 0.01)
			{
				continue;
			}
			const FVector2D T = (B - A) / Len;
			while (Next <= Walked + Len)
			{
				Fn(A + T * (Next - Walked), T);
				Next += Spacing * Rng.FRandRange(0.8f, 1.25f);
			}
			Walked += Len;
		}
	}

	bool FBuilder::FindFreeSpot(const FVector2D& Around, double SearchRadius, double BuildingClear, double RoadClear, double CoastClear, FVector2D& Out)
	{
		// Rings of growing radius around the point, 12 directions each: the nearest free spot, deterministic.
		for (double R = 0.0; R <= SearchRadius; R += 20.0)
		{
			const int32 Steps = R < 1.0 ? 1 : 12;
			for (int32 S = 0; S < Steps; ++S)
			{
				const double A = 2.0 * PI * S / Steps;
				const FVector2D Cand = Around + FVector2D(R * FMath::Cos(A), R * FMath::Sin(A));
				if (Ok(Cand, BuildingClear, RoadClear, CoastClear))
				{
					Out = Cand;
					return true;
				}
			}
		}
		return false;
	}

	bool FBuilder::RandomFreeSpot(double BuildingClear, double RoadClear, double CoastClear, FVector2D& Out)
	{
		const FVector2D C = Land->GetDistrictCentre();
		const double R = Land->GetRadiusM();
		for (int32 Try = 0; Try < 600; ++Try)
		{
			const FVector2D Cand = C + FVector2D(Rng.FRandRange(-R, R), Rng.FRandRange(-R, R));
			if (Ok(Cand, BuildingClear, RoadClear, CoastClear) && Spaced(Cand, BuildingClear))
			{
				Out = Cand;
				return true;
			}
		}
		return false;
	}

	bool FBuilder::RectOk(const FVector2D& Centre, double W, double D, double YawDeg, double BuildingClear, double RoadClear, double CoastClear) const
	{
		if (!Ok(Centre, BuildingClear, RoadClear, CoastClear))
		{
			return false;
		}
		for (const FVector2D& Corner : Rect(Centre.X, Centre.Y, W, D, YawDeg))
		{
			if (!Ok(Corner, BuildingClear, RoadClear, CoastClear))
			{
				return false;
			}
		}
		return true;
	}

	// ---- the real parks: their real outline, with trees, benches and a few features inside ----
	void FBuilder::RealParks()
	{
		struct FCand { int32 Index; double AreaM2; };
		TArray<FCand> Cands;
		const TArray<FTADemoLand::FRing>& Parks = Land->GetParks();
		for (int32 I = 0; I < Parks.Num(); ++I)
		{
			const double A = FTADemoLand::RingArea(Parks[I].Pts);
			if (A < 1500.0 || A > 80000.0)
			{
				continue;
			}
			bool bGood = true;
			for (const FVector2D& V : Parks[I].Pts)
			{
				if (FVector2D::Distance(V, Land->GetDistrictCentre()) > Land->GetRadiusM() - 25.0 || Land->IsSea(V) || Land->DistanceToCoast(V) < 8.0)
				{
					bGood = false;
					break;
				}
			}
			if (bGood)
			{
				Cands.Add({ I, A });
			}
		}
		Cands.Sort([](const FCand& L, const FCand& R) { return L.AreaM2 != R.AreaM2 ? L.AreaM2 > R.AreaM2 : L.Index < R.Index; });
		const int32 MaxParks = 8;
		for (int32 K = 0; K < Cands.Num() && K < MaxParks; ++K)
		{
			const FTADemoLand::FRing& Ring = Parks[Cands[K].Index];
			const double AreaM2 = Cands[K].AreaM2;
			// The outline, thinned to at most 24 points (the closing duplicate dropped).
			TArray<FVector2D> Outline = Ring.Pts;
			if (Outline.Num() > 3 && Outline.Last().Equals(Outline[0], 0.01))
			{
				Outline.Pop();
			}
			if (Outline.Num() > 24)
			{
				TArray<FVector2D> Thin;
				const int32 Step = FMath::CeilToInt(Outline.Num() / 24.0);
				for (int32 I = 0; I < Outline.Num(); I += Step)
				{
					Thin.Add(Outline[I]);
				}
				Outline = Thin;
			}
			if (Outline.Num() < 3)
			{
				continue;
			}
			Area(ETAComponentType::GardenPark, NextName(TEXT("Park")), Outline, 0.f, FTAComponentMeshBuilder::GetDefaultColour(ETAComponentType::GardenPark));

			auto Inside = [&](FVector2D& Out, double MinBuildingClear)
			{
				for (int32 Try = 0; Try < 60; ++Try)
				{
					const FVector2D C(Rng.FRandRange(Ring.Bounds.Min.X, Ring.Bounds.Max.X), Rng.FRandRange(Ring.Bounds.Min.Y, Ring.Bounds.Max.Y));
					if (FTADemoLand::PointInRing(C, Outline) && Land->DistanceToBuilding(C, MinBuildingClear + 1.0) >= MinBuildingClear
						&& Land->DistanceToRoadEdge(C, 4.0) >= 2.0 && Spaced(C, 6.0))
					{
						Out = C;
						return true;
					}
				}
				return false;
			};

			FVector2D At;
			const int32 Trees = FMath::Clamp(static_cast<int32>(AreaM2 / 1200.0), 4, 14);
			for (int32 I = 0; I < Trees; ++I)
			{
				if (Inside(At, 2.0)) { Point(ETAComponentType::Trees, NextName(TEXT("Tree")), At); Claim(At, 6.0); }
			}
			if (AreaM2 > 3000.0)
			{
				for (int32 I = 0; I < 2; ++I)
				{
					if (Inside(At, 3.0)) { Model(IdGhaf, TEXT("Ghaf tree"), At, static_cast<float>(Rng.RandRange(0, 359))); Claim(At, 8.0); }
				}
			}
			for (int32 I = 0; I < 2; ++I)
			{
				if (Inside(At, 3.0)) { Model(IdBench, TEXT("Bench"), At, static_cast<float>(Rng.RandRange(0, 359))); Claim(At, 6.0); }
			}
			if (AreaM2 > 6000.0 && Inside(At, 6.0)) { Model(IdFountain, TEXT("Fountain"), At, 0.f); Claim(At, 14.0); }
			if (AreaM2 > 9000.0 && Inside(At, 6.0)) { Model(IdPavilion, TEXT("Pavilion"), At, static_cast<float>(Rng.RandRange(0, 359))); Claim(At, 14.0); }
			if (AreaM2 > 12000.0 && Inside(At, 6.0)) { Model(IdKiosk, TEXT("Cafe kiosk"), At, static_cast<float>(Rng.RandRange(0, 359))); Claim(At, 10.0); }
			if (AreaM2 > 4000.0)
			{
				// A walk through the park: three interior points, west to east, each leg staying inside.
				FVector2D A, B, C;
				if (Inside(A, 2.0) && Inside(B, 2.0) && Inside(C, 2.0))
				{
					TArray<FVector2D> Walk = { A, B, C };
					Walk.Sort([](const FVector2D& L, const FVector2D& R) { return L.X < R.X; });
					if (FTADemoLand::PointInRing((Walk[0] + Walk[1]) * 0.5, Outline) && FTADemoLand::PointInRing((Walk[1] + Walk[2]) * 0.5, Outline))
					{
						Line(ETAComponentType::Pedestrian, NextName(TEXT("Path")), Walk, 4.f);
					}
				}
			}
		}
	}

	// ---- towers, apartments and new buildings on the empty land beside the main roads ----
	void FBuilder::MajorRoadBuildings()
	{
		int32 Towers = 0, Apartments = 0, Buildings = 0;
		for (const int32 Index : RoadOrder)
		{
			const FTADemoLand::FRoad& Road = Land->GetRoads()[Index];
			if (!IsMajor(Road.Class) && Road.Class != TEXT("tertiary"))
			{
				continue;
			}
			int32 Side = Rng.RandRange(0, 1) ? 1 : -1;
			Along(Road, 120.0, Rng.FRandRange(10.f, 60.f), [&](const FVector2D& Pos, const FVector2D& T)
			{
				Side = -Side;
				const FVector2D Normal = Left(T) * Side;
				const double Setback = Road.WidthM * 0.5 + 34.0;
				const FVector2D At = Pos + Normal * Setback;
				const float Yaw = Heading(T) + (Side > 0 ? 180.f : 0.f);
				if (Towers < 8 && IsMajor(Road.Class) && Spaced(At, 60.0) && RectOk(At, 40.0, 40.0, 0.0, 14.0, 10.0, 40.0))
				{
					Model(IdTower, TEXT("Office tower"), At, Yaw);
					Claim(At, 60.0);
					++Towers;
				}
				else if (Apartments < 22 && Spaced(At, 48.0) && RectOk(At, 34.0, 34.0, 0.0, 12.0, 8.0, 35.0))
				{
					Model(IdApartment, TEXT("Apartment block"), At, Yaw);
					Claim(At, 48.0);
					++Apartments;
				}
				else if (Buildings < 14 && Spaced(At, 44.0) && RectOk(At, 32.0, 26.0, FMath::RadiansToDegrees(FMath::Atan2(T.Y, T.X)), 10.0, 8.0, 35.0))
				{
					Area(ETAComponentType::Building, NextName(TEXT("Building")),
						Rect(At.X, At.Y, 32.0, 26.0, FMath::RadiansToDegrees(FMath::Atan2(T.Y, T.X))), static_cast<float>(Rng.RandRange(18, 70)), BuildingColour(BuildingColourIndex++));
					Claim(At, 44.0);
					++Buildings;
				}
			});
		}
	}

	// ---- villas along the residential streets: beside the road, facing it, never in a footprint ----
	void FBuilder::Villas()
	{
		int32 Count = 0;
		for (const int32 Index : RoadOrder)
		{
			const FTADemoLand::FRoad& Road = Land->GetRoads()[Index];
			if (Road.Class != TEXT("local"))
			{
				continue;
			}
			int32 Side = Rng.RandRange(0, 1) ? 1 : -1;
			Along(Road, 38.0, Rng.FRandRange(6.f, 30.f), [&](const FVector2D& Pos, const FVector2D& T)
			{
				if (Count >= 90)
				{
					return;
				}
				Side = -Side;
				const FVector2D At = Pos + Left(T) * Side * (Road.WidthM * 0.5 + 16.0 + Rng.FRandRange(0.f, 5.f));
				if (Spaced(At, 20.0) && Ok(At, 9.0, 7.0, 30.0) && !Land->InPark(At))
				{
					Model(IdVilla, TEXT("Villa"), At, Heading(T) + (Side > 0 ? 180.f : 0.f));
					Claim(At, 20.0);
					++Count;
				}
			});
			if (Count >= 90)
			{
				break;
			}
		}
	}

	// ---- single features on big empty plots: plazas, mosques, water towers, a few turbines and a solar field ----
	void FBuilder::FreeSpotFeatures()
	{
		FVector2D At;
		for (int32 I = 0; I < 4; ++I)
		{
			if (RandomFreeSpot(30.0, 12.0, 30.0, At))
			{
				// The plaza is axis-aligned so its props can be placed and checked against the real map one by one.
				if (!RectOk(At, 44.0, 32.0, 0.0, 4.0, 3.0, 15.0))
				{
					continue;
				}
				Area(ETAComponentType::Plaza, NextName(TEXT("Plaza")), Rect(At.X, At.Y, 44.0, 32.0, 0.0), 0.f, FTAComponentMeshBuilder::GetDefaultColour(ETAComponentType::Plaza));
				Model(IdFountain, TEXT("Fountain"), At, 0.f);
				Model(IdBench, TEXT("Bench"), At + FVector2D(9.0, 6.0), 0.f);
				Model(IdBench, TEXT("Bench"), At + FVector2D(-9.0, -6.0), 180.f);
				Model(IdShelter, TEXT("Bus shelter"), At + FVector2D(0.0, 11.0), 180.f);
				Model(IdLamp, TEXT("Street lamp"), At + FVector2D(-18.0, 12.0), 0.f);
				Model(IdLamp, TEXT("Street lamp"), At + FVector2D(18.0, -12.0), 0.f);
				Claim(At, 36.0);
			}
		}
		for (int32 I = 0; I < 2; ++I)
		{
			if (RandomFreeSpot(30.0, 14.0, 30.0, At)) { Model(IdMosque, TEXT("Mosque"), At, static_cast<float>(Rng.RandRange(0, 359))); Claim(At, 44.0); }
		}
		for (int32 I = 0; I < 2; ++I)
		{
			if (RandomFreeSpot(20.0, 10.0, 30.0, At)) { Model(IdWaterTower, TEXT("Water tower"), At, 0.f); Claim(At, 30.0); }
		}
		for (int32 I = 0; I < 3; ++I)
		{
			if (RandomFreeSpot(60.0, 14.0, 60.0, At)) { Model(IdTurbine, TEXT("Wind turbine"), At, 40.f); Claim(At, 80.0); }
		}
		if (RandomFreeSpot(60.0, 14.0, 60.0, At))
		{
			// A field of arrays at three times the model's size: every array must itself stand on free land.
			for (int32 R = 0; R < 2; ++R)
			{
				for (int32 C = 0; C < 3; ++C)
				{
					const FVector2D Cell = At + FVector2D(C * 60.0, R * 36.0);
					if (Ok(Cell, 12.0, 8.0, 40.0)) { Model(IdSolar, TEXT("Solar array"), Cell, 0.f, 3.f); }
				}
			}
			Claim(At, 120.0);
		}
	}

	// ---- along the real streets: palms, trees, lamps, traffic, bus shelters, street name signs ----
	void FBuilder::RoadFurniture()
	{
		int32 Palms = 0, Trees = 0, Lamps = 0, Cars = 0, Shelters = 0, Buses = 0, Signs = 0;
		TSet<FString> SignedNames;
		for (const int32 Index : RoadOrder)
		{
			const FTADemoLand::FRoad& Road = Land->GetRoads()[Index];
			if (!IsStreet(Road.Class) && Road.Class != TEXT("trunk"))
			{
				continue;
			}
			const double Edge = Road.WidthM * 0.5;
			int32 Side = 1;
			if (Road.Class != TEXT("local") && Palms < 40)
			{
				Along(Road, 55.0, Rng.FRandRange(5.f, 40.f), [&](const FVector2D& Pos, const FVector2D& T)
				{
					Side = -Side;
					const FVector2D At = Pos + Left(T) * Side * (Edge + 6.0);
					if (Palms < 40 && Spaced(At, 10.0) && Ok(At, 4.0, 3.0, 12.0)) { Model(IdPalm, TEXT("Date palm"), At, 0.f); Claim(At, 10.0); ++Palms; }
				});
			}
			if (Trees < 120)
			{
				Along(Road, 42.0, Rng.FRandRange(5.f, 40.f), [&](const FVector2D& Pos, const FVector2D& T)
				{
					Side = -Side;
					const FVector2D At = Pos + Left(T) * Side * (Edge + 3.5);
					if (Trees < 120 && Spaced(At, 7.0) && Ok(At, 2.5, 2.0, 10.0)) { Point(ETAComponentType::Trees, NextName(TEXT("Tree")), At); Claim(At, 7.0); ++Trees; }
				});
			}
			if (Lamps < 90)
			{
				Along(Road, 70.0, Rng.FRandRange(5.f, 40.f), [&](const FVector2D& Pos, const FVector2D& T)
				{
					Side = -Side;
					const FVector2D At = Pos + Left(T) * Side * (Edge + 1.5);
					if (Lamps < 90 && Spaced(At, 5.0) && Ok(At, 1.5, 0.5, 8.0)) { Point(ETAComponentType::StreetLight, NextName(TEXT("Street light")), At, Heading(T)); Claim(At, 5.0); ++Lamps; }
				});
			}
			if (IsMajor(Road.Class))
			{
				if (Cars < 30)
				{
					Along(Road, 150.0, Rng.FRandRange(10.f, 80.f), [&](const FVector2D& Pos, const FVector2D& T)
					{
						const FVector2D At = Pos - Left(T) * (Edge * 0.5); // the right-hand lane
						if (Cars < 30 && Spaced(At, 20.0) && !Land->IsSea(At)) { Point(ETAComponentType::Vehicles, NextName(TEXT("Vehicle")), At, Heading(T)); Claim(At, 20.0); ++Cars; }
					});
				}
				if (Shelters < 8)
				{
					Along(Road, 260.0, Rng.FRandRange(20.f, 100.f), [&](const FVector2D& Pos, const FVector2D& T)
					{
						const FVector2D At = Pos + Left(T) * (Edge + 4.0);
						if (Shelters < 8 && Spaced(At, 14.0) && Ok(At, 3.0, 2.0, 12.0)) 
						{
							Model(IdShelter, TEXT("Bus shelter"), At, Heading(T) + 90.f);
							Claim(At, 14.0);
							++Shelters;
							const FVector2D LampAt = At + T * 6.0; // a street lamp beside every shelter
							if (Ok(LampAt, 1.5, 1.0, 10.0)) { Model(IdLamp, TEXT("Street lamp"), LampAt, 0.f); }
						}
					});
				}
				if (Buses < 2 && Road.Pts.Num() >= 2 && Road.Bounds.GetSize().GetMax() > 200.0)
				{
					Along(Road, 400.0, 60.0, [&](const FVector2D& Pos, const FVector2D& T)
					{
						const FVector2D At = Pos - Left(T) * (Edge * 0.5);
						if (Buses < 2 && Spaced(At, 30.0) && !Land->IsSea(At)) { Model(IdBus, TEXT("Bus"), At, Heading(T)); Claim(At, 30.0); ++Buses; }
					});
				}
				if (Signs < 6 && !Road.Name.IsEmpty() && !SignedNames.Contains(Road.Name))
				{
					const FVector2D Mid = Road.Pts[Road.Pts.Num() / 2];
					const FVector2D Dir = (Road.Pts[FMath::Min(Road.Pts.Num() - 1, Road.Pts.Num() / 2 + 1)] - Mid).GetSafeNormal();
					const FVector2D At = Mid + Left(Dir) * (Edge + 6.0);
					if (Ok(At, 2.0, 2.0, 15.0))
					{
						Point(ETAComponentType::PoiSigns, Road.Name, At);
						SignedNames.Add(Road.Name);
						++Signs;
					}
				}
			}
		}
	}

	FTAProjectData FBuilder::Run()
	{
		Data = FTAProjectData();
		Data.SchemaVersion = UTAProjectSubsystem::CurrentSchemaVersion;
		Data.ProjectId = FTADemoPreset::GetProjectId();
		Data.Name = FTADemoPreset::GetProjectName();
		Data.CreatedUtc = FDateTime(2026, 12, 4, 9, 0, 0);
		Data.ModifiedUtc = Data.CreatedUtc;
		Data.Environment.TimeOfDayHours = 16.5f;
		Data.Environment.Date = FDateTime(2026, 12, 4);
		Data.Environment.Weather = ETAWeather::Sunny;
		Data.Layers = FTALayerState(); // satellite, the city's 3D buildings, "My components" on

		Land = FTADemoLand::GetShared();
		if (!Land.IsValid())
		{
			// No real map on disk: an empty project at the map centre, never an invented layout.
			Data.Location = P(0.0, 0.0);
			Data.CameraTarget = Data.Location;
			Data.CameraHeading = 20.f;
			Data.CameraPitch = -32.f;
			Data.CameraDistance = 950.f;
			return Data;
		}

		// The AI tower: twin towers on the free plot nearest the district centre.
		FVector2D Site = Land->GetDistrictCentre();
		FindFreeSpot(Land->GetDistrictCentre(), Land->GetRadiusM() - 100.0, 45.0, 20.0, 70.0, Site);
		Data.Location = P(Site);
		Data.CameraTarget = Data.Location;
		Data.CameraHeading = 20.f;
		Data.CameraPitch = -32.f;
		Data.CameraDistance = 800.f;
		FTABuildingInstance Tower;
		Tower.Id = FGuid(0xDE30A000u, 0x20261204u, 0x7F0A0001u, 0x544Au);
		Tower.Site = P(Site);
		Tower.Spec.Form = ETABuildingForm::Twin;
		Tower.Spec.Floors = 22;
		Tower.Spec.SkyGardenFloors = { 8, 15 };
		Tower.Spec.Facade = ETAFacadePreset::SilverGlass;
		Tower.Spec.Summary = TEXT("Demo twin towers on a shared podium");
		Tower.Source = ETAAiSource::StaticFallback;
		Tower.Prompt = TEXT("Twin towers with a shared podium and sky gardens (demo preset)");
		Data.AiStructure = Tower;
		Data.BuildSite = Tower.Site;
		Claim(Site, 70.0);

		// The roads are visited in a seeded random order, so the caps spread the demo over the whole district instead of
		// filling the first streets in the file.
		for (int32 I = 0; I < Land->GetRoads().Num(); ++I)
		{
			RoadOrder.Add(I);
		}
		for (int32 I = RoadOrder.Num() - 1; I > 0; --I)
		{
			RoadOrder.Swap(I, Rng.RandRange(0, I));
		}

		RealParks();
		MajorRoadBuildings();
		Villas();
		FreeSpotFeatures();
		RoadFurniture();
		return Data;
	}
}

// ---------------------------------------------------------------------------------------------------------------------

const TArray<FTADemoModel>& FTADemoPreset::GetModels()
{
	using namespace TADemoPrivate;
	static const TArray<FTADemoModel> Models = {
		{ IdPalm, TEXT("Date Palm"), TEXT("Date Palm.glb") },
		{ IdGhaf, TEXT("Ghaf Tree"), TEXT("Ghaf Tree.glb") },
		{ IdLamp, TEXT("Street Lamp"), TEXT("Street Lamp.glb") },
		{ IdBench, TEXT("Park Bench"), TEXT("Park Bench.glb") },
		{ IdPavilion, TEXT("Garden Pavilion"), TEXT("Garden Pavilion.glb") },
		{ IdFountain, TEXT("Courtyard Fountain"), TEXT("Courtyard Fountain.glb") },
		{ IdKiosk, TEXT("Cafe Kiosk"), TEXT("Cafe Kiosk.glb") },
		{ IdMosque, TEXT("Neighbourhood Mosque"), TEXT("Neighbourhood Mosque.glb") },
		{ IdVilla, TEXT("Family Villa"), TEXT("Family Villa.glb") },
		{ IdApartment, TEXT("Apartment Block"), TEXT("Apartment Block.glb") },
		{ IdTower, TEXT("Office Tower"), TEXT("Office Tower.glb") },
		{ IdTurbine, TEXT("Wind Turbine"), TEXT("Wind Turbine.glb") },
		{ IdSolar, TEXT("Solar Array"), TEXT("Solar Array.glb") },
		{ IdBus, TEXT("City Bus"), TEXT("City Bus.glb") },
		{ IdWaterTower, TEXT("Water Tower"), TEXT("Water Tower.glb") },
		{ IdShelter, TEXT("Bus Shelter"), TEXT("Bus Shelter.glb") },
	};
	return Models;
}

FGuid FTADemoPreset::GetProjectId()
{
	return FGuid(0xDE30A000u, 0x20261204u, 0x0D0A0001u, 0x00000001u);
}

FString FTADemoPreset::GetProjectName()
{
	return TEXT("Doha Demo - City District");
}

FString FTADemoPreset::GetProjectFileName()
{
	return GetProjectId().ToString(EGuidFormats::DigitsWithHyphens) + TEXT(".tajson");
}

FString FTADemoPreset::GetBundledDir()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Data/Demo"));
}

FString FTADemoPreset::GetBundledModelPath(const FTADemoModel& Model)
{
	return GetBundledDir() / TEXT("Models") / Model.File;
}

FString FTADemoPreset::GetBundledProjectPath()
{
	return GetBundledDir() / TEXT("DohaDemo.tajson");
}

FTAProjectData FTADemoPreset::Build()
{
	TADemoPrivate::FBuilder Builder;
	return Builder.Run();
}

FString FTADemoPreset::ToJson(const FTAProjectData& Data)
{
	FString Json;
	UTAProjectSubsystem::SerializeProjectToJson(Data, Json);
	return Json;
}

void FTADemoPreset::GetAreaBounds(double& OutMinLat, double& OutMaxLat, double& OutMinLon, double& OutMaxLon)
{
	const double HalfM = AreaKm * 1000.0 / 2.0;
	const double DLat = HalfM / TADemoPrivate::MetresPerDegreeLat;
	const double DLon = HalfM / (TADemoPrivate::MetresPerDegreeLat * FMath::Cos(FMath::DegreesToRadians(CentreLat)));
	OutMinLat = CentreLat - DLat;
	OutMaxLat = CentreLat + DLat;
	OutMinLon = CentreLon - DLon;
	OutMaxLon = CentreLon + DLon;
}

int32 FTADemoPreset::EstimateElevationNodes(const FTAProjectData& Data)
{
	constexpr double Lattice = UTAElevationService::LatticeDegrees;
	TSet<FIntPoint> Nodes;
	auto Need = [&Nodes](double Lat, double Lon)
	{
		// The four lattice nodes around a point.
		const int32 La = FMath::FloorToInt(Lat / Lattice);
		const int32 Lo = FMath::FloorToInt(Lon / Lattice);
		for (int32 Dy = 0; Dy <= 1; ++Dy)
		{
			for (int32 Dx = 0; Dx <= 1; ++Dx)
			{
				Nodes.Add(FIntPoint(La + Dx, Lo + Dy));
			}
		}
	};
	const double CosLat = FMath::Cos(FMath::DegreesToRadians(CentreLat));
	for (const FTAPlacedComponent& C : Data.Components)
	{
		if (!C.bVisible || C.Points.Num() == 0)
		{
			continue;
		}
		if (C.Type == ETAComponentType::Road || C.Type == ETAComponentType::Waterway || C.Type == ETAComponentType::Pedestrian)
		{
			// Ground height is sampled every FTAComponentMeshBuilder::LineSampleStepM along a line.
			for (int32 I = 0; I + 1 < C.Points.Num(); ++I)
			{
				const FTAGeoPoint& A = C.Points[I];
				const FTAGeoPoint& B = C.Points[I + 1];
				const double LenM = FVector2D((B.Lon - A.Lon) * TADemoPrivate::MetresPerDegreeLat * CosLat, (B.Lat - A.Lat) * TADemoPrivate::MetresPerDegreeLat).Size();
				const int32 Steps = FMath::Max(1, FMath::CeilToInt(LenM / FTAComponentMeshBuilder::LineSampleStepM));
				for (int32 S = 0; S <= Steps; ++S)
				{
					const double T = static_cast<double>(S) / Steps;
					Need(FMath::Lerp(A.Lat, B.Lat, T), FMath::Lerp(A.Lon, B.Lon, T));
				}
			}
		}
		else if (FTAComponentMeshBuilder::IsAreaType(C.Type))
		{
			// A grid over the bounding box (the component service's own spacing rule: sqrt(area / 200), at least 4 m).
			double MinLat = C.Points[0].Lat, MaxLat = MinLat, MinLon = C.Points[0].Lon, MaxLon = MinLon;
			for (const FTAGeoPoint& P : C.Points)
			{
				MinLat = FMath::Min(MinLat, P.Lat); MaxLat = FMath::Max(MaxLat, P.Lat);
				MinLon = FMath::Min(MinLon, P.Lon); MaxLon = FMath::Max(MaxLon, P.Lon);
			}
			const double HeightM = (MaxLat - MinLat) * TADemoPrivate::MetresPerDegreeLat;
			const double WidthM = (MaxLon - MinLon) * TADemoPrivate::MetresPerDegreeLat * CosLat;
			const double Step = FMath::Max(4.0, FMath::Sqrt(FMath::Max(WidthM * HeightM, 1.0) / 200.0));
			const int32 NumX = FMath::Min(20, FMath::Max(2, FMath::CeilToInt(WidthM / Step) + 1));
			const int32 NumY = FMath::Min(20, FMath::Max(2, FMath::CeilToInt(HeightM / Step) + 1));
			for (int32 Y = 0; Y < NumY; ++Y)
			{
				for (int32 X = 0; X < NumX; ++X)
				{
					Need(FMath::Lerp(MinLat, MaxLat, static_cast<double>(Y) / (NumY - 1)), FMath::Lerp(MinLon, MaxLon, static_cast<double>(X) / (NumX - 1)));
				}
			}
		}
		else
		{
			Need(C.Points[0].Lat, C.Points[0].Lon); // a point, a model
		}
	}
	return Nodes.Num();
}

// ---------------------------------------------------------------------------------------------------------------------

FString UTADemoSubsystem::GetMarkerPath() const
{
	return MarkerPathOverride.IsEmpty() ? FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Demo") / TEXT("installed.txt"))
		: MarkerPathOverride;
}

UTADemoSubsystem::FInstallResult UTADemoSubsystem::Install(const FString& ProjectsDir, bool bResetProject)
{
	FInstallResult Result;
	UGameInstance* GI = GetGameInstance();
	UTAModelLibrary* Library = GI ? GI->GetSubsystem<UTAModelLibrary>() : nullptr;
	if (!Library)
	{
		Result.Message = TEXT("The model library is not available.");
		return Result;
	}

	// 1. The models, under their fixed ids.
	TArray<FString> Failures;
	for (const FTADemoModel& Model : FTADemoPreset::GetModels())
	{
		const FTAModelImportResult Imported = Library->ImportBundled(Model.Id, FTADemoPreset::GetBundledModelPath(Model), Model.Name);
		if (!Imported.bOk)
		{
			Failures.Add(FString::Printf(TEXT("%s: %s"), Model.Name, *Imported.Error));
		}
		else if (Imported.bAlreadyPresent)
		{
			++Result.ModelsPresent;
		}
		else
		{
			++Result.ModelsInstalled;
		}
	}

	// 2. The project: the committed file (or, in a checkout that has not generated it, the generator's own output).
	const FString Dir = ProjectsDir.IsEmpty() ? UTAProjectSubsystem::GetProjectsDir() : ProjectsDir;
	const FString Path = Dir / FTADemoPreset::GetProjectFileName();
	Result.ProjectPath = Path;
	// An installed project from an older layout version is replaced by the bundled one (the old layout had buildings and roads in the sea).
	const FString LayoutMarker = FPaths::GetPath(Path) / TEXT("DohaDemo.layout");
	FString StoredVersion;
	FFileHelper::LoadFileToString(StoredVersion, *LayoutMarker);
	const bool bStaleLayout = FCString::Atoi(*StoredVersion) < FTADemoPreset::Version;
	if (bResetProject || bStaleLayout || !IFileManager::Get().FileExists(*Path))
	{
		FTAProjectData Data;
		FString Text;
		const bool bFromFile = FFileHelper::LoadFileToString(Text, *FTADemoPreset::GetBundledProjectPath())
			&& UTAProjectSubsystem::DeserializeProjectFromJson(Text, Data);
		if (!bFromFile)
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("Demo: the bundled preset file is missing or unreadable; building it in memory."));
			Data = FTADemoPreset::Build();
		}
		Data.CreatedUtc = FDateTime::UtcNow();
		Data.ModifiedUtc = Data.CreatedUtc;
		FString Json;
		if (!IFileManager::Get().MakeDirectory(*Dir, /*Tree=*/true) || !UTAProjectSubsystem::SerializeProjectToJson(Data, Json)
			|| !UTAProjectSubsystem::WriteFileAtomic(Path, Json))
		{
			Failures.Add(TEXT("the demo project could not be written"));
		}
		else
		{
			Result.bProjectWritten = true;
				FFileHelper::SaveStringToFile(FString::FromInt(FTADemoPreset::Version), *LayoutMarker);
				IFileManager::Get().Delete(*(FPaths::GetPath(Path) / (FPaths::GetBaseFilename(Path) + TEXT(".autosave.tajson"))), false, true, true);
		}
	}

	Result.bOk = Failures.Num() == 0;
	Result.Message = Result.bOk
		? FString::Printf(TEXT("Demo installed: %d models (%d new), project %s."), Result.ModelsPresent + Result.ModelsInstalled,
			Result.ModelsInstalled, Result.bProjectWritten ? TEXT("added") : TEXT("already there"))
		: FString::Printf(TEXT("Demo install had problems: %s"), *FString::Join(Failures, TEXT("; ")));
	UE_LOG(LogTwinArchitect, Log, TEXT("%s"), *Result.Message);
	return Result;
}

bool UTADemoSubsystem::EnsureInstalledOnce(const FString& ProjectsDir)
{
	const FString Marker = GetMarkerPath();
	if (IFileManager::Get().FileExists(*Marker))
	{
		return false;
	}
	const FInstallResult Result = Install(ProjectsDir);
	if (Result.bOk)
	{
		FFileHelper::SaveStringToFile(FString::Printf(TEXT("%d"), FTADemoPreset::Version), *Marker);
	}
	return Result.bOk;
}

bool UTADemoSubsystem::OpenDemo(bool bPristine)
{
	const FInstallResult Result = Install(FString(), bPristine);
	if (bPristine && Result.bOk)
	{
		// A leftover autosave of an old session would be offered for recovery over the fresh project.
		IFileManager::Get().Delete(*(FPaths::GetPath(Result.ProjectPath) / (FPaths::GetBaseFilename(Result.ProjectPath) + TEXT(".autosave.tajson"))), false, true, true);
	}
	UGameInstance* GI = GetGameInstance();
	UTAProjectSubsystem* Project = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
	if (!Result.bOk || !Project)
	{
		return false;
	}
	return Project->Load(Result.ProjectPath);
}

// ---------------------------------------------------------------------------------------------------------------------
// Console commands
// ---------------------------------------------------------------------------------------------------------------------

// ta.demo [reset]: installs the demo preset (models + project) and opens it. "reset" first rewrites the project from the bundle.
static FAutoConsoleCommandWithWorldAndArgs GTADemoCmd(
	TEXT("ta.demo"),
	TEXT("Installs the built-in Doha demo preset (3D models and the project) and opens it. ta.demo reset restores the project to the bundled version first."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
		UTADemoSubsystem* Demo = GI ? GI->GetSubsystem<UTADemoSubsystem>() : nullptr;
		if (!Demo)
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("ta.demo: no game instance"));
			return;
		}
		if (Args.Num() > 0 && Args[0].Equals(TEXT("reset"), ESearchCase::IgnoreCase))
		{
			Demo->Install(FString(), /*bResetProject=*/true);
		}
		if (!Demo->OpenDemo())
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("ta.demo: the demo could not be opened (see the log above)."));
		}
	}));

// ta.demo.export [path]: writes the generator's output over Content/Data/Demo/DohaDemo.tajson (developers: after changing the layout).
static FAutoConsoleCommandWithWorldAndArgs GTADemoExportCmd(
	TEXT("ta.demo.export"),
	TEXT("Developer: writes the demo preset the generator produces to Content/Data/Demo/DohaDemo.tajson (or to the given path)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* /*World*/)
	{
		const FString Path = Args.Num() > 0 ? Args[0] : FTADemoPreset::GetBundledProjectPath();
		const FTAProjectData Data = FTADemoPreset::Build();
		const FString Json = FTADemoPreset::ToJson(Data);
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
		if (!Json.IsEmpty() && UTAProjectSubsystem::WriteFileAtomic(Path, Json))
		{
			UE_LOG(LogTwinArchitect, Log, TEXT("ta.demo.export: wrote %d components (%d elevation points) to %s"),
				Data.Components.Num(), FTADemoPreset::EstimateElevationNodes(Data), *Path);
		}
		else
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("ta.demo.export: could not write %s"), *Path);
		}
	}));
