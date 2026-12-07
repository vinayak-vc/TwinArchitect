#include "Building/TAFloorPlanGenerator.h"

FTAFloorPlan UTAFloorPlanGenerator::Generate(const FTABuildingSpec& Spec, int32 TowerIndex, int32 FloorNumber, const FGuid& BuildingId)
{
	FTAFloorPlan Plan;
	Plan.Floor = FloorNumber;

	const float PlateW = (Spec.FootprintWidth > 0.f) ? Spec.FootprintWidth : 36.f;
	const float PlateD = (Spec.FootprintDepth > 0.f) ? Spec.FootprintDepth : 36.f;
	const float HalfW = PlateW * 0.5f;
	const float HalfD = PlateD * 0.5f;
	const bool bIsRoundOrOval = (Spec.Form == ETABuildingForm::Round || Spec.Form == ETABuildingForm::Oval);

	const uint32 Seed = HashCombine(GetTypeHash(BuildingId), HashCombine(static_cast<uint32>(TowerIndex), static_cast<uint32>(FloorNumber)));
	FRandomStream Rng(static_cast<int32>(Seed));

	const float CoreW = FMath::Max(6.f, PlateW * 0.35f);
	const float CoreD = FMath::Max(6.f, PlateD * 0.35f);
	const float CoreHalfW = CoreW * 0.5f;
	const float CoreHalfD = CoreD * 0.5f;

	auto MakeRoom = [bIsRoundOrOval, HalfW, HalfD](ETARoomType Type, const FString& Label, float MinX, float MinY, float MaxX, float MaxY) -> FTARoom
	{
		FTARoom R;
		R.Type = Type;
		R.Label = Label;
		TArray<FVector2D> Poly = {
			FVector2D(MinX, MinY),
			FVector2D(MaxX, MinY),
			FVector2D(MaxX, MaxY),
			FVector2D(MinX, MaxY)
		};
		if (bIsRoundOrOval && HalfW > 0.f && HalfD > 0.f)
		{
			// Clip rectangle to ellipse (x/HalfW)^2 + (y/HalfD)^2 <= 1 by subdividing edges and projecting outside points onto ellipse
			TArray<FVector2D> Clipped;
			const int32 Subdiv = 8;
			for (int32 i = 0; i < Poly.Num(); ++i)
			{
				const FVector2D A = Poly[i];
				const FVector2D B = Poly[(i + 1) % Poly.Num()];
				for (int32 s = 0; s < Subdiv; ++s)
				{
					const float T = static_cast<float>(s) / static_cast<float>(Subdiv);
					FVector2D P = FMath::Lerp(A, B, T);
					const float Norm = FMath::Sqrt((P.X / HalfW) * (P.X / HalfW) + (P.Y / HalfD) * (P.Y / HalfD));
					if (Norm > 1.f)
					{
						P.X /= Norm;
						P.Y /= Norm;
					}
					Clipped.Add(P);
				}
			}
			R.Polygon = MoveTemp(Clipped);
			float Area2 = 0.f;
			for (int32 i = 0; i < R.Polygon.Num(); ++i)
			{
				const FVector2D& P1 = R.Polygon[i];
				const FVector2D& P2 = R.Polygon[(i + 1) % R.Polygon.Num()];
				Area2 += (P1.X * P2.Y - P2.X * P1.Y);
			}
			R.AreaM2 = FMath::Abs(Area2) * 0.5f;
		}
		else
		{
			R.Polygon = MoveTemp(Poly);
			R.AreaM2 = FMath::Max(0.f, (MaxX - MinX) * (MaxY - MinY));
		}
		return R;
	};

	// Core: Lift + Stair
	// BT-35: the core uses its own room types (Lift / Stair), so overlays and the popup never match on labels.
	Plan.Rooms.Add(MakeRoom(ETARoomType::Lift, TEXT("LIFT"), -CoreHalfW, -CoreHalfD, 0.f, CoreHalfD));
	Plan.Rooms.Add(MakeRoom(ETARoomType::Stair, TEXT("STAIR"), 0.f, -CoreHalfD, CoreHalfW, CoreHalfD));

	const bool bIsSkyGarden = Spec.SkyGardenFloors.Contains(FloorNumber);
	const bool bIsPodium = (FloorNumber <= Spec.PodiumFloors);
	const bool bIsUpper = (FloorNumber > FMath::RoundToInt(Spec.Floors * 0.65f));

	TArray<ETARoomType> BandTypes;
	if (bIsSkyGarden)
	{
		BandTypes = { ETARoomType::Void, ETARoomType::Void, ETARoomType::Service };
	}
	else if (bIsPodium)
	{
		BandTypes = { ETARoomType::Office, ETARoomType::Meeting, ETARoomType::Service };
	}
	else if (bIsUpper)
	{
		BandTypes = { ETARoomType::Living, ETARoomType::Dining, ETARoomType::Suite };
	}
	else
	{
		BandTypes = { ETARoomType::Office, ETARoomType::Meeting, ETARoomType::Suite };
	}

	auto TypeLabel = [](ETARoomType T) -> FString
	{
		switch (T)
		{
		case ETARoomType::Void: return TEXT("VOID");
		case ETARoomType::Suite: return TEXT("SUITE");
		case ETARoomType::Meeting: return TEXT("MEETING");
		case ETARoomType::Office: return TEXT("OFFICE");
		case ETARoomType::Service: return TEXT("SERVICE");
		case ETARoomType::Living: return TEXT("LIVING");
		case ETARoomType::Dining: return TEXT("DINING");
		default: return TEXT("ROOM");
		}
	};

	auto PickType = [&]() -> ETARoomType
	{
		return BandTypes[Rng.RandRange(0, BandTypes.Num() - 1)];
	};

	const ETARoomType T1 = PickType();
	Plan.Rooms.Add(MakeRoom(T1, TypeLabel(T1), -HalfW, CoreHalfD, HalfW, HalfD));

	const ETARoomType T2 = PickType();
	Plan.Rooms.Add(MakeRoom(T2, TypeLabel(T2), -HalfW, -HalfD, HalfW, -CoreHalfD));

	const float MidSplitY = Rng.FRandRange(-CoreHalfD * 0.4f, CoreHalfD * 0.4f);
	const ETARoomType L1 = PickType();
	const ETARoomType L2 = PickType();
	Plan.Rooms.Add(MakeRoom(L1, TypeLabel(L1), -HalfW, -CoreHalfD, -CoreHalfW, MidSplitY));
	Plan.Rooms.Add(MakeRoom(L2, TypeLabel(L2), -HalfW, MidSplitY, -CoreHalfW, CoreHalfD));

	const ETARoomType R1 = PickType();
	const ETARoomType R2 = PickType();
	Plan.Rooms.Add(MakeRoom(R1, TypeLabel(R1), CoreHalfW, -CoreHalfD, HalfW, MidSplitY));
	Plan.Rooms.Add(MakeRoom(R2, TypeLabel(R2), CoreHalfW, MidSplitY, HalfW, CoreHalfD));

	Plan.GrossAreaM2 = bIsRoundOrOval ? (PI * 0.25f * PlateW * PlateD) : (PlateW * PlateD);
	return Plan;
}

FLinearColor UTAFloorPlanGenerator::GetRoomColor(ETARoomType Type)
{
	switch (Type)
	{
	case ETARoomType::Void:    return FLinearColor(0.20f, 0.24f, 0.28f, 0.45f);
	case ETARoomType::Suite:   return FLinearColor(0.24f, 0.56f, 0.88f, 0.85f);
	case ETARoomType::Meeting: return FLinearColor(0.95f, 0.62f, 0.04f, 0.85f);
	case ETARoomType::Office:  return FLinearColor(0.18f, 0.72f, 0.58f, 0.85f);
	case ETARoomType::Service: return FLinearColor(0.45f, 0.48f, 0.52f, 0.85f);
	case ETARoomType::Living:  return FLinearColor(0.58f, 0.42f, 0.86f, 0.85f);
	case ETARoomType::Dining:  return FLinearColor(0.88f, 0.36f, 0.44f, 0.85f);
	case ETARoomType::Lift:    return FLinearColor(0.30f, 0.33f, 0.38f, 0.95f);
	case ETARoomType::Stair:   return FLinearColor(0.38f, 0.41f, 0.46f, 0.95f);
	case ETARoomType::Lobby:   return FLinearColor(0.93f, 0.80f, 0.45f, 0.85f);
	case ETARoomType::Retail:  return FLinearColor(0.96f, 0.47f, 0.20f, 0.85f);
	default:                   return FLinearColor(0.60f, 0.60f, 0.60f, 0.85f);
	}
}

float UTAFloorPlanGenerator::GetCoreArea(const FTAFloorPlan& Plan)
{
	float Core = 0.f;
	for (const FTARoom& R : Plan.Rooms)
	{
		if (R.Type == ETARoomType::Lift || R.Type == ETARoomType::Stair)
		{
			Core += R.AreaM2;
		}
	}
	return Core;
}

FString UTAFloorPlanGenerator::GetRoomTypeName(ETARoomType Type)
{
	switch (Type)
	{
	case ETARoomType::Suite:   return TEXT("Suite");
	case ETARoomType::Office:  return TEXT("Office");
	case ETARoomType::Meeting: return TEXT("Meeting");
	case ETARoomType::Service: return TEXT("Service");
	case ETARoomType::Living:  return TEXT("Living");
	case ETARoomType::Dining:  return TEXT("Dining");
	case ETARoomType::Lobby:   return TEXT("Lobby");
	case ETARoomType::Retail:  return TEXT("Retail");
	case ETARoomType::Void:    return TEXT("Void");
	case ETARoomType::Lift:    return TEXT("Lift");
	case ETARoomType::Stair:   return TEXT("Stair");
	default:                   return TEXT("Room");
	}
}
