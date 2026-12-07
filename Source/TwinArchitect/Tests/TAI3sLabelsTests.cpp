#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Twin/TAI3sLabels.h"

// Esri's label scene layer read by the app itself: node pages, Draco geometry and label texts. The sample files in Tests/Data/i3s are
// one real node (1905950, about 8 labels in Doha West Bay) fetched from the public service.

namespace TAI3sTestsPrivate
{
	static FString Dir() { return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Tests/Data/i3s")); }
	static bool Load(const TCHAR* Name, TArray<uint8>& Out) { return FFileHelper::LoadFileToArray(Out, *(Dir() / Name)); }
	static const FTAI3sLabels::FNode* Find(const TArray<FTAI3sLabels::FNode>& Nodes, int32 Index)
	{
		return Nodes.FindByPredicate([Index](const FTAI3sLabels::FNode& N) { return N.Index == Index; });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAI3sSampleTest, "TwinArchitect.I3sLabels.RealNode", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAI3sSampleTest::RunTest(const FString& Parameters)
{
	using namespace TAI3sTestsPrivate;
	FString PageJson;
	if (!FFileHelper::LoadFileToString(PageJson, *(Dir() / TEXT("nodepage_sample.json")))) { AddInfo(TEXT("Sample files not present: skipped.")); return true; }
	TArray<FTAI3sLabels::FNode> Nodes;
	FString Error;
	if (!TestTrue(TEXT("the node page parses"), FTAI3sLabels::ParseNodePage(PageJson, Nodes, Error))) { AddError(Error); return false; }
	TestTrue(TEXT("a page holds up to 84 nodes"), Nodes.Num() > 0 && Nodes.Num() <= FTAI3sLabels::NodesPerPage);
	const FTAI3sLabels::FNode* N = Find(Nodes, 1905950);
	if (!TestNotNull(TEXT("the sample node is in its page"), N)) { return false; }
	TestEqual(TEXT("its page"), FTAI3sLabels::PageOf(1905950), 1905950 / 84);
	TestTrue(TEXT("it has a mesh with its resources"), N->bHasMesh && N->GeometryResource == 1905950 && N->AttributeResource == 1905950 && N->VertexCount == 8);
	TestTrue(TEXT("it is in Doha"), FMath::Abs(N->CentreLon - 51.5187) < 0.01 && FMath::Abs(N->CentreLat - 25.3095) < 0.01);
	TestEqual(TEXT("three children"), N->Children.Num(), 3);

	TArray<uint8> Geo, Attr;
	TestTrue(TEXT("sample geometry present"), Load(TEXT("node_1905950_geometry.draco"), Geo));
	TestTrue(TEXT("sample label attribute present"), Load(TEXT("node_1905950_attr_f0.bin"), Attr));
	TArray<FVector3f> Offsets;
	TArray<int32> Feature;
	if (!TestTrue(TEXT("the Draco geometry decodes"), FTAI3sLabels::DecodeGeometry(Geo, Offsets, Feature, Error))) { AddError(Error); return false; }
	TestEqual(TEXT("eight points"), Offsets.Num(), 8);
	TestEqual(TEXT("with a feature index each"), Feature.Num(), 8);
	TArray<FString> Labels;
	if (!TestTrue(TEXT("the labels read"), FTAI3sLabels::ParseLabelAttribute(Attr, 8, Labels, Error))) { AddError(Error); return false; }
	TestEqual(TEXT("eight labels"), Labels.Num(), 8);
	for (int32 I = 0; I < Offsets.Num(); ++I)
	{
		FTAGeoPoint P;
		const bool bOk = FTAI3sLabels::ToGeo(*N, Offsets[I], P);
		AddInfo(FString::Printf(TEXT("label %d: offset (%.6f, %.6f, %.2f) feature %d -> %.5f, %.5f alt %.1f  '%s'"), I, Offsets[I].X, Offsets[I].Y, Offsets[I].Z, Feature[I], P.Lat, P.Lon, P.Alt, I < Labels.Num() ? *Labels[I] : TEXT("")));
		TestTrue(TEXT("every label is a place on Earth"), bOk);
		// Whatever the unit of the offsets, the label must land inside the node's own bounds (a few hundred metres around the centre).
		if (bOk)
		{
			const double Dist = FTAI3sLabels::DistanceToNodeM(*N, P.Lat, P.Lon, 0.0);
			TestTrue(*FString::Printf(TEXT("label %d is within the node's bounds (%.0f m from its centre, radius %.0f m)"), I, Dist, N->RadiusM()), Dist <= N->RadiusM() * 1.5 + 50.0);
		}
		TestTrue(TEXT("and has text"), Labels.IsValidIndex(Feature[I]) && !Labels[Feature[I]].IsEmpty());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAI3sFormatTest, "TwinArchitect.I3sLabels.Formats", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAI3sFormatTest::RunTest(const FString& Parameters)
{
	FString Error;
	// Node pages.
	TArray<FTAI3sLabels::FNode> Nodes;
	TestTrue(TEXT("a small page parses"), FTAI3sLabels::ParseNodePage(TEXT(R"({"nodes":[
		{"index":5,"lodThreshold":1.0,"obb":{"center":[51.5,25.3,2.0],"halfSize":[100,50,5],"quaternion":[0,0,0,1]},"children":[11,12],"mesh":{"geometry":{"definition":0,"resource":5,"vertexCount":3,"featureCount":3},"attribute":{"resource":5}}},
		{"index":6,"obb":{"center":[200.0,25.3,2.0],"halfSize":[100,50,5]}},
		{"index":7,"obb":{"center":[51.5,25.3,2.0],"halfSize":[100,"x",5]}},
		{"index":-3,"obb":{"center":[51.5,25.3,2.0],"halfSize":[1,1,1]}},
		{"index":8,"obb":{"center":[51.6,25.4,0],"halfSize":[10,10,1]}},
		"junk", null, 4
	]})"), Nodes, Error));
	TestEqual(TEXT("two good nodes: bad longitude, bad number, negative index and junk are dropped"), Nodes.Num(), 2);
	if (Nodes.Num() == 2)
	{
		TestTrue(TEXT("node 5 has its children and mesh"), Nodes[0].Index == 5 && Nodes[0].Children.Num() == 2 && Nodes[0].bHasMesh && Nodes[0].VertexCount == 3);
		TestTrue(TEXT("node 8 has no mesh and no children"), Nodes[1].Index == 8 && !Nodes[1].bHasMesh && Nodes[1].Children.Num() == 0);
		TestEqual(TEXT("the radius is the longest half size"), Nodes[0].RadiusM(), 100.0);
	}
	TestFalse(TEXT("not JSON"), FTAI3sLabels::ParseNodePage(TEXT("nope"), Nodes, Error));
	TestFalse(TEXT("no nodes list"), FTAI3sLabels::ParseNodePage(TEXT("{\"a\":1}"), Nodes, Error));
	TestFalse(TEXT("empty"), FTAI3sLabels::ParseNodePage(TEXT(""), Nodes, Error));

	// Label attribute: build one by hand.
	auto Build = [](const TArray<FString>& Texts, bool bBreak)
	{
		TArray<TArray<uint8>> Enc;
		uint32 Total = 0;
		for (const FString& T : Texts) { FTCHARToUTF8 U(*T); TArray<uint8> B; B.Append(reinterpret_cast<const uint8*>(U.Get()), U.Length()); B.Add(0); Total += B.Num(); Enc.Add(B); }
		TArray<uint8> Out;
		auto Put = [&Out](uint32 V) { Out.Append(reinterpret_cast<const uint8*>(&V), 4); };
		Put(Texts.Num()); Put(bBreak ? Total + 5 : Total);
		for (const TArray<uint8>& B : Enc) { Put(B.Num()); }
		for (const TArray<uint8>& B : Enc) { Out.Append(B); }
		return Out;
	};
	TArray<FString> Out;
	TestTrue(TEXT("labels read, incl. non-ASCII"), FTAI3sLabels::ParseLabelAttribute(Build({ TEXT("Olympic Tower"), TEXT("  Spaced\tname  "), FString(TEXT("برج"))}, false), 3, Out, Error) && Out.Num() == 3);
	if (Out.Num() == 3) { TestTrue(TEXT("cleaned and the Arabic kept"), Out[0] == TEXT("Olympic Tower") && Out[1] == TEXT("Spaced name") && Out[2].Len() == 3); }
	TestFalse(TEXT("a wrong expected count is refused"), FTAI3sLabels::ParseLabelAttribute(Build({ TEXT("A") }, false), 2, Out, Error));
	TestFalse(TEXT("sizes that do not add up are refused"), FTAI3sLabels::ParseLabelAttribute(Build({ TEXT("A"), TEXT("B") }, true), 2, Out, Error));
	TestFalse(TEXT("too short"), FTAI3sLabels::ParseLabelAttribute(TArray<uint8>{ 1, 2, 3 }, -1, Out, Error));
	TArray<uint8> Huge; Huge.SetNumZeroed(8); uint32 Big = 4000000000u; FMemory::Memcpy(Huge.GetData(), &Big, 4);
	TestFalse(TEXT("an absurd count is refused (no allocation bomb)"), FTAI3sLabels::ParseLabelAttribute(Huge, -1, Out, Error));
	TestTrue(TEXT("an empty list is fine"), FTAI3sLabels::ParseLabelAttribute(Build({}, false), 0, Out, Error) && Out.Num() == 0);

	// Draco: garbage is refused, never crashes.
	TArray<FVector3f> Offs; TArray<int32> Feat;
	TestFalse(TEXT("random bytes are not Draco"), FTAI3sLabels::DecodeGeometry(TArray<uint8>{ 'N','O','T','D','R','A','C','O',1,2,3,4,5,6,7,8,9,10 }, Offs, Feat, Error));
	TestFalse(TEXT("too short"), FTAI3sLabels::DecodeGeometry(TArray<uint8>{ 'D','R','A','C','O' }, Offs, Feat, Error));
	TArray<uint8> Cut = { 'D','R','A','C','O',2,2,1,0,0,0,0,0,0,0,0,0,0,0,0 };
	TestFalse(TEXT("a truncated Draco header is refused"), FTAI3sLabels::DecodeGeometry(Cut, Offs, Feat, Error));

	// Choosing nodes.
	FTAI3sLabels::FNode Node; Node.CentreLon = 51.5; Node.CentreLat = 25.3; Node.HalfSizeM[0] = 1000.0; Node.Children = { 1, 2 };
	TestTrue(TEXT("a camera close to a node refines it"), FTAI3sLabels::ShouldRefine(Node, 25.3, 51.5, 500.0));
	TestFalse(TEXT("a camera far away does not"), FTAI3sLabels::ShouldRefine(Node, 25.5, 51.5, 500.0));
	FTAI3sLabels::FNode Leaf = Node; Leaf.Children.Reset();
	TestFalse(TEXT("a node without children cannot be refined"), FTAI3sLabels::ShouldRefine(Leaf, 25.3, 51.5, 500.0));
	TestTrue(TEXT("a node near the camera is relevant"), FTAI3sLabels::IsNodeRelevant(Node, 25.3, 51.5, 500.0, 4500.0));
	TestFalse(TEXT("a node 100 km away is not"), FTAI3sLabels::IsNodeRelevant(Node, 26.3, 51.5, 500.0, 4500.0));
	TestTrue(TEXT("distance includes the camera height"), FTAI3sLabels::DistanceToNodeM(Node, 25.3, 51.5, 3000.0) > 2999.0);
	FTAGeoPoint G;
	TestFalse(TEXT("an offset that leaves the Earth is refused"), FTAI3sLabels::ToGeo(Node, FVector3f(1.0e9f, 0.f, 0.f), G));
	TestTrue(TEXT("an offset is metres east / north / up"), FTAI3sLabels::ToGeo(Node, FVector3f(100.f, -100.f, 3.f), G)
		&& FMath::IsNearlyEqual(G.Lat, 25.3 - 100.0 / 111320.0, 1e-7) && FMath::IsNearlyEqual(G.Lon, 51.5 + 100.0 / (111320.0 * FMath::Cos(FMath::DegreesToRadians(25.3))), 1e-7) && FMath::IsNearlyEqual(G.Alt, 3.0, 1e-3));
	TestFalse(TEXT("NaN is refused"), FTAI3sLabels::ToGeo(Node, FVector3f(std::numeric_limits<float>::quiet_NaN(), 0.f, 0.f), G));
	return true;
}

#include "Twin/TABuildingNamesService.h"

// Which nodes the camera needs, on a small synthetic tree: root 0 (20 km) with children 1 (near Doha) and 2 (far away); node 1 has leaves 3 and 4.
namespace TAI3sCutTestsPrivate
{
	static FTAI3sLabels::FNode Node(int32 Index, double Lon, double Lat, double Radius, TArray<int32> Children)
	{
		FTAI3sLabels::FNode N; N.Index = Index; N.CentreLon = Lon; N.CentreLat = Lat; N.HalfSizeM[0] = Radius; N.Children = MoveTemp(Children); N.bHasMesh = true; N.GeometryResource = Index; N.AttributeResource = Index; N.VertexCount = 3;
		return N;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAI3sCutTest, "TwinArchitect.I3sLabels.Cut", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAI3sCutTest::RunTest(const FString& Parameters)
{
	using namespace TAI3sCutTestsPrivate;
	TMap<int32, FTAI3sLabels::FNode> Tree;
	Tree.Add(0, Node(0, 51.5, 25.3, 20000.0, { 1, 2 }));
	Tree.Add(1, Node(1, 51.52, 25.31, 1500.0, { 3, 4 }));
	Tree.Add(2, Node(2, 52.5, 26.3, 1500.0, {}));
	Tree.Add(3, Node(3, 51.515, 25.308, 400.0, {}));
	Tree.Add(4, Node(4, 51.525, 25.312, 400.0, {}));
	TSet<int32> Loaded;
	TMap<int32, int32> Levels;
	auto Cut = [&](double Lat, double Lon, double Alt, int32 Max = 80)
	{
		return FTAI3sLabels::SelectCut([&Tree](int32 I) { return Tree.Find(I); }, [&Loaded](int32 I) { return Loaded.Contains(I); }, Levels, Lat, Lon, Alt, 5000.0, Max);
	};

	// High above: the root only (the camera is not near any node's size), and it is asked for.
	FTAI3sLabels::FCut C = Cut(25.3, 51.5, 80000.0);
	TestTrue(TEXT("from far away only the root is needed"), C.Selected.Num() == 0 || (C.Selected.Num() == 1 && C.Selected[0] == 0));
	// Low over node 1: refine root -> node 1 -> leaves; nothing loaded yet, so the parents stay and the children are asked for.
	C = Cut(25.31, 51.52, 300.0);
	TestTrue(TEXT("nothing loaded: the labels needed are asked for"), C.NeedNodes.Num() > 0);
	TestTrue(TEXT("and no node is skipped for lack of a page"), C.NeedPages.Num() == 0);
	Loaded = { 0, 1, 2, 3, 4 };
	C = Cut(25.31, 51.52, 300.0);
	TestTrue(TEXT("everything loaded: the leaves replace their parent"), C.Selected.Contains(3) && C.Selected.Contains(4) && !C.Selected.Contains(1) && !C.Selected.Contains(0));
	TestEqual(TEXT("the node far away is out of range"), C.Selected.Contains(2), false);
	TestEqual(TEXT("depth is recorded while walking down"), Levels.FindRef(3), 2);
	TestEqual(TEXT("nothing more to fetch"), C.NeedNodes.Num(), 0);
	// A leaf not loaded yet: its parent keeps showing and the leaf is asked for.
	Loaded.Remove(4);
	C = Cut(25.31, 51.52, 300.0);
	TestTrue(TEXT("a missing leaf keeps the parent on screen (no gap while flying in)"), C.Selected.Contains(1) && !C.Selected.Contains(3));
	TestTrue(TEXT("and the missing leaf is asked for"), C.NeedNodes.Contains(4));
	// A node whose page is not loaded.
	Tree.Remove(1);
	C = Cut(25.31, 51.52, 300.0);
	TestTrue(TEXT("a missing page is asked for"), C.NeedPages.Contains(FTAI3sLabels::PageOf(1)));
	TestFalse(TEXT("and an unknown node is never selected"), C.Selected.Contains(1));
	// Cap and order.
	Tree.Add(1, Node(1, 51.52, 25.31, 1500.0, { 3, 4 }));
	Loaded = { 0, 1, 2, 3, 4 };
	C = Cut(25.31, 51.52, 300.0, 1);
	TestEqual(TEXT("at most the cap"), C.Selected.Num(), 1);
	const FTAI3sLabels::FCut All = Cut(25.31, 51.52, 300.0);
	if (All.Selected.Num() >= 2)
	{
		TestTrue(TEXT("nearest first"), FTAI3sLabels::DistanceToNodeM(Tree[All.Selected[0]], 25.31, 51.52, 300.0) <= FTAI3sLabels::DistanceToNodeM(Tree[All.Selected[1]], 25.31, 51.52, 300.0));
	}
	// A cycle in the data cannot loop forever.
	Tree[3].Children = { 1 };
	Tree[1].Children = { 3, 4 };
	Cut(25.31, 51.52, 300.0);
	TestTrue(TEXT("a looped tree ends"), true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAI3sStoreTest, "TwinArchitect.I3sLabels.Store", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAI3sStoreTest::RunTest(const FString& Parameters)
{
	UTABuildingNamesService* S = NewObject<UTABuildingNamesService>(GetTransientPackage());
	auto L = [](const TCHAR* T, double Lat, double Lon, int32 Level) { FTAI3sLabels::FLabel X; X.Text = T; X.Point = { Lat, Lon, 0.0 }; X.Level = Level; return X; };
	TestEqual(TEXT("empty texts are dropped and the same label twice is one"), S->StoreNodeLabels(7, { L(TEXT("Corniche"), 25.30, 51.52, 3), L(TEXT("corniche"), 25.30001, 51.52001, 3), L(TEXT(""), 25.3, 51.5, 3), L(TEXT("Law Courts"), 25.314, 51.519, 3) }), 2);
	TestEqual(TEXT("one node held"), S->GetLoadedNodeCount(), 1);
	TestEqual(TEXT("storing the same node again replaces it, not adds"), S->StoreNodeLabels(7, { L(TEXT("Only one"), 25.3, 51.5, 3) }), 1);
	TestEqual(TEXT("still one node"), S->GetLoadedNodeCount(), 1);
	S->StoreNodeLabels(8, { L(TEXT("Another"), 25.31, 51.51, 4) });
	TestEqual(TEXT("two nodes"), S->GetLoadedNodeCount(), 2);
	TestEqual(TEXT("nothing is requested outside a running game"), S->GetRequestsInFlight(), 0);
	TestFalse(TEXT("and nothing is streamed yet"), S->IsUsingStreamedLabels());
	return true;
}

// The top nodes of the tree have their centre deep inside the Earth: a flat lat / lon distance called the whole world "far" and nothing streamed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAI3sRootTest, "TwinArchitect.I3sLabels.RootNode", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTAI3sRootTest::RunTest(const FString& Parameters)
{
	FTAI3sLabels::FNode Root; // the real root of the labels layer
	Root.CentreLon = -85.95558; Root.CentreLat = -3.68291; Root.CentreAltM = -5032629.996;
	Root.HalfSizeM[0] = 10705991.0; Root.HalfSizeM[1] = 9624330.0; Root.HalfSizeM[2] = 9046521.0;
	Root.Children = { 1, 2, 3, 4 };
	TestTrue(TEXT("a camera over Doha is inside the root's range"), FTAI3sLabels::IsNodeRelevant(Root, 25.3195, 51.528, 600.0, 5000.0));
	TestTrue(TEXT("and so is a camera over Lima"), FTAI3sLabels::IsNodeRelevant(Root, -12.05, -77.04, 600.0, 5000.0));
	TestTrue(TEXT("the root is refined when the camera is low over the Earth"), FTAI3sLabels::ShouldRefine(Root, 25.3195, 51.528, 600.0));
	FTAI3sLabels::FNode Small; Small.CentreLon = 51.52; Small.CentreLat = 25.31; Small.HalfSizeM[0] = 500.0;
	TestTrue(TEXT("a small node on the other side of the Earth is far"), !FTAI3sLabels::IsNodeRelevant(Small, -25.3, -128.5, 600.0, 5000.0));
	TestTrue(TEXT("a small node 2 km away is in range"), FTAI3sLabels::IsNodeRelevant(Small, 25.31, 51.5, 600.0, 5000.0));
	return true;
}
