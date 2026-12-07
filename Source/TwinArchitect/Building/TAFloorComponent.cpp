#include "Building/TAFloorComponent.h"

UTAFloorComponent::UTAFloorComponent()
{
	SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	SetCollisionResponseToAllChannels(ECR_Block);
	// A UDynamicMeshComponent builds NO collision mesh unless complex collision is enabled, so floor clicks /
	// hover traces (TAFloor channel) never hit anything. Use the render mesh as the query shape; it is rebuilt
	// by SetMesh. Synchronous cooking keeps a freshly built floor pickable at once (BT-38 found this).
	bEnableComplexCollision = true;
	CollisionType = ECollisionTraceFlag::CTF_UseComplexAsSimple;
	bUseAsyncCooking = false;
}
