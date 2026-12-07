#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "Core/TAProjectTypes.h"
#include "TAMapPawn.generated.h"

class UCameraComponent;
class UArcGISCameraComponent;
class UTAArcGISCameraComponent;

/**
 * Free-orbit GIS camera pawn for Twin Architect.
 * Supports LMB pan, RMB/Alt+LMB orbit, wheel zoom, MMB/Ctrl+wheel tilt,
 * WASD/QE movement, FlyTo, FrameBounds, ResetNorth, and ZoomStep.
 */
UCLASS()
class TWINARCHITECT_API ATAMapPawn : public APawn
{
	GENERATED_BODY()

public:
	/** BT-124: left-drag pans only after the pointer has moved this far from where the button went down (a click never moves the map). */
	static constexpr float PanDragThresholdPx = 6.f;
	/** Pure rule behind the threshold (tests): true once the pointer is PanDragThresholdPx or more from the press position. */
	static bool HasDraggedPastThreshold(const FVector2D& PressPos, const FVector2D& CurrentPos, float ThresholdPx = PanDragThresholdPx);

	ATAMapPawn();

	virtual void Tick(float DeltaTime) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Camera")
	void FlyTo(const FTAGeoPoint& Target, float DistanceM, float HeadingDeg, float PitchDeg, float DurationSec = 1.2f);
	void FlyToWorld(const FVector& TargetWorld, float DistanceM, float HeadingDeg, float PitchDeg, float DurationSec = 1.2f);

	/**
	 * Showcase (BT-133): while the camera director plays it owns the camera: the pawn ignores the mouse and keyboard and takes
	 * its pose from SetCinematicPose each frame.
	 */
	void SetCinematicActive(bool bOn);
	bool IsCinematicActive() const { return bCinematicActive; }
	void SetCinematicPose(const FVector& InTargetWorld, float InHeadingDeg, float InPitchDeg, float InDistanceM);
	/** The current pose: the point the camera looks at (world), heading, pitch and distance in metres. */
	void GetPose(FVector& OutTargetWorld, float& OutHeadingDeg, float& OutPitchDeg, float& OutDistanceM) const;

	/** Current orbit target in world space (used by TwinArchitect.Geo.FrameBoundsWorld). */
	const FVector& GetTargetWorld() const { return TargetWorld; }

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Camera")
	void FrameBounds(const FBox& Bounds);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Camera")
	void ResetNorth();

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Camera")
	void ZoomStep(int32 Direction);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Camera")
	void TogglePedestrianMode();

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Camera")
	bool IsPedestrianMode() const { return bPedestrianMode; }

	// Pure helpers (public for unit testing)
	static float ClampPitch(float PitchDeg);
	static float ClampDistance(float DistanceM);
	static float ComputeZoomStepDistance(float CurrentDistanceM, int32 Direction);
	static float EaseInOutCubic(float Alpha);

protected:
	virtual void BeginPlay() override;

private:
	void UpdateCameraTransform();


	void RestoreCameraFromProject();
	void SaveCameraToProject();
	void OnDebugFlyToPressed();
	bool IsCursorOverUI() const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Camera", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> RootScene;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Camera", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCameraComponent> CameraComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Camera", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UArcGISCameraComponent> ArcGISCamera;

	/** Restores the saved camera once the ArcGIS map has a spatial reference. Returns true when done. */
	bool TryRestoreCameraFromProject();

	bool bCameraRestored = false;
	bool bCinematicActive = false;
	FVector TargetWorld = FVector::ZeroVector;
	float HeadingDeg = 0.f;
	float PitchDeg = -35.f;
	float DistanceM = 2500.f;

	// FlyTo animation state
	bool bFlying = false;
	float FlyElapsed = 0.f;
	float FlyDuration = 1.2f;
	FVector FlyStartTarget = FVector::ZeroVector;
	FVector FlyEndTarget = FVector::ZeroVector;
	float FlyStartHeading = 0.f;
	float FlyEndHeading = 0.f;
	float FlyStartPitch = -35.f;
	float FlyEndPitch = -35.f;
	float FlyStartDistance = 2500.f;
	float FlyEndDistance = 2500.f;

	FVector2D LastMousePos = FVector2D::ZeroVector;
	/** Left button state for the drag threshold. */
	bool bLmbWasDown = false;
	bool bLmbDragging = false;
	FVector2D LmbPressPos = FVector2D::ZeroVector;
	bool bHasLastMouse = false;
	bool bPedestrianMode = false;
	float SavedOrbitDistanceM = 2500.f;
	float SavedOrbitPitchDeg = -35.f;
};
