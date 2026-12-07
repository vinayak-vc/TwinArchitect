#include "Environment/TAPrecipitationActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/DynamicMeshComponent.h"
#include "Core/TALog.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

using namespace UE::Geometry;

namespace TAPrecip
{
	static const TCHAR* MaterialPath = TEXT("/Game/Environment/M_TA_Precip.M_TA_Precip");

	// Rain: fast thin streaks, slight wind slant. Snow: slow round flakes with a sideways drift.
	static constexpr float RainFallSpeed = 900.f;  // cm/s
	static constexpr float SnowFallSpeed = 110.f;
	static constexpr float RainLength = 70.f;      // cm
	static constexpr float RainWidth = 1.2f;
	static constexpr float SnowSize = 5.f;
	static constexpr float SnowWobble = 25.f;
	static constexpr float RainMaxAlpha = 0.35f;
	static constexpr float SnowMaxAlpha = 0.9f;
	static const FVector RainFallDir = FVector(0.12f, 0.05f, -1.f).GetSafeNormal();
	static const FLinearColor RainColor(0.70f, 0.76f, 0.85f);
	static const FLinearColor SnowColor(0.95f, 0.97f, 1.0f);
}

ATAPrecipitationActor::ATAPrecipitationActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork; // after the camera has moved this frame
	SetCanBeDamaged(false);

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	RootComponent = Root;

	auto MakeLayer = [this, Root](const TCHAR* Name)
	{
		UDynamicMeshComponent* C = CreateDefaultSubobject<UDynamicMeshComponent>(Name);
		C->SetupAttachment(Root);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetVisibility(false);
		C->SetBoundsScale(1.5f); // WPO adds the streak length beyond the particle centres
		C->bEnableRaytracing = false;
		return C;
	};
	RainMesh = MakeLayer(TEXT("Rain"));
	SnowMesh = MakeLayer(TEXT("Snow"));
}

void ATAPrecipitationActor::BeginPlay()
{
	Super::BeginPlay();
	if (!bMeshesBuilt)
	{
		BuildLayer(RainMesh, RainParticleCount, RainBoxCm, 1337);
		BuildLayer(SnowMesh, SnowParticleCount, SnowBoxCm, 4242);
		bMeshesBuilt = true;
	}
}

void ATAPrecipitationActor::BuildLayer(UDynamicMeshComponent* Comp, int32 Count, float BoxCm, int32 Seed)
{
	if (!Comp)
	{
		return;
	}

	FDynamicMesh3 Mesh;
	Mesh.EnableAttributes();
	Mesh.Attributes()->SetNumUVLayers(2);
	FDynamicMeshUVOverlay* Corner = Mesh.Attributes()->GetUVLayer(0);
	FDynamicMeshUVOverlay* SeedUV = Mesh.Attributes()->GetUVLayer(1);
	FDynamicMeshNormalOverlay* Normals = Mesh.Attributes()->PrimaryNormals();

	static const FVector2f Corners[4] = { {-0.5f, 0.f}, {0.5f, 0.f}, {0.5f, 1.f}, {-0.5f, 1.f} };
	FRandomStream Rand(Seed);
	const double Half = BoxCm * 0.5;

	for (int32 i = 0; i < Count; ++i)
	{
		const FVector3d Centre(Rand.FRandRange(-Half, Half), Rand.FRandRange(-Half, Half), Rand.FRandRange(-Half, Half));
		const FVector2f S(Rand.FRand(), Rand.FRand());
		int32 V[4], C[4], R[4], N[4];
		for (int32 k = 0; k < 4; ++k)
		{
			V[k] = Mesh.AppendVertex(Centre); // all four corners at the centre: the material expands the quad
			C[k] = Corner->AppendElement(Corners[k]);
			R[k] = SeedUV->AppendElement(S);
			N[k] = Normals->AppendElement(FVector3f::UnitZ());
		}
		const int32 T0 = Mesh.AppendTriangle(V[0], V[1], V[2]);
		const int32 T1 = Mesh.AppendTriangle(V[0], V[2], V[3]);
		if (T0 < 0 || T1 < 0)
		{
			continue;
		}
		Corner->SetTriangle(T0, FIndex3i(C[0], C[1], C[2]));
		Corner->SetTriangle(T1, FIndex3i(C[0], C[2], C[3]));
		SeedUV->SetTriangle(T0, FIndex3i(R[0], R[1], R[2]));
		SeedUV->SetTriangle(T1, FIndex3i(R[0], R[2], R[3]));
		Normals->SetTriangle(T0, FIndex3i(N[0], N[1], N[2]));
		Normals->SetTriangle(T1, FIndex3i(N[0], N[2], N[3]));
	}
	Comp->SetMesh(MoveTemp(Mesh));

	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TAPrecip::MaterialPath);
	if (!Base)
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Weather: %s is missing; run Tools/CreateWeatherAssets.py. Precipitation disabled."), TAPrecip::MaterialPath);
		return;
	}
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, this);
	MID->SetScalarParameterValue(TEXT("BoxSize"), BoxCm);
	MID->SetScalarParameterValue(TEXT("Alpha"), 0.f);
	const bool bRain = (Comp == RainMesh);
	MID->SetScalarParameterValue(TEXT("Round"), bRain ? 0.f : 1.f);
	MID->SetScalarParameterValue(TEXT("Length"), bRain ? TAPrecip::RainLength : TAPrecip::SnowSize);
	MID->SetScalarParameterValue(TEXT("Width"), bRain ? TAPrecip::RainWidth : TAPrecip::SnowSize);
	MID->SetScalarParameterValue(TEXT("Wobble"), bRain ? 0.f : TAPrecip::SnowWobble);
	MID->SetVectorParameterValue(TEXT("Color"), bRain ? TAPrecip::RainColor : TAPrecip::SnowColor);
	Comp->ConfigureMaterialSet({ MID });
	(bRain ? RainMID : SnowMID) = MID;
}

void ATAPrecipitationActor::SetIntensities(float InRain, float InSnow)
{
	RainIntensity = FMath::Clamp(InRain, 0.f, 1.f);
	SnowIntensity = FMath::Clamp(InSnow, 0.f, 1.f);
	if (!bMeshesBuilt && (RainIntensity > 0.f || SnowIntensity > 0.f) && GetWorld())
	{
		// Spawned after BeginPlay in some flows (tests, late weather changes): build on first use.
		BuildLayer(RainMesh, RainParticleCount, RainBoxCm, 1337);
		BuildLayer(SnowMesh, SnowParticleCount, SnowBoxCm, 4242);
		bMeshesBuilt = true;
	}
}

bool ATAPrecipitationActor::IsRainVisible() const
{
	return RainMesh && RainMesh->IsVisible();
}

bool ATAPrecipitationActor::IsSnowVisible() const
{
	return SnowMesh && SnowMesh->IsVisible();
}

void ATAPrecipitationActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (RainIntensity <= 0.f && SnowIntensity <= 0.f)
	{
		if (RainMesh->IsVisible()) { RainMesh->SetVisibility(false); }
		if (SnowMesh->IsVisible()) { SnowMesh->SetVisibility(false); }
		return;
	}
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (PC && PC->PlayerCameraManager)
	{
		UpdateForCamera(PC->PlayerCameraManager->GetCameraLocation(), PC->PlayerCameraManager->GetCameraRotation(), DeltaSeconds);
	}
}

void ATAPrecipitationActor::UpdateForCamera(const FVector& CamLocation, const FRotator& CamRotation, float DeltaSeconds)
{
	// The actor sits on the camera with no rotation or scale: the material works in camera-centred world axes.
	SetActorLocationAndRotation(CamLocation, FRotator::ZeroRotator);

	// ArcGIS puts the site origin at ground level (Doha is near sea level), so Z is a fair height above ground.
	HeightFade = 1.f - FMath::SmoothStep(300.f, 1500.f, static_cast<float>(CamLocation.Z / 100.0));

	const FVector Fwd = CamRotation.Vector();
	const FVector Right = FRotationMatrix(CamRotation).GetUnitAxis(EAxis::Y);
	const FVector Up = FRotationMatrix(CamRotation).GetUnitAxis(EAxis::Z);

	// Rain streaks: long axis along the fall direction, width across the view.
	FVector RainAcross = FVector::CrossProduct(TAPrecip::RainFallDir, Fwd);
	RainAcross = RainAcross.IsNearlyZero(1e-3) ? Right : RainAcross.GetSafeNormal();

	ApplyLayer(RainMesh, RainMID, FMath::Min(RainIntensity * RainDensityScale, 1.f) * TAPrecip::RainMaxAlpha, RainBoxCm, RainPhase, TAPrecip::RainFallSpeed,
		CamLocation, RainAcross, TAPrecip::RainFallDir, DeltaSeconds);
	// Snow flakes: camera-facing squares.
	ApplyLayer(SnowMesh, SnowMID, SnowIntensity * TAPrecip::SnowMaxAlpha, SnowBoxCm, SnowPhase, TAPrecip::SnowFallSpeed,
		CamLocation, Right, -Up, DeltaSeconds);
}

void ATAPrecipitationActor::ApplyLayer(UDynamicMeshComponent* Comp, UMaterialInstanceDynamic* MID, float Intensity, float BoxCm,
	float& Phase, float FallSpeed, const FVector& CamLocation, const FVector& AxisA, const FVector& AxisB, float DeltaSeconds)
{
	if (!Comp)
	{
		return;
	}
	const float Alpha = Intensity * HeightFade;
	const bool bShow = MID && Alpha > 0.001f;
	if (Comp->IsVisible() != bShow)
	{
		Comp->SetVisibility(bShow);
	}
	if (!bShow)
	{
		return;
	}
	// Keep every shader input small: the fall phase and the camera offset are wrapped to the box size here,
	// so precision doesn't degrade with play time or with distance from the world origin.
	Phase = FMath::Fmod(Phase + FallSpeed * DeltaSeconds, BoxCm);
	const FVector CamOffset(FMath::Fmod(CamLocation.X, (double)BoxCm), FMath::Fmod(CamLocation.Y, (double)BoxCm), FMath::Fmod(CamLocation.Z, (double)BoxCm));

	MID->SetScalarParameterValue(TEXT("FallOffset"), Phase);
	MID->SetVectorParameterValue(TEXT("CamOffset"), FLinearColor(CamOffset));
	MID->SetVectorParameterValue(TEXT("AxisA"), FLinearColor(AxisA));
	MID->SetVectorParameterValue(TEXT("AxisB"), FLinearColor(AxisB));
	MID->SetScalarParameterValue(TEXT("Alpha"), Alpha);
	MID->SetScalarParameterValue(TEXT("Brightness"), Brightness);
}
