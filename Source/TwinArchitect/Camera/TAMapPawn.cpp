#include "Camera/TAMapPawn.h"
#include "Core/TALog.h"
#include "Core/TAProjectSubsystem.h"
#include "Geo/TAGeoSubsystem.h"
#include "Camera/CameraComponent.h"
#include "Components/InputComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"

#include "Camera/TAArcGISCameraComponent.h"

ATAMapPawn::ATAMapPawn()
{
	PrimaryActorTick.bCanEverTick = true;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	RootComponent = RootScene;

	CameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("CameraComponent"));
	CameraComponent->SetupAttachment(RootScene);

	ArcGISCamera = CreateDefaultSubobject<UTAArcGISCameraComponent>(TEXT("ArcGISCamera"));
	ArcGISCamera->SetupAttachment(CameraComponent);
}

void ATAMapPawn::BeginPlay()
{
	Super::BeginPlay();
	// The ArcGIS map may not have a spatial reference yet; Tick retries until it does.
	bCameraRestored = TryRestoreCameraFromProject();
	UpdateCameraTransform();
}

bool ATAMapPawn::TryRestoreCameraFromProject()
{
	UWorld* World = GetWorld();
	UTAGeoSubsystem* GeoSub = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	if (!GeoSub || !GeoSub->IsMapReady())
	{
		return false;
	}
	RestoreCameraFromProject();
	return true;
}

void ATAMapPawn::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	if (PlayerInputComponent)
	{
		PlayerInputComponent->BindKey(EKeys::F10, IE_Pressed, this, &ATAMapPawn::OnDebugFlyToPressed);
	}
}

float ATAMapPawn::ClampPitch(float InPitchDeg)
{
	return FMath::Clamp(InPitchDeg, -89.f, -5.f);
}

float ATAMapPawn::ClampDistance(float InDistanceM)
{
	return FMath::Clamp(InDistanceM, 20.f, 50000.f);
}

float ATAMapPawn::ComputeZoomStepDistance(float CurrentDistanceM, int32 Direction)
{
	const float Factor = (Direction > 0) ? 0.7f : 1.3f;
	return ClampDistance(CurrentDistanceM * Factor);
}

float ATAMapPawn::EaseInOutCubic(float Alpha)
{
	const float T = FMath::Clamp(Alpha, 0.f, 1.f);
	return (T < 0.5f) ? (4.f * T * T * T) : (1.f - FMath::Pow(-2.f * T + 2.f, 3.f) / 2.f);
}

bool ATAMapPawn::IsCursorOverUI() const
{
	if (!FSlateApplication::IsInitialized())
	{
		return false;
	}
	return FSlateApplication::Get().IsDragDropping();
}

void ATAMapPawn::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (!bCameraRestored && TryRestoreCameraFromProject())
	{
		bCameraRestored = true;
		UpdateCameraTransform();
	}

	if (bCinematicActive)
	{
		return; // the camera director drives the camera; the user's input is ignored
	}

	if (bFlying)
	{
		FlyElapsed += DeltaTime;
		const float Alpha = (FlyDuration > 0.f) ? FMath::Clamp(FlyElapsed / FlyDuration, 0.f, 1.f) : 1.f;
		const float Eased = EaseInOutCubic(Alpha);

		TargetWorld = FMath::Lerp(FlyStartTarget, FlyEndTarget, Eased);
		HeadingDeg = FMath::Lerp(FlyStartHeading, FlyEndHeading, Eased);
		PitchDeg = ClampPitch(FMath::Lerp(FlyStartPitch, FlyEndPitch, Eased));
		DistanceM = ClampDistance(FMath::Lerp(FlyStartDistance, FlyEndDistance, Eased));

		if (Alpha >= 1.f)
		{
			bFlying = false;
			SaveCameraToProject();
		}
		UpdateCameraTransform();
		return;
	}

	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC)
	{
		return;
	}

	float MouseX = 0.f, MouseY = 0.f;
	PC->GetMousePosition(MouseX, MouseY);
	const FVector2D CurrentMouse(MouseX, MouseY);
	const FVector2D DeltaMouse = bHasLastMouse ? (CurrentMouse - LastMousePos) : FVector2D::ZeroVector;
	LastMousePos = CurrentMouse;
	bHasLastMouse = true;

	const bool bLMB = PC->IsInputKeyDown(EKeys::LeftMouseButton);
	// A click (or a click with a little jitter) must never move the map: panning starts only after a real drag.
	if (bLMB && !bLmbWasDown)
	{
		LmbPressPos = CurrentMouse;
		bLmbDragging = false;
	}
	if (bLMB && !bLmbDragging && HasDraggedPastThreshold(LmbPressPos, CurrentMouse))
	{
		bLmbDragging = true;
	}
	if (!bLMB)
	{
		bLmbDragging = false;
	}
	bLmbWasDown = bLMB;
	const bool bRMB = PC->IsInputKeyDown(EKeys::RightMouseButton);
	const bool bMMB = PC->IsInputKeyDown(EKeys::MiddleMouseButton);
	const bool bAlt = PC->IsInputKeyDown(EKeys::LeftAlt) || PC->IsInputKeyDown(EKeys::RightAlt);
	const bool bCtrl = PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::RightControl);
	const bool bShift = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift);

	bool bMoved = false;

	if ((bRMB || (bLMB && bAlt)) && !DeltaMouse.IsNearlyZero())
	{
		HeadingDeg += DeltaMouse.X * 0.25f;
		PitchDeg = ClampPitch(PitchDeg - DeltaMouse.Y * 0.25f);
		bMoved = true;
	}
	else if (bMMB && !DeltaMouse.IsNearlyZero())
	{
		PitchDeg = ClampPitch(PitchDeg - DeltaMouse.Y * 0.25f);
		bMoved = true;
	}
	else if (bLMB && bLmbDragging && !DeltaMouse.IsNearlyZero())
	{
		const float PanScale = DistanceM * 0.15f; // cm per pixel
		const FRotator YawRot(0.f, HeadingDeg, 0.f);
		const FVector Forward = YawRot.Vector();
		const FVector Right = FRotationMatrix(YawRot).GetScaledAxis(EAxis::Y);
		TargetWorld -= Right * DeltaMouse.X * PanScale;
		TargetWorld += Forward * DeltaMouse.Y * PanScale;
		bMoved = true;
	}

	const float WheelDelta = PC->GetInputAnalogKeyState(EKeys::MouseWheelAxis);
	if (!FMath::IsNearlyZero(WheelDelta))
	{
		if (bCtrl)
		{
			PitchDeg = ClampPitch(PitchDeg + WheelDelta * 3.f);
		}
		else
		{
			DistanceM = ClampDistance(DistanceM * (WheelDelta > 0.f ? 0.85f : 1.15f));
		}
		bMoved = true;
	}

	// WASD / QE movement
	const float MoveSpeed = DistanceM * 100.f * (bShift ? 2.5f : 1.0f) * DeltaTime;
	const FRotator YawRot(0.f, HeadingDeg, 0.f);
	const FVector Forward = YawRot.Vector();
	const FVector Right = FRotationMatrix(YawRot).GetScaledAxis(EAxis::Y);

	if (PC->IsInputKeyDown(EKeys::W)) { TargetWorld += Forward * MoveSpeed; bMoved = true; }
	if (PC->IsInputKeyDown(EKeys::S)) { TargetWorld -= Forward * MoveSpeed; bMoved = true; }
	if (PC->IsInputKeyDown(EKeys::D)) { TargetWorld += Right * MoveSpeed; bMoved = true; }
	if (PC->IsInputKeyDown(EKeys::A)) { TargetWorld -= Right * MoveSpeed; bMoved = true; }
	if (PC->IsInputKeyDown(EKeys::E)) { DistanceM = ClampDistance(DistanceM * (1.f - 0.8f * DeltaTime)); bMoved = true; }
	if (PC->IsInputKeyDown(EKeys::Q)) { DistanceM = ClampDistance(DistanceM * (1.f + 0.8f * DeltaTime)); bMoved = true; }

	if (bMoved)
	{
		UpdateCameraTransform();
	}
}

void ATAMapPawn::SetCinematicActive(bool bOn)
{
	if (bCinematicActive == bOn)
	{
		return;
	}
	bCinematicActive = bOn;
	if (bOn)
	{
		bFlying = false;
		bLmbDragging = false;
	}
	else
	{
		SaveCameraToProject(); // keep the view the cinematic ended on
	}
}

void ATAMapPawn::SetCinematicPose(const FVector& InTargetWorld, float InHeadingDeg, float InPitchDeg, float InDistanceM)
{
	if (InTargetWorld.ContainsNaN() || !FMath::IsFinite(InHeadingDeg) || !FMath::IsFinite(InPitchDeg) || !FMath::IsFinite(InDistanceM))
	{
		return;
	}
	TargetWorld = InTargetWorld;
	HeadingDeg = InHeadingDeg;
	PitchDeg = ClampPitch(InPitchDeg);
	DistanceM = ClampDistance(InDistanceM);
	UpdateCameraTransform();
}

void ATAMapPawn::GetPose(FVector& OutTargetWorld, float& OutHeadingDeg, float& OutPitchDeg, float& OutDistanceM) const
{
	OutTargetWorld = TargetWorld;
	OutHeadingDeg = HeadingDeg;
	OutPitchDeg = PitchDeg;
	OutDistanceM = DistanceM;
}

bool ATAMapPawn::HasDraggedPastThreshold(const FVector2D& PressPos, const FVector2D& CurrentPos, float ThresholdPx)
{
	return FVector2D::Distance(PressPos, CurrentPos) >= ThresholdPx;
}

void ATAMapPawn::UpdateCameraTransform()
{
	if (TargetWorld.ContainsNaN() || !FMath::IsFinite(HeadingDeg))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Camera target was not finite; reset to the map origin"));
		TargetWorld = FVector::ZeroVector;
		HeadingDeg = 0.f;
	}
	const FRotator OrbitRot(PitchDeg, HeadingDeg, 0.f);
	const FVector Offset = OrbitRot.Vector() * (-DistanceM * 100.f); // metres -> cm
	SetActorLocation(TargetWorld + Offset);
	SetActorRotation(OrbitRot);
}

void ATAMapPawn::FlyTo(const FTAGeoPoint& Target, float InDistanceM, float InHeadingDeg, float InPitchDeg, float DurationSec)
{
	UWorld* World = GetWorld();
	UTAGeoSubsystem* GeoSub = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	const FVector EndWorld = GeoSub ? GeoSub->GeoToWorld(Target) : FVector::ZeroVector;
	FlyToWorld(EndWorld, InDistanceM, InHeadingDeg, InPitchDeg, DurationSec);
}

void ATAMapPawn::FlyToWorld(const FVector& InTargetWorld, float InDistanceM, float InHeadingDeg, float InPitchDeg, float DurationSec)
{
	FlyStartTarget = TargetWorld;
	FlyEndTarget = InTargetWorld;
	FlyStartHeading = HeadingDeg;
	FlyEndHeading = InHeadingDeg;
	FlyStartPitch = PitchDeg;
	FlyEndPitch = ClampPitch(InPitchDeg);
	FlyStartDistance = DistanceM;
	FlyEndDistance = ClampDistance(InDistanceM);
	FlyDuration = FMath::Max(0.01f, DurationSec);
	FlyElapsed = 0.f;
	bFlying = true;
}

void ATAMapPawn::FrameBounds(const FBox& Bounds)
{
	if (!Bounds.IsValid)
	{
		return;
	}
	const FVector Center = Bounds.GetCenter();
	const float RadiusM = Bounds.GetExtent().Size() / 100.f;
	const float TargetDist = ClampDistance(FMath::Max(120.f, RadiusM * 2.5f));
	FlyToWorld(Center, TargetDist, HeadingDeg, -35.f, 1.2f);
}

void ATAMapPawn::ResetNorth()
{
	FlyStartTarget = TargetWorld;
	FlyEndTarget = TargetWorld;
	FlyStartHeading = HeadingDeg;
	FlyEndHeading = 0.f;
	FlyStartPitch = PitchDeg;
	FlyEndPitch = PitchDeg;
	FlyStartDistance = DistanceM;
	FlyEndDistance = DistanceM;
	FlyDuration = 0.5f;
	FlyElapsed = 0.f;
	bFlying = true;
}

void ATAMapPawn::ZoomStep(int32 Direction)
{
	DistanceM = ComputeZoomStepDistance(DistanceM, Direction);
	UpdateCameraTransform();
}

void ATAMapPawn::TogglePedestrianMode()
{
	bPedestrianMode = !bPedestrianMode;
	if (bPedestrianMode)
	{
		SavedOrbitDistanceM = DistanceM;
		SavedOrbitPitchDeg = PitchDeg;
		DistanceM = 20.f;
		PitchDeg = -5.f;
		// Snap 1.7 m above terrain if world is active
		if (UWorld* World = GetWorld())
		{
			FHitResult Hit;
			const FVector Start = TargetWorld + FVector(0.f, 0.f, 50000.f);
			const FVector End = TargetWorld - FVector(0.f, 0.f, 50000.f);
			if (World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility))
			{
				TargetWorld.Z = Hit.Location.Z + 170.f;
			}
		}
	}
	else
	{
		DistanceM = SavedOrbitDistanceM;
		PitchDeg = SavedOrbitPitchDeg;
	}
	UpdateCameraTransform();
}

void ATAMapPawn::RestoreCameraFromProject()
{
	UGameInstance* GI = GetGameInstance();
	UTAProjectSubsystem* ProjectSub = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
	if (!ProjectSub)
	{
		return;
	}

	const FTAProjectData& Data = ProjectSub->GetProject();
	HeadingDeg = Data.CameraHeading;
	PitchDeg = ClampPitch(Data.CameraPitch);
	DistanceM = ClampDistance(Data.CameraDistance);

	if (UWorld* World = GetWorld())
	{
		if (UTAGeoSubsystem* GeoSub = World->GetSubsystem<UTAGeoSubsystem>())
		{
			TargetWorld = GeoSub->GeoToWorld(Data.CameraTarget);
		}
	}
}

void ATAMapPawn::SaveCameraToProject()
{
	// Camera state persistence hook; UTAProjectSubsystem owns FTAProjectData.
	UE_LOG(LogTwinArchitect, Verbose, TEXT("Camera settled at Heading=%.1f Pitch=%.1f Dist=%.1f m"), HeadingDeg, PitchDeg, DistanceM);
}

void ATAMapPawn::OnDebugFlyToPressed()
{
	FlyTo({ 25.3174, 51.5320, 0.0 }, 800.f, 30.f, -35.f, 1.2f);
	UE_LOG(LogTwinArchitect, Log, TEXT("F10 FlyTo -> Doha West Bay (25.3174, 51.5320)"));
}
