#include "Building/TAFloorPlanOverlay.h"
#include "Building/TABuildingActor.h"
#include "Building/TAFloorComponent.h"
#include "Building/TAFloorPlanGenerator.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Core/TALog.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GeometryScript/MeshPrimitiveFunctions.h"
#include "Materials/MaterialInterface.h"

namespace TAFloorPlanOverlayUtil
{
	static constexpr float GapCm = 15.f;        // 0.15 m between rooms
	static constexpr float SlabCm = 30.f;       // 0.3 m room slab
	static constexpr float CoreCm = 200.f;      // 2.0 m lift / stair block
	static constexpr float LabelLiftCm = 25.f;
	static constexpr float MinScale = 0.01f;

	static bool IsCore(const FTARoom& Room)
	{
		return Room.Type == ETARoomType::Lift || Room.Type == ETARoomType::Stair;
	}
}

ATAFloorPlanOverlay::ATAFloorPlanOverlay()
{
	// BT-36: ticks for the rise animation, camera-facing labels and floor following.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

FVector ATAFloorPlanOverlay::ComputeOverlayLocation(const FVector& BuildingLoc, const FVector& CameraRight, float FootprintWidthM, float FloorZ)
{
	FVector RightDir = CameraRight.GetSafeNormal2D();
	if (RightDir.IsNearlyZero())
	{
		RightDir = FVector::RightVector;
	}
	const float OffsetCm = (FootprintWidthM + 8.0f) * 100.0f;
	FVector OutLoc = BuildingLoc + RightDir * OffsetCm;
	OutLoc.Z = FloorZ;
	return OutLoc;
}

FString ATAFloorPlanOverlay::FormatRoomTooltip(const FTARoom& Room)
{
	return FString::Printf(TEXT("%s · %d m²"), *Room.Label.ToUpper(), FMath::RoundToInt(Room.AreaM2));
}

UMaterialInterface* ATAFloorPlanOverlay::GetRoomTileMaterial()
{
	// BT-35: one shared material (Tools/CreateRoomTileMaterial.py); colour comes from custom primitive data.
	static TWeakObjectPtr<UMaterialInterface> Cached;
	if (!Cached.IsValid())
	{
		Cached = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_TA_RoomTile.M_TA_RoomTile"));
		if (!Cached.IsValid())
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("FloorPlanOverlay: /Game/Materials/M_TA_RoomTile missing - run Tools/CreateRoomTileMaterial.py"));
		}
	}
	return Cached.Get();
}

void ATAFloorPlanOverlay::ClearRooms()
{
	for (UDynamicMeshComponent* Comp : SlabComponents)
	{
		if (Comp) { Comp->DestroyComponent(); }
	}
	SlabComponents.Empty();
	for (UTextRenderComponent* Txt : LabelComponents)
	{
		if (Txt) { Txt->DestroyComponent(); }
	}
	LabelComponents.Empty();
	SlabHeightsCm.Empty();
	HoveredRoom = INDEX_NONE;
	AnimElapsed = 0.f;
}

void ATAFloorPlanOverlay::BuildFromPlan(const FTAFloorPlan& Plan)
{
	using namespace TAFloorPlanOverlayUtil;
	ClearRooms();
	CurrentPlan = Plan;
	UMaterialInterface* TileMat = GetRoomTileMaterial();

	for (int32 i = 0; i < Plan.Rooms.Num(); ++i)
	{
		const FTARoom& Room = Plan.Rooms[i];
		const FBox2D Box(Room.Polygon);
		const FVector2D SizeM = Box.GetSize();
		const FVector2D CenterM = Box.GetCenter();
		const float DimX = FMath::Max(20.f, static_cast<float>(SizeM.X) * 100.f - GapCm);
		const float DimY = FMath::Max(20.f, static_cast<float>(SizeM.Y) * 100.f - GapCm);
		const float HeightCm = IsCore(Room) ? CoreCm : SlabCm;

		UDynamicMeshComponent* Slab = NewObject<UDynamicMeshComponent>(this);
		Slab->SetupAttachment(RootComponent);
		Slab->SetRelativeLocation(FVector(CenterM.X * 100.f, CenterM.Y * 100.f, 0.f));
		Slab->SetCollisionEnabled(ECollisionEnabled::NoCollision); // hover / click use HitTestRoom
		Slab->SetCastShadow(false);
		if (TileMat)
		{
			Slab->SetMaterial(0, TileMat);
		}
		const FLinearColor RoomColor = UTAFloorPlanGenerator::GetRoomColor(Room.Type);
		Slab->SetCustomPrimitiveDataVector4(ColorDataIndex, FVector4(RoomColor.R, RoomColor.G, RoomColor.B, RoomColor.A));
		Slab->SetCustomPrimitiveDataFloat(HoveredDataIndex, 0.f);
		Slab->RegisterComponent();

		if (UDynamicMesh* DynMesh = Slab->GetDynamicMesh())
		{
			FGeometryScriptPrimitiveOptions Opts;
			UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendBox(
				DynMesh, Opts, FTransform::Identity, DimX, DimY, HeightCm,
				0, 0, 0, EGeometryScriptPrimitiveOriginMode::Base);
		}
		Slab->SetRelativeScale3D(FVector(1.f, 1.f, MinScale)); // rises in StepRise
		SlabComponents.Add(Slab);
		SlabHeightsCm.Add(HeightCm);

		UTextRenderComponent* Label = NewObject<UTextRenderComponent>(this);
		Label->SetupAttachment(RootComponent);
		Label->SetRelativeLocation(FVector(CenterM.X * 100.f, CenterM.Y * 100.f, HeightCm + LabelLiftCm));
		Label->SetText(FText::FromString(Room.Label));
		Label->SetHorizontalAlignment(EHTA_Center);
		Label->SetVerticalAlignment(EVRTA_TextBottom);
		Label->SetWorldSize(IsCore(Room) ? 90.f : 120.f);
		Label->SetTextRenderColor(FColor(30, 41, 59));
		Label->RegisterComponent();
		LabelComponents.Add(Label);
	}
}

void ATAFloorPlanOverlay::SetFollowTarget(ATABuildingActor* Building, UTAFloorComponent* Floor, const FVector& CameraRight, float FootprintWidthM)
{
	if (ATABuildingActor* Old = FollowBuilding.Get())
	{
		Old->OnExplodeUpdated.Remove(ExplodeHandle);
	}
	ExplodeHandle.Reset();
	FollowBuilding = Building;
	FollowFloor = Floor;
	if (!Building)
	{
		return;
	}
	FollowXY = ComputeOverlayLocation(Building->GetActorLocation(), CameraRight, FootprintWidthM, 0.f);
	ExplodeHandle = Building->OnExplodeUpdated.AddUObject(this, &ATAFloorPlanOverlay::HandleExplodeUpdated);
	UpdateFollow();
}

void ATAFloorPlanOverlay::HandleExplodeUpdated(float /*Alpha*/)
{
	UpdateFollow();
}

void ATAFloorPlanOverlay::UpdateFollow()
{
	const ATABuildingActor* Building = FollowBuilding.Get();
	if (!Building)
	{
		return;
	}
	float FloorZ = Building->GetActorLocation().Z;
	if (UTAFloorComponent* Floor = FollowFloor.Get())
	{
		// Floor meshes are generated at their real height; the bounds bottom is the slab's world Z (explode included).
		Floor->UpdateBounds();
		FloorZ = static_cast<float>(Floor->Bounds.GetBox().Min.Z);
	}
	SetActorLocation(FVector(FollowXY.X, FollowXY.Y, FloorZ));
}

float ATAFloorPlanOverlay::StepRise(float DeltaTime)
{
	using namespace TAFloorPlanOverlayUtil;
	AnimElapsed += FMath::Max(0.f, DeltaTime);
	float Progress = 1.f;
	for (int32 i = 0; i < SlabComponents.Num(); ++i)
	{
		const float Alpha = FMath::Clamp((AnimElapsed - i * RiseStaggerSeconds) / RiseSeconds, MinScale, 1.f);
		if (UDynamicMeshComponent* Slab = SlabComponents[i])
		{
			Slab->SetRelativeScale3D(FVector(1.f, 1.f, Alpha));
		}
		Progress = FMath::Min(Progress, Alpha);
	}
	return Progress;
}

void ATAFloorPlanOverlay::FaceLabelsTo(const FVector& ViewLocation)
{
	for (UTextRenderComponent* Label : LabelComponents)
	{
		if (!Label)
		{
			continue;
		}
		// Yaw only, so labels stay upright; text renders facing +X.
		FVector Dir = ViewLocation - Label->GetComponentLocation();
		Dir.Z = 0.f;
		if (!Dir.IsNearlyZero())
		{
			Label->SetWorldRotation(FRotator(0.f, Dir.Rotation().Yaw, 0.f));
		}
	}
}

int32 ATAFloorPlanOverlay::HitTestRoom(const FVector& RayOrigin, const FVector& RayDir) const
{
	const FVector Dir = RayDir.GetSafeNormal();
	if (Dir.IsNearlyZero())
	{
		return INDEX_NONE;
	}
	const FVector End = RayOrigin + Dir * 1.0e7;
	int32 Best = INDEX_NONE;
	double BestDistSq = TNumericLimits<double>::Max();
	for (int32 i = 0; i < SlabComponents.Num(); ++i)
	{
		const UDynamicMeshComponent* Slab = SlabComponents[i];
		if (!Slab)
		{
			continue;
		}
		// Test against the full-height box, so a room is hoverable while it rises.
		FBox Box = Slab->Bounds.GetBox();
		if (SlabHeightsCm.IsValidIndex(i))
		{
			Box.Max.Z = FMath::Max(Box.Max.Z, Box.Min.Z + SlabHeightsCm[i]);
		}
		FVector HitLoc, HitNormal;
		float HitTime = 0.f;
		if (FMath::LineExtentBoxIntersection(Box, RayOrigin, End, FVector::ZeroVector, HitLoc, HitNormal, HitTime))
		{
			const double D = FVector::DistSquared(RayOrigin, HitLoc);
			if (D < BestDistSq)
			{
				BestDistSq = D;
				Best = i;
			}
		}
	}
	return Best;
}

void ATAFloorPlanOverlay::SetHoveredRoom(int32 Index)
{
	if (!SlabComponents.IsValidIndex(Index))
	{
		Index = INDEX_NONE;
	}
	if (HoveredRoom == Index)
	{
		return;
	}
	if (SlabComponents.IsValidIndex(HoveredRoom))
	{
		if (UDynamicMeshComponent* Old = SlabComponents[HoveredRoom]) { Old->SetCustomPrimitiveDataFloat(HoveredDataIndex, 0.f); }
		if (UTextRenderComponent* OldLabel = LabelComponents[HoveredRoom])
		{
			OldLabel->SetText(FText::FromString(CurrentPlan.Rooms.IsValidIndex(HoveredRoom) ? CurrentPlan.Rooms[HoveredRoom].Label : FString()));
		}
	}
	HoveredRoom = Index;
	if (SlabComponents.IsValidIndex(HoveredRoom) && CurrentPlan.Rooms.IsValidIndex(HoveredRoom))
	{
		if (UDynamicMeshComponent* Slab = SlabComponents[HoveredRoom]) { Slab->SetCustomPrimitiveDataFloat(HoveredDataIndex, 1.f); }
		if (UTextRenderComponent* Label = LabelComponents[HoveredRoom])
		{
			Label->SetText(FText::FromString(FormatRoomTooltip(CurrentPlan.Rooms[HoveredRoom]) + TEXT("\nClick: open 2D plan")));
		}
	}
}

void ATAFloorPlanOverlay::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	StepRise(DeltaTime);
	UpdateFollow();
	if (APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
	{
		FVector CamLoc;
		FRotator CamRot;
		PC->GetPlayerViewPoint(CamLoc, CamRot);
		FaceLabelsTo(CamLoc);
	}
}

void ATAFloorPlanOverlay::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ATABuildingActor* Building = FollowBuilding.Get())
	{
		Building->OnExplodeUpdated.Remove(ExplodeHandle);
	}
	ExplodeHandle.Reset();
	Super::EndPlay(EndPlayReason);
}
