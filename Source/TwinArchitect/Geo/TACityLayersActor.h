#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Geo/TAGeoJsonLoader.h"
#include "Geo/TAGeoSubsystem.h"
#include "TACityLayersActor.generated.h"

class UDynamicMeshComponent;

/**
 * BT-12: draws the GeoJSON city layers loaded by UTAGeoSubsystem.
 * - Road network: one merged ribbon mesh (BuildLineMesh-style strips via FTAComponentMeshBuilder::AppendStrip).
 * - Traffic signals / street lights: small post markers. Power grid: thin raised lines.
 * All meshes share M_TA_RoomTile; the colour is custom primitive data (so SetRoadColor recolours without MIDs).
 * Visibility and road colour follow UTAGeoSubsystem::OnLayersChanged.
 */
UCLASS()
class TWINARCHITECT_API ATACityLayersActor : public AActor
{
	GENERATED_BODY()

public:
	ATACityLayersActor();

	static constexpr float RoadWidthM = 8.f;
	static constexpr float PowerWidthM = 0.6f;
	static constexpr float MarkerSizeM = 1.6f;

	/** Replaces the mesh of Layer. GeoToWorld returns centimetres; the mesh is built relative to the actor. Returns triangles. */
	int32 BuildLayer(ETALayer Layer, const TArray<FTAGeoJsonFeature>& Features, TFunctionRef<FVector(const FTAGeoPoint&)> GeoToWorld);

	/** BT-47: empties the layer's mesh (the component stays, ready for the next build). */
	void ClearLayer(ETALayer Layer);

	void SetLayerShown(ETALayer Layer, bool bShown);
	void SetRoadColor(const FLinearColor& Color);

	/** Follows Geo->OnLayersChanged (visibility + road colour) and applies Geo's current state now. */
	void BindToGeo(UTAGeoSubsystem* Geo);

	UDynamicMeshComponent* GetLayerMesh(ETALayer Layer) const;
	int32 GetTriangleCount(ETALayer Layer) const;
	static FLinearColor GetLayerColor(ETALayer Layer);

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UDynamicMeshComponent* EnsureLayerMesh(ETALayer Layer);
	void HandleLayersChanged(ETALayer Layer, bool bVisible);

	UPROPERTY(Transient)
	TMap<ETALayer, TObjectPtr<UDynamicMeshComponent>> LayerMeshes;

	TWeakObjectPtr<UTAGeoSubsystem> BoundGeo;
	FDelegateHandle LayersChangedHandle;
};
