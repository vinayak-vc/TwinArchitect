#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TASitePinActor.generated.h"

class UBillboardComponent;

/**
 * Billboard pin marker actor placed on the map when setting the AI build site.
 */
UCLASS()
class TWINARCHITECT_API ATASitePinActor : public AActor
{
	GENERATED_BODY()

public:
	ATASitePinActor();

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Geo", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UBillboardComponent> PinBillboard;
};
