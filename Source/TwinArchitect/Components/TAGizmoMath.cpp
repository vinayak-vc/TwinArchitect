#include "Components/TAGizmoMath.h"

bool FTAGizmoMath::ToolForKey(const FKey& Key, ETAGizmoTool& Out)
{
	if (Key == EKeys::W) { Out = ETAGizmoTool::Move; return true; }
	if (Key == EKeys::E) { Out = ETAGizmoTool::Rotate; return true; }
	if (Key == EKeys::R) { Out = ETAGizmoTool::Scale; return true; }
	if (Key == EKeys::Q) { Out = ETAGizmoTool::Hand; return true; }
	return false;
}

FVector FTAGizmoMath::AxisDirection(ETAGizmoAxis Axis)
{
	switch (Axis)
	{
	case ETAGizmoAxis::X: return FVector::XAxisVector;
	case ETAGizmoAxis::Y: return FVector::YAxisVector;
	case ETAGizmoAxis::Z:
	case ETAGizmoAxis::PlaneXY: return FVector::ZAxisVector; // for the plane handle this is the plane normal
	default: return FVector::ZeroVector;
	}
}

bool FTAGizmoMath::ClosestPointOnAxis(const FVector& RayOrigin, const FVector& RayDir, const FVector& AxisOrigin, const FVector& AxisDir, FVector& OutPoint)
{
	const FVector D1 = RayDir.GetSafeNormal();
	const FVector D2 = AxisDir.GetSafeNormal();
	if (D1.IsNearlyZero() || D2.IsNearlyZero()) { return false; }
	const FVector R = RayOrigin - AxisOrigin;
	const double A = D1 | D1, B = D1 | D2, C = D2 | D2;
	const double D = D1 | R, E = D2 | R;
	const double Denom = A * C - B * B;
	if (FMath::Abs(Denom) < 1e-8) { return false; } // parallel
	const double T2 = (A * E - B * D) / Denom;       // parameter on the axis
	OutPoint = AxisOrigin + D2 * T2;
	return true;
}

bool FTAGizmoMath::RayPlane(const FVector& RayOrigin, const FVector& RayDir, const FVector& PlaneOrigin, const FVector& PlaneNormal, FVector& OutPoint)
{
	const FVector D = RayDir.GetSafeNormal();
	const FVector N = PlaneNormal.GetSafeNormal();
	const double Denom = D | N;
	if (FMath::Abs(Denom) < 1e-8) { return false; }
	const double T = ((PlaneOrigin - RayOrigin) | N) / Denom;
	if (T < 0.0) { return false; }
	OutPoint = RayOrigin + D * T;
	return true;
}

double FTAGizmoMath::Snap(double Value, double Step)
{
	if (!FMath::IsFinite(Step) || Step <= 0.0 || !FMath::IsFinite(Value)) { return Value; }
	return FMath::RoundToDouble(Value / Step) * Step;
}

double FTAGizmoMath::SignedAngleDeg(const FVector& From, const FVector& To, const FVector& Axis)
{
	const FVector A = Axis.GetSafeNormal();
	const FVector F = (From - A * (From | A)).GetSafeNormal();
	const FVector T = (To - A * (To | A)).GetSafeNormal();
	if (F.IsNearlyZero() || T.IsNearlyZero()) { return 0.0; }
	const double Cos = FMath::Clamp(F | T, -1.0, 1.0);
	const double Sin = (F ^ T) | A;
	return FMath::RadiansToDegrees(FMath::Atan2(Sin, Cos));
}

double FTAGizmoMath::ConstantScreenScale(double DistanceCm, double VerticalFovDeg, double ViewportHeightPx, double TargetPixels)
{
	if (!(DistanceCm > 0.0) || !(ViewportHeightPx > 0.0) || !(TargetPixels > 0.0)) { return 1.0; }
	const double Fov = FMath::Clamp(VerticalFovDeg, 5.0, 170.0);
	const double WorldHeightAtDistance = 2.0 * DistanceCm * FMath::Tan(FMath::DegreesToRadians(Fov * 0.5));
	return WorldHeightAtDistance * (TargetPixels / ViewportHeightPx);
}

double FTAGizmoMath::SnapStepFor(ETAGizmoTool Tool, bool bCtrl, bool bShift)
{
	if (!bCtrl && !bShift) { return 0.0; }
	double Step = 0.0;
	switch (Tool)
	{
	case ETAGizmoTool::Move: Step = SnapMoveM * 100.0; break; // cm
	case ETAGizmoTool::Rotate: Step = SnapRotateDeg; break;
	case ETAGizmoTool::Scale: Step = SnapScalePercent; break;
	default: return 0.0;
	}
	return (bShift && !bCtrl) ? Step * FineFactor : Step;
}

// -------------------------------------------------------------------------------------------------

bool FTAGizmoDrag::Begin(ETAGizmoTool InTool, ETAGizmoAxis InAxis, const FVector& InPivot, const FVector& RayOrigin, const FVector& RayDir)
{
	bActive = false;
	if (InTool == ETAGizmoTool::Hand || InAxis == ETAGizmoAxis::None) { return false; }
	Tool = InTool;
	Axis = InAxis;
	Pivot = InPivot;
	bool bOk = false;
	if (Tool == ETAGizmoTool::Rotate || Axis == ETAGizmoAxis::PlaneXY)
	{
		bOk = FTAGizmoMath::RayPlane(RayOrigin, RayDir, Pivot, FTAGizmoMath::AxisDirection(Axis), StartPoint);
	}
	else
	{
		bOk = FTAGizmoMath::ClosestPointOnAxis(RayOrigin, RayDir, Pivot, FTAGizmoMath::AxisDirection(Axis), StartPoint);
	}
	bActive = bOk;
	return bOk;
}

bool FTAGizmoDrag::UpdateMove(const FVector& RayOrigin, const FVector& RayDir, double SnapStepCm, FVector& OutPosition) const
{
	if (!bActive || Tool != ETAGizmoTool::Move) { return false; }
	FVector Now;
	if (Axis == ETAGizmoAxis::PlaneXY)
	{
		if (!FTAGizmoMath::RayPlane(RayOrigin, RayDir, Pivot, FVector::ZAxisVector, Now)) { return false; }
		const FVector Delta = Now - StartPoint;
		OutPosition = Pivot + FVector(FTAGizmoMath::Snap(Delta.X, SnapStepCm), FTAGizmoMath::Snap(Delta.Y, SnapStepCm), 0.0);
		return true;
	}
	const FVector Dir = FTAGizmoMath::AxisDirection(Axis);
	if (!FTAGizmoMath::ClosestPointOnAxis(RayOrigin, RayDir, Pivot, Dir, Now)) { return false; }
	const double Along = FTAGizmoMath::Snap((Now - StartPoint) | Dir, SnapStepCm); // only the part along the axis counts
	OutPosition = Pivot + Dir * Along;
	return true;
}

bool FTAGizmoDrag::UpdateRotate(const FVector& RayOrigin, const FVector& RayDir, double SnapStepDeg, double& OutDegrees) const
{
	if (!bActive || Tool != ETAGizmoTool::Rotate) { return false; }
	const FVector Axis3 = FTAGizmoMath::AxisDirection(Axis);
	FVector Now;
	if (!FTAGizmoMath::RayPlane(RayOrigin, RayDir, Pivot, Axis3, Now)) { return false; }
	OutDegrees = FTAGizmoMath::Snap(FTAGizmoMath::SignedAngleDeg(StartPoint - Pivot, Now - Pivot, Axis3), SnapStepDeg);
	return true;
}

bool FTAGizmoDrag::UpdateScale(const FVector& RayOrigin, const FVector& RayDir, double SnapStepPercent, double& OutFactor) const
{
	if (!bActive || Tool != ETAGizmoTool::Scale) { return false; }
	const FVector Dir = FTAGizmoMath::AxisDirection(Axis);
	FVector Now;
	if (!FTAGizmoMath::ClosestPointOnAxis(RayOrigin, RayDir, Pivot, Dir, Now)) { return false; }
	const double Percent = FTAGizmoMath::Snap((Now - StartPoint) | Dir, SnapStepPercent);
	OutFactor = FMath::Max(0.01, 1.0 + Percent / 100.0);
	return true;
}
