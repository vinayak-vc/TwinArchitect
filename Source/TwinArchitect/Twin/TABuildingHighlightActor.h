#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TABuildingHighlightActor.generated.h"

class UDynamicMeshComponent;

/**
 * The colour feedback on a building: a glowing shell over its footprint, hover (cyan) and selected (amber), each with an elastic pop when it appears
 * (the height springs past its size and settles; a little squash in width follows) and a quick fade when it goes. The city buildings come from the Esri
 * layer, whose materials cannot be tinted, so the shell is drawn over the real footprint from the West Bay twin data.
 */
UCLASS()
class TWINARCHITECT_API ATABuildingHighlightActor : public AActor
{
	GENERATED_BODY()

public:
	enum class ESlot : uint8 { Hover = 0, Selected = 1 };

	ATABuildingHighlightActor();

	/** Shows the shell of a building: the footprint ring in world space (cm, at ground level) and the height in metres. A repeat of the same id does nothing. */
	void Show(ESlot Slot, const FString& BuildingId, const TArray<FVector>& WorldRingCm, float HeightM);
	/** Fades the slot out. */
	void Hide(ESlot Slot);
	FString GetShownId(ESlot Slot) const { return Slots[static_cast<int32>(Slot)].Id; }
	bool IsShown(ESlot Slot) const { return Slots[static_cast<int32>(Slot)].bWanted; }
	/** 0..1 how far the pop has come (the elastic curve of the slot's age); tests. */
	float GetPopValue(ESlot Slot) const { return Slots[static_cast<int32>(Slot)].Pop; }

	/** easeOutElastic: 0 at 0, 1 at 1, swinging past 1 on the way (about 1.2 at its first peak). */
	static float ElasticOut(float T);
	/** Quick ease-in for leaving. */
	static float EaseIn(float T);
	static constexpr float PopSeconds = 0.6f;
	static constexpr float LeaveSeconds = 0.16f;

	virtual void Tick(float DeltaSeconds) override;

private:
	struct FSlotState
	{
		UDynamicMeshComponent* Comp = nullptr;
		FString Id;
		bool bWanted = false;
		float Age = 0.f;     // seconds since it appeared
		float Leave = 0.f;   // seconds since it was told to go
		float Pop = 0.f;
		float Fade = 0.f;
	};
	FSlotState Slots[2];
	float Clock = 0.f;

	void ApplySlot(int32 Index);
};
