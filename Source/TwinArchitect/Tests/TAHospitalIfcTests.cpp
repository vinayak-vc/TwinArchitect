#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "HAL/PlatformTime.h"
#include "Semantic/TAIfcImport.h"
#include "Semantic/TAIfcParser.h"
#include "Semantic/TAOntology.h"
#include "Semantic/TASemanticTools.h"
#include "UI/TAScreenControls.h"

// The real King Khalid Hospital twin export (the reference model of the feature video). The files live outside the repo, so every test
// here skips with a note when they are not there. They run the same steps the Semantic Mapper runs: read, import, auto-tag, graph, viewer.

namespace TAHospitalTestsPrivate
{
	static FString HospitalDir() { return TEXT("D:/GISProject/Hospital Twin-20261207T060832Z-1-001/Hospital Twin/IFC/"); }
	static const TCHAR* const Files[] =
	{
		TEXT("KKH-PSHSC_HospitalTwin_01_Exterior-and-Site.ifc"),
		TEXT("KKH-PSHSC_HospitalTwin_02_Floors-from-CAD-plans.ifc"),
		TEXT("KKH-PSHSC_HospitalTwin_03_Services-and-Devices.ifc"),
		TEXT("KKH-PSHSC_HospitalTwin_04_Walk-Interiors.ifc"),
		TEXT("KKH-PSHSC_HospitalTwin_00_Complete.ifc"),
	};
}

using namespace TAHospitalTestsPrivate;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAHospitalFilesTest, "TwinArchitect.Hospital.AllFilesRead", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAHospitalFilesTest::RunTest(const FString& Parameters)
{
	int32 Ran = 0;
	for (const TCHAR* File : Files)
	{
		const FString Path = HospitalDir() + File;
		if (!FPaths::FileExists(Path)) { AddInfo(FString::Printf(TEXT("%s is not there: skipped."), File)); continue; }
		++Ran;
		const FTAIfcResult R = FTAIfcParser::ParseFile(Path);
		if (!TestTrue(*FString::Printf(TEXT("%s reads (%s)"), File, *R.Error), R.bOk)) { continue; }
		AddInfo(FString::Printf(TEXT("%s: %.1f MB, elements=%d, noGeometry=%d, tris=%lld, parse=%.1fs mesh=%.1fs, storeys=%d"), File, R.FileBytes / 1048576.0,
			R.Model.Elements.Num(), R.Model.ElementsWithoutGeometry, R.Model.TotalTriangles, R.ParseSeconds, R.MeshSeconds, R.Model.Storeys.Num()));
		TestTrue(*FString::Printf(TEXT("%s has elements"), File), R.Model.Elements.Num() > 0);
		TestTrue(*FString::Printf(TEXT("%s has valid bounds"), File), R.Model.Bounds.IsValid && !R.Model.Bounds.GetSize().ContainsNaN());
		TestTrue(*FString::Printf(TEXT("%s reads within the 20 s target"), File), R.ParseSeconds + R.MeshSeconds < 20.0);
		TestFalse(*FString::Printf(TEXT("%s: every element has a global id and a class"), File),
			R.Model.Elements.ContainsByPredicate([](const FTAIfcElement& E) { return E.GlobalId.IsEmpty() || E.IfcClass.IsEmpty(); }));
	}
	if (Ran == 0) { AddInfo(TEXT("No hospital file found: nothing was checked.")); }
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAHospitalMapperFlowTest, "TwinArchitect.Hospital.MapperFlow", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAHospitalMapperFlowTest::RunTest(const FString& Parameters)
{
	const FString Path = HospitalDir() + TEXT("KKH-PSHSC_HospitalTwin_00_Complete.ifc");
	if (!FPaths::FileExists(Path)) { AddInfo(TEXT("The complete hospital IFC is not there: skipped.")); return true; }
	const TSharedPtr<const FTAOntology> Ontology = FTAOntology::GetShared();
	if (!TestTrue(TEXT("ontology"), Ontology.IsValid())) { return false; }

	// Import: builds the building and category assets, as "Load IFC" does.
	const FTAIfcImportResult Imp = FTAIfcImport::ImportFile(Path);
	if (!TestTrue(*FString::Printf(TEXT("import (%s)"), *Imp.Error), Imp.bOk) || !TestTrue(TEXT("model"), Imp.Model.IsValid())) { return false; }
	FTASemanticStore Store;
	FTAIfcImport::ApplyToStore(Imp, Store);
	AddInfo(FString::Printf(TEXT("assets=%d categories=%d relationships=%d elements=%d"), Store.Assets.Num(), Imp.Categories.Num(), Store.Relationships.Num(), Imp.Model->Elements.Num()));
	TestTrue(TEXT("the building and its categories became assets"), Store.Assets.Num() >= 1 + Imp.Categories.Num());

	// Auto-tagging.
	const FTAAutoTagReport Report = FTAAutoTagger::Run(Store, *Ontology);
	int32 Tagged = 0, Total = 0;
	FTAAutoTagger::CountTagged(Store, Tagged, Total);
	AddInfo(FString::Printf(TEXT("tagged %d of %d, unclassified elements=%d"), Tagged, Total, Report.ElementsUnclassified));
	TestEqual(TEXT("everything is tagged"), Tagged, Total);

	// The relationships graph: centred, every node clickable.
	FTARelationshipGraph Graph;
	Graph.Build(Store);
	Graph.Layout();
	TestTrue(TEXT("the graph has nodes and edges"), Graph.GetNodes().Num() > 1 && Graph.GetEdges().Num() > 0);
	UTAGraphView* View = NewObject<UTAGraphView>(GetTransientPackage());
	View->SetChartSize(900.f, 600.f);
	View->SetGraph(MakeShared<FTARelationshipGraph>(Graph), INDEX_NONE, INDEX_NONE);
	FBox2D All(ForceInit);
	for (int32 I = 0; I < Graph.GetNodes().Num(); ++I) { All += View->GetNodeRect(I); }
	TestTrue(TEXT("the whole graph is inside the canvas"), All.Min.X >= 0.0 && All.Min.Y >= 0.0 && All.Max.X <= 900.0 && All.Max.Y <= 600.0);
	const FVector2D Mid = All.GetCenter();
	TestTrue(TEXT("the graph is centred in the canvas"), FMath::Abs(Mid.X - 450.0) < 40.0 && FMath::Abs(Mid.Y - 300.0) < 40.0);
	int32 Misses = 0;
	for (int32 I = 0; I < Graph.GetNodes().Num(); ++I)
	{
		const int32 Hit = View->HitNode(View->GetNodeRect(I).GetCenter());
		if (Hit == INDEX_NONE) { ++Misses; }
		else
		{
			// where pills overlap the nearest centre wins, so clicking a centre must hit that very node
			TestEqual(*FString::Printf(TEXT("clicking the centre of node %d chooses it"), I), Hit, I);
		}
	}
	TestEqual(TEXT("every node can be clicked"), Misses, 0);
	TestEqual(TEXT("empty space chooses nothing"), View->HitNode(FVector2D(-50.0, -50.0)), static_cast<int32>(INDEX_NONE));

	// The 3D viewer: the orbit centre is in the building, Fit sees the building, panning moves the look-at point.
	FTAIfcViewerState V;
	V.SetModel(Imp.Model);
	const FBox& B = Imp.Model->Bounds;
	const FVector Focus = V.GetFocusCenter();
	AddInfo(FString::Printf(TEXT("bounds %.0f x %.0f x %.0f m, focus %.1f,%.1f,%.1f, focus radius %.0f m, bounds centre %.1f,%.1f,%.1f"), B.GetSize().X, B.GetSize().Y, B.GetSize().Z,
		Focus.X, Focus.Y, Focus.Z, V.GetFocusRadius(), B.GetCenter().X, B.GetCenter().Y, B.GetCenter().Z));
	TestTrue(TEXT("the focus point is inside the bounds"), B.ExpandBy(1.0).IsInside(Focus));
	TestTrue(TEXT("the focus radius does not exceed the bounds"), V.GetFocusRadius() <= B.GetSize().Size() * 0.5 + 1.0);
	TestTrue(TEXT("the camera orbits the focus point"), FMath::Abs(FVector::Distance(V.GetCameraPosition(), V.GetTarget()) - V.GetDistance()) < 1e-6);
	const FVector T0 = V.GetTarget();
	V.Orbit(90.0, 10.0);
	TestTrue(TEXT("orbiting keeps the look-at point"), V.GetTarget().Equals(T0, 1e-6));
	V.Pan(0.1, 0.0);
	TestFalse(TEXT("panning moves the look-at point"), V.GetTarget().Equals(T0, 1e-3));
	V.Fit();
	TestTrue(TEXT("Fit re-centres"), V.GetTarget().Equals(T0, 1e-6));

	// Picking the middle of the picture finds an element, as a click does.
	UTAIfcPreviewView* Preview = NewObject<UTAIfcPreviewView>(GetTransientPackage());
	Preview->SetChartSize(900.f, 560.f);
	Preview->SetViewer(MakeShared<FTAIfcViewerState>(V));
	FVector O, D;
	Preview->MakeRay(FVector2D(450.0, 280.0), O, D);
	const int32 Hit = V.PickElement(O, D);
	AddInfo(FString::Printf(TEXT("a click in the middle of the picture selects element %d"), Hit));
	TestTrue(TEXT("a click in the middle of the building selects an element"), Hit != INDEX_NONE);
	return true;
}
