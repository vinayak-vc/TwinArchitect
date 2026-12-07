#include "Models/TAModelActor.h"
#include "Components/TAOutline.h"
#include "Components/TAComponentActor.h" // TA_COMPONENT_TRACE_CHANNEL

#include "Components/DynamicMeshComponent.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace TAModelActorPrivate
{
	// Same master material as the other placed components, so the opacity / selection switches behave the same way.
	static const TCHAR* BaseMaterialPath = TEXT("/Game/Materials/M_TA_Facade.M_TA_Facade");
	static const TCHAR* FallbackMaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	static const FLinearColor PlaceholderColour = FLinearColor::FromSRGBColor(FColor(0xD6, 0x3B, 0x3B));

	static UMaterialInterface* LoadBaseMaterial()
	{
		if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, BaseMaterialPath))
		{
			return Mat;
		}
		return LoadObject<UMaterialInterface>(nullptr, FallbackMaterialPath);
	}

	static void SetSurface(UMaterialInstanceDynamic* MID, const FLinearColor& Colour, float Opacity, float Selected)
	{
		if (!MID)
		{
			return;
		}
		const float Clamped = FMath::Clamp(Opacity, 0.f, 1.f);
		MID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(Colour.R, Colour.G, Colour.B, 1.f));
		MID->SetScalarParameterValue(TEXT("Opacity"), Clamped);
		MID->SetScalarParameterValue(TEXT("bOpaque"), Clamped >= 0.999f ? 1.f : 0.f);
		MID->SetScalarParameterValue(TEXT("Metallic"), 0.f);
		MID->SetScalarParameterValue(TEXT("Roughness"), 0.7f);
		MID->SetScalarParameterValue(TEXT("NightEmissive"), 0.f);
		MID->SetScalarParameterValue(TEXT("Selected"), Selected);
	}
}

ATAModelActor::ATAModelActor()
{
	PrimaryActorTick.bCanEverTick = false;

	MeshComponent = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("ModelMesh"));
	RootComponent = MeshComponent;
	MeshComponent->SetMobility(EComponentMobility::Movable);

	// Picking (card 39) traces the TAComponent channel; Visibility keeps the ground / cursor traces working.
	MeshComponent->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	MeshComponent->SetCollisionResponseToAllChannels(ECR_Ignore);
	MeshComponent->SetCollisionResponseToChannel(TA_COMPONENT_TRACE_CHANNEL, ECR_Block);
	MeshComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	MeshComponent->bEnableComplexCollision = true;
	MeshComponent->CollisionType = ECollisionTraceFlag::CTF_UseComplexAsSimple;
	MeshComponent->bUseAsyncCooking = false;
}

void ATAModelActor::EnsureMaterials(const FTAGltfModel* Model)
{
	using namespace TAModelActorPrivate;
	UMaterialInterface* Base = LoadBaseMaterial();
	Materials.Reset();
	SlotColours.Reset();
	SlotBlend.Reset();
	const int32 Slots = Model ? FMath::Clamp(Model->Materials.Num(), 1, MaxMaterialSlots) : 1;
	TArray<UMaterialInterface*> Set;
	for (int32 i = 0; i < Slots; ++i)
	{
		const FTAGltfMaterial* Src = (Model && Model->Materials.IsValidIndex(i)) ? &Model->Materials[i] : nullptr;
		SlotColours.Add(Src ? Src->BaseColour : PlaceholderColour);
		SlotBlend.Add(Src ? Src->bBlend : false);
		UMaterialInstanceDynamic* MID = Base ? UMaterialInstanceDynamic::Create(Base, this) : nullptr;
		Materials.Add(MID);
		Set.Add(MID);
	}
	if (Base)
	{
		MeshComponent->ConfigureMaterialSet(Set);
	}
}

void ATAModelActor::RebuildMesh(const FTAGltfModel& Model)
{
	using namespace UE::Geometry;
	FDynamicMesh3 Mesh;
	Mesh.EnableAttributes();
	if (Mesh.Attributes()->NumNormalLayers() < 1)
	{
		Mesh.Attributes()->SetNumNormalLayers(1);
	}
	Mesh.Attributes()->EnableMaterialID();
	FDynamicMeshNormalOverlay* Normals = Mesh.Attributes()->PrimaryNormals();
	FDynamicMeshMaterialAttribute* MatAttr = Mesh.Attributes()->GetMaterialID();

	for (const FTAGltfPrimitive& Prim : Model.Primitives)
	{
		const int32 Material = FMath::Clamp(Prim.MaterialIndex, 0, MaxMaterialSlots - 1);
		TArray<int32> VertexIds;
		TArray<int32> ElementIds;
		VertexIds.SetNumUninitialized(Prim.Positions.Num());
		ElementIds.SetNumUninitialized(Prim.Positions.Num());
		for (int32 i = 0; i < Prim.Positions.Num(); ++i)
		{
			VertexIds[i] = Mesh.AppendVertex(FVector3d(Prim.Positions[i]));
			ElementIds[i] = Normals ? Normals->AppendElement(Prim.Normals[i]) : INDEX_NONE;
		}
		for (int32 t = 0; t + 2 < Prim.Indices.Num(); t += 3)
		{
			const int32 A = Prim.Indices[t], B = Prim.Indices[t + 1], C = Prim.Indices[t + 2];
			int32 Tid = Mesh.AppendTriangle(VertexIds[A], VertexIds[B], VertexIds[C]);
			if (Tid < 0)
			{
				// A non-manifold edge (three or more faces on one edge) is refused by the mesh. Real models have them,
				// so the triangle gets its own three vertices instead of being dropped.
				const int32 Va = Mesh.AppendVertex(FVector3d(Prim.Positions[A]));
				const int32 Vb = Mesh.AppendVertex(FVector3d(Prim.Positions[B]));
				const int32 Vc = Mesh.AppendVertex(FVector3d(Prim.Positions[C]));
				Tid = Mesh.AppendTriangle(Va, Vb, Vc);
				if (Tid < 0)
				{
					continue;
				}
			}
			if (Normals)
			{
				Normals->SetTriangle(Tid, FIndex3i(ElementIds[A], ElementIds[B], ElementIds[C]));
			}
			if (MatAttr)
			{
				MatAttr->SetValue(Tid, Material);
			}
		}
	}
	MeshComponent->bUseAsyncCooking = Mesh.TriangleCount() > MaxSyncCollisionTriangles;
	MeshComponent->SetMesh(MoveTemp(Mesh));
	MeshComponent->UpdateCollision(false);
}

void ATAModelActor::RebuildPlaceholder()
{
	// A 4 m box with its base on the ground, made through the same path as a real model.
	FTAGltfModel Box;
	FTAGltfMaterial Mat;
	Mat.BaseColour = TAModelActorPrivate::PlaceholderColour;
	Box.Materials.Add(Mat);
	FTAGltfPrimitive& P = Box.Primitives.AddDefaulted_GetRef();
	const float H = PlaceholderSizeM * 50.f; // half edge in cm
	const FVector3f Corners[8] = {
		{ -H, -H, 0 }, { H, -H, 0 }, { H, H, 0 }, { -H, H, 0 },
		{ -H, -H, 2 * H }, { H, -H, 2 * H }, { H, H, 2 * H }, { -H, H, 2 * H } };
	P.Positions.Append(Corners, 8);
	P.Normals.Init(FVector3f(0.f, 0.f, 1.f), 8);
	const uint32 Tris[] = { 0, 2, 1, 0, 3, 2,  4, 5, 6, 4, 6, 7,  0, 1, 5, 0, 5, 4,  1, 2, 6, 1, 6, 5,  2, 3, 7, 2, 7, 6,  3, 0, 4, 3, 4, 7 };
	P.Indices.Append(Tris, UE_ARRAY_COUNT(Tris));
	Box.TriangleCount = 12;
	Box.VertexCount = 8;
	Box.Bounds = FBox(FVector(-H, -H, 0), FVector(H, H, 2 * H));
	RebuildMesh(Box);
}

void ATAModelActor::ApplyPlacement(const FTAPlacedComponent& Data, TSharedPtr<const FTAGltfModel> Model)
{
	const bool bModelChanged = !bHasMesh || BuiltFrom != Model.Get() || bPlaceholder != !Model.IsValid()
		|| Data.ModelId != ComponentData.ModelId;
	ComponentData = Data;

	if (bModelChanged)
	{
		bPlaceholder = !Model.IsValid();
		EnsureMaterials(Model.Get());
		if (Model.IsValid())
		{
			RebuildMesh(*Model);
		}
		else
		{
			RebuildPlaceholder();
		}
		BuiltFrom = Model.Get();
		bHasMesh = true;
	}

	ApplyTransform();
	ApplyAppearance();
}

void ATAModelActor::UpdatePlacement(const FTAPlacedComponent& Data)
{
	ComponentData = Data;
	ApplyTransform();
	ApplyAppearance();
}

void ATAModelActor::ApplyTransform()
{
	// Real size (glTF is metres; the mesh is built in cm) times the user's scale. Yaw is clockwise seen from above.
	// A hand-edited project file can carry NaN / inf: fall back to 1 / 0 rather than a 10000x or invalid transform.
	const float Scale = FMath::Clamp(FMath::IsFinite(ComponentData.Scale) ? ComponentData.Scale : 1.f, 0.001f, 10000.f);
	const float Yaw = FMath::IsFinite(ComponentData.YawDeg) ? ComponentData.YawDeg : 0.f;
	SetActorRotation(FRotator(0.f, Yaw, 0.f));
	SetActorScale3D(FVector(Scale));
}

void ATAModelActor::ApplyAppearance()
{
	using namespace TAModelActorPrivate;
	const float Selected = bSelected ? 1.f : 0.f;
	for (int32 i = 0; i < Materials.Num(); ++i)
	{
		// BLEND materials keep their own alpha; everything is then multiplied by the placement's opacity.
		const float Alpha = (SlotBlend.IsValidIndex(i) && SlotBlend[i] && SlotColours.IsValidIndex(i))
			? FMath::Max(0.05f, SlotColours[i].A) : 1.f;
		SetSurface(Materials[i], SlotColours.IsValidIndex(i) ? SlotColours[i] : PlaceholderColour,
			Alpha * ComponentData.Opacity, Selected);
	}
	if (MeshComponent)
	{
		// Same switch as the other placed components: slot 0 of the custom primitive data is the material's "Selected".
		MeshComponent->SetCustomPrimitiveDataFloat(TASelectedDataIndex, Selected);
		FTAOutline::Apply(MeshComponent, bSelected ? ETAOutlineLevel::Selected : ETAOutlineLevel::None);
	}
	const bool bVisible = ComponentData.bVisible;
	SetActorHiddenInGame(!bVisible);
	SetActorEnableCollision(bVisible);
#if WITH_EDITOR
	SetIsTemporarilyHiddenInEditor(!bVisible);
#endif
}

void ATAModelActor::SetSelected(bool bInSelected)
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

int32 ATAModelActor::GetTriangleCount() const
{
	return MeshComponent && MeshComponent->GetMesh() ? MeshComponent->GetMesh()->TriangleCount() : 0;
}
