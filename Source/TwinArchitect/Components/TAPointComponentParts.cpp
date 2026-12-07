#include "Components/TAPointComponentParts.h"
#include "Math/RandomStream.h"

namespace TAPointComponentPartsPrivate
{
	/** A part from its size in centimetres and its centre (BasicShapes are 100 units, pivot at the centre). */
	static FTAPointPart MakePart(ETAPointShape Shape, ETAPointSlot Slot, const FVector& CentreCm, const FVector& SizeCm,
		const FRotator& Rot = FRotator::ZeroRotator)
	{
		FTAPointPart Part;
		Part.Shape = Shape;
		Part.Slot = Slot;
		Part.Local = FTransform(Rot, CentreCm, SizeCm / 100.0);
		return Part;
	}

	/** Four wheels: cylinders lying along Y. */
	static void AddWheels(TArray<FTAPointPart>& Parts, float HalfBaseCm, float HalfTrackCm, float DiameterCm)
	{
		const FRotator Lying(0.f, 0.f, 90.f); // cylinder axis Z -> Y
		for (const float X : { -HalfBaseCm, HalfBaseCm })
		{
			for (const float Y : { -HalfTrackCm, HalfTrackCm })
			{
				Parts.Add(MakePart(ETAPointShape::Cylinder, ETAPointSlot::Secondary, FVector(X, Y, DiameterCm * 0.5f),
					FVector(DiameterCm, DiameterCm, 25.f), Lying));
			}
		}
	}
}

bool FTAPointComponentParts::IsPointType(ETAComponentType Type)
{
	return Type == ETAComponentType::Trees || Type == ETAComponentType::Vehicles
		|| Type == ETAComponentType::PoiSigns || Type == ETAComponentType::StreetLight;
}

int32 FTAPointComponentParts::GetVehicleVariant(int32 Seed)
{
	return FMath::Abs(Seed) % VehicleVariantCount;
}

FLinearColor FTAPointComponentParts::GetVehicleColour(int32 Seed)
{
	static const FColor Palette[] = {
		FColor(0xE8, 0xE8, 0xE6), // white
		FColor(0x2B, 0x2D, 0x31), // black
		FColor(0x9A, 0x9E, 0xA3), // silver
		FColor(0xB0, 0x2E, 0x26), // red
		FColor(0x2E, 0x55, 0x8C), // blue
		FColor(0xD9, 0xA4, 0x41), // sand
	};
	return FLinearColor::FromSRGBColor(Palette[(FMath::Abs(Seed) / VehicleVariantCount) % UE_ARRAY_COUNT(Palette)]);
}

FLinearColor FTAPointComponentParts::GetSlotColour(ETAComponentType Type, ETAPointSlot Slot)
{
	switch (Slot)
	{
	case ETAPointSlot::Secondary:
		switch (Type)
		{
		case ETAComponentType::Trees:    return FLinearColor::FromSRGBColor(FColor(0x6B, 0x4F, 0x34)); // trunk
		case ETAComponentType::Vehicles: return FLinearColor::FromSRGBColor(FColor(0x1C, 0x1C, 0x1E)); // tyres
		default:                         return FLinearColor::FromSRGBColor(FColor(0x8A, 0x8E, 0x93)); // post
		}
	case ETAPointSlot::Glass:    return FLinearColor::FromSRGBColor(FColor(0x26, 0x33, 0x40));
	case ETAPointSlot::Emissive: return FLinearColor::FromSRGBColor(FColor(0xFF, 0xE3, 0xA8)); // warm white
	default:                     return FLinearColor::White;
	}
}

TArray<FTAPointPart> FTAPointComponentParts::BuildParts(ETAComponentType Type, int32 Seed)
{
	using namespace TAPointComponentPartsPrivate;
	TArray<FTAPointPart> Parts;
	switch (Type)
	{
	case ETAComponentType::Trees:
	{
		// Same style as the garden trees: cylinder trunk + cone canopy.
		FRandomStream Rng(Seed ^ 0x73ee);
		const float S = Rng.FRandRange(0.8f, 1.2f);
		const float TrunkH = 250.f * S;
		const float CanopyH = 450.f * S;
		Parts.Add(MakePart(ETAPointShape::Cylinder, ETAPointSlot::Secondary, FVector(0, 0, TrunkH * 0.5f),
			FVector(25.f * S, 25.f * S, TrunkH)));
		Parts.Add(MakePart(ETAPointShape::Cone, ETAPointSlot::Main, FVector(0, 0, TrunkH + CanopyH * 0.5f),
			FVector(240.f * S, 240.f * S, CanopyH)));
		break;
	}
	case ETAComponentType::Vehicles:
	{
		switch (GetVehicleVariant(Seed))
		{
		case 0: // car 4.5 x 1.8 x 1.45 m
			Parts.Add(MakePart(ETAPointShape::Cube, ETAPointSlot::Main, FVector(0, 0, 60), FVector(450, 180, 70)));
			Parts.Add(MakePart(ETAPointShape::Cube, ETAPointSlot::Glass, FVector(-20, 0, 120), FVector(240, 164, 50)));
			AddWheels(Parts, 140.f, 80.f, 64.f);
			break;
		case 1: // van 5.2 x 2.0 x 2.3 m
			Parts.Add(MakePart(ETAPointShape::Cube, ETAPointSlot::Main, FVector(-40, 0, 125), FVector(440, 200, 190)));
			Parts.Add(MakePart(ETAPointShape::Cube, ETAPointSlot::Main, FVector(220, 0, 85), FVector(80, 196, 110)));
			Parts.Add(MakePart(ETAPointShape::Cube, ETAPointSlot::Glass, FVector(185, 0, 170), FVector(10, 180, 70)));
			AddWheels(Parts, 170.f, 88.f, 70.f);
			break;
		default: // bus 12 x 2.55 x 3.2 m
			Parts.Add(MakePart(ETAPointShape::Cube, ETAPointSlot::Main, FVector(0, 0, 175), FVector(1200, 255, 290)));
			Parts.Add(MakePart(ETAPointShape::Cube, ETAPointSlot::Glass, FVector(0, 0, 230), FVector(1180, 259, 90)));
			AddWheels(Parts, 420.f, 110.f, 100.f);
			break;
		}
		break;
	}
	case ETAComponentType::PoiSigns:
		// Post + pin head; the label floats above (PoiLabelHeightCm).
		Parts.Add(MakePart(ETAPointShape::Cylinder, ETAPointSlot::Secondary, FVector(0, 0, 150), FVector(12, 12, 300)));
		Parts.Add(MakePart(ETAPointShape::Sphere, ETAPointSlot::Main, FVector(0, 0, 340), FVector(80, 80, 80)));
		Parts.Add(MakePart(ETAPointShape::Cone, ETAPointSlot::Main, FVector(0, 0, 290), FVector(60, 60, 50),
			FRotator(180.f, 0.f, 0.f)));
		break;
	case ETAComponentType::StreetLight:
		// 8 m pole, an arm along +X and a flat head at its end.
		Parts.Add(MakePart(ETAPointShape::Cylinder, ETAPointSlot::Main, FVector(0, 0, 400), FVector(18, 18, 800)));
		Parts.Add(MakePart(ETAPointShape::Cube, ETAPointSlot::Main, FVector(LightArmReachCm * 0.5f, 0, 790),
			FVector(LightArmReachCm + 10.f, 12, 12)));
		Parts.Add(MakePart(ETAPointShape::Cube, ETAPointSlot::Emissive, FVector(LightArmReachCm, 0, 778),
			FVector(70, 32, 14)));
		break;
	default:
		break;
	}
	return Parts;
}

float FTAPointComponentParts::GetPlacementYaw(ETAComponentType Type, float YawDeg, int32 Seed)
{
	float Yaw = YawDeg;
	if (Type == ETAComponentType::Trees)
	{
		FRandomStream Rng(Seed ^ 0x9a3);
		Yaw += Rng.FRandRange(0.f, 360.f);
	}
	return FRotator::NormalizeAxis(Yaw);
}

TArray<int32> FTAPointComponentParts::SelectNearest(const TArray<FVector>& Positions, const FVector& Ref, int32 MaxCount)
{
	TArray<int32> Order;
	Order.Reserve(Positions.Num());
	for (int32 i = 0; i < Positions.Num(); ++i)
	{
		Order.Add(i);
	}
	Order.StableSort([&Positions, &Ref](int32 A, int32 B)
	{
		return FVector::DistSquared(Positions[A], Ref) < FVector::DistSquared(Positions[B], Ref);
	});
	if (Order.Num() > FMath::Max(MaxCount, 0))
	{
		Order.SetNum(FMath::Max(MaxCount, 0));
	}
	return Order;
}
