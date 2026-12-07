#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TAPrecipitationActor.generated.h"

class UDynamicMeshComponent;
class UMaterialInstanceDynamic;

/**
 * Camera-attached rain and snow (BT-45). Each layer is one mesh of N quads whose vertices sit at the particle
 * centres; M_TA_Precip's World Position Offset does the falling, the wrap inside a box around the camera and the
 * quad expansion on the GPU. Per frame the CPU only writes a handful of material parameters.
 *
 * Particles are world-stable (the wrap uses the camera position modulo the box), so moving the camera doesn't
 * drag the rain along. Density fades out between 300 m and 1500 m camera height.
 */
UCLASS(NotPlaceable, Transient)
class TWINARCHITECT_API ATAPrecipitationActor : public AActor
{
	GENERATED_BODY()

public:
	ATAPrecipitationActor();

	virtual void Tick(float DeltaSeconds) override;
	virtual void BeginPlay() override;

	/** 0..1 opacity of each layer (from the weather blend). */
	void SetIntensities(float InRain, float InSnow);
	/** Light level for the unlit streaks (1 = day, low at night). */
	void SetBrightness(float InBrightness) { Brightness = InBrightness; }

	/** Multiplier on the rain's density (0.3..2.0): a flood scenario makes a cloudburst heavier than the Rainy preset. BT-82. */
	void SetRainDensityScale(float InScale) { RainDensityScale = FMath::Clamp(InScale, 0.3f, 2.0f); }
	float GetRainDensityScale() const { return RainDensityScale; }

	float GetRainIntensity() const { return RainIntensity; }
	float GetSnowIntensity() const { return SnowIntensity; }
	bool IsRainVisible() const;
	bool IsSnowVisible() const;

	static constexpr int32 RainParticleCount = 8000;
	static constexpr int32 SnowParticleCount = 5000;
	static constexpr float RainBoxCm = 4000.f;
	static constexpr float SnowBoxCm = 3000.f;

	/** Pure helper (tested): number of quads -> triangle count in the generated mesh. */
	static int32 TrianglesForParticles(int32 Count) { return Count * 2; }

	/** Updates material parameters for a camera pose. Public so tests can drive it without a player. */
	void UpdateForCamera(const FVector& CamLocation, const FRotator& CamRotation, float DeltaSeconds);

private:
	void BuildLayer(UDynamicMeshComponent* Comp, int32 Count, float BoxCm, int32 Seed);
	void ApplyLayer(UDynamicMeshComponent* Comp, UMaterialInstanceDynamic* MID, float Intensity, float BoxCm, float& Phase,
		float FallSpeed, const FVector& CamLocation, const FVector& AxisA, const FVector& AxisB, float DeltaSeconds);

	UPROPERTY(VisibleAnywhere, Category = "TwinArchitect|Weather")
	TObjectPtr<UDynamicMeshComponent> RainMesh;

	UPROPERTY(VisibleAnywhere, Category = "TwinArchitect|Weather")
	TObjectPtr<UDynamicMeshComponent> SnowMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RainMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SnowMID;

	float RainIntensity = 0.f;
	float SnowIntensity = 0.f;
	float RainDensityScale = 1.f;
	float Brightness = 1.f;
	float RainPhase = 0.f;
	float SnowPhase = 0.f;
	float HeightFade = 1.f;
	bool bMeshesBuilt = false;
};
