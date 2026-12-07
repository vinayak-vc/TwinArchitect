#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TAFocusActor.generated.h"

class UDynamicMeshComponent;

/**
 * The focus highlight (BT-88): one thing at a time. A building gets a yellow wireframe volume and its footprint tinted in its
 * flood-band colour; a road link is drawn in yellow and pulses to twice its width for 1.5 s; a facility or sensor gets a pole
 * that pulses. All geometry comes in as local metres relative to the actor.
 */
UCLASS(NotPlaceable, Transient)
class TWINARCHITECT_API ATAFocusActor : public AActor
{
	GENERATED_BODY()

public:
	ATAFocusActor();

	static constexpr float EdgeThicknessM = 0.6f;
	static constexpr float PulseSeconds = 1.5f;
	static constexpr float LineWidthM = 9.f;

	/** The focus yellow (volume, link, marker). */
	static FLinearColor FocusColour() { return FLinearColor(1.f, 0.85f, 0.15f, 1.f); }
	/** The accent used when a building has no flood. */
	static FLinearColor AccentColour() { return FLinearColor(0.16f, 0.46f, 0.92f, 1.f); }

	/** A wireframe volume over a footprint ring (metres, local) from Z0M to Z1M, plus the footprint tint. */
	void ShowVolume(const TArray<FVector2D>& RingM, float Z0M, float Z1M, const FLinearColor& FootprintColour);
	/** A road link: points (metres, local, ground heights included). Pulses to double width for PulseSeconds. */
	void ShowLine(const TArray<FVector>& PointsM);
	/** A facility / sensor marker at a point (metres, local). */
	void ShowMarker(const FVector& CentreM);
	void Clear();

	bool IsShowing() const { return bShowing; }
	/** Pure (tested): width multiplier of the road pulse at a time since it started: 1 -> 2 -> 1 over PulseSeconds, then 1. */
	static float PulseWidthFactor(float SecondsSinceStart);

	virtual void Tick(float DeltaSeconds) override;

private:
	UDynamicMeshComponent* MakeMesh(const TCHAR* Name, const FLinearColor& Colour);
	void RebuildLine(float WidthM);

	UPROPERTY(Transient) TObjectPtr<UDynamicMeshComponent> EdgesMesh;
	UPROPERTY(Transient) TObjectPtr<UDynamicMeshComponent> FootprintMesh;
	UPROPERTY(Transient) TObjectPtr<UDynamicMeshComponent> LineMesh;
	UPROPERTY(Transient) TObjectPtr<UDynamicMeshComponent> MarkerMesh;

	TArray<FVector> LinePoints;
	FVector MarkerCentre = FVector::ZeroVector;
	float Clock = 0.f;
	bool bShowing = false;
	bool bLineMode = false;
	bool bMarkerMode = false;
};
