#include "Misc/AutomationTest.h"
#include "Components/TAGizmoMath.h"

// BT-125: gizmo maths - ray/axis, ray/plane, snap, tool keys, drag along an axis only, rotation, constant screen size.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGizmoMathTest, "TwinArchitect.Gizmo.Math",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAGizmoMathTest::RunTest(const FString& Parameters)
{
	ETAGizmoTool T = ETAGizmoTool::Hand;
	TestTrue(TEXT("W is move"), FTAGizmoMath::ToolForKey(EKeys::W, T) && T == ETAGizmoTool::Move);
	TestTrue(TEXT("E is rotate"), FTAGizmoMath::ToolForKey(EKeys::E, T) && T == ETAGizmoTool::Rotate);
	TestTrue(TEXT("R is scale"), FTAGizmoMath::ToolForKey(EKeys::R, T) && T == ETAGizmoTool::Scale);
	TestTrue(TEXT("Q is hand"), FTAGizmoMath::ToolForKey(EKeys::Q, T) && T == ETAGizmoTool::Hand);
	T = ETAGizmoTool::Scale;
	TestFalse(TEXT("another key is not a tool"), FTAGizmoMath::ToolForKey(EKeys::A, T));
	TestTrue(TEXT("and leaves the tool alone"), T == ETAGizmoTool::Scale);

	// A ray from above (5, 3, 10) looking down meets the X axis at x = 5.
	FVector P;
	TestTrue(TEXT("closest point"), FTAGizmoMath::ClosestPointOnAxis(FVector(5, 3, 10), FVector(0, 0, -1), FVector::ZeroVector, FVector::XAxisVector, P));
	TestTrue(TEXT("x = 5, on the axis"), FMath::IsNearlyEqual(P.X, 5.0, 1e-6) && FMath::IsNearlyZero(P.Y) && FMath::IsNearlyZero(P.Z));
	TestFalse(TEXT("a ray parallel to the axis has no answer"), FTAGizmoMath::ClosestPointOnAxis(FVector(0, 5, 5), FVector::XAxisVector, FVector::ZeroVector, FVector::XAxisVector, P));
	TestFalse(TEXT("a zero direction has no answer"), FTAGizmoMath::ClosestPointOnAxis(FVector(0, 5, 5), FVector::ZeroVector, FVector::ZeroVector, FVector::XAxisVector, P));

	TestTrue(TEXT("ray meets the ground"), FTAGizmoMath::RayPlane(FVector(2, 4, 10), FVector(0, 0, -1), FVector::ZeroVector, FVector::ZAxisVector, P));
	TestTrue(TEXT("at (2, 4, 0)"), P.Equals(FVector(2, 4, 0), 1e-6));
	TestFalse(TEXT("parallel ray misses"), FTAGizmoMath::RayPlane(FVector(0, 0, 10), FVector::XAxisVector, FVector::ZeroVector, FVector::ZAxisVector, P));
	TestFalse(TEXT("a plane behind the ray is not hit"), FTAGizmoMath::RayPlane(FVector(0, 0, 10), FVector(0, 0, 1), FVector::ZeroVector, FVector::ZAxisVector, P));

	TestEqual(TEXT("snap 1.4 to 1"), FTAGizmoMath::Snap(1.4, 1.0), 1.0);
	TestEqual(TEXT("snap 1.6 to 2"), FTAGizmoMath::Snap(1.6, 1.0), 2.0);
	TestEqual(TEXT("snap -37 to 15 steps"), FTAGizmoMath::Snap(-37.0, 15.0), -30.0);
	TestEqual(TEXT("no step means free"), FTAGizmoMath::Snap(1.37, 0.0), 1.37);
	TestEqual(TEXT("free without modifiers"), FTAGizmoMath::SnapStepFor(ETAGizmoTool::Move, false, false), 0.0);
	TestEqual(TEXT("Ctrl move snaps to 1 m (100 cm)"), FTAGizmoMath::SnapStepFor(ETAGizmoTool::Move, true, false), 100.0);
	TestEqual(TEXT("Ctrl rotate snaps to 15 degrees"), FTAGizmoMath::SnapStepFor(ETAGizmoTool::Rotate, true, false), 15.0);
	TestEqual(TEXT("Ctrl scale snaps to 10 percent"), FTAGizmoMath::SnapStepFor(ETAGizmoTool::Scale, true, false), 10.0);
	TestEqual(TEXT("Shift is a tenth of the step"), FTAGizmoMath::SnapStepFor(ETAGizmoTool::Move, false, true), 10.0);

	TestEqual(TEXT("X to Y is +90"), FTAGizmoMath::SignedAngleDeg(FVector::XAxisVector, FVector::YAxisVector, FVector::ZAxisVector), 90.0, 1e-6);
	TestEqual(TEXT("Y to X is -90"), FTAGizmoMath::SignedAngleDeg(FVector::YAxisVector, FVector::XAxisVector, FVector::ZAxisVector), -90.0, 1e-6);
	TestEqual(TEXT("same direction is 0"), FTAGizmoMath::SignedAngleDeg(FVector::XAxisVector, FVector::XAxisVector, FVector::ZAxisVector), 0.0, 1e-6);

	const double S1 = FTAGizmoMath::ConstantScreenScale(1000.0, 60.0, 1080.0, 100.0);
	const double S2 = FTAGizmoMath::ConstantScreenScale(2000.0, 60.0, 1080.0, 100.0);
	TestEqual(TEXT("scale doubles with distance"), S2 / S1, 2.0, 1e-6);
	TestEqual(TEXT("a bad input gives 1"), FTAGizmoMath::ConstantScreenScale(-5.0, 60.0, 1080.0, 100.0), 1.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGizmoDragTest, "TwinArchitect.Gizmo.Drag",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAGizmoDragTest::RunTest(const FString& Parameters)
{
	const FVector Pivot(1000, 500, 0);
	const FVector Down(0, 0, -1);
	// Move along X: the first ray is above the pivot, the second 300 to the right and 200 off the axis in Y: only X counts.
	FTAGizmoDrag Drag;
	TestTrue(TEXT("begin"), Drag.Begin(ETAGizmoTool::Move, ETAGizmoAxis::X, Pivot, FVector(1000, 500, 800), Down));
	FVector Out;
	TestTrue(TEXT("update"), Drag.UpdateMove(FVector(1300, 700, 800), Down, 0.0, Out));
	TestTrue(TEXT("moved 300 along X only"), Out.Equals(FVector(1300, 500, 0), 1e-6));
	TestTrue(TEXT("with Ctrl it snaps to 100 cm"), Drag.UpdateMove(FVector(1349, 700, 800), Down, 100.0, Out) && Out.Equals(FVector(1300, 500, 0), 1e-6));
	// Plane handle: X and Y, never Z.
	FTAGizmoDrag Plane;
	TestTrue(TEXT("plane begin"), Plane.Begin(ETAGizmoTool::Move, ETAGizmoAxis::PlaneXY, Pivot, FVector(1000, 500, 800), Down));
	TestTrue(TEXT("plane update"), Plane.UpdateMove(FVector(1200, 900, 800), Down, 0.0, Out));
	TestTrue(TEXT("moved in the plane"), Out.Equals(FVector(1200, 900, 0), 1e-6));
	// Z axis (height): a side ray moving up lifts the pivot.
	FTAGizmoDrag Lift;
	TestTrue(TEXT("lift begin"), Lift.Begin(ETAGizmoTool::Move, ETAGizmoAxis::Z, Pivot, FVector(0, 500, 100), FVector(1, 0, 0)));
	TestTrue(TEXT("lift update"), Lift.UpdateMove(FVector(0, 500, 250), FVector(1, 0, 0), 0.0, Out));
	TestTrue(TEXT("lifted by 150, X and Y unchanged"), Out.Equals(FVector(1000, 500, 150), 1e-6));
	// The wrong update for the tool is refused.
	double Deg = 0.0;
	TestFalse(TEXT("a move drag is not a rotation"), Drag.UpdateRotate(FVector(0, 0, 800), Down, 0.0, Deg));
	// Rotate around Z: from +X of the pivot to +Y of it is +90 degrees; snapping to 15.
	FTAGizmoDrag Rot;
	TestTrue(TEXT("rotate begin"), Rot.Begin(ETAGizmoTool::Rotate, ETAGizmoAxis::Z, Pivot, Pivot + FVector(200, 0, 800), Down));
	TestTrue(TEXT("rotate update"), Rot.UpdateRotate(Pivot + FVector(0, 200, 800), Down, 0.0, Deg));
	TestEqual(TEXT("90 degrees"), Deg, 90.0, 1e-6);
	TestTrue(TEXT("rotate snapped"), Rot.UpdateRotate(Pivot + FVector(200, 40, 800), Down, 15.0, Deg));
	TestEqual(TEXT("11 degrees snaps to 15"), Deg, 15.0, 1e-6);
	// Scale: pulling 50 units along the axis is +50 percent.
	FTAGizmoDrag Sc;
	TestTrue(TEXT("scale begin"), Sc.Begin(ETAGizmoTool::Scale, ETAGizmoAxis::X, Pivot, FVector(1100, 500, 800), Down));
	double Factor = 0.0;
	TestTrue(TEXT("scale update"), Sc.UpdateScale(FVector(1150, 500, 800), Down, 0.0, Factor));
	TestEqual(TEXT("1.5x"), Factor, 1.5, 1e-6);
	TestTrue(TEXT("pulling far back never goes to zero or below"), Sc.UpdateScale(FVector(-5000, 500, 800), Down, 0.0, Factor) && Factor >= 0.01);
	// Hand and no axis never start; End stops a drag.
	FTAGizmoDrag Bad;
	TestFalse(TEXT("hand has no drag"), Bad.Begin(ETAGizmoTool::Hand, ETAGizmoAxis::X, Pivot, FVector(0, 0, 800), Down));
	TestFalse(TEXT("no axis, no drag"), Bad.Begin(ETAGizmoTool::Move, ETAGizmoAxis::None, Pivot, FVector(0, 0, 800), Down));
	Drag.End();
	TestFalse(TEXT("an ended drag is inactive"), Drag.UpdateMove(FVector(1300, 700, 800), Down, 0.0, Out));
	return true;
}
