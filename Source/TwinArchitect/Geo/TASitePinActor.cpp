#include "Geo/TASitePinActor.h"
#include "Components/BillboardComponent.h"

ATASitePinActor::ATASitePinActor()
{
	PrimaryActorTick.bCanEverTick = false;
	PinBillboard = CreateDefaultSubobject<UBillboardComponent>(TEXT("PinBillboard"));
	RootComponent = PinBillboard;
}
