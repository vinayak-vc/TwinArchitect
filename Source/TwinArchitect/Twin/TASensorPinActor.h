#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TASensorPinActor.generated.h"

class UDynamicMeshComponent;

/**
 * A sensor pin on the map (BT-70): a round marker in the sensor colour with a white rim and a pole so it can be seen from far away.
 * When it appears it pulses a ring for 0.6 s. A breached sensor turns red and pulses slowly until it clears.
 */
UCLASS(NotPlaceable, Transient)
class TWINARCHITECT_API ATASensorPinActor : public AActor
{
	GENERATED_BODY()

public:
	ATASensorPinActor();

	static constexpr float SpawnPulseSeconds = 0.6f;
	static constexpr float BreachPulseSeconds = 2.0f;
	static FLinearColor BreachColour() { return FLinearColor(0.85f, 0.10f, 0.15f, 1.f); }

	void SetBaseColour(const FLinearColor& Colour);
	/** True: red + slow pulse. False: back to the base colour. */
	void SetBreached(bool bBreached);
	bool IsBreached() const { return bBreachedState; }
	FLinearColor GetShownColour() const { return bBreachedState ? BreachColour() : BaseColour; }
	void PlaySpawnPulse() { PulseClock = 0.f; bSpawnPulse = true; }
	bool IsSpawnPulsing() const { return bSpawnPulse; }

	/** Pure (tested): the pulse ring's scale 1 -> 3 over SpawnPulseSeconds, then 0 (hidden). */
	static float SpawnRingScale(float SecondsSinceSpawn);
	/** Pure (tested): the breach pulse scale 1 .. 1.25 over BreachPulseSeconds. */
	static float BreachPulseScale(float Seconds);

	virtual void Tick(float DeltaSeconds) override;

private:
	void ApplyColour();

	UPROPERTY(Transient) TObjectPtr<UDynamicMeshComponent> RimMesh;
	UPROPERTY(Transient) TObjectPtr<UDynamicMeshComponent> DiscMesh;
	UPROPERTY(Transient) TObjectPtr<UDynamicMeshComponent> PoleMesh;
	UPROPERTY(Transient) TObjectPtr<UDynamicMeshComponent> RingMesh;

	FLinearColor BaseColour = FLinearColor::White;
	bool bBreachedState = false;
	bool bSpawnPulse = false;
	float PulseClock = 0.f;
	float BreachClock = 0.f;
};
