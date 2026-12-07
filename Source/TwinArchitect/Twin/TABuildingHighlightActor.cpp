#include "Twin/TABuildingHighlightActor.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/TAComponentMeshBuilder.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace TAHighlightPrivate
{
	// Tints (the materials add their own glow on top: rim light, bands, the beam's 2.6x).
	static const FLinearColor HoverTint(0.15f, 0.85f, 1.0f, 1.f);
	static const FLinearColor SelectedTint(1.0f, 0.52f, 0.06f, 1.f);
	static constexpr float ShellGrowM = 1.6f;      // the shell stands a little above and outside the real building so it is never hidden inside it
	static constexpr float MaxHeightM = 400.f;
	static constexpr int32 HoverSparks = 70;
	static constexpr int32 SelectedSparks = 150;
	static constexpr int32 MaterialMode = 5;       // custom primitive data: 0 shell, 1 beam
	static constexpr int32 MaterialHeight = 6;     // custom primitive data: beam height (m) / spark rise height (cm)

	static UMaterialInterface* Load(const TCHAR* Path) { return LoadObject<UMaterialInterface>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet); }
}

ATABuildingHighlightActor::ATABuildingHighlightActor()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	for (int32 i = 0; i < 2; ++i)
	{
		const FString Tag = i == 0 ? TEXT("Hover") : TEXT("Selected");
		auto MakeDyn = [&](const TCHAR* Suffix)
		{
			UDynamicMeshComponent* C = CreateDefaultSubobject<UDynamicMeshComponent>(*(Tag + Suffix));
			C->SetupAttachment(RootComponent);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCastShadow(false);
			C->SetVisibility(false);
			return C;
		};
		Slots[i].Shell = MakeDyn(TEXT("Shell"));
		Slots[i].Xray = MakeDyn(TEXT("Xray"));
		Slots[i].Beam = MakeDyn(TEXT("Beam"));
		UInstancedStaticMeshComponent* Sp = CreateDefaultSubobject<UInstancedStaticMeshComponent>(*(Tag + TEXT("Sparks")));
		Sp->SetupAttachment(RootComponent);
		Sp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Sp->SetCastShadow(false);
		Sp->SetVisibility(false);
		Sp->bDisableCollision = true;
		if (SphereMesh.Succeeded()) { Sp->SetStaticMesh(SphereMesh.Object); }
		Slots[i].Sparks = Sp;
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

int32 ATABuildingHighlightActor::GetSparkCount(ESlot SlotKind) const
{
	const FSlotState& S = Slots[static_cast<int32>(SlotKind)];
	return S.Sparks ? S.Sparks->GetInstanceCount() : 0;
}

void ATABuildingHighlightActor::SetVisible(FSlotState& S, bool bVisible)
{
	if (S.Shell) { S.Shell->SetVisibility(bVisible); }
	if (S.Xray) { S.Xray->SetVisibility(bVisible); }
	if (S.Beam) { S.Beam->SetVisibility(bVisible); }
	if (S.Sparks) { S.Sparks->SetVisibility(bVisible); }
}

void ATABuildingHighlightActor::Show(ESlot SlotKind, const FString& BuildingId, const TArray<FVector>& WorldRingCm, float HeightM)
{
	using namespace TAHighlightPrivate;
	const int32 Index = static_cast<int32>(SlotKind);
	FSlotState& S = Slots[Index];
	if (S.bWanted && S.Id == BuildingId) { return; }
	if (WorldRingCm.Num() < 3 || !S.Shell) { Hide(SlotKind); return; }

	// Everything is built around the base centre of the footprint: the components sit there, so scaling pops the building from its foot.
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
	double Area2 = 0.0;
	for (int32 i = 0; i < PolyM.Num(); ++i) { const FVector2D& A = PolyM[i]; const FVector2D& B = PolyM[(i + 1) % PolyM.Num()]; Area2 += A.X * B.Y - B.X * A.Y; }
	if (Area2 < 0.0) { Algo::Reverse(PolyM); } // ear clipping wants counter-clockwise

	const float Height = FMath::Clamp(HeightM, 3.f, MaxHeightM) + ShellGrowM;
	UE::Geometry::FDynamicMesh3 Mesh;
	if (!FTAComponentMeshBuilder::AppendExtrudedPolygon(Mesh, PolyM, -0.2f, Height, 0)) { Hide(SlotKind); return; }
	UE::Geometry::FDynamicMesh3 MeshCopy = Mesh;

	for (UDynamicMeshComponent* C : { S.Shell, S.Xray, S.Beam }) { C->SetWorldLocation(Centre); }
	S.Shell->SetMesh(MoveTemp(Mesh));
	S.Xray->SetMesh(MoveTemp(MeshCopy));
	if (UMaterialInterface* M = Load(TEXT("/Game/Materials/M_TA_Highlight.M_TA_Highlight"))) { S.Shell->SetMaterial(0, M); }
	if (UMaterialInterface* M = Load(TEXT("/Game/Materials/M_TA_HighlightXray.M_TA_HighlightXray"))) { S.Xray->SetMaterial(0, M); }

	// The light beam over the selected building: a thin eight-sided column from the roof line up.
	{
		TArray<FVector2D> Octagon;
		const double R = SlotKind == ESlot::Selected ? 7.0 : 3.5;
		for (int32 k = 0; k < 8; ++k) { const double A = 2.0 * PI * k / 8.0; Octagon.Add(FVector2D(FMath::Cos(A) * R, FMath::Sin(A) * R)); }
		UE::Geometry::FDynamicMesh3 BeamMesh;
		if (FTAComponentMeshBuilder::AppendExtrudedPolygon(BeamMesh, Octagon, 0.f, BeamHeightM, 0)) { S.Beam->SetMesh(MoveTemp(BeamMesh)); }
		if (UMaterialInterface* M = Load(TEXT("/Game/Materials/M_TA_HighlightXray.M_TA_HighlightXray"))) { S.Beam->SetMaterial(0, M); }
	}

	// Sparks: points along the footprint edge that rise past the roof and sway. Their motion is in the material; the instances are static.
	S.Sparks->ClearInstances();
	FRandomStream Rand(GetTypeHash(BuildingId) ^ 0x5A17u);
	const int32 SparkCount = SlotKind == ESlot::Selected ? SelectedSparks : HoverSparks;
	for (int32 k = 0; k < SparkCount; ++k)
	{
		const int32 E = Rand.RandRange(0, PolyM.Num() - 1);
		const FVector2D A = PolyM[E], B = PolyM[(E + 1) % PolyM.Num()];
		const FVector2D P = FMath::Lerp(A, B, Rand.FRand());
		const float Size = Rand.FRandRange(1.2f, 3.2f); // metres across (the sphere is 1 m)
		S.Sparks->AddInstance(FTransform(FRotator::ZeroRotator, FVector(P.X * 100.0, P.Y * 100.0, Rand.FRandRange(0.f, 300.f)), FVector(Size)), /*bWorldSpace=*/false);
	}
	S.Sparks->SetWorldLocation(Centre);
	if (UMaterialInterface* M = Load(TEXT("/Game/Materials/M_TA_Sparks.M_TA_Sparks"))) { S.Sparks->SetMaterial(0, M); }
	S.Sparks->SetCustomPrimitiveDataFloat(MaterialHeight, (Height + 40.f) * 100.f);

	S.Id = BuildingId;
	S.bWanted = true;
	S.Age = 0.f;
	S.Leave = 0.f;
	S.Pop = 0.f;
	S.Fade = 0.f;
	SetVisible(S, true);
	S.Beam->SetVisibility(SlotKind == ESlot::Selected);
	ApplySlot(Index);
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
	if (!S.Shell) { return; }
	const FLinearColor Tint = Index == 0 ? HoverTint : SelectedTint;
	// Pop: the height springs (the elastic curve overshoots), the width answers with a smaller counter-swing: a little squash and stretch.
	const float Height = FMath::Max(0.02f, S.Pop);
	const float Width = FMath::Clamp(1.f - (S.Pop - 1.f) * 0.35f, 0.9f, 1.04f) * FMath::Lerp(0.88f, 1.f, FMath::Min(S.Pop, 1.f));
	const FVector Scale(Width, Width, Height);
	S.Shell->SetWorldScale3D(Scale);
	S.Xray->SetWorldScale3D(Scale);
	const float Breath = Index == 1 ? 0.9f + 0.1f * FMath::Sin(Clock * 3.1f) : 1.f; // the selection breathes a little
	const float F = S.Fade * Breath;
	auto SetTint = [&](UPrimitiveComponent* C, float Alpha, float Mode, float K)
	{
		C->SetCustomPrimitiveDataVector4(0, FVector4(Tint.R * K, Tint.G * K, Tint.B * K, Alpha));
		C->SetCustomPrimitiveDataFloat(MaterialMode, Mode);
	};
	SetTint(S.Shell, (Index == 1 ? 0.78f : 0.58f) * F, 0.f, 1.f);
	SetTint(S.Xray, (Index == 1 ? 0.30f : 0.20f) * F, 0.f, 1.f);        // through the building: a tinted ghost of the cube
	SetTint(S.Beam, 0.9f * F, 1.f, 1.f);
	S.Beam->SetCustomPrimitiveDataFloat(MaterialHeight, BeamHeightM);
	SetTint(S.Sparks, 1.f, 0.f, S.Fade);
}

void ATABuildingHighlightActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	for (int32 i = 0; i < 2; ++i)
	{
		FSlotState& S = Slots[i];
		if (!S.Shell || (!S.bWanted && S.Fade <= 0.f)) { continue; }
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
			if (S.Fade <= 0.f) { S.Fade = 0.f; SetVisible(S, false); continue; }
		}
		ApplySlot(i);
	}
}

// ta.shell: puts a test building (40 x 30 x 70 m) in front of the camera in either slot, to look at the effect without any map data.
static FAutoConsoleCommandWithWorldAndArgs GTAShellCmd(
	TEXT("ta.shell"),
	TEXT("ta.shell [hover|selected|off]: shows a test highlight 250 m in front of the camera."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (!PC) { return; }
		static TWeakObjectPtr<ATABuildingHighlightActor> Test;
		if (!Test.IsValid()) { Test = World->SpawnActor<ATABuildingHighlightActor>(FVector::ZeroVector, FRotator::ZeroRotator); }
		ATABuildingHighlightActor* A = Test.Get();
		if (!A) { return; }
		const FString Mode = Args.Num() > 0 ? Args[0].ToLower() : TEXT("selected");
		using ESlot = ATABuildingHighlightActor::ESlot;
		if (Mode == TEXT("off")) { A->Hide(ESlot::Hover); A->Hide(ESlot::Selected); return; }
		FVector Loc; FRotator Rot;
		PC->GetPlayerViewPoint(Loc, Rot);
		const FVector Fwd = Rot.Vector().GetSafeNormal2D();
		const FVector Base = Loc + Rot.Vector() * 70000.0 - FVector(0, 0, 3500.0); // on the line of sight, so it is in the middle of the picture
		const FVector Right(-Fwd.Y, Fwd.X, 0.0);
		const TArray<FVector> Ring = { Base - Right * 2000 - Fwd * 1500, Base + Right * 2000 - Fwd * 1500, Base + Right * 2000 + Fwd * 1500, Base - Right * 2000 + Fwd * 1500 };
		A->Show(Mode == TEXT("hover") ? ESlot::Hover : ESlot::Selected, TEXT("test"), Ring, 70.f);
	}));
