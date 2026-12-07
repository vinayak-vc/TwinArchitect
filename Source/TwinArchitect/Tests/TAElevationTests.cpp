#include "Misc/AutomationTest.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/TAComponentActor.h"
#include "Components/TAComponentMeshBuilder.h"
#include "Components/TAComponentService.h"
#include "Components/TATerrainField.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Geo/TAElevationService.h"
#include "HAL/FileManager.h"
#include "Models/TAModelActor.h"
#include "Models/TAModelLibrary.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/TAModelTestKit.h"

// BT-52 follow-up (owner PIE): a garden, a plaza and models went underground. The ground is now sampled from ArcGIS
// elevation (UTAElevationService) on a grid under each component, and the components follow it.

namespace TAElevationTestsPrivate
{
	constexpr double Lat0 = 25.30;
	constexpr double Lon0 = 51.52;

	static double MetresPerDegLon() { return 111320.0 * FMath::Cos(FMath::DegreesToRadians(Lat0)); }

	/** The test map: east = +X, north = -Y (UE is left-handed), altitude in metres -> Z in cm. */
	static FVector TestGeoToWorld(const FTAGeoPoint& P)
	{
		return FVector((P.Lon - Lon0) * MetresPerDegLon() * 100.0, -(P.Lat - Lat0) * 110540.0 * 100.0, P.Alt * 100.0);
	}

	static FTAGeoPoint GeoAt(double EastM, double NorthM, double Alt = 0.0)
	{
		return { Lat0 + NorthM / 110540.0, Lon0 + EastM / MetresPerDegLon(), Alt };
	}

	/** A tilted plane with a 4 m hill at (30, 30) m: the ground is 5..9+ m, never flat. */
	static double HillAlt(double EastM, double NorthM)
	{
		const double R2 = FMath::Square(EastM - 30.0) + FMath::Square(NorthM - 30.0);
		return 5.0 + 0.02 * EastM + 4.0 * FMath::Exp(-R2 / (2.0 * 400.0));
	}

	static bool HillFunction(double Lat, double Lon, double& Alt)
	{
		Alt = HillAlt((Lon - Lon0) * MetresPerDegLon(), (Lat - Lat0) * 110540.0);
		return true;
	}

	/** Ground (cm) under a world XY (cm). */
	static double GroundCm(double X, double Y)
	{
		return HillAlt(X / 100.0, -Y / 100.0) * 100.0;
	}

	/** Lowest true ground (cm) in a square [0, SizeM]^2, by dense sampling. */
	static double LowestGroundCm(double SizeM)
	{
		double Lowest = TNumericLimits<double>::Max();
		for (double E = 0.0; E <= SizeM; E += 1.0)
		{
			for (double N = 0.0; N <= SizeM; N += 1.0)
			{
				Lowest = FMath::Min(Lowest, HillAlt(E, N) * 100.0);
			}
		}
		return Lowest;
	}

	static bool WorldVertices(const ATAComponentActor* Actor, TArray<FVector>& Out)
	{
		UDynamicMeshComponent* Component = Actor ? Actor->GetMeshComponent() : nullptr;
		const UE::Geometry::FDynamicMesh3* Mesh = Component ? Component->GetMesh() : nullptr;
		if (!Mesh)
		{
			return false;
		}
		const FTransform Transform = Actor->GetActorTransform();
		for (const int32 Vid : Mesh->VertexIndicesItr())
		{
			Out.Add(Transform.TransformPosition(FVector(Mesh->GetVertex(Vid))));
		}
		return Out.Num() > 0;
	}

	/** True if something solid is under the origin in the test world (an editor template floor would defeat the "unknown ground" cases). */
	static bool HasGroundCollision(UWorld* World)
	{
		FHitResult Hit;
		return World && World->LineTraceSingleByChannel(Hit, FVector(0, 0, 50000.0), FVector(0, 0, -200000.0), ECC_Visibility);
	}

	struct FElevationFixture
	{
		UWorld* World = nullptr;
		UTAComponentService* Service = nullptr;
		UTAElevationService* Elevation = nullptr;
		UGameInstance* GI = nullptr;
		UTAProjectSubsystem* Project = nullptr;
		bool bOk = false;

		FElevationFixture()
		{
			World = FAutomationEditorCommonUtils::CreateNewMap();
			Service = World ? World->GetSubsystem<UTAComponentService>() : nullptr;
			Elevation = World ? World->GetSubsystem<UTAElevationService>() : nullptr;
			if (!Service || !Elevation)
			{
				return;
			}
			GI = NewObject<UGameInstance>(GetTransientPackage());
			GI->Init();
			World->SetGameInstance(GI);
			Project = GI->GetSubsystem<UTAProjectSubsystem>();
			if (!Project)
			{
				return;
			}
			Project->NewProject();
			Service->SetGeoToWorldOverrideForTest(&TestGeoToWorld);
			bOk = true;
		}

		~FElevationFixture()
		{
			if (Elevation) { Elevation->SetElevationFunctionForTest(nullptr); }
			if (Service) { Service->SetGeoToWorldOverrideForTest(nullptr); }
			if (Project) { Project->NewProject(); }
			if (World) { World->SetGameInstance(nullptr); }
			if (GI) { GI->Shutdown(); }
		}
	};
}

// ---------------------------------------------------------------------------------------------
// Pure: the height grid
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTATerrainFieldTest, "TwinArchitect.Elevation.Field",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTATerrainFieldTest::RunTest(const FString& Parameters)
{
	// Grid shape.
	FTATerrainField Grid = FTATerrainField::MakeGrid(FVector2D(0, 0), FVector2D(40, 20), 4.0);
	TestTrue(TEXT("valid"), Grid.IsValid());
	TestEqual(TEXT("40 m / 4 m = 11 columns"), Grid.NumX, 11);
	TestEqual(TEXT("20 m / 4 m = 6 rows"), Grid.NumY, 6);
	TestEqual(TEXT("node count"), Grid.NodeCount(), 66);
	TestEqual(TEXT("node (10, 5) is at (40, 20)"), Grid.NodePosition(10, 5).X, 40.0, 1e-9);
	TestEqual(TEXT("node (10, 5) y"), Grid.NodePosition(10, 5).Y, 20.0, 1e-9);
	TestEqual(TEXT("heights start at zero"), Grid.MaxHeight(), 0.0, 1e-9);

	// A request finer than the minimum is lifted to it; NaN / negative are safe.
	TestEqual(TEXT("step is never below 4 m"), FTATerrainField::MakeGrid(FVector2D(0, 0), FVector2D(40, 20), 0.5).Step, FTATerrainField::MinStepM, 1e-9);
	TestEqual(TEXT("NaN step -> minimum"), FTATerrainField::MakeGrid(FVector2D(0, 0), FVector2D(40, 20), std::numeric_limits<double>::quiet_NaN()).Step, FTATerrainField::MinStepM, 1e-9);
	TestEqual(TEXT("negative step -> minimum"), FTATerrainField::MakeGrid(FVector2D(0, 0), FVector2D(40, 20), -9.0).Step, FTATerrainField::MinStepM, 1e-9);

	// Big component: never more than the node cap, and the grid still covers it.
	const FTATerrainField Big = FTATerrainField::MakeGrid(FVector2D(-2500, -2500), FVector2D(2500, 2500), 4.0);
	TestTrue(TEXT("a 5 km component stays within the node cap"), Big.NodeCount() <= FTATerrainField::MaxNodes);
	TestTrue(TEXT("the spacing grew"), Big.Step > 4.0);
	TestTrue(TEXT("and the grid still covers the bounds"), (Big.NumX - 1) * Big.Step >= 5000.0 - 1e-6 && (Big.NumY - 1) * Big.Step >= 5000.0 - 1e-6);

	// Degenerate bounds.
	const FTATerrainField Point = FTATerrainField::MakeGrid(FVector2D(3, 3), FVector2D(3, 3), 4.0);
	TestTrue(TEXT("a zero-size area still gives a valid 2 x 2 grid"), Point.IsValid() && Point.NumX == 2 && Point.NumY == 2);
	const FTATerrainField Inverted = FTATerrainField::MakeGrid(FVector2D(10, 10), FVector2D(0, 0), 4.0);
	TestTrue(TEXT("inverted bounds do not crash"), Inverted.IsValid());

	// Bilinear sampling on a ramp H = 0.5 * x.
	for (int32 Y = 0; Y < Grid.NumY; ++Y)
	{
		for (int32 X = 0; X < Grid.NumX; ++X)
		{
			Grid.Heights[Grid.NodeIndex(X, Y)] = static_cast<float>(0.5 * Grid.NodePosition(X, Y).X);
		}
	}
	TestEqual(TEXT("node value"), Grid.Sample(8.0, 4.0), 4.0, 1e-5);
	TestEqual(TEXT("between nodes"), Grid.Sample(10.0, 5.0), 5.0, 1e-5);
	TestEqual(TEXT("at the far edge"), Grid.Sample(40.0, 20.0), 20.0, 1e-5);
	TestEqual(TEXT("left of the grid clamps to the edge"), Grid.Sample(-100.0, 5.0), 0.0, 1e-5);
	TestEqual(TEXT("right of the grid clamps"), Grid.Sample(500.0, 5.0), 20.0, 1e-5);
	TestEqual(TEXT("min"), Grid.MinHeight(), 0.0, 1e-6);
	TestEqual(TEXT("max"), Grid.MaxHeight(), 20.0, 1e-6);

	// A bump in one node: bilinear peak and falloff.
	FTATerrainField Bump = FTATerrainField::MakeGrid(FVector2D(0, 0), FVector2D(8, 8), 4.0);
	Bump.Heights[Bump.NodeIndex(1, 1)] = 2.f;
	TestEqual(TEXT("bump peak"), Bump.Sample(4.0, 4.0), 2.0, 1e-5);
	TestEqual(TEXT("halfway down the bump"), Bump.Sample(6.0, 4.0), 1.0, 1e-5);
	TestEqual(TEXT("diagonal"), Bump.Sample(6.0, 6.0), 0.5, 1e-5);

	// An invalid field samples as 0 and has no extremes.
	const FTATerrainField Empty;
	TestFalse(TEXT("empty is invalid"), Empty.IsValid());
	TestEqual(TEXT("empty samples 0"), Empty.Sample(1, 1), 0.0, 1e-9);
	TestEqual(TEXT("empty min"), Empty.MinHeight(), 0.0, 1e-9);

	// Signature: equal fields match, a centimetre changes it, a sub-millimetre does not.
	FTATerrainField A = Grid;
	FTATerrainField B = Grid;
	TestEqual(TEXT("equal fields, equal signatures"), A.Signature(), B.Signature());
	B.Heights[5] += 0.01f;
	TestTrue(TEXT("a centimetre changes the signature"), A.Signature() != B.Signature());
	FTATerrainField C = Grid;
	C.Heights[5] += 0.0004f;
	TestEqual(TEXT("less than half a centimetre does not"), A.Signature(), C.Signature());
	return true;
}

// ---------------------------------------------------------------------------------------------
// Pure: world XY back to lat / lon
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGeoFrameTest, "TwinArchitect.Elevation.GeoFrame",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAGeoFrameTest::RunTest(const FString& Parameters)
{
	using namespace TAElevationTestsPrivate;
	const auto Project = [](const FTAGeoPoint& P, FVector& W) { W = TestGeoToWorld(P); return true; };

	const FTAGeoFrame Frame = FTAGeoFrame::Make(GeoAt(10.0, 20.0, 7.0), Project);
	if (!TestTrue(TEXT("frame is valid"), Frame.bValid)) { return false; }

	// Round trip at the reference and up to 2 km away: far below a millimetre.
	for (const FVector2D& Local : { FVector2D(0, 0), FVector2D(60, 60), FVector2D(-500, 300), FVector2D(2000, -2000) })
	{
		const FTAGeoPoint Expected = GeoAt(Local.X, Local.Y, 7.0);
		const FVector W = TestGeoToWorld(Expected);
		const FTAGeoPoint Got = Frame.At(W.X, W.Y);
		TestEqual(TEXT("latitude round trip"), Got.Lat, Expected.Lat, 1e-9);
		TestEqual(TEXT("longitude round trip"), Got.Lon, Expected.Lon, 1e-9);
		TestEqual(TEXT("altitude is the reference's"), Got.Alt, 7.0, 1e-9);
	}

	// A mapping that is unavailable or cannot be inverted gives an invalid frame that returns the reference.
	const FTAGeoFrame Unavailable = FTAGeoFrame::Make(GeoAt(0, 0), [](const FTAGeoPoint&, FVector&) { return false; });
	TestFalse(TEXT("unavailable mapping -> invalid"), Unavailable.bValid);
	const FTAGeoFrame Collapsed = FTAGeoFrame::Make(GeoAt(5, 5), [](const FTAGeoPoint&, FVector& W) { W = FVector(1, 2, 3); return true; });
	TestFalse(TEXT("a mapping that sends everything to one point cannot be inverted"), Collapsed.bValid);
	const FTAGeoPoint Fallback = Collapsed.At(100.0, 100.0);
	TestEqual(TEXT("invalid frame returns the reference (lat)"), Fallback.Lat, GeoAt(5, 5).Lat, 1e-12);
	TestEqual(TEXT("invalid frame returns the reference (lon)"), Fallback.Lon, GeoAt(5, 5).Lon, 1e-12);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Pure: draping a mesh on the field
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADrapeMeshTest, "TwinArchitect.Elevation.Drape",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTADrapeMeshTest::RunTest(const FString& Parameters)
{
	using Builder = FTAComponentMeshBuilder;
	const TArray<FVector2D> Square = { FVector2D(0, 0), FVector2D(40, 0), FVector2D(40, 40), FVector2D(0, 40) };

	// A ramp rising 0.1 m per metre east (0..4 m over the square).
	FTATerrainField Ramp = FTATerrainField::MakeGrid(FVector2D(0, 0), FVector2D(40, 40), 4.0);
	for (int32 Y = 0; Y < Ramp.NumY; ++Y)
	{
		for (int32 X = 0; X < Ramp.NumX; ++X)
		{
			Ramp.Heights[Ramp.NodeIndex(X, Y)] = static_cast<float>(0.1 * Ramp.NodePosition(X, Y).X);
		}
	}

	// Without a field the shapes are the old flat ones (12 triangles each for a 4-corner slab).
	const UE::Geometry::FDynamicMesh3 Flat = Builder::BuildAreaMesh(ETAComponentType::GardenPark, Square, 0.f);
	TestEqual(TEXT("flat garden slab: 12 triangles"), Flat.TriangleCount(), 12);

	// A garden on the ramp: many more triangles, closed, every vertex between the skirt and the top surface (walls split along
	// their diagonals have vertices in between, so the invariant is the range, not two exact heights).
	const UE::Geometry::FDynamicMesh3 Garden = Builder::BuildAreaMesh(ETAComponentType::GardenPark, Square, 0.f, &Ramp);
	TestTrue(TEXT("draped garden has many triangles"), Garden.TriangleCount() > 100);
	TestTrue(TEXT("and stays within the triangle cap"), Garden.TriangleCount() <= Builder::MaxDrapedTriangles + 64);
	TestTrue(TEXT("still a closed shell"), Garden.IsClosed());
	const double TopOffsetCm = (Builder::GardenSlabM + Builder::TerrainLiftM) * 100.0;      // 35 cm above the ground
	const double BottomOffsetCm = (Builder::TerrainLiftM - Builder::SlabSkirtM) * 100.0;    // 15 cm below it
	int32 Top = 0, Bottom = 0, Outside = 0;
	for (const int32 Vid : Garden.VertexIndicesItr())
	{
		const FVector3d V = Garden.GetVertex(Vid);
		const double Offset = V.Z - Ramp.Sample(V.X / 100.0, V.Y / 100.0) * 100.0;
		Top += FMath::IsNearlyEqual(Offset, TopOffsetCm, 0.5) ? 1 : 0;
		Bottom += FMath::IsNearlyEqual(Offset, BottomOffsetCm, 0.5) ? 1 : 0;
		Outside += (Offset < BottomOffsetCm - 0.5 || Offset > TopOffsetCm + 0.5) ? 1 : 0;
	}
	TestTrue(TEXT("a top surface 35 cm above the ground"), Top > 20);
	TestTrue(TEXT("a skirt 15 cm below it"), Bottom > 20);
	TestEqual(TEXT("no vertex is below the skirt or above the top"), Outside, 0);

	// The top surface really follows the ramp: its east edge is 4 m higher than its west edge.
	double WestZ = TNumericLimits<double>::Max(), EastZ = -TNumericLimits<double>::Max();
	for (const int32 Vid : Garden.VertexIndicesItr())
	{
		const FVector3d V = Garden.GetVertex(Vid);
		if (FMath::IsNearlyEqual(V.Z - Ramp.Sample(V.X / 100.0, V.Y / 100.0) * 100.0, TopOffsetCm, 0.5))
		{
			if (V.X < 1.0) { WestZ = FMath::Min(WestZ, V.Z); }
			if (V.X > 3999.0) { EastZ = FMath::Max(EastZ, V.Z); }
		}
	}
	TestEqual(TEXT("east edge is 4 m above the west edge"), EastZ - WestZ, 400.0, 1.0);

	// A plaza (slab + kerb) is draped the same way.
	const UE::Geometry::FDynamicMesh3 Plaza = Builder::BuildAreaMesh(ETAComponentType::Plaza, Square, 0.f, &Ramp);
	TestTrue(TEXT("draped plaza has many triangles"), Plaza.TriangleCount() > Garden.TriangleCount() / 2);
	double LowestPlaza = TNumericLimits<double>::Max();
	for (const int32 Vid : Plaza.VertexIndicesItr())
	{
		const FVector3d V = Plaza.GetVertex(Vid);
		LowestPlaza = FMath::Min(LowestPlaza, V.Z - Ramp.Sample(V.X / 100.0, V.Y / 100.0) * 100.0);
	}
	TestTrue(TEXT("no plaza vertex is more than the skirt below the ground"), LowestPlaza >= BottomOffsetCm - 0.5);

	// A building is not draped: a hidden foundation under the lowest ground, flat roof at the height.
	const UE::Geometry::FDynamicMesh3 Building = Builder::BuildAreaMesh(ETAComponentType::Building, Square, 30.f, &Ramp);
	TestEqual(TEXT("building keeps its 12 triangles"), Building.TriangleCount(), 12);
	const UE::Geometry::FAxisAlignedBox3d Bounds = Building.GetBounds();
	TestEqual(TEXT("foundation 1 m below the origin"), Bounds.Min.Z, -Builder::FoundationM * 100.0, 0.5);
	TestEqual(TEXT("roof at the height above the origin"), Bounds.Max.Z, 3000.0, 0.5);
	const UE::Geometry::FDynamicMesh3 FlatBuilding = Builder::BuildAreaMesh(ETAComponentType::Building, Square, 30.f);
	TestEqual(TEXT("without a field the building starts at the origin"), FlatBuilding.GetBounds().Min.Z, 0.0, 0.5);

	// DrapeMesh refuses an invalid field and leaves the mesh alone.
	UE::Geometry::FDynamicMesh3 Untouched = Builder::BuildAreaMesh(ETAComponentType::GardenPark, Square, 0.f);
	const int32 TrianglesBefore = Untouched.TriangleCount();
	const double TopBefore = Untouched.GetBounds().Max.Z;
	TestFalse(TEXT("invalid field refused"), Builder::DrapeMesh(Untouched, FTATerrainField(), 4.f, 0.f));
	TestEqual(TEXT("mesh untouched (triangles)"), Untouched.TriangleCount(), TrianglesBefore);
	TestEqual(TEXT("mesh untouched (height)"), Untouched.GetBounds().Max.Z, TopBefore, 1e-9);

	// A very large garden stops at the triangle cap instead of exploding.
	const TArray<FVector2D> Huge = { FVector2D(0, 0), FVector2D(3000, 0), FVector2D(3000, 3000), FVector2D(0, 3000) };
	FTATerrainField HugeField = FTATerrainField::MakeGrid(FVector2D(0, 0), FVector2D(3000, 3000), 4.0);
	UE::Geometry::FDynamicMesh3 HugeMesh = Builder::BuildAreaMesh(ETAComponentType::GardenPark, Huge, 0.f);
	Builder::DrapeMesh(HugeMesh, HugeField, 1.f, 0.f, 5000); // a 1 m edge on 3 km would be 18 million triangles
	TestTrue(TEXT("a huge component respects the triangle cap"), HugeMesh.TriangleCount() <= 5000 + 64);
	return true;
}

// ---------------------------------------------------------------------------------------------
// The elevation service
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAElevationServiceTest, "TwinArchitect.Elevation.Service",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAElevationServiceTest::RunTest(const FString& Parameters)
{
	using namespace TAElevationTestsPrivate;
	FElevationFixture F;
	if (!TestTrue(TEXT("world with the services"), F.bOk)) { return false; }
	UTAElevationService* E = F.Elevation;

	// The lattice: ~22 m between nodes, a point belongs to its nearest node.
	TestTrue(TEXT("points 1 m apart share a node"), UTAElevationService::MakeKey(25.30000, 51.52000) == UTAElevationService::MakeKey(25.300009, 51.520009));
	TestTrue(TEXT("points 44 m apart do not"), UTAElevationService::MakeKey(25.30000, 51.52000) != UTAElevationService::MakeKey(25.30040, 51.52000));
	double NodeLat = 0.0;
	double NodeLon = 0.0;
	UTAElevationService::KeyToLatLon(UTAElevationService::MakeKey(25.30003, 51.52004), NodeLat, NodeLon);
	TestTrue(TEXT("a node maps back to its own position"), FMath::IsNearlyEqual(NodeLat, 25.3, 1e-9) && FMath::IsNearlyEqual(NodeLon, 51.52, 1e-9));

	// A world without an ArcGIS map: nothing is known, and no monitor is created.
	double Alt = 0.0;
	TestFalse(TEXT("nothing known at the start"), E->TryGetGroundAlt(25.3, 51.52, Alt));
	TestFalse(TEXT("Request is false without a value"), E->Request(25.3, 51.52));
	TestEqual(TEXT("no monitor without a map"), E->GetMonitorCount(), 0);
	TestFalse(TEXT("bad latitude refused"), E->Request(999.0, 51.52));
	TestFalse(TEXT("NaN longitude refused"), E->Request(25.3, std::numeric_limits<double>::quiet_NaN()));
	TestFalse(TEXT("bad latitude has no value"), E->TryGetGroundAlt(-91.0, 0.0, Alt));
	TestTrue(TEXT("the status line says what it is"), E->DescribeStatus().Contains(TEXT("monitors")));

	// Values delivered by ArcGIS (the test hook behaves as a callback would).
	uint32 Changes = 0;
	const FDelegateHandle Handle = E->OnElevationChanged.AddLambda([&Changes]() { ++Changes; });
	const uint32 Revision0 = E->GetRevision();
	// One lattice cell is 4 nodes; a height inside it needs all four.
	// Four lattice nodes: 25.3000 / 25.3002 north, 51.5200 / 51.5202 east (the spacing is 2e-4 degrees).
	E->SetValueForTest(25.3000, 51.5200, 10.0);
	E->SetValueForTest(25.3002, 51.5200, 12.0);
	E->SetValueForTest(25.3000, 51.5202, 14.0);
	TestFalse(TEXT("three of four nodes: still unknown inside the cell"), E->TryGetGroundAlt(25.3001, 51.5201, Alt));
	TestFalse(TEXT("and Request says not known yet"), E->Request(25.3001, 51.5201));
	E->SetValueForTest(25.3002, 51.5202, 16.0);
	TestEqual(TEXT("four known nodes"), E->GetKnownCount(), 4);
	TestTrue(TEXT("a new value bumps the revision"), E->GetRevision() > Revision0);
	TestTrue(TEXT("on a node: that node's height"), E->TryGetGroundAlt(25.3000, 51.5200, Alt) && FMath::IsNearlyEqual(Alt, 10.0, 1e-6));
	TestTrue(TEXT("on the far node"), E->TryGetGroundAlt(25.3002, 51.5202, Alt) && FMath::IsNearlyEqual(Alt, 16.0, 1e-6));
	TestTrue(TEXT("the middle blends all four"), E->TryGetGroundAlt(25.3001, 51.5201, Alt) && FMath::IsNearlyEqual(Alt, 13.0, 1e-6));
	TestTrue(TEXT("a quarter of the way along latitude"), E->TryGetGroundAlt(25.30005, 51.5200, Alt) && FMath::IsNearlyEqual(Alt, 10.5, 1e-6));
	TestTrue(TEXT("Request now reports it known"), E->Request(25.3001, 51.5201));
	TestFalse(TEXT("a point in a cell nothing was delivered for is not known"), E->TryGetGroundAlt(25.3010, 51.52, Alt));

	// Tiny changes are not changes; real ones are.
	const uint32 Revision1 = E->GetRevision();
	E->SetValueForTest(25.3000, 51.5200, 10.02);
	TestEqual(TEXT("2 cm is below the threshold"), E->GetRevision(), Revision1);
	E->SetValueForTest(25.3000, 51.5200, 10.30);
	TestTrue(TEXT("30 cm is a change"), E->GetRevision() > Revision1);

	// The listener hears about it once, and not again until something changes.
	E->BroadcastIfChanged();
	TestEqual(TEXT("listener told once"), Changes, 1u);
	E->BroadcastIfChanged();
	TestEqual(TEXT("and not twice for the same change"), Changes, 1u);
	E->SetValueForTest(25.3000, 51.5200, 20.0);
	E->BroadcastIfChanged();
	TestEqual(TEXT("told again after a new change"), Changes, 2u);
	E->OnElevationChanged.Remove(Handle);

	// The test function replaces ArcGIS.
	E->SetElevationFunctionForTest([](double Lat, double Lon, double& A) { A = 42.0; return Lat > 25.31; });
	TestTrue(TEXT("function: known where it says so"), E->TryGetGroundAlt(25.32, 51.52, Alt) && FMath::IsNearlyEqual(Alt, 42.0));
	TestFalse(TEXT("function: unknown where it says so"), E->TryGetGroundAlt(25.30, 51.52, Alt));
	TestTrue(TEXT("Request follows the function"), E->Request(25.32, 51.52) && !E->Request(25.30, 51.52));
	E->SetElevationFunctionForTest([](double, double, double& A) { A = std::numeric_limits<double>::quiet_NaN(); return true; });
	TestFalse(TEXT("a NaN altitude is never accepted"), E->TryGetGroundAlt(25.3, 51.52, Alt));
	E->SetElevationFunctionForTest(nullptr);
	TestTrue(TEXT("restored: the delivered value is back"), E->TryGetGroundAlt(25.3, 51.52, Alt) && FMath::IsNearlyEqual(Alt, 20.0, 1e-6));
	return true;
}

// ---------------------------------------------------------------------------------------------
// In the scene: nothing goes underground
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAElevationPlacementTest, "TwinArchitect.Elevation.Placement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAElevationPlacementTest::RunTest(const FString& Parameters)
{
	using namespace TAElevationTestsPrivate;
	using Builder = FTAComponentMeshBuilder;
	FElevationFixture F;
	if (!TestTrue(TEXT("scene set up"), F.bOk)) { return false; }
	// Checked before anything is placed: our own actors would otherwise count as "ground collision".
	const bool bWorldHasGround = HasGroundCollision(F.World);
	F.Elevation->SetElevationFunctionForTest(&HillFunction);

	const TArray<FTAGeoPoint> Square60 = { GeoAt(0, 0), GeoAt(60, 0), GeoAt(60, 60), GeoAt(0, 60) };
	const double LowestCm = LowestGroundCm(60.0);
	TestTrue(TEXT("the test hill is not flat (its ground spans metres)"), HillAlt(30, 30) - HillAlt(0, 0) > 3.0);

	// ---- Garden: every top vertex above the true ground, the origin at the lowest ground ----
	const FGuid GardenId = F.Service->CreateFromDraw(ETAComponentType::GardenPark, Square60, false);
	const ATAComponentActor* Garden = F.Service->FindActor(GardenId);
	if (TestNotNull(TEXT("garden actor"), Garden))
	{
		TArray<FVector> Verts;
		TestTrue(TEXT("garden has vertices"), WorldVertices(Garden, Verts));
		TestTrue(TEXT("garden follows the ground (many triangles, not a flat slab)"), Garden->GetTriangleCount() > 100);
		TestEqual(TEXT("garden origin is the lowest ground under it"), Garden->GetActorLocation().Z, LowestCm, 15.0);
		// Offsets are measured against the TRUE ground; the mesh used a grid sampled every ~4 m, which differs from it by a few
		// centimetres on this hill. The top surface is 35 cm above the ground and the skirt reaches 15 cm below it.
		int32 TopVerts = 0, Buried = 0;
		double MaxOffset = -TNumericLimits<double>::Max();
		for (const FVector& V : Verts)
		{
			const double Offset = V.Z - GroundCm(V.X, V.Y);
			TopVerts += Offset >= 27.0 ? 1 : 0;
			Buried += Offset < -25.0 ? 1 : 0; // deeper than the skirt
			MaxOffset = FMath::Max(MaxOffset, Offset);
		}
		TestTrue(TEXT("garden has a top surface well above the ground"), TopVerts > 20 && MaxOffset >= 27.0);
		TestEqual(TEXT("no garden vertex is buried below its skirt"), Buried, 0);
		TestTrue(TEXT("garden trees stand on it"), Garden->GetTreeCount() > 20);
	}

	// ---- Plaza ----
	const FGuid PlazaId = F.Service->CreateFromDraw(ETAComponentType::Plaza, { GeoAt(100, 0), GeoAt(160, 0), GeoAt(160, 60), GeoAt(100, 60) }, false);
	if (const ATAComponentActor* Plaza = F.Service->FindActor(PlazaId))
	{
		TArray<FVector> Verts;
		WorldVertices(Plaza, Verts);
		int32 Buried = 0;
		for (const FVector& V : Verts)
		{
			Buried += (V.Z - GroundCm(V.X, V.Y)) < -25.0 ? 1 : 0;
		}
		TestEqual(TEXT("no plaza vertex is buried below its skirt"), Buried, 0);
		TestTrue(TEXT("plaza follows the ground"), Plaza->GetTriangleCount() > 100);
	}
	else
	{
		AddError(TEXT("no plaza actor"));
	}

	// ---- Building: foundation below the lowest ground, flat roof at the height ----
	const FGuid BuildingId = F.Service->CreateFromDraw(ETAComponentType::Building, Square60, false);
	if (const ATAComponentActor* Building = F.Service->FindActor(BuildingId))
	{
		TArray<FVector> Verts;
		WorldVertices(Building, Verts);
		double MinZ = TNumericLimits<double>::Max(), MaxZ = -TNumericLimits<double>::Max();
		for (const FVector& V : Verts)
		{
			MinZ = FMath::Min(MinZ, V.Z);
			MaxZ = FMath::Max(MaxZ, V.Z);
		}
		TestEqual(TEXT("building starts 1 m below the lowest ground"), MinZ, LowestCm - 100.0, 15.0);
		TestEqual(TEXT("roof is the default 30 m above the lowest ground"), MaxZ, LowestCm + 3000.0, 15.0);
		TestTrue(TEXT("the base is under the highest ground too (nothing floats)"), MinZ < HillAlt(30, 30) * 100.0);
	}
	else
	{
		AddError(TEXT("no building actor"));
	}

	// ---- Road over the hill: the ribbon rises with it ----
	const FGuid RoadId = F.Service->CreateFromDraw(ETAComponentType::Road, { GeoAt(0, 30), GeoAt(60, 30) }, false);
	if (const ATAComponentActor* Road = F.Service->FindActor(RoadId))
	{
		TArray<FVector> Verts;
		WorldVertices(Road, Verts);
		double MaxZ = -TNumericLimits<double>::Max();
		for (const FVector& V : Verts)
		{
			MaxZ = FMath::Max(MaxZ, V.Z);
		}
		TestTrue(TEXT("the road climbs the hill (its crest is metres above its start)"), MaxZ > HillAlt(0, 30) * 100.0 + 250.0);
	}
	else
	{
		AddError(TEXT("no road actor"));
	}

	// ---- A model: placed on the hill from a picked point that has no altitude (Alt 0) ----
	const FString Dir = TAModelTestKit::MakeTempDir(TEXT("ElevModel"));
	UTAModelLibrary* Library = F.GI->GetSubsystem<UTAModelLibrary>();
	if (TestNotNull(TEXT("library"), Library))
	{
		Library->SetRootDirOverride(Dir / TEXT("Models"));
		TAModelTestKit::FGlbSpec Spec;
		Spec.Meshes.Add(TAModelTestKit::MakeBox(FVector3f(2.f, 2.f, 2.f)));
		const FTAModelImportResult Imported = Library->ImportFile(TAModelTestKit::WriteTempFile(Dir, TEXT("Box.glb"), TAModelTestKit::BuildGlb(Spec)));
		if (TestTrue(TEXT("model import"), Imported.bOk))
		{
			const FGuid ModelId = F.Service->CreateModelFromDraw(Imported.Entry.Id, GeoAt(30, 30, 0.0), false);
			const ATAModelActor* Model = F.Service->FindModelActor(ModelId);
			if (TestNotNull(TEXT("model actor"), Model))
			{
				TestEqual(TEXT("the model stands on the hill, not at the picked altitude 0"), Model->GetActorLocation().Z, HillAlt(30, 30) * 100.0, 1.0);

				// ---- New elevation data (finer tiles loaded: the ground is 6 m higher) -> everything re-snaps ----
				const double ModelZBefore = Model->GetActorLocation().Z;
				const double GardenZBefore = Garden ? Garden->GetActorLocation().Z : 0.0;
				F.Elevation->SetElevationFunctionForTest([](double Lat, double Lon, double& A) { HillFunction(Lat, Lon, A); A += 6.0; return true; });
				F.Elevation->BroadcastIfChanged();
				TestEqual(TEXT("the model rose 6 m"), Model->GetActorLocation().Z - ModelZBefore, 600.0, 1.0);
				if (Garden)
				{
					TestEqual(TEXT("the garden rose 6 m"), Garden->GetActorLocation().Z - GardenZBefore, 600.0, 15.0);
				}
				F.Elevation->SetElevationFunctionForTest(&HillFunction);
				F.Elevation->BroadcastIfChanged();
				TestEqual(TEXT("and back down"), Model->GetActorLocation().Z, ModelZBefore, 1.0);
			}
		}
	}
	IFileManager::Get().DeleteDirectory(*Dir, false, true);

	// ---- Elevation not known (ArcGIS has not delivered yet): the old behaviour, no worse than before ----
	if (bWorldHasGround)
	{
		AddInfo(TEXT("the test world has ground collision at the origin: the 'unknown ground' cases are skipped"));
	}
	else
	{
		F.Elevation->SetElevationFunctionForTest([](double, double, double&) { return false; });
		const FGuid Unknown = F.Service->CreateFromDraw(ETAComponentType::GardenPark, { GeoAt(300, 0), GeoAt(340, 0), GeoAt(340, 40), GeoAt(300, 40) }, false);
		if (const ATAComponentActor* Flat = F.Service->FindActor(Unknown))
		{
			TestEqual(TEXT("unknown ground: the flat 12-triangle slab"), Flat->GetTriangleCount(), 12);
			TestEqual(TEXT("unknown ground: origin at the drawn altitude"), Flat->GetActorLocation().Z, 0.0, 0.5);
		}
		else
		{
			AddError(TEXT("no actor for the unknown-ground garden"));
		}

		// Only a sliver of the grid known (< 60 %): still the flat slab, never a lumpy half-loaded mesh.
		F.Elevation->SetElevationFunctionForTest([](double Lat, double Lon, double& A)
		{
			A = HillAlt((Lon - Lon0) * MetresPerDegLon(), (Lat - Lat0) * 110540.0);
			return (Lon - Lon0) * MetresPerDegLon() < 410.0; // the west ~10 % of a 400-440 m garden
		});
		const FGuid Partial = F.Service->CreateFromDraw(ETAComponentType::GardenPark, { GeoAt(400, 0), GeoAt(440, 0), GeoAt(440, 40), GeoAt(400, 40) }, false);
		if (const ATAComponentActor* Lumpy = F.Service->FindActor(Partial))
		{
			TestEqual(TEXT("a mostly unknown grid keeps the flat slab"), Lumpy->GetTriangleCount(), 12);
		}
	}
	return true;
}
