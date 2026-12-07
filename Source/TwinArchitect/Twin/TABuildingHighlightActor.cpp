#include "Twin/TABuildingHighlightActor.h"
#include "Building/TAFloorPlanOverlay.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/TAComponentMeshBuilder.h"
#include "DynamicMesh/DynamicMesh3.h"

namespace TAHighlightPrivate
{
	// Colours above 1.0 glow under the bloom. Hover: cool cyan. Selected: warm amber.
	static const FLinearColor HoverColour(0.30f, 1.40f, 2.40f, 1.f);
	static const FLinearColor SelectedColour(3.2f, 1.9f, 0.25f, 1.f);
	static constexpr float HoverAlpha = 0.34f;
	static constexpr float SelectedAlpha = 0.52f;
	static constexpr float ShellGrowM = 0.7f;   // the shell stands a little above and outside the real building so it is never hidden inside it
	static constexpr float MaxHeightM = 400.f;
}

ATABuildingHighlightActor::ATABuildingHighlightActor()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	for (int32 i = 0; i < 2; ++i)
	{
		UDynamicMeshComponent* C = CreateDefaultSubobject<UDynamicMeshComponent>(i == 0 ? TEXT("HoverShell") : TEXT("SelectedShell"));
		C->SetupAttachment(RootComponent);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetVisibility(false);
		Slots[i].Comp = C;
	}
}

float ATABuildingHighlightActor::ElasticOut(float T)
{
	if (T <= 0.f) { return 0.f; }
	if (T >= 1.f) { return 1.f; }
	constexpr float C4 = (2.f * PI) / 3.f;
	return FMath::Pow(2.f, -10.f * T) * FMath::Sin((T * 10.f - 0.75f) * C4) + 1.f;
}

float ATABuildingHighlightActor::EaseIn(float T)
{
	T = FMath::Clamp(T, 0.f, 1.f);
	return T * T;
}

void ATABuildingHighlightActor::Show(ESlot SlotKind, const FString& BuildingId, const TArray<FVector>& WorldRingCm, float HeightM)
{
	using namespace TAHighlightPrivate;
	FSlotState& S = Slots[static_cast<int32>(SlotKind)];
	if (S.bWanted && S.Id == BuildingId) { return; }
	if (WorldRingCm.Num() < 3 || !S.Comp) { Hide(SlotKind); return; }

	// The shell is built around the base centre of the footprint: the component sits there, so scaling it pops the building from its foot.
	FVector Centre = FVector::ZeroVector;
	double MinZ = TNumericLimits<double>::Max();
	for (const FVector& P : WorldRingCm) { Centre += P; MinZ = FMath::Min(MinZ, P.Z); }
	Centre /= WorldRingCm.Num();
	Centre.Z = MinZ;
	TArray<FVector2D> PolyM;
	PolyM.Reserve(WorldRingCm.Num());
	double MaxRadius = 1.0;
	for (const FVector& P : WorldRingCm) { MaxRadius = FMath::Max(MaxRadius, FVector2D(P.X - Centre.X, P.Y - Centre.Y).Size() / 100.0); }
	const double Grow = 1.0 + ShellGrowM / MaxRadius;
	for (const FVector& P : WorldRingCm) { PolyM.Add(FVector2D((P.X - Centre.X) / 100.0 * Grow, (P.Y - Centre.Y) / 100.0 * Grow)); }
	// ear clipping wants counter-clockwise
	double Area2 = 0.0;
	for (int32 i = 0; i < PolyM.Num(); ++i) { const FVector2D& A = PolyM[i]; const FVector2D& B = PolyM[(i + 1) % PolyM.Num()]; Area2 += A.X * B.Y - B.X * A.Y; }
	if (Area2 < 0.0) { Algo::Reverse(PolyM); }

	UE::Geometry::FDynamicMesh3 Mesh;
	const float Height = FMath::Clamp(HeightM, 3.f, MaxHeightM) + ShellGrowM;
	if (!FTAComponentMeshBuilder::AppendExtrudedPolygon(Mesh, PolyM, -0.2f, Height, 0)) { Hide(SlotKind); return; }

	S.Comp->SetWorldLocation(Centre);
	S.Comp->SetMesh(MoveTemp(Mesh));
	if (UMaterialInterface* Mat = ATAFloorPlanOverlay::GetRoomTileMaterial()) { S.Comp->SetMaterial(0, Mat); }
	S.Comp->SetCustomPrimitiveDataFloat(ATAFloorPlanOverlay::HoveredDataIndex, 0.f);
	S.Id = BuildingId;
	S.bWanted = true;
	S.Age = 0.f;
	S.Leave = 0.f;
	S.Pop = 0.f;
	S.Fade = 0.f;
	S.Comp->SetVisibility(true);
	ApplySlot(static_cast<int32>(SlotKind));
}

void ATABuildingHighlightActor::Hide(ESlot SlotKind)
{
	FSlotState& S = Slots[static_cast<int32>(SlotKind)];
	if (!S.bWanted && S.Fade <= 0.f) { return; }
	S.bWanted = false;
	S.Leave = 0.f;
	S.Id.Reset();
}

void ATABuildingHighlightActor::ApplySlot(int32 Index)
{
	using namespace TAHighlightPrivate;
	FSlotState& S = Slots[Index];
	if (!S.Comp) { return; }
	const FLinearColor Base = Index == 0 ? HoverColour : SelectedColour;
	const float AlphaMax = Index == 0 ? HoverAlpha : SelectedAlpha;
	// Pop: the height springs (the elastic curve overshoots), the width answers with a smaller counter-swing: a little squash and stretch.
	const float Height = FMath::Max(0.02f, S.Pop);
	const float Width = FMath::Clamp(1.f - (S.Pop - 1.f) * 0.35f, 0.9f, 1.04f) * FMath::Lerp(0.88f, 1.f, FMath::Min(S.Pop, 1.f));
	S.Comp->SetWorldScale3D(FVector(Width, Width, Height));
	const float Pulse = Index == 1 ? 0.92f + 0.08f * FMath::Sin(Clock * 3.1f) : 1.f; // the selection breathes a little
	const float K = S.Fade * Pulse;
	S.Comp->SetCustomPrimitiveDataVector4(ATAFloorPlanOverlay::ColorDataIndex, FVector4(Base.R * K, Base.G * K, Base.B * K, AlphaMax * S.Fade));
}

void ATABuildingHighlightActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	for (int32 i = 0; i < 2; ++i)
	{
		FSlotState& S = Slots[i];
		if (!S.Comp || (!S.bWanted && S.Fade <= 0.f)) { continue; }
		if (S.bWanted)
		{
			S.Age += DeltaSeconds;
			S.Pop = ElasticOut(S.Age / PopSeconds);
			S.Fade = FMath::Min(1.f, S.Age / 0.08f); // in over 80 ms; the elastic does the rest
		}
		else
		{
			S.Leave += DeltaSeconds;
			S.Fade = 1.f - EaseIn(S.Leave / LeaveSeconds);
			S.Pop = FMath::Max(S.Pop, 1.f);
			if (S.Fade <= 0.f) { S.Fade = 0.f; S.Comp->SetVisibility(false); continue; }
		}
		ApplySlot(i);
	}
}
