#pragma once

#include "CoreMinimal.h"
#include "Core/TAProjectTypes.h"

/** Engine BasicShapes used by point components (no third-party assets). All are 100 units, pivot at the centre. */
enum class ETAPointShape : uint8
{
	Cube,
	Cylinder,
	Cone,
	Sphere
};

/** Which colour a part takes: the component's own colour, or a fixed accent. */
enum class ETAPointSlot : uint8
{
	Main,      // component colour (canopy, car body, POI pin, street-light pole)
	Secondary, // trunk / post / wheels
	Glass,     // vehicle windows
	Emissive   // street-light head, glows at night
};

/** One primitive of a point component, in centimetres around the placement (pivot on the ground). */
struct FTAPointPart
{
	ETAPointShape Shape = ETAPointShape::Cube;
	ETAPointSlot Slot = ETAPointSlot::Main;
	FTransform Local;
};

/**
 * Pure helpers for the point component types (BT-42, card 37): Trees, Vehicles, POI / Signs, Street Light.
 * No UObject or world access, so the shapes and the light budget are unit-tested directly.
 */
struct TWINARCHITECT_API FTAPointComponentParts
{
	/** Card 37: at most this many real point lights; street lights beyond it only glow (emissive). */
	static constexpr int32 MaxActiveLights = 64;
	static constexpr int32 VehicleVariantCount = 3;

	/** Street-light head position (cm, before yaw) and light settings. */
	static constexpr float LightHeightCm = 760.f;
	static constexpr float LightArmReachCm = 130.f;
	static constexpr float LightIntensityCd = 600.f;
	static constexpr float LightRadiusCm = 2500.f;
	/** NightEmissive on the head material at full night. */
	static constexpr float HeadEmissiveAtNight = 25.f;
	/** Height of the POI label above the ground (cm). */
	static constexpr float PoiLabelHeightCm = 440.f;

	static bool IsPointType(ETAComponentType Type);

	/** 0 = car, 1 = van, 2 = bus; stable per component. */
	static int32 GetVehicleVariant(int32 Seed);

	/** A body colour from a small palette, stable per component. */
	static FLinearColor GetVehicleColour(int32 Seed);

	/** Fixed colour of a non-Main slot. */
	static FLinearColor GetSlotColour(ETAComponentType Type, ETAPointSlot Slot);

	/**
	 * The parts of one placement, in local centimetres (X forward, pivot on the ground, before the placement yaw).
	 * Trees get a seeded scale (0.8-1.2); everything else is fixed per type / variant.
	 */
	static TArray<FTAPointPart> BuildParts(ETAComponentType Type, int32 Seed);

	/** Final yaw: the stored YawDeg, plus a seeded random yaw for trees. */
	static float GetPlacementYaw(ETAComponentType Type, float YawDeg, int32 Seed);

	/** Indices of the (up to) MaxCount positions closest to Ref, nearest first. */
	static TArray<int32> SelectNearest(const TArray<FVector>& Positions, const FVector& Ref, int32 MaxCount);
};
