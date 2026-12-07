#include "Demo/TADemoLand.h"

#include "Core/TALog.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace TADemoLandPrivate
{
	/** [[e,n],...] -> points; false when a pair is malformed or not finite (untrusted file: never index blindly). */
	static bool ReadPoints(const TArray<TSharedPtr<FJsonValue>>& Array, TArray<FVector2D>& Out)
	{
		Out.Reset();
		Out.Reserve(Array.Num());
		for (const TSharedPtr<FJsonValue>& V : Array)
		{
			const TArray<TSharedPtr<FJsonValue>>* Pair = nullptr;
			if (!V.IsValid() || !V->TryGetArray(Pair) || !Pair || Pair->Num() < 2)
			{
				return false;
			}
			double E = 0.0, N = 0.0;
			if (!(*Pair)[0]->TryGetNumber(E) || !(*Pair)[1]->TryGetNumber(N) || !FMath::IsFinite(E) || !FMath::IsFinite(N))
			{
				return false;
			}
			Out.Add(FVector2D(E, N));
		}
		return true;
	}

	static FBox2D BoundsOf(const TArray<FVector2D>& Pts)
	{
		FBox2D B(ForceInit);
		for (const FVector2D& P : Pts)
		{
			B += P;
		}
		return B;
	}

	static bool NearBox(const FBox2D& B, const FVector2D& P, double Margin)
	{
		return P.X >= B.Min.X - Margin && P.X <= B.Max.X + Margin && P.Y >= B.Min.Y - Margin && P.Y <= B.Max.Y + Margin;
	}

	static void ReadRings(const TSharedPtr<FJsonObject>& Root, const TCHAR* Field, TArray<FTADemoLand::FRing>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Rings = nullptr;
		if (!Root->TryGetArrayField(Field, Rings))
		{
			return;
		}
		for (const TSharedPtr<FJsonValue>& R : *Rings)
		{
			const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
			FTADemoLand::FRing Ring;
			if (R.IsValid() && R->TryGetArray(Arr) && Arr && ReadPoints(*Arr, Ring.Pts) && Ring.Pts.Num() >= 3)
			{
				Ring.Bounds = BoundsOf(Ring.Pts);
				Out.Add(MoveTemp(Ring));
			}
		}
	}
}

FString FTADemoLand::GetSourcePath()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Data/Demo/district_source.json"));
}

TSharedPtr<const FTADemoLand> FTADemoLand::GetShared()
{
	static TSharedPtr<const FTADemoLand> Cached;
	static bool bTried = false;
	if (!bTried)
	{
		bTried = true;
		FString Json;
		TSharedRef<FTADemoLand> Land = MakeShared<FTADemoLand>();
		if (FFileHelper::LoadFileToString(Json, *GetSourcePath()) && Land->LoadFromJson(Json))
		{
			Cached = Land;
		}
		else
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("Demo: %s is missing or invalid (run Tools/FetchDemoDistrict.py)"), *GetSourcePath());
		}
	}
	return Cached;
}

bool FTADemoLand::LoadFromJson(const FString& Json)
{
	using namespace TADemoLandPrivate;
	Roads.Reset(); Buildings.Reset(); Parks.Reset(); Water.Reset(); CoastSegments.Reset();
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		return false;
	}
	double E = 0.0, N = 0.0;
	Root->TryGetNumberField(TEXT("districtE"), E);
	Root->TryGetNumberField(TEXT("districtN"), N);
	Root->TryGetNumberField(TEXT("radiusM"), RadiusM);
	Centre = FVector2D(E, N);

	const TArray<TSharedPtr<FJsonValue>>* RoadArray = nullptr;
	if (Root->TryGetArrayField(TEXT("roads"), RoadArray))
	{
		for (const TSharedPtr<FJsonValue>& V : *RoadArray)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (!V.IsValid() || !V->TryGetObject(Obj) || !Obj)
			{
				continue;
			}
			FRoad Road;
			(*Obj)->TryGetStringField(TEXT("class"), Road.Class);
			(*Obj)->TryGetStringField(TEXT("name"), Road.Name);
			double W = 9.0;
			(*Obj)->TryGetNumberField(TEXT("width"), W);
			Road.WidthM = static_cast<float>(FMath::Clamp(W, 2.0, 60.0));
			const TArray<TSharedPtr<FJsonValue>>* Pts = nullptr;
			if ((*Obj)->TryGetArrayField(TEXT("pts"), Pts) && Pts && ReadPoints(*Pts, Road.Pts) && Road.Pts.Num() >= 2)
			{
				Road.Bounds = BoundsOf(Road.Pts);
				Roads.Add(MoveTemp(Road));
			}
		}
	}
	ReadRings(Root, TEXT("buildings"), Buildings);
	ReadRings(Root, TEXT("parks"), Parks);
	ReadRings(Root, TEXT("water"), Water);

	const TArray<TSharedPtr<FJsonValue>>* Coast = nullptr;
	if (Root->TryGetArrayField(TEXT("coast"), Coast))
	{
		for (const TSharedPtr<FJsonValue>& V : *Coast)
		{
			const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
			TArray<FVector2D> Line;
			if (V.IsValid() && V->TryGetArray(Arr) && Arr && ReadPoints(*Arr, Line))
			{
				for (int32 I = 0; I + 1 < Line.Num(); ++I)
				{
					CoastSegments.Add({ Line[I], Line[I + 1] });
				}
			}
		}
	}
	return IsLoaded();
}

double FTADemoLand::DistanceToSegment(const FVector2D& P, const FVector2D& A, const FVector2D& B)
{
	const FVector2D D = B - A;
	const double L2 = D.SizeSquared();
	const double T = L2 > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - A, D) / L2, 0.0, 1.0) : 0.0;
	return FVector2D::Distance(P, A + D * T);
}

bool FTADemoLand::PointInRing(const FVector2D& P, const TArray<FVector2D>& Ring)
{
	bool bInside = false;
	for (int32 I = 0, J = Ring.Num() - 1; I < Ring.Num(); J = I++)
	{
		const FVector2D& A = Ring[I];
		const FVector2D& B = Ring[J];
		if (((A.Y > P.Y) != (B.Y > P.Y)) && (P.X < (B.X - A.X) * (P.Y - A.Y) / (B.Y - A.Y) + A.X))
		{
			bInside = !bInside;
		}
	}
	return bInside;
}

double FTADemoLand::RingArea(const TArray<FVector2D>& Ring)
{
	double Sum = 0.0;
	for (int32 I = 0, J = Ring.Num() - 1; I < Ring.Num(); J = I++)
	{
		Sum += Ring[J].X * Ring[I].Y - Ring[I].X * Ring[J].Y;
	}
	return FMath::Abs(Sum) * 0.5;
}

double FTADemoLand::DistanceToCoast(const FVector2D& P) const
{
	double Best = 1.0e9;
	for (const FSegment& S : CoastSegments)
	{
		Best = FMath::Min(Best, DistanceToSegment(P, S.A, S.B));
	}
	return Best;
}

bool FTADemoLand::IsSea(const FVector2D& P) const
{
	for (const FRing& W : Water)
	{
		if (TADemoLandPrivate::NearBox(W.Bounds, P, 0.0) && PointInRing(P, W.Pts))
		{
			return true;
		}
	}
	double Best = 1.0e9;
	double Side = 0.0;
	for (const FSegment& S : CoastSegments)
	{
		const double D = DistanceToSegment(P, S.A, S.B);
		if (D < Best)
		{
			Best = D;
			const FVector2D Dir = S.B - S.A;
			Side = Dir.X * (P.Y - S.A.Y) - Dir.Y * (P.X - S.A.X); // > 0: left of the way = land
		}
	}
	return CoastSegments.Num() > 0 && Side < 0.0;
}

double FTADemoLand::DistanceToBuilding(const FVector2D& P, double Limit) const
{
	double Best = Limit;
	for (const FRing& B : Buildings)
	{
		if (!TADemoLandPrivate::NearBox(B.Bounds, P, Limit))
		{
			continue;
		}
		if (TADemoLandPrivate::NearBox(B.Bounds, P, 0.0) && PointInRing(P, B.Pts))
		{
			return 0.0;
		}
		for (int32 I = 0, J = B.Pts.Num() - 1; I < B.Pts.Num(); J = I++)
		{
			Best = FMath::Min(Best, DistanceToSegment(P, B.Pts[J], B.Pts[I]));
		}
	}
	return Best;
}

double FTADemoLand::DistanceToRoadEdge(const FVector2D& P, double Limit) const
{
	double Best = Limit;
	for (const FRoad& R : Roads)
	{
		if (!TADemoLandPrivate::NearBox(R.Bounds, P, Limit + R.WidthM))
		{
			continue;
		}
		for (int32 I = 0; I + 1 < R.Pts.Num(); ++I)
		{
			Best = FMath::Min(Best, DistanceToSegment(P, R.Pts[I], R.Pts[I + 1]) - R.WidthM * 0.5);
		}
	}
	return Best;
}

bool FTADemoLand::InPark(const FVector2D& P) const
{
	for (const FRing& R : Parks)
	{
		if (TADemoLandPrivate::NearBox(R.Bounds, P, 0.0) && PointInRing(P, R.Pts))
		{
			return true;
		}
	}
	return false;
}

bool FTADemoLand::IsFree(const FVector2D& P, double BuildingClear, double RoadClear, double CoastClear) const
{
	if (FVector2D::Distance(P, Centre) > RadiusM - 25.0 || IsSea(P) || DistanceToCoast(P) < CoastClear)
	{
		return false;
	}
	return DistanceToBuilding(P, BuildingClear + 1.0) >= BuildingClear && DistanceToRoadEdge(P, RoadClear + 1.0) >= RoadClear;
}
