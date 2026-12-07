#include "Components/TAComponentActor.h"
#include "Components/TAOutline.h"
#include "Components/TAComponentMeshBuilder.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Math/RandomStream.h"

namespace TAComponentActorPrivate
{
	// Same master material as the AI building, so components react to the same opacity/opaque switches.
	static const TCHAR* BaseMaterialPath = TEXT("/Game/Materials/M_TA_Facade.M_TA_Facade");
	static const TCHAR* FallbackMaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	static const TCHAR* TrunkMeshPath = TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
	static const TCHAR* CanopyMeshPath = TEXT("/Engine/BasicShapes/Cone.Cone");

	static const FLinearColor BorderColour = FLinearColor::FromSRGBColor(FColor(0xE6, 0xE6, 0xE3));
	static const FLinearColor KerbColour = FLinearColor::FromSRGBColor(FColor(0xB8, 0xB8, 0xB4));
	static const FLinearColor BankColour = FLinearColor::FromSRGBColor(FColor(0x5C, 0x6B, 0x4A));
	static const FLinearColor PathEdgeColour = FLinearColor::FromSRGBColor(FColor(0x8C, 0x85, 0x78));
	static const FLinearColor MarkingColour = FLinearColor::FromSRGBColor(FColor(0xF5, 0xF5, 0xF0));

	/** Edge colour (material slot 1) per type: plaza border, road kerb, waterway bank, path dots. */
	static FLinearColor GetEdgeColour(ETAComponentType Type)
	{
		switch (Type)
		{
		case ETAComponentType::Road:       return KerbColour;
		case ETAComponentType::Waterway:   return BankColour;
		case ETAComponentType::Pedestrian: return PathEdgeColour;
		default:                           return BorderColour;
		}
	}
	static const FLinearColor TrunkColour = FLinearColor::FromSRGBColor(FColor(0x6B, 0x4F, 0x34));
	static const FLinearColor CanopyColour = FLinearColor::FromSRGBColor(FColor(0x3E, 0x7D, 0x3A));

	// Low-poly tree in centimetres: the engine Cylinder/Cone are 100 units tall with the pivot at the centre.
	static constexpr float TrunkHeightCm = 250.f;
	static constexpr float TrunkRadiusScale = 0.25f;
	static constexpr float CanopyHeightCm = 450.f;
	static constexpr float CanopyRadiusScale = 2.4f;

	static UMaterialInterface* LoadBaseMaterial()
	{
		if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, BaseMaterialPath))
		{
			return Mat;
		}
		return LoadObject<UMaterialInterface>(nullptr, FallbackMaterialPath);
	}

	static void SetSurface(UMaterialInstanceDynamic* MID, const FLinearColor& Colour, float Opacity, float Roughness)
	{
		if (!MID)
		{
			return;
		}
		const float ClampedOpacity = FMath::Clamp(Opacity, 0.f, 1.f);
		MID->SetVectorParameterValue(TEXT("BaseColor"), Colour);
		MID->SetScalarParameterValue(TEXT("Opacity"), ClampedOpacity);
		MID->SetScalarParameterValue(TEXT("bOpaque"), ClampedOpacity >= 0.999f ? 1.f : 0.f);
		MID->SetScalarParameterValue(TEXT("Metallic"), 0.f);
		MID->SetScalarParameterValue(TEXT("Roughness"), Roughness);
		MID->SetScalarParameterValue(TEXT("NightEmissive"), 0.f);
	}
}

ATAComponentActor::ATAComponentActor()
{
	PrimaryActorTick.bCanEverTick = false;

	MeshComponent = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("ComponentMesh"));
	RootComponent = MeshComponent;
	MeshComponent->SetMobility(EComponentMobility::Movable);

	// Picking (card 39) traces TAComponent; Visibility keeps cursor-under-UI / F9 style traces working.
	MeshComponent->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	MeshComponent->SetCollisionResponseToAllChannels(ECR_Ignore);
	MeshComponent->SetCollisionResponseToChannel(TA_COMPONENT_TRACE_CHANNEL, ECR_Block);
	MeshComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	// A dynamic mesh has no collision unless complex collision is on (same finding as BT-38's floor picking).
	MeshComponent->bEnableComplexCollision = true;
	MeshComponent->CollisionType = ECollisionTraceFlag::CTF_UseComplexAsSimple;
	MeshComponent->bUseAsyncCooking = false;
}

void ATAComponentActor::EnsureMaterials()
{
	using namespace TAComponentActorPrivate;
	if (MainMID)
	{
		return;
	}
	UMaterialInterface* Base = LoadBaseMaterial();
	if (!Base)
	{
		return;
	}
	MainMID = UMaterialInstanceDynamic::Create(Base, this);
	BorderMID = UMaterialInstanceDynamic::Create(Base, this);
	MarkingMID = UMaterialInstanceDynamic::Create(Base, this);
	SetSurface(BorderMID, BorderColour, 1.f, 0.9f);
	SetSurface(MarkingMID, MarkingColour, 1.f, 0.7f);
	MeshComponent->ConfigureMaterialSet({ MainMID.Get(), BorderMID.Get(), MarkingMID.Get() });
}

void ATAComponentActor::ApplyComponent(const FTAPlacedComponent& Data, const TArray<FVector>& LocalPointsM, bool bForceRebuild)
{
	ApplyComponent(Data, LocalPointsM, nullptr, bForceRebuild);
}

void ATAComponentActor::ApplyComponent(const FTAPlacedComponent& Data, const TArray<FVector>& LocalPointsM, const FTATerrainField* Field, bool bForceRebuild)
{
	const uint32 FieldSignature = (Field && Field->IsValid()) ? Field->Signature() : 0u;
	const bool bShapeChanged = !bHasMesh
		|| bForceRebuild
		|| Data.Type != ComponentData.Type
		|| !FMath::IsNearlyEqual(Data.Height, ComponentData.Height)
		|| !FMath::IsNearlyEqual(Data.Width, ComponentData.Width)
		|| LocalPointsM != BuiltPointsM
		|| FieldSignature != BuiltFieldSignature;

	ComponentData = Data;
	EnsureMaterials();

	if (bShapeChanged)
	{
		RebuildMesh(LocalPointsM, Field);
		TArray<FVector2D> Outline;
		if (FTAComponentMeshBuilder::IsAreaType(Data.Type))
		{
			Outline.Reserve(LocalPointsM.Num());
			for (const FVector& P : LocalPointsM)
			{
				Outline.Add(FVector2D(P.X, P.Y));
			}
		}
		RebuildTrees(Outline, Field);
		BuiltPointsM = LocalPointsM;
		BuiltFieldSignature = FieldSignature;
		bHasMesh = true;
	}
	ApplyAppearance();
}

void ATAComponentActor::RebuildMesh(const TArray<FVector>& LocalPointsM, const FTATerrainField* Field)
{
	UE::Geometry::FDynamicMesh3 Mesh;
	if (FTAComponentMeshBuilder::IsLineType(ComponentData.Type))
	{
		// BT-129: lift the line a little above its points so it is not buried in the rendered tiles.
		TArray<FVector> Lifted = LocalPointsM;
		for (FVector& P : Lifted) { P.Z += FTAComponentMeshBuilder::LineLiftM; }
		Mesh = FTAComponentMeshBuilder::BuildLineMesh(ComponentData.Type, Lifted, FTAComponentMeshBuilder::VisibleWidthM(ComponentData.Width, 0.f));
	}
	else
	{
		TArray<FVector2D> Outline;
		Outline.Reserve(LocalPointsM.Num());
		for (const FVector& P : LocalPointsM)
		{
			Outline.Add(FVector2D(P.X, P.Y));
		}
		Mesh = FTAComponentMeshBuilder::BuildAreaMesh(ComponentData.Type, Outline, ComponentData.Height, Field);
	}
	MeshComponent->SetMesh(MoveTemp(Mesh));
	MeshComponent->UpdateCollision(false);
}

void ATAComponentActor::RebuildTrees(const TArray<FVector2D>& LocalPolyM, const FTATerrainField* Field)
{
	using namespace TAComponentActorPrivate;
	if (TreeTrunks)
	{
		TreeTrunks->ClearInstances();
	}
	if (TreeCanopies)
	{
		TreeCanopies->ClearInstances();
	}
	if (ComponentData.Type != ETAComponentType::GardenPark)
	{
		return;
	}

	TArray<FVector2D> Poly = LocalPolyM;
	FTAComponentMeshBuilder::Sanitize(Poly);
	if (!FTAComponentMeshBuilder::IsValidArea(Poly))
	{
		return;
	}
	const int32 Seed = FTAComponentMeshBuilder::SeedFromGuid(ComponentData.Id);
	const int32 Count = FTAComponentMeshBuilder::ComputeGardenTreeCount(FTAComponentMeshBuilder::SignedAreaM2(Poly));
	const TArray<FVector2D> Points = FTAComponentMeshBuilder::ScatterPointsInPolygon(Poly, Count, Seed);
	if (Points.Num() == 0)
	{
		return;
	}

	auto MakeHism = [this](const TCHAR* MeshPath, const FName Name, const FLinearColor& Colour, TObjectPtr<UMaterialInstanceDynamic>& OutMID)
	{
		UHierarchicalInstancedStaticMeshComponent* Hism = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, Name);
		Hism->SetupAttachment(RootComponent);
		Hism->SetMobility(EComponentMobility::Movable);
		Hism->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Hism->SetCastShadow(true);
		if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, MeshPath))
		{
			Hism->SetStaticMesh(Mesh);
		}
		if (UMaterialInterface* Base = LoadBaseMaterial())
		{
			OutMID = UMaterialInstanceDynamic::Create(Base, this);
			SetSurface(OutMID, Colour, 1.f, 0.9f);
			Hism->SetMaterial(0, OutMID);
		}
		Hism->RegisterComponent();
		return Hism;
	};
	if (!TreeTrunks)
	{
		TreeTrunks = MakeHism(TrunkMeshPath, TEXT("TreeTrunks"), TrunkColour, TrunkMID);
	}
	if (!TreeCanopies)
	{
		TreeCanopies = MakeHism(CanopyMeshPath, TEXT("TreeCanopies"), CanopyColour, CanopyMID);
	}

	FRandomStream Rng(Seed ^ 0x5eed);
	const bool bField = Field && Field->IsValid();
	const float BaseZ = FTAComponentMeshBuilder::GardenSlabM * 100.f;
	TArray<FTransform> Trunks;
	TArray<FTransform> Canopies;
	Trunks.Reserve(Points.Num());
	Canopies.Reserve(Points.Num());
	for (const FVector2D& P : Points)
	{
		const float S = Rng.FRandRange(0.8f, 1.2f);
		const FRotator Yaw(0.f, Rng.FRandRange(0.f, 360.f), 0.f);
		// On a draped garden the trees stand on the ground under them (plus the same lift the slab has).
		const double GroundCm = bField ? (Field->Sample(P.X, P.Y) + FTAComponentMeshBuilder::TerrainLiftM) * 100.0 : 0.0;
		const FVector XY(P.X * 100.0, P.Y * 100.0, GroundCm);
		const float TrunkH = TrunkHeightCm * S;
		const float CanopyH = CanopyHeightCm * S;
		Trunks.Add(FTransform(Yaw, XY + FVector(0, 0, BaseZ + TrunkH * 0.5f),
			FVector(TrunkRadiusScale * S, TrunkRadiusScale * S, TrunkH / 100.f)));
		Canopies.Add(FTransform(Yaw, XY + FVector(0, 0, BaseZ + TrunkH + CanopyH * 0.5f),
			FVector(CanopyRadiusScale * S, CanopyRadiusScale * S, CanopyH / 100.f)));
	}
	TreeTrunks->AddInstances(Trunks, /*bShouldReturnIndices=*/false);
	TreeCanopies->AddInstances(Canopies, /*bShouldReturnIndices=*/false);
}

void ATAComponentActor::ApplyAppearance()
{
	using namespace TAComponentActorPrivate;
	float Roughness = 0.95f;
	if (ComponentData.Type == ETAComponentType::Building)
	{
		Roughness = 0.6f;
	}
	else if (ComponentData.Type == ETAComponentType::Waterway)
	{
		Roughness = 0.08f; // glossy water until a panning water material is approved
	}
	SetSurface(MainMID, ComponentData.Colour, ComponentData.Opacity, Roughness);
	SetSurface(BorderMID, GetEdgeColour(ComponentData.Type), ComponentData.Opacity, 0.9f);
	SetSurface(MarkingMID, MarkingColour, ComponentData.Opacity, 0.7f);
	SetSurface(TrunkMID, TrunkColour, ComponentData.Opacity, 0.9f);
	SetSurface(CanopyMID, CanopyColour, ComponentData.Opacity, 0.9f);
	for (UMaterialInstanceDynamic* MID : { MainMID.Get(), BorderMID.Get(), MarkingMID.Get(), TrunkMID.Get(), CanopyMID.Get() })
	{
		if (MID)
		{
			MID->SetScalarParameterValue(TEXT("Selected"), bSelected ? 1.f : 0.f);
		}
	}
	if (MeshComponent)
	{
		// M_TA_Facade reads "Selected" from custom primitive data slot 0 (the floors use the same slot). The MID scalar above
		// only supplies its default, so write the slot too: the accent is then driven the same way everywhere.
		MeshComponent->SetCustomPrimitiveDataFloat(TASelectedDataIndex, bSelected ? 1.f : 0.f);
		FTAOutline::Apply(MeshComponent, bSelected ? ETAOutlineLevel::Selected : ETAOutlineLevel::None);
	}

	const bool bVisible = ComponentData.bVisible;
	SetActorHiddenInGame(!bVisible);
	SetActorEnableCollision(bVisible);
#if WITH_EDITOR
	SetIsTemporarilyHiddenInEditor(!bVisible);
#endif
}

void ATAComponentActor::SetSelected(bool bInSelected)
{
	if (bSelected == bInSelected)
	{
		return;
	}
	bSelected = bInSelected;
	if (bHasMesh)
	{
		ApplyAppearance();
	}
}

int32 ATAComponentActor::GetTriangleCount() const
{
	return MeshComponent && MeshComponent->GetMesh() ? MeshComponent->GetMesh()->TriangleCount() : 0;
}

int32 ATAComponentActor::GetTreeCount() const
{
	return TreeCanopies ? TreeCanopies->GetInstanceCount() : 0;
}
