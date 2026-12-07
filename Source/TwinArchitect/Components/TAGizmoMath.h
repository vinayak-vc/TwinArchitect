#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

/**
 * BT-125: the maths and the tool state of the transform gizmo (Move / Rotate / Scale), pure and tested. The drawn gizmo actor
 * and its wiring into selection are the next step; this is what makes dragging a handle exact: a drag along an arrow moves only
 * along that axis, a ring rotates around its axis, snapping is applied on top, and a handle keeps a constant size on screen.
 */
enum class ETAGizmoTool : uint8 { Hand, Move, Rotate, Scale };
enum class ETAGizmoAxis : uint8 { None, X, Y, Z, PlaneXY };

struct TWINARCHITECT_API FTAGizmoMath
{
	static constexpr float SnapMoveM = 1.f;
	static constexpr float SnapRotateDeg = 15.f;
	static constexpr float SnapScalePercent = 10.f;
	static constexpr float FineFactor = 0.1f;

	/** W move, E rotate, R scale, Q hand. Returns false (and leaves Out alone) for any other key. */
	static bool ToolForKey(const FKey& Key, ETAGizmoTool& Out);
	static FVector AxisDirection(ETAGizmoAxis Axis);

	/** The point on the axis line (through AxisOrigin) closest to the ray; false when the ray runs parallel to the axis. */
	static bool ClosestPointOnAxis(const FVector& RayOrigin, const FVector& RayDir, const FVector& AxisOrigin, const FVector& AxisDir, FVector& OutPoint);
	/** Where the ray meets a plane; false when parallel or the hit is behind the ray origin. */
	static bool RayPlane(const FVector& RayOrigin, const FVector& RayDir, const FVector& PlaneOrigin, const FVector& PlaneNormal, FVector& OutPoint);
	/** Value rounded to the nearest multiple of Step (Step <= 0 or non-finite returns the value). */
	static double Snap(double Value, double Step);
	/** The angle (degrees, -180..180) from From to To around Axis (right-hand rule). */
	static double SignedAngleDeg(const FVector& From, const FVector& To, const FVector& Axis);
	/** Scale that keeps a handle about TargetPixels tall on screen at a distance (vertical FOV in degrees). */
	static double ConstantScreenScale(double DistanceCm, double VerticalFovDeg, double ViewportHeightPx, double TargetPixels);
	/** Step to snap to for a tool given the modifier keys: Ctrl = the tool step, Shift = fine (a tenth), neither = free (0). Move steps are in cm. */
	static double SnapStepFor(ETAGizmoTool Tool, bool bCtrl, bool bShift);
};

/** A drag on one handle: Begin on mouse down, Update on every mouse move; the result is the new transform part, never the raw mouse delta. */
class TWINARCHITECT_API FTAGizmoDrag
{
public:
	bool Begin(ETAGizmoTool InTool, ETAGizmoAxis InAxis, const FVector& InPivot, const FVector& RayOrigin, const FVector& RayDir);
	bool IsActive() const { return bActive; }
	void End() { bActive = false; }
	/** Move: the new pivot position (stays on the axis, or on the horizontal plane for PlaneXY). */
	bool UpdateMove(const FVector& RayOrigin, const FVector& RayDir, double SnapStepCm, FVector& OutPosition) const;
	/** Rotate: the angle in degrees from the start of the drag around the axis. */
	bool UpdateRotate(const FVector& RayOrigin, const FVector& RayDir, double SnapStepDeg, double& OutDegrees) const;
	/** Scale: the factor (1 = unchanged); a pull of 100 units along the axis is +100 percent. */
	bool UpdateScale(const FVector& RayOrigin, const FVector& RayDir, double SnapStepPercent, double& OutFactor) const;
	ETAGizmoTool GetTool() const { return Tool; }
	ETAGizmoAxis GetAxis() const { return Axis; }

private:
	bool bActive = false;
	ETAGizmoTool Tool = ETAGizmoTool::Move;
	ETAGizmoAxis Axis = ETAGizmoAxis::None;
	FVector Pivot = FVector::ZeroVector;
	FVector StartPoint = FVector::ZeroVector; // where the first ray met the axis or the plane
};
