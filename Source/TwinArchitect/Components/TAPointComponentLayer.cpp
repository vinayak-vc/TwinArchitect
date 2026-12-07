#include "Components/TAPointComponentLayer.h"
#include "Components/TAOutline.h"
#include "Components/TAComponentActor.h"
#include "Components/TAComponentMeshBuilder.h"
#include "Components/TAPointComponentParts.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/TextRenderComponent.h"
#include "Environment/TAEnvironmentService.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace TAPointComponentLayerPrivate
{
	static const TCHAR* BaseMaterialPath = TEXT("/Game/Materials/M_TA_Facade.M_TA_Facade");
	static const TCHAR* FallbackMaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");

	static const TCHAR* GetShapePath(ETAPointShape Shape)
	{
		switch (Shape)
		{
		case ETAPointShape::Cylinder: return TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
		case ETAPointShape::Cone:     return TEXT("/Engine/BasicShapes/Cone.Cone");
		case ETAPointShape::Sphere:   return TEXT("/Engine/BasicShapes/Sphere.Sphere");
		default:                      return TEXT("/Engine/BasicShapes/Cube.Cube");
		}
	}

	/** Nearest-light reassignment while the camera moves (only when there are more lights than the budget). */
	static constexpr float LightRefreshInterval = 0.5f;
	static constexpr float LabelWorldSizeCm = 120.f;
}

ATAPointComponentLayer::ATAPointComponentLayer()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.TickInterval = 0.1f;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Root->SetMobility(EComponentMobility::Movable);
}

void ATAPointComponentLayer::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindEnvironment();
	Super::EndPlay(EndPlayReason);
}

void ATAPointComponentLayer::Destroyed()
{
	UnbindEnvironment();
	Super::Destroyed();
}

void ATAPointComponentLayer::BindEnvironment()
{
	if (BoundEnvironment.IsValid())
	{
		return;
	}
	UWorld* World = GetWorld();
	UTAEnvironmentService* Env = World ? World->GetSubsystem<UTAEnvironmentService>() : nullptr;
	if (!Env)
	{
		return;
	}
	BoundEnvironment = Env;
	NightHandle = Env->OnNightAlphaChanged.AddUObject(this, &ATAPointComponentLayer::SetNightAlpha);
	NightAlpha = FMath::Clamp(Env->GetNightAlpha(), 0.f, 1.f);
}

void ATAPointComponentLayer::UnbindEnvironment()
{
	if (UTAEnvironmentService* Env = BoundEnvironment.Get())
	{
		Env->OnNightAlphaChanged.Remove(NightHandle);
	}
	NightHandle.Reset();
	BoundEnvironment.Reset();
}

FTAPointBatch& ATAPointComponentLayer::FindOrAddBatch(uint8 Shape, const FLinearColor& Colour, float Opacity, bool bEmissive,
	bool bSelected, FString& Key)
{
	using namespace TAPointComponentLayerPrivate;
	const FColor Srgb = Colour.ToFColor(true);
	const int32 OpacityQ = FMath::RoundToInt(FMath::Clamp(Opacity, 0.f, 1.f) * 100.f);
	Key = FString::Printf(TEXT("%d_%s_%d_%d%s"), Shape, *Srgb.ToHex(), OpacityQ, bEmissive ? 1 : 0, bSelected ? TEXT("_sel") : TEXT(""));
	if (FTAPointBatch* Existing = Batches.Find(Key))
	{
		if (IsValid(Existing->Hism))
		{
			return *Existing;
		}
	}

	FTAPointBatch Batch;
	Batch.bEmissive = bEmissive;
	Batch.bSelected = bSelected;
	UHierarchicalInstancedStaticMeshComponent* Hism = NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
	Hism->SetupAttachment(Root);
	Hism->SetMobility(EComponentMobility::Movable);
	// Picking (card 39) traces TAComponent; Visibility matches the area / line actors.
	Hism->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Hism->SetCollisionResponseToAllChannels(ECR_Ignore);
	Hism->SetCollisionResponseToChannel(TA_COMPONENT_TRACE_CHANNEL, ECR_Block);
	Hism->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	Hism->SetCastShadow(!bEmissive);
	FTAOutline::Apply(Hism, bSelected ? ETAOutlineLevel::Selected : ETAOutlineLevel::None); // same outline as hovered floors
	Hism->SetCustomPrimitiveDataFloat(TASelectedDataIndex, bSelected ? 1.f : 0.f); // the material's "Selected" slot
	if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, GetShapePath(static_cast<ETAPointShape>(Shape))))
	{
		Hism->SetStaticMesh(Mesh);
	}
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, BaseMaterialPath);
	if (!Base)
	{
		Base = LoadObject<UMaterialInterface>(nullptr, FallbackMaterialPath);
	}
	if (Base)
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, this);
		const float ClampedOpacity = OpacityQ / 100.f;
		MID->SetVectorParameterValue(TEXT("BaseColor"), Colour);
		MID->SetScalarParameterValue(TEXT("Opacity"), ClampedOpacity);
		MID->SetScalarParameterValue(TEXT("bOpaque"), ClampedOpacity >= 0.999f ? 1.f : 0.f);
		MID->SetScalarParameterValue(TEXT("Metallic"), 0.f);
		MID->SetScalarParameterValue(TEXT("Roughness"), bEmissive ? 0.4f : 0.8f);
		MID->SetScalarParameterValue(TEXT("NightEmissive"),
			bEmissive ? NightAlpha * FTAPointComponentParts::HeadEmissiveAtNight : 0.f);
		MID->SetScalarParameterValue(TEXT("Selected"), bSelected ? 1.f : 0.f);
		Hism->SetMaterial(0, MID);
		Batch.MID = MID;
	}
	Hism->RegisterComponent();
	Batch.Hism = Hism;
	return Batches.Add(Key, MoveTemp(Batch));
}

void ATAPointComponentLayer::Rebuild(const TArray<FTAPointPlacement>& Placements)
{
	using namespace TAPointComponentLayerPrivate;
	BindEnvironment();
	if (&Placements != &LastPlacements)
	{
		LastPlacements = Placements;
	}
	PlacementBounds.Reset();

	for (TPair<FString, FTAPointBatch>& Pair : Batches)
	{
		if (IsValid(Pair.Value.Hism))
		{
			Pair.Value.Hism->ClearInstances();
		}
		Pair.Value.InstanceIds.Reset();
	}
	PlacedIds.Reset();
	LightPositions.Reset();

	TMap<FString, TArray<FTransform>> Pending;
	TSet<FGuid> LabelIds;

	for (const FTAPointPlacement& P : Placements)
	{
		const FTAPlacedComponent& Data = P.Data;
		if (!Data.bVisible || !FTAPointComponentParts::IsPointType(Data.Type))
		{
			continue;
		}
		PlacedIds.Add(Data.Id);
		const int32 Seed = FTAComponentMeshBuilder::SeedFromGuid(Data.Id);
		const FTransform Place(FRotator(0.f, FTAPointComponentParts::GetPlacementYaw(Data.Type, Data.YawDeg, Seed), 0.f),
			P.WorldLocation);

		const bool bSel = SelectedId.IsValid() && Data.Id == SelectedId;
		FBox& Bounds = PlacementBounds.Add(Data.Id, FBox(ForceInit));
		for (const FTAPointPart& Part : FTAPointComponentParts::BuildParts(Data.Type, Seed))
		{
			const FTransform PartWorld = Part.Local * Place;
			for (int32 Corner = 0; Corner < 8; ++Corner)
			{
				Bounds += PartWorld.TransformPosition(FVector((Corner & 1) ? 50.0 : -50.0, (Corner & 2) ? 50.0 : -50.0,
					(Corner & 4) ? 50.0 : -50.0));
			}
			const bool bEmissive = Part.Slot == ETAPointSlot::Emissive;
			const FLinearColor Colour = Part.Slot == ETAPointSlot::Main
				? Data.Colour : FTAPointComponentParts::GetSlotColour(Data.Type, Part.Slot);
			FString Key;
			FindOrAddBatch(static_cast<uint8>(Part.Shape), Colour, Data.Opacity, bEmissive, bSel, Key).InstanceIds.Add(Data.Id);
			// Same order as InstanceIds, so instance index == id index.
			Pending.FindOrAdd(Key).Add(PartWorld);
		}

		if (Data.Type == ETAComponentType::StreetLight)
		{
			LightPositions.Add(Place.TransformPosition(
				FVector(FTAPointComponentParts::LightArmReachCm, 0.0, FTAPointComponentParts::LightHeightCm)));
		}
		else if (Data.Type == ETAComponentType::PoiSigns)
		{
			LabelIds.Add(Data.Id);
			TObjectPtr<UTextRenderComponent>& Label = Labels.FindOrAdd(Data.Id);
			if (!IsValid(Label))
			{
				Label = NewObject<UTextRenderComponent>(this);
				Label->SetupAttachment(Root);
				Label->SetMobility(EComponentMobility::Movable);
				Label->SetHorizontalAlignment(EHTA_Center);
				Label->SetVerticalAlignment(EVRTA_TextBottom);
				Label->SetWorldSize(LabelWorldSizeCm);
				Label->SetTextRenderColor(FColor::White);
				Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Label->SetCastShadow(false);
				Label->RegisterComponent();
			}
			Label->SetText(FText::FromString(Data.Name));
			Label->SetWorldLocation(P.WorldLocation + FVector(0.0, 0.0, FTAPointComponentParts::PoiLabelHeightCm));
		}
	}

	for (TPair<FString, TArray<FTransform>>& Pair : Pending)
	{
		FTAPointBatch* Batch = Batches.Find(Pair.Key);
		if (Batch && IsValid(Batch->Hism))
		{
			Batch->Hism->AddInstances(Pair.Value, /*bShouldReturnIndices=*/false, /*bWorldSpace=*/true);
		}
	}

	for (auto It = Labels.CreateIterator(); It; ++It)
	{
		if (!LabelIds.Contains(It.Key()))
		{
			if (IsValid(It.Value()))
			{
				It.Value()->DestroyComponent();
			}
			It.RemoveCurrent();
		}
	}

	FaceLabels();
	UpdateLights();
	UpdateTickState();
}

void ATAPointComponentLayer::SetNightAlpha(float InNightAlpha)
{
	NightAlpha = FMath::Clamp(InNightAlpha, 0.f, 1.f);
	UpdateLights();
	UpdateTickState();
}

FVector ATAPointComponentLayer::GetViewLocation() const
{
	if (ViewOverride.IsSet())
	{
		return ViewOverride.GetValue();
	}
	const UWorld* World = GetWorld();
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (PC && PC->PlayerCameraManager)
	{
		return PC->PlayerCameraManager->GetCameraLocation();
	}
	return FVector::ZeroVector;
}

void ATAPointComponentLayer::UpdateLights()
{
	// Lights only at night (card 41's blend), and only the nearest MaxActiveLights; the rest glow (emissive head).
	const bool bNight = NightAlpha > 0.01f;
	const TArray<int32> Chosen = bNight
		? FTAPointComponentParts::SelectNearest(LightPositions, GetViewLocation(), FTAPointComponentParts::MaxActiveLights)
		: TArray<int32>();

	while (LightPool.Num() < Chosen.Num())
	{
		UPointLightComponent* Light = NewObject<UPointLightComponent>(this);
		Light->SetupAttachment(Root);
		Light->SetMobility(EComponentMobility::Movable);
		Light->IntensityUnits = ELightUnits::Candelas;
		Light->SetCastShadows(false);
		Light->SetAttenuationRadius(FTAPointComponentParts::LightRadiusCm);
		Light->SetLightColor(FTAPointComponentParts::GetSlotColour(ETAComponentType::StreetLight, ETAPointSlot::Emissive));
		Light->SetVisibility(false);
		Light->RegisterComponent();
		LightPool.Add(Light);
	}

	ActiveLightCount = 0;
	for (int32 i = 0; i < LightPool.Num(); ++i)
	{
		UPointLightComponent* Light = LightPool[i];
		if (!IsValid(Light))
		{
			continue;
		}
		if (i < Chosen.Num())
		{
			Light->SetWorldLocation(LightPositions[Chosen[i]]);
			Light->SetIntensity(FTAPointComponentParts::LightIntensityCd * NightAlpha);
			Light->SetVisibility(true);
			++ActiveLightCount;
		}
		else if (Light->IsVisible())
		{
			Light->SetVisibility(false);
		}
	}

	for (TPair<FString, FTAPointBatch>& Pair : Batches)
	{
		if (Pair.Value.bEmissive && Pair.Value.MID)
		{
			Pair.Value.MID->SetScalarParameterValue(TEXT("NightEmissive"), NightAlpha * FTAPointComponentParts::HeadEmissiveAtNight);
		}
	}
	LightRefreshSeconds = 0.f;
}

void ATAPointComponentLayer::FaceLabels()
{
	if (Labels.Num() == 0)
	{
		return;
	}
	const FVector View = GetViewLocation();
	for (const TPair<FGuid, TObjectPtr<UTextRenderComponent>>& Pair : Labels)
	{
		if (UTextRenderComponent* Label = Pair.Value.Get())
		{
			// Text faces +X: yaw it toward the camera, kept upright.
			const FVector ToView = View - Label->GetComponentLocation();
			if (!ToView.IsNearlyZero())
			{
				Label->SetWorldRotation(FRotator(0.f, ToView.Rotation().Yaw, 0.f));
			}
		}
	}
}

void ATAPointComponentLayer::UpdateTickState()
{
	const bool bNeedsTick = Labels.Num() > 0
		|| (NightAlpha > 0.01f && LightPositions.Num() > FTAPointComponentParts::MaxActiveLights);
	if (IsActorTickEnabled() != bNeedsTick)
	{
		SetActorTickEnabled(bNeedsTick);
	}
}

void ATAPointComponentLayer::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	FaceLabels();
	if (NightAlpha > 0.01f && LightPositions.Num() > FTAPointComponentParts::MaxActiveLights)
	{
		LightRefreshSeconds += DeltaSeconds;
		if (LightRefreshSeconds >= TAPointComponentLayerPrivate::LightRefreshInterval)
		{
			UpdateLights();
		}
	}
}

void ATAPointComponentLayer::SetSelectedId(const FGuid& Id)
{
	if (SelectedId == Id)
	{
		return;
	}
	SelectedId = Id;
	Rebuild(LastPlacements);
}

bool ATAPointComponentLayer::GetPlacementBounds(const FGuid& Id, FBox& OutBounds) const
{
	const FBox* Found = PlacementBounds.Find(Id);
	if (!Found || !Found->IsValid)
	{
		return false;
	}
	OutBounds = *Found;
	return true;
}

int32 ATAPointComponentLayer::GetSelectedInstanceCount() const
{
	int32 Count = 0;
	for (const TPair<FString, FTAPointBatch>& Pair : Batches)
	{
		if (Pair.Value.bSelected && IsValid(Pair.Value.Hism))
		{
			Count += Pair.Value.Hism->GetInstanceCount();
		}
	}
	return Count;
}

bool ATAPointComponentLayer::FindComponentId(const UPrimitiveComponent* HitComponent, int32 Item, FGuid& OutId) const
{
	if (!HitComponent || Item < 0)
	{
		return false;
	}
	for (const TPair<FString, FTAPointBatch>& Pair : Batches)
	{
		if (Pair.Value.Hism == HitComponent && Pair.Value.InstanceIds.IsValidIndex(Item))
		{
			OutId = Pair.Value.InstanceIds[Item];
			return true;
		}
	}
	return false;
}

int32 ATAPointComponentLayer::GetInstanceCount() const
{
	int32 Count = 0;
	for (const TPair<FString, FTAPointBatch>& Pair : Batches)
	{
		Count += IsValid(Pair.Value.Hism) ? Pair.Value.Hism->GetInstanceCount() : 0;
	}
	return Count;
}

int32 ATAPointComponentLayer::GetUsedBatchCount() const
{
	int32 Count = 0;
	for (const TPair<FString, FTAPointBatch>& Pair : Batches)
	{
		Count += (IsValid(Pair.Value.Hism) && Pair.Value.Hism->GetInstanceCount() > 0) ? 1 : 0;
	}
	return Count;
}

FString ATAPointComponentLayer::GetLabelText(const FGuid& Id) const
{
	const TObjectPtr<UTextRenderComponent>* Found = Labels.Find(Id);
	return (Found && IsValid(*Found)) ? (*Found)->Text.ToString() : FString();
}

TArray<FVector> ATAPointComponentLayer::GetActiveLightPositions() const
{
	TArray<FVector> Out;
	for (const TObjectPtr<UPointLightComponent>& Light : LightPool)
	{
		if (IsValid(Light) && Light->IsVisible())
		{
			Out.Add(Light->GetComponentLocation());
		}
	}
	return Out;
}
