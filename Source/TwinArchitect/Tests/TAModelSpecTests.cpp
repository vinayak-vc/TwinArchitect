#include "Misc/AutomationTest.h"
#include "Algo/Reverse.h"
#include "AI/TAAiModelRunner.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/MultiLineEditableTextBox.h"
#include "Components/UniformGridPanel.h"
#include "UI/TAPanelAiBuilder.h"
#include "AI/TAModelSpec.h"
#include "AI/TAProviderChain.h"
#include "Core/TASettingsSubsystem.h"
#include "Tests/TATestIsolation.h"
#include "Components/TAComponentService.h"
#include "Core/TAProjectSubsystem.h"
#include "Demo/TADemoPreset.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Models/TAGltfParser.h"
#include "Models/TAModelLibrary.h"
#include "Models/TAModelSceneBuilder.h"
#include "Models/TAModelSpecCompiler.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/TAModelTestKit.h"

// BT-121: the AI Builder's part-assembly models and scenes - JSON parsing and limits, the deterministic compiler,
// the template fallback, library import and placement round the site pin.

namespace TAModelSpecTestsPrivate
{
	static FTAModelPart MakePart(ETAPartShape Shape)
	{
		FTAModelPart P;
		P.Shape = Shape;
		P.Size = FVector(4.0, 3.0, 2.0);
		P.Radius = 1.5f;
		P.Height = 3.f;
		P.Segments = 8;
		P.Sides = 5;
		return P;
	}

	static FTAModelSpec OnePart(const FTAModelPart& Part)
	{
		FTAModelSpec S;
		S.Name = TEXT("Test");
		S.Materials.Add(FTAModelMaterialSpec());
		S.Parts.Add(Part);
		return S;
	}

	static const TCHAR* GoodModelJson =
		TEXT("{\"name\":\"Kiosk\",\"materials\":[{\"name\":\"wall\",\"color\":\"#E8DCC8\"},{\"name\":\"roof\",\"color\":\"#AA3322\"}],\"parts\":["
			 "{\"shape\":\"box\",\"material\":0,\"pos\":[0,0,0],\"size\":[4,3,2]},"
			 "{\"shape\":\"cone\",\"material\":1,\"pos\":[0,3,0],\"radius\":2.5,\"height\":1.5}]}");

	/** Equirectangular stand-in for the ArcGIS mapping (no map in headless tests). */
	static FVector TestGeoToWorld(const FTAGeoPoint& P)
	{
		constexpr double Lat0 = 25.30;
		constexpr double Lon0 = 51.52;
		return FVector((P.Lon - Lon0) * 111320.0 * FMath::Cos(FMath::DegreesToRadians(Lat0)) * 100.0, -(P.Lat - Lat0) * 110540.0 * 100.0, P.Alt * 100.0);
	}

	struct FSceneFixture
	{
		UWorld* World = nullptr;
		UGameInstance* GI = nullptr;
		UTAComponentService* Service = nullptr;
		UTAProjectSubsystem* Project = nullptr;
		UTAModelLibrary* Lib = nullptr;
		FString Dir;
		bool bOk = false;

		explicit FSceneFixture(const TCHAR* Label)
		{
			World = FAutomationEditorCommonUtils::CreateNewMap();
			Service = World ? World->GetSubsystem<UTAComponentService>() : nullptr;
			if (!Service)
			{
				return;
			}
			GI = NewObject<UGameInstance>(GetTransientPackage());
			GI->Init();
			World->SetGameInstance(GI);
			Project = GI->GetSubsystem<UTAProjectSubsystem>();
			Lib = GI->GetSubsystem<UTAModelLibrary>();
			if (!Project || !Lib)
			{
				return;
			}
			Dir = TAModelTestKit::MakeTempDir(Label);
			Lib->SetRootDirOverride(Dir / TEXT("Models")); // never the real Saved/Models
			Project->NewProject();
			Service->SetGeoToWorldOverrideForTest(&TestGeoToWorld);
			bOk = true;
		}

		~FSceneFixture()
		{
			if (Service) { Service->SetGeoToWorldOverrideForTest(nullptr); }
			if (Project) { Project->NewProject(); }
			if (World) { World->SetGameInstance(nullptr); }
			if (GI) { GI->Shutdown(); }
			if (!Dir.IsEmpty()) { IFileManager::Get().DeleteDirectory(*Dir, false, true); }
		}
	};
}

// ---------------------------------------------------------------------------------------------
// JSON parsing and limits
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelSpecParseTest, "TwinArchitect.AiModel.Spec.Parse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAModelSpecParseTest::RunTest(const FString& Parameters)
{
	using namespace TAModelSpecTestsPrivate;

	// A model becomes a one-item scene.
	const FTASceneParseResult Good = FTAModelSpecs::Parse(GoodModelJson);
	if (!TestTrue(TEXT("a good model parses"), Good.bOk)) { AddError(Good.Error); return false; }
	TestEqual(TEXT("one item"), Good.Scene.Items.Num(), 1);
	TestTrue(TEXT("it is a custom model"), Good.Scene.Items[0].bHasModel);
	TestEqual(TEXT("2 materials"), Good.Scene.Items[0].Model.Materials.Num(), 2);
	TestEqual(TEXT("2 parts"), Good.Scene.Items[0].Model.Parts.Num(), 2);
	TestEqual(TEXT("name"), Good.Scene.Items[0].Model.Name, FString(TEXT("Kiosk")));
	TestTrue(TEXT("first part is a box"), Good.Scene.Items[0].Model.Parts[0].Shape == ETAPartShape::Box);
	TestTrue(TEXT("box size kept"), Good.Scene.Items[0].Model.Parts[0].Size.Equals(FVector(4, 3, 2)));
	TestTrue(TEXT("second part is a cone with material 1"), Good.Scene.Items[0].Model.Parts[1].Shape == ETAPartShape::Cone && Good.Scene.Items[0].Model.Parts[1].Material == 1);
	TestTrue(TEXT("hex colour is converted to linear (E8 > 0.8 sRGB -> ~0.8 linear)"), Good.Scene.Items[0].Model.Materials[0].Colour.R > 0.7f
		&& Good.Scene.Items[0].Model.Materials[0].Colour.R < 0.9f);

	// A code fence and prose round the object are tolerated (models do that).
	const FTASceneParseResult Fenced = FTAModelSpecs::Parse(FString(TEXT("Here you go:\n```json\n")) + GoodModelJson + TEXT("\n```\nHope it helps {not json}"));
	TestTrue(TEXT("fenced JSON with prose parses"), Fenced.bOk);

	// A scene: one template (by alias) and one custom model.
	const FTASceneParseResult Scene = FTAModelSpecs::Parse(TEXT("{\"name\":\"Compound\",\"items\":["
		"{\"template\":\"House\",\"offset\":[0,0]},"
		"{\"template\":\"palm\",\"offset\":[-14,6],\"yaw\":45,\"scale\":2},"
		"{\"model\":{\"parts\":[{\"shape\":\"cylinder\",\"radius\":1,\"height\":2}]},\"offset\":[20,0]}]}"));
	if (!TestTrue(TEXT("a scene parses"), Scene.bOk)) { AddError(Scene.Error); return false; }
	TestEqual(TEXT("3 items"), Scene.Scene.Items.Num(), 3);
	TestEqual(TEXT("template stored lower-case"), Scene.Scene.Items[0].Template, FString(TEXT("house")));
	TestFalse(TEXT("item 0 is a template"), Scene.Scene.Items[0].bHasModel);
	TestTrue(TEXT("offset kept"), Scene.Scene.Items[1].OffsetM.Equals(FVector2D(-14.0, 6.0)));
	TestEqual(TEXT("yaw kept"), Scene.Scene.Items[1].YawDeg, 45.f);
	TestEqual(TEXT("scale kept"), Scene.Scene.Items[1].Scale, 2.f);
	TestTrue(TEXT("item 2 is custom"), Scene.Scene.Items[2].bHasModel);
	TestEqual(TEXT("a model without materials gets one default"), Scene.Scene.Items[2].Model.Materials.Num(), 1);

	// Refusals: each one names the problem (the text goes back to the model for its retry).
	auto Refuses = [this](const TCHAR* What, const FString& Json, const TCHAR* ErrorContains)
	{
		const FTASceneParseResult R = FTAModelSpecs::Parse(Json);
		TestFalse(*FString::Printf(TEXT("%s is refused"), What), R.bOk);
		TestTrue(*FString::Printf(TEXT("%s: error mentions '%s' (was '%s')"), What, ErrorContains, *R.Error), R.Error.Contains(ErrorContains));
	};
	Refuses(TEXT("empty text"), FString(), TEXT("no JSON"));
	Refuses(TEXT("prose only"), TEXT("Sorry, I cannot do that."), TEXT("no JSON"));
	Refuses(TEXT("broken JSON"), TEXT("{\"parts\": [1, 2,"), TEXT("no JSON"));
	Refuses(TEXT("neither parts nor items"), TEXT("{\"name\":\"x\"}"), TEXT("parts"));
	Refuses(TEXT("empty parts"), TEXT("{\"parts\":[]}"), TEXT("non-empty"));
	Refuses(TEXT("unknown shape"), TEXT("{\"parts\":[{\"shape\":\"torus\"}]}"), TEXT("shape"));
	Refuses(TEXT("box without size"), TEXT("{\"parts\":[{\"shape\":\"box\"}]}"), TEXT("size"));
	Refuses(TEXT("cylinder without radius"), TEXT("{\"parts\":[{\"shape\":\"cylinder\",\"height\":1}]}"), TEXT("radius"));
	Refuses(TEXT("lathe with one point"), TEXT("{\"parts\":[{\"shape\":\"lathe\",\"profile\":[[1,0]]}]}"), TEXT("profile"));
	Refuses(TEXT("bad pos"), TEXT("{\"parts\":[{\"shape\":\"box\",\"size\":[1,1,1],\"pos\":[1,2]}]}"), TEXT("pos"));
	Refuses(TEXT("bad colour"), TEXT("{\"materials\":[{\"color\":\"red\"}],\"parts\":[{\"shape\":\"box\",\"size\":[1,1,1]}]}"), TEXT("color"));
	Refuses(TEXT("unknown template"), TEXT("{\"items\":[{\"template\":\"castle\"}]}"), TEXT("unknown template"));
	Refuses(TEXT("item without template or model"), TEXT("{\"items\":[{\"offset\":[1,1]}]}"), TEXT("template"));
	Refuses(TEXT("empty items"), TEXT("{\"items\":[]}"), TEXT("empty"));

	// Count limits.
	FString TooManyParts = TEXT("{\"parts\":[");
	for (int32 i = 0; i < 201; ++i)
	{
		TooManyParts += FString(i ? TEXT(",") : TEXT("")) + TEXT("{\"shape\":\"box\",\"size\":[1,1,1]}");
	}
	TooManyParts += TEXT("]}");
	Refuses(TEXT("201 parts"), TooManyParts, TEXT("too many parts"));

	FString TooManyItems = TEXT("{\"items\":[");
	for (int32 i = 0; i < 31; ++i)
	{
		TooManyItems += FString(i ? TEXT(",") : TEXT("")) + TEXT("{\"template\":\"palm\"}");
	}
	TooManyItems += TEXT("]}");
	Refuses(TEXT("31 items"), TooManyItems, TEXT("Too many scene items"));
	Refuses(TEXT("a huge reply"), FString::ChrN(FTAModelSpecLimits().MaxJsonChars + 1, TEXT(' ')), TEXT("too large"));

	// Clamps (accepted, with a warning).
	const FTASceneParseResult Clamped = FTAModelSpecs::Parse(TEXT("{\"items\":[{\"template\":\"palm\",\"offset\":[9999,-9999],\"scale\":500},"
		"{\"model\":{\"parts\":[{\"shape\":\"prism\",\"radius\":2,\"height\":1,\"sides\":500,\"material\":7,\"pos\":[0,5000,0]}]}}]}"));
	if (!TestTrue(TEXT("out-of-range numbers are clamped, not fatal"), Clamped.bOk)) { return false; }
	TestEqual(TEXT("offset east clamped to 500 m"), Clamped.Scene.Items[0].OffsetM.X, 500.0);
	TestEqual(TEXT("offset north clamped to -500 m"), Clamped.Scene.Items[0].OffsetM.Y, -500.0);
	TestEqual(TEXT("scale clamped to 10"), Clamped.Scene.Items[0].Scale, 10.f);
	TestEqual(TEXT("sides clamped to 48"), Clamped.Scene.Items[1].Model.Parts[0].Sides, 48);
	TestEqual(TEXT("an unknown material index falls back to 0"), Clamped.Scene.Items[1].Model.Parts[0].Material, 0);
	TestEqual(TEXT("pos y clamped to 300 m"), Clamped.Scene.Items[1].Model.Parts[0].Pos.Y, 300.0);
	TestTrue(TEXT("warnings were recorded"), Clamped.Warnings.Num() >= 4);

	// The prompt carries the catalogue, the limits and every template, and has no unresolved format codes.
	const FString Prompt = FTAModelSpecs::GetSystemPrompt();
	for (const TCHAR* Shape : { TEXT("box"), TEXT("cylinder"), TEXT("cone"), TEXT("dome"), TEXT("prism"), TEXT("lathe") })
	{
		TestTrue(*FString::Printf(TEXT("prompt names the %s shape"), Shape), Prompt.Contains(Shape));
	}
	for (const FString& Keyword : FTAModelSpecs::GetTemplateKeywords())
	{
		TestTrue(*FString::Printf(TEXT("prompt names the template '%s'"), *Keyword), Prompt.Contains(Keyword));
	}
	TestTrue(TEXT("prompt states the part limit"), Prompt.Contains(TEXT("200 parts")));
	TestFalse(TEXT("no unresolved % in the prompt"), Prompt.Contains(TEXT("%")));
	return true;
}

// ---------------------------------------------------------------------------------------------
// The compiler
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelSpecCompilerTest, "TwinArchitect.AiModel.Compiler",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAModelSpecCompilerTest::RunTest(const FString& Parameters)
{
	using namespace TAModelSpecTestsPrivate;

	// A box: 16 triangles, and the parser sees the size we asked for (UE space: X = depth, Y = width, Z = height).
	{
		const FTAModelCompileResult R = FTAModelSpecCompiler::Compile(OnePart(MakePart(ETAPartShape::Box)));
		if (!TestTrue(TEXT("a box compiles"), R.bOk)) { AddError(R.Error); return false; }
		TestEqual(TEXT("a box is 16 triangles"), R.Triangles, 16);
		const FTAGltfResult P = FTAGltf::Parse(R.Glb);
		if (!TestTrue(TEXT("our own parser accepts the .glb"), P.bOk)) { AddError(P.Error); return false; }
		TestEqual(TEXT("the parser counts the same triangles"), P.Model.TriangleCount, 16);
		const FVector Size = P.Model.GetSizeM();
		TestTrue(*FString::Printf(TEXT("box size 2 x 4 x 3 m (was %s)"), *Size.ToString()), Size.Equals(FVector(2.0, 4.0, 3.0), 0.01));
		TestEqual(TEXT("it stands on the ground (min Z = 0)"), P.Model.Bounds.Min.Z, 0.0);
	}

	// Every shape: compiles, parses, faces outward, and the triangle counts match the construction.
	struct FCase { ETAPartShape Shape; int32 ExpectedTris; };
	for (const FCase& C : { FCase{ ETAPartShape::Box, 16 }, FCase{ ETAPartShape::Cylinder, 32 }, FCase{ ETAPartShape::Cone, 16 },
		FCase{ ETAPartShape::Prism, 20 }, FCase{ ETAPartShape::Dome, -1 } })
	{
		const FString Name = FTAModelSpecs::ShapeToString(C.Shape);
		const FTAModelCompileResult R = FTAModelSpecCompiler::Compile(OnePart(MakePart(C.Shape)));
		if (!TestTrue(*FString::Printf(TEXT("%s compiles"), *Name), R.bOk)) { AddError(R.Error); continue; }
		if (C.ExpectedTris >= 0)
		{
			TestEqual(*FString::Printf(TEXT("%s triangle count"), *Name), R.Triangles, C.ExpectedTris);
		}
		else
		{
			TestTrue(*FString::Printf(TEXT("%s has triangles"), *Name), R.Triangles > 8);
		}
		const FTAGltfResult P = FTAGltf::Parse(R.Glb);
		if (!TestTrue(*FString::Printf(TEXT("%s: the parser accepts it"), *Name), P.bOk)) { AddError(P.Error); continue; }
		TestEqual(*FString::Printf(TEXT("%s: triangles survive parsing"), *Name), P.Model.TriangleCount, R.Triangles);
		int32 Bad = 0;
		TestTrue(*FString::Printf(TEXT("%s faces outward (%d bad)"), *Name, Bad), TAModelTestKit::IsOutwardAndConsistent(P.Model, true, &Bad));
	}

	// A lathe: a profile listed top-to-bottom is reversed, so it compiles to the same solid as bottom-to-top.
	{
		FTAModelPart Up = MakePart(ETAPartShape::Lathe);
		Up.Profile = { FVector2D(0, 0), FVector2D(1.0, 0), FVector2D(1.0, 2.0), FVector2D(0, 2.0) };
		FTAModelPart Down = Up;
		Algo::Reverse(Down.Profile);
		const FTAModelCompileResult A = FTAModelSpecCompiler::Compile(OnePart(Up));
		const FTAModelCompileResult B = FTAModelSpecCompiler::Compile(OnePart(Down));
		if (!TestTrue(TEXT("both lathes compile"), A.bOk && B.bOk)) { return false; }
		TestEqual(TEXT("same triangle count either way"), A.Triangles, B.Triangles);
		TestTrue(TEXT("identical bytes either way"), A.Glb == B.Glb);
		const FTAGltfResult P = FTAGltf::Parse(B.Glb);
		TestTrue(TEXT("the reversed lathe still faces outward"), P.bOk && TAModelTestKit::IsOutwardAndConsistent(P.Model));
	}

	// Rotation, several materials, several parts: still valid.
	{
		FTAModelSpec Spec;
		Spec.Name = TEXT("Mixed \"quoted\" name\\");
		FTAModelMaterialSpec Red; Red.Name = TEXT("red"); Red.Colour = FLinearColor(0.8f, 0.1f, 0.1f);
		FTAModelMaterialSpec Blue; Blue.Name = TEXT("blue"); Blue.Colour = FLinearColor(0.1f, 0.1f, 0.8f);
		Spec.Materials = { Red, Blue };
		FTAModelPart Box = MakePart(ETAPartShape::Box);
		Box.RotDeg = FVector(0, 30, 0);
		FTAModelPart Cone = MakePart(ETAPartShape::Cone);
		Cone.Material = 1;
		Cone.Pos = FVector(0, 3, 0);
		Spec.Parts = { Box, Cone };
		const FTAModelCompileResult R = FTAModelSpecCompiler::Compile(Spec);
		if (!TestTrue(TEXT("a mixed model compiles"), R.bOk)) { AddError(R.Error); return false; }
		const FTAGltfResult P = FTAGltf::Parse(R.Glb);
		if (!TestTrue(TEXT("the parser accepts a name with quotes and a backslash (they are stripped)"), P.bOk)) { AddError(P.Error); return false; }
		TestTrue(TEXT("both materials survive (the parser may add its own default)"), P.Model.Materials.Num() >= 2);
		TestEqual(TEXT("two primitives (one per material)"), P.Model.Primitives.Num(), 2);
	}

	// Deterministic: the same spec gives the same bytes.
	{
		const FTASceneParseResult Parsed = FTAModelSpecs::Parse(GoodModelJson);
		if (!TestTrue(TEXT("parsed"), Parsed.bOk)) { return false; }
		const FTAModelCompileResult A = FTAModelSpecCompiler::Compile(Parsed.Scene.Items[0].Model);
		const FTAModelCompileResult B = FTAModelSpecCompiler::Compile(Parsed.Scene.Items[0].Model);
		TestTrue(TEXT("both compile"), A.bOk && B.bOk);
		TestTrue(TEXT("deterministic output"), A.Glb == B.Glb && A.Glb.Num() > 100);
	}

	// Hard limits are enforced in the compiler too (a spec built in code cannot bypass the parser).
	{
		FTAModelSpecLimits Tight;
		Tight.MaxTriangles = 20;
		FTAModelSpec Spec = OnePart(MakePart(ETAPartShape::Box));
		Spec.Parts.Add(MakePart(ETAPartShape::Box));
		const FTAModelCompileResult R = FTAModelSpecCompiler::Compile(Spec, Tight);
		TestFalse(TEXT("32 triangles against a limit of 20 is refused"), R.bOk);
		TestTrue(TEXT("the error says too detailed"), R.Error.Contains(TEXT("too detailed")));
		TestEqual(TEXT("no bytes for a refused model"), R.Glb.Num(), 0);

		FTAModelPart Huge = MakePart(ETAPartShape::Box);
		Huge.Size = FVector(400, 1, 1);
		const FTAModelCompileResult H = FTAModelSpecCompiler::Compile(OnePart(Huge));
		TestFalse(TEXT("a 400 m box is refused (limit 300 m)"), H.bOk);
		TestTrue(TEXT("the error names the limit"), H.Error.Contains(TEXT("limit")));

		FTAModelSpec Empty;
		TestFalse(TEXT("no parts is refused"), FTAModelSpecCompiler::Compile(Empty).bOk);

		FTAModelPart Flat = MakePart(ETAPartShape::Box);
		Flat.Size = FVector(0, 0, 0);
		TestFalse(TEXT("a zero-size part makes no geometry"), FTAModelSpecCompiler::Compile(OnePart(Flat)).bOk);

		FTAModelSpec ManyParts;
		for (int32 i = 0; i < 201; ++i) { ManyParts.Parts.Add(MakePart(ETAPartShape::Box)); }
		TestFalse(TEXT("201 parts is refused"), FTAModelSpecCompiler::Compile(ManyParts).bOk);
	}

	// Many detailed parts: the triangle limit stops the build cleanly (200 x 48-segment lathes of 24 points are ~440,000 triangles).
	{
		FTAModelSpec Many;
		Many.Materials.Add(FTAModelMaterialSpec());
		FTAModelPart Vase = MakePart(ETAPartShape::Lathe);
		Vase.Segments = 48;
		for (int32 k = 0; k < 24; ++k) { Vase.Profile.Add(FVector2D(0.5 + 0.4 * (k % 2), k * 0.1)); }
		for (int32 i = 0; i < 200; ++i) { Vase.Pos = FVector(i * 0.5, 0, 0); Many.Parts.Add(Vase); }
		const FTAModelCompileResult R = FTAModelSpecCompiler::Compile(Many);
		TestFalse(TEXT("200 x 48-segment lathes exceed 50,000 triangles and are refused"), R.bOk);
		TestTrue(TEXT("the error says too detailed"), R.Error.Contains(TEXT("too detailed")));
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Templates, the no-key fallback and the geometry helpers
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelSpecTemplatesTest, "TwinArchitect.AiModel.Templates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAModelSpecTemplatesTest::RunTest(const FString& Parameters)
{
	// Every keyword maps to a bundled demo model that exists (so a template can never name a model the app does not ship).
	const TArray<FString> Keywords = FTAModelSpecs::GetTemplateKeywords();
	TestEqual(TEXT("16 templates"), Keywords.Num(), 16);
	for (const FString& Keyword : Keywords)
	{
		const FString Id = FTAModelSpecs::TemplateIdForKeyword(Keyword);
		TestTrue(*FString::Printf(TEXT("'%s' has a valid library id"), *Keyword), UTAModelLibrary::IsValidId(Id));
		bool bShips = false;
		for (const FTADemoModel& Model : FTADemoPreset::GetModels())
		{
			bShips |= (Id == Model.Id);
		}
		TestTrue(*FString::Printf(TEXT("'%s' (%s) is one of the bundled demo models"), *Keyword, *Id), bShips);
	}
	TestEqual(TEXT("alias house -> villa"), FTAModelSpecs::TemplateIdForKeyword(TEXT("House")), FString(TEXT("demovilla")));
	TestEqual(TEXT("alias palms -> palm"), FTAModelSpecs::TemplateIdForKeyword(TEXT("palms")), FString(TEXT("demopalm")));
	TestTrue(TEXT("unknown word"), FTAModelSpecs::TemplateIdForKeyword(TEXT("castle")).IsEmpty());
	TestTrue(TEXT("a path is not a template"), FTAModelSpecs::TemplateIdForKeyword(TEXT("../villa")).IsEmpty());

	// The fallback: a prompt picks templates and lays them out round the first one.
	const FTASceneSpec Compound = FTAModelSpecs::GuessSceneFromPrompt(TEXT("a villa compound with palms"));
	if (!TestEqual(TEXT("villa + 4 palms"), Compound.Items.Num(), 5)) { return false; }
	TestEqual(TEXT("the first item is the villa"), Compound.Items[0].Template, FString(TEXT("villa")));
	TestTrue(TEXT("it sits on the pin"), Compound.Items[0].OffsetM.IsNearlyZero());
	for (int32 i = 1; i < Compound.Items.Num(); ++i)
	{
		TestEqual(TEXT("the others are palms"), Compound.Items[i].Template, FString(TEXT("palm")));
		const double Dist = Compound.Items[i].OffsetM.Size();
		TestTrue(*FString::Printf(TEXT("palm %d is 22 m out (was %.1f)"), i, Dist), FMath::IsNearlyEqual(Dist, 22.0, 0.01));
	}
	TestFalse(TEXT("palms do not overlap"), Compound.Items[1].OffsetM.Equals(Compound.Items[2].OffsetM, 1.0));
	TestEqual(TEXT("'3 benches' -> 3"), FTAModelSpecs::GuessSceneFromPrompt(TEXT("3 benches")).Items.Num(), 3);
	TestEqual(TEXT("'two palms' -> 2"), FTAModelSpecs::GuessSceneFromPrompt(TEXT("two palms")).Items.Num(), 2);
	TestEqual(TEXT("'a mosque' -> 1"), FTAModelSpecs::GuessSceneFromPrompt(TEXT("a mosque")).Items.Num(), 1);
	TestEqual(TEXT("'50 palms' is capped at 8"), FTAModelSpecs::GuessSceneFromPrompt(TEXT("50 palms")).Items.Num(), 8);
	TestEqual(TEXT("no known word -> empty"), FTAModelSpecs::GuessSceneFromPrompt(TEXT("something nice")).Items.Num(), 0);
	TestEqual(TEXT("empty prompt -> empty"), FTAModelSpecs::GuessSceneFromPrompt(FString()).Items.Num(), 0);
	TestTrue(TEXT("deterministic"), FTAModelSpecs::GuessSceneFromPrompt(TEXT("a villa compound with palms")).Items[3].OffsetM.Equals(Compound.Items[3].OffsetM));

	// Metres -> degrees.
	double Lat = 0, Lon = 0;
	FTAModelSpecs::OffsetToLatLon(25.0, 51.0, FVector2D(0.0, 111320.0), Lat, Lon);
	TestTrue(TEXT("111.32 km north = +1 degree of latitude"), FMath::IsNearlyEqual(Lat, 26.0, 1e-9) && FMath::IsNearlyEqual(Lon, 51.0, 1e-9));
	FTAModelSpecs::OffsetToLatLon(25.0, 51.0, FVector2D(100.0, 0.0), Lat, Lon);
	const double ExpectedLon = 51.0 + 100.0 / (111320.0 * FMath::Cos(FMath::DegreesToRadians(25.0)));
	TestTrue(TEXT("100 m east at 25 N"), FMath::IsNearlyEqual(Lon, ExpectedLon, 1e-9) && FMath::IsNearlyEqual(Lat, 25.0, 1e-9));

	// JSON extraction.
	TestEqual(TEXT("first balanced object"), FTAModelSpecs::ExtractJsonObject(TEXT("x {\"a\":{\"b\":1}} y {\"c\":2}")), FString(TEXT("{\"a\":{\"b\":1}}")));
	TestEqual(TEXT("braces in strings are ignored"), FTAModelSpecs::ExtractJsonObject(TEXT("{\"a\":\"}{\"}")), FString(TEXT("{\"a\":\"}{\"}")));
	TestTrue(TEXT("unbalanced -> empty"), FTAModelSpecs::ExtractJsonObject(TEXT("{\"a\":{")).IsEmpty());
	return true;
}

// ---------------------------------------------------------------------------------------------
// Library import and placement
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelSceneBuildTest, "TwinArchitect.AiModel.SceneBuild",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAModelSceneBuildTest::RunTest(const FString& Parameters)
{
	using namespace TAModelSpecTestsPrivate;

	FSceneFixture F(TEXT("AiScene"));
	if (!TestTrue(TEXT("scene set up"), F.bOk)) { return false; }

	// ImportGenerated: same validation as a picked file.
	{
		const FTAModelCompileResult C = FTAModelSpecCompiler::Compile(OnePart(MakePart(ETAPartShape::Box)));
		const FTAModelImportResult Ok = F.Lib->ImportGenerated(C.Glb, TEXT("Generated box"));
		if (!TestTrue(TEXT("a compiled model imports"), Ok.bOk)) { AddError(Ok.Error); return false; }
		TestEqual(TEXT("entry triangles = compiled triangles"), Ok.Entry.Triangles, C.Triangles);
		TestEqual(TEXT("entry name"), Ok.Entry.Name, FString(TEXT("Generated box")));
		TestEqual(TEXT("one model in the library"), F.Lib->GetCount(), 1);
		TArray<uint8> Garbage;
		Garbage.Init(0x41, 64);
		TestFalse(TEXT("garbage bytes are refused"), F.Lib->ImportGenerated(Garbage, TEXT("x")).bOk);
		TestEqual(TEXT("a refused import adds nothing"), F.Lib->GetCount(), 1);
		F.Lib->RemoveModel(Ok.Entry.Id);
		TestEqual(TEXT("removed again"), F.Lib->GetCount(), 0);
	}

	const FTAGeoPoint Site{ 25.30, 51.52, 0.0 };
	const FTASceneParseResult Parsed = FTAModelSpecs::Parse(TEXT("{\"name\":\"Compound\",\"items\":["
		"{\"template\":\"villa\",\"offset\":[0,0]},"
		"{\"template\":\"palm\",\"offset\":[-14,6],\"yaw\":45},"
		"{\"model\":{\"name\":\"Hut\",\"materials\":[{\"color\":\"#C8B58A\"}],\"parts\":[{\"shape\":\"box\",\"size\":[4,3,3]},"
		"{\"shape\":\"cone\",\"pos\":[0,3,0],\"radius\":3,\"height\":2}]},\"offset\":[20,0],\"yaw\":90,\"scale\":1.5}]}"));
	if (!TestTrue(TEXT("scene parses"), Parsed.bOk)) { AddError(Parsed.Error); return false; }

	const FTAModelSceneBuildResult R = FTAModelSceneBuilder::Build(F.World, Parsed.Scene, Site);
	if (!TestTrue(TEXT("the scene builds"), R.bOk)) { AddError(R.Error); return false; }
	TestEqual(TEXT("3 components placed"), R.Placed.Num(), 3);
	TestEqual(TEXT("1 model generated"), R.ModelsGenerated, 1);
	TestEqual(TEXT("2 templates used"), R.TemplatesUsed, 2);
	TestEqual(TEXT("3 models in the library (2 templates installed on demand + 1 generated)"), F.Lib->GetCount(), 3);
	TestEqual(TEXT("3 model actors in the scene"), F.Service->GetModelActorCount(), 3);

	const TArray<FTAPlacedComponent>& Components = F.Project->GetProject().Components;
	int32 ModelCount = 0;
	for (const FTAPlacedComponent& C : Components) { ModelCount += C.Type == ETAComponentType::Model ? 1 : 0; }
	TestEqual(TEXT("3 Model components in the project (so save / load / undo work)"), ModelCount, 3);

	const FTAPlacedComponent* Villa = Components.FindByPredicate([](const FTAPlacedComponent& C) { return C.ModelId == TEXT("demovilla"); });
	const FTAPlacedComponent* Palm = Components.FindByPredicate([](const FTAPlacedComponent& C) { return C.ModelId == TEXT("demopalm"); });
	const FTAPlacedComponent* Hut = Components.FindByPredicate([](const FTAPlacedComponent& C) { return C.ModelId != TEXT("demovilla") && C.ModelId != TEXT("demopalm"); });
	if (!TestTrue(TEXT("each item is in the project"), Villa && Palm && Hut)) { return false; }
	TestTrue(TEXT("the villa sits on the pin"), FMath::IsNearlyEqual(Villa->Points[0].Lat, Site.Lat, 1e-9) && FMath::IsNearlyEqual(Villa->Points[0].Lon, Site.Lon, 1e-9));
	const double MetresPerLon = 111320.0 * FMath::Cos(FMath::DegreesToRadians(Site.Lat));
	TestTrue(TEXT("the palm is 14 m west and 6 m north"),
		FMath::IsNearlyEqual((Palm->Points[0].Lon - Site.Lon) * MetresPerLon, -14.0, 0.05) && FMath::IsNearlyEqual((Palm->Points[0].Lat - Site.Lat) * 111320.0, 6.0, 0.05));
	TestEqual(TEXT("palm yaw kept"), Palm->YawDeg, 45.f);
	TestEqual(TEXT("hut yaw kept"), Hut->YawDeg, 90.f);
	TestTrue(TEXT("the hut is 20 m east"), FMath::IsNearlyEqual((Hut->Points[0].Lon - Site.Lon) * MetresPerLon, 20.0, 0.05));
	// The hut is about 6 m wide (inside the 3-300 m placement range), so the suggested scale is 1 and the item's scale is used as is.
	TestTrue(*FString::Printf(TEXT("the hut scale is 1.5 (was %.3f)"), Hut->Scale), FMath::IsNearlyEqual(Hut->Scale, 1.5f, 0.001f));

	// A second build leaves the templates alone (already installed): only the generated model is new.
	const FTAModelSceneBuildResult Again = FTAModelSceneBuilder::Build(F.World, Parsed.Scene, Site);
	TestTrue(TEXT("a second build works"), Again.bOk);
	TestEqual(TEXT("templates are not installed twice (3 + 1 generated)"), F.Lib->GetCount(), 4);

	// A bad item changes nothing: no component placed, nothing added to the library.
	const int32 ComponentsBefore = Components.Num();
	const int32 LibraryBefore = F.Lib->GetCount();
	FTASceneSpec Bad = Parsed.Scene;
	Bad.Items[2].Model.Parts[0].Size = FVector(900, 1, 1);
	const FTAModelSceneBuildResult Refused = FTAModelSceneBuilder::Build(F.World, Bad, Site);
	TestFalse(TEXT("an oversized model refuses the whole scene"), Refused.bOk);
	TestTrue(TEXT("the error names the item"), Refused.Error.Contains(TEXT("Item 2")));
	TestEqual(TEXT("nothing was placed"), F.Project->GetProject().Components.Num(), ComponentsBefore);
	TestEqual(TEXT("nothing was stored"), F.Lib->GetCount(), LibraryBefore);

	// Bad inputs.
	TestFalse(TEXT("an empty scene is refused"), FTAModelSceneBuilder::Build(F.World, FTASceneSpec(), Site).bOk);
	TestFalse(TEXT("an invalid site is refused"), FTAModelSceneBuilder::Build(F.World, Parsed.Scene, FTAGeoPoint{ 999.0, 0.0, 0.0 }).bOk);
	TestFalse(TEXT("no world is refused"), FTAModelSceneBuilder::Build(nullptr, Parsed.Scene, Site).bOk);
	FTASceneSpec Unknown;
	FTASceneItem Item;
	Item.Template = TEXT("castle");
	Unknown.Items.Add(Item);
	TestFalse(TEXT("a scene whose only template is unknown builds nothing"), FTAModelSceneBuilder::Build(F.World, Unknown, Site).bOk);
	return true;
}

// ---------------------------------------------------------------------------------------------
// The AI run: provider reply -> validate -> build, one retry, template fallback
// ---------------------------------------------------------------------------------------------

namespace TAModelSpecTestsPrivate
{
	/** A scripted provider: returns the queued results one by one (the last one repeats) and records the requests it got. */
	class FScriptedModelProvider : public ITABuildingProvider
	{
	public:
		TArray<FTABuildResult> Replies;
		TArray<FTABuildRequest> Requests;

		virtual FString GetProviderName() const override { return TEXT("Scripted"); }
		virtual ETAAiProvider GetKind() const override { return ETAAiProvider::ClaudeApi; }
		virtual bool IsConfigured() const override { return true; }
		virtual void BuildAsync(const FTABuildRequest& Request, TFunction<void(const FTABuildResult&)> OnDone) override
		{
			Requests.Add(Request);
			const int32 Index = FMath::Min(Requests.Num() - 1, Replies.Num() - 1);
			if (OnDone && Replies.IsValidIndex(Index))
			{
				OnDone(Replies[Index]);
			}
		}
	};

	static FTABuildResult Reply(const FString& Text)
	{
		FTABuildResult R;
		R.Status = ETABuildResultStatus::Success;
		R.Source = ETASpecSource::ClaudeApi;
		R.RawText = Text;
		R.Reason = TEXT("OK");
		return R;
	}

	static FTABuildResult Failure(const FString& Reason)
	{
		FTABuildResult R;
		R.Status = ETABuildResultStatus::Failed;
		R.Source = ETASpecSource::ClaudeApi;
		R.Reason = Reason;
		return R;
	}

	static int32 CountModelComponents(const UTAProjectSubsystem* Project)
	{
		int32 N = 0;
		for (const FTAPlacedComponent& C : Project->GetProject().Components) { N += C.Type == ETAComponentType::Model ? 1 : 0; }
		return N;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAAiModelRunnerTest, "TwinArchitect.AiModel.Runner",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAAiModelRunnerTest::RunTest(const FString& Parameters)
{
	using namespace TAModelSpecTestsPrivate;

	FTATestIsolation Isolation; // empty secrets, throw-away ini: the real settings are never touched
	FSceneFixture F(TEXT("AiRunner"));
	if (!TestTrue(TEXT("scene set up"), F.bOk)) { return false; }
	UTAProviderChain* Chain = F.GI->GetSubsystem<UTAProviderChain>();
	UTASettingsSubsystem* SettingsSub = F.GI->GetSubsystem<UTASettingsSubsystem>();
	if (!TestTrue(TEXT("chain and settings exist"), Chain && SettingsSub)) { return false; }

	TSharedPtr<FScriptedModelProvider> Provider = MakeShared<FScriptedModelProvider>();
	Chain->SetProviders({ Provider });
	FTASettingsData Settings = SettingsSub->GetSettings();
	Settings.AiProvider = ETAAiProvider::ClaudeApi;
	SettingsSub->UpdateSettings(Settings, false);

	const FTAGeoPoint Site{ 25.30, 51.52, 0.0 };
	const TCHAR* GoodReply = TEXT("```json\n{\"name\":\"Hut\",\"materials\":[{\"color\":\"#C8B58A\"}],\"parts\":["
		"{\"shape\":\"box\",\"size\":[4,3,3]},{\"shape\":\"cone\",\"pos\":[0,3,0],\"radius\":3,\"height\":2}]}\n```");

	auto RunOnce = [&](const FString& Prompt) -> FTAAiModelOutcome
	{
		FTAAiModelOutcome Out;
		bool bCalled = false;
		FTAAiModelRunner::Run(F.World, Prompt, {}, Site, [&Out, &bCalled](const FTAAiModelOutcome& O) { Out = O; bCalled = true; });
		TestTrue(TEXT("the callback fired"), bCalled);
		return Out;
	};
	auto Reset = [&]()
	{
		Provider->Requests.Reset();
		Provider->Replies.Reset();
		F.Project->NewProject();
	};

	// 1. A good reply: built from the AI's model, one request, shaped as a Model request.
	Reset();
	Provider->Replies = { Reply(GoodReply) };
	FTAAiModelOutcome Out = RunOnce(TEXT("a small hut"));
	if (!TestTrue(TEXT("a good reply builds"), Out.bOk)) { AddError(Out.Error); return false; }
	TestTrue(TEXT("the AI's scene was used"), Out.bUsedAi);
	TestEqual(TEXT("one attempt"), Out.Attempts, 1);
	TestEqual(TEXT("1 custom model placed"), Out.Build.ModelsGenerated, 1);
	TestEqual(TEXT("1 Model component in the project"), CountModelComponents(F.Project), 1);
	if (!TestEqual(TEXT("the provider was asked once"), Provider->Requests.Num(), 1)) { return false; }
	TestTrue(TEXT("it is a Model request"), Provider->Requests[0].Kind == ETABuildKind::Model);
	TestEqual(TEXT("the prompt is passed unchanged"), Provider->Requests[0].Prompt, FString(TEXT("a small hut")));
	TestTrue(TEXT("the system prompt carries the catalogue"), Provider->Requests[0].SystemPromptOverride.Contains(TEXT("lathe")));
	TestTrue(TEXT("the site is passed"), FMath::IsNearlyEqual(Provider->Requests[0].Site.Lat, 25.30));
	TestTrue(TEXT("the message says what was built"), FTAAiModelRunner::DescribeOutcome(Out).StartsWith(TEXT("Built 1 object (1 custom model, 0 templates)")));

	// 2. A rejected reply gets ONE retry with the error text; the second reply is good.
	Reset();
	Provider->Replies = { Reply(TEXT("{\"parts\":[{\"shape\":\"torus\"}]}")), Reply(GoodReply) };
	Out = RunOnce(TEXT("a small hut"));
	TestTrue(TEXT("the retry builds"), Out.bOk && Out.bUsedAi);
	TestEqual(TEXT("two attempts"), Out.Attempts, 2);
	if (!TestEqual(TEXT("the provider was asked twice"), Provider->Requests.Num(), 2)) { return false; }
	TestTrue(TEXT("the retry prompt keeps the original wish"), Provider->Requests[1].Prompt.Contains(TEXT("a small hut")));
	TestTrue(TEXT("the retry prompt carries the error"), Provider->Requests[1].Prompt.Contains(TEXT("shape")));
	TestEqual(TEXT("only the good model was placed"), CountModelComponents(F.Project), 1);

	// 3. A reply that parses but cannot be compiled (900 m wide) is also retried with the build error.
	Reset();
	const TCHAR* TooWide = TEXT("{\"parts\":[{\"shape\":\"box\",\"pos\":[-300,0,0],\"size\":[300,1,1]},{\"shape\":\"box\",\"pos\":[300,0,0],\"size\":[300,1,1]}]}");
	Provider->Replies = { Reply(TooWide), Reply(GoodReply) };
	Out = RunOnce(TEXT("a long wall"));
	TestTrue(TEXT("the retry after a build error works"), Out.bOk && Out.bUsedAi && Out.Attempts == 2);
	if (Provider->Requests.Num() == 2) { TestTrue(TEXT("the retry prompt names the size limit"), Provider->Requests[1].Prompt.Contains(TEXT("limit"))); }
	TestEqual(TEXT("nothing from the failed reply was placed"), CountModelComponents(F.Project), 1);

	// 4. Two bad replies: the template fallback builds what the prompt names, and says why.
	Reset();
	Provider->Replies = { Reply(TEXT("not json at all")) };
	Out = RunOnce(TEXT("a villa and palms"));
	TestTrue(TEXT("the fallback builds"), Out.bOk);
	TestFalse(TEXT("it is not the AI's scene"), Out.bUsedAi);
	TestEqual(TEXT("two attempts were made"), Out.Attempts, 2);
	TestTrue(TEXT("the reason mentions the rejected answer"), Out.FallbackReason.Contains(TEXT("rejected")));
	TestEqual(TEXT("villa + 4 palms from templates"), Out.Build.TemplatesUsed, 5);
	TestEqual(TEXT("5 Model components"), CountModelComponents(F.Project), 5);
	TestTrue(TEXT("the message says templates were used"), FTAAiModelRunner::DescribeOutcome(Out).Contains(TEXT("templates were used")));

	// 5. The provider fails (no key, network): templates, with the provider's reason.
	Reset();
	Provider->Replies = { Failure(TEXT("Claude API key not set")) };
	Out = RunOnce(TEXT("two benches"));
	TestTrue(TEXT("the fallback builds"), Out.bOk && !Out.bUsedAi);
	TestEqual(TEXT("one attempt (a failed provider is not retried)"), Out.Attempts, 1);
	TestEqual(TEXT("the reason is the provider's"), Out.FallbackReason, FString(TEXT("Claude API key not set")));
	TestEqual(TEXT("2 benches"), CountModelComponents(F.Project), 2);

	// 6. No AI and nothing the templates know: a clear error, nothing placed.
	Reset();
	Provider->Replies = { Failure(TEXT("Claude API key not set")) };
	Out = RunOnce(TEXT("something very abstract"));
	TestFalse(TEXT("nothing to build"), Out.bOk);
	TestTrue(TEXT("the error names the reason and suggests words"), Out.Error.Contains(TEXT("Claude API key not set")) && Out.Error.Contains(TEXT("villa")));
	TestEqual(TEXT("nothing placed"), CountModelComponents(F.Project), 0);

	// 7. Cancelled; empty prompt (the provider is not asked); the AI sends an empty answer.
	Reset();
	FTABuildResult Cancelled;
	Cancelled.Status = ETABuildResultStatus::Cancelled;
	Provider->Replies = { Cancelled };
	Out = RunOnce(TEXT("a villa"));
	TestTrue(TEXT("cancelled is reported"), Out.bCancelled && !Out.bOk);
	TestEqual(TEXT("and nothing placed"), CountModelComponents(F.Project), 0);

	Reset();
	Provider->Replies = { Reply(GoodReply) };
	Out = RunOnce(TEXT("   "));
	TestFalse(TEXT("an empty prompt is refused"), Out.bOk);
	TestEqual(TEXT("without asking the provider"), Provider->Requests.Num(), 0);

	Reset();
	Provider->Replies = { Reply(FString()) };
	Out = RunOnce(TEXT("a mosque"));
	TestTrue(TEXT("an empty AI answer falls back to templates"), Out.bOk && !Out.bUsedAi && Out.FallbackReason.Contains(TEXT("empty")));

	// 8. A scene reply from the AI: template + custom, placed round the pin.
	Reset();
	Provider->Replies = { Reply(TEXT("{\"name\":\"Compound\",\"items\":[{\"template\":\"villa\"},{\"template\":\"palm\",\"offset\":[-14,6]},"
		"{\"model\":{\"parts\":[{\"shape\":\"cylinder\",\"radius\":2,\"height\":6}]},\"offset\":[25,0]}]}")) };
	Out = RunOnce(TEXT("a villa compound with a water tank"));
	TestTrue(TEXT("a scene reply builds"), Out.bOk && Out.bUsedAi);
	TestEqual(TEXT("3 objects"), Out.Build.Placed.Num(), 3);
	TestEqual(TEXT("1 custom + 2 templates"), Out.Build.ModelsGenerated * 10 + Out.Build.TemplatesUsed, 12);

	// The retry prompt helper.
	const FString Retry = FTAAiModelRunner::MakeRetryPrompt(TEXT("a hut"), TEXT("part 0: unknown shape"));
	TestTrue(TEXT("retry prompt has both"), Retry.Contains(TEXT("a hut")) && Retry.Contains(TEXT("unknown shape")));
	return true;
}

// ---------------------------------------------------------------------------------------------
// The AI Builder panel: "What to build" -> Model / scene, through the real buttons
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAAiModelPanelTest, "TwinArchitect.AiModel.Panel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAAiModelPanelTest::RunTest(const FString& Parameters)
{
	using namespace TAModelSpecTestsPrivate;

	FTATestIsolation Isolation;
	FSceneFixture F(TEXT("AiPanel"));
	if (!TestTrue(TEXT("scene set up"), F.bOk)) { return false; }
	UTAProviderChain* Chain = F.GI->GetSubsystem<UTAProviderChain>();
	UTASettingsSubsystem* SettingsSub = F.GI->GetSubsystem<UTASettingsSubsystem>();
	if (!TestTrue(TEXT("chain and settings exist"), Chain && SettingsSub)) { return false; }

	// No provider, "None" selected: Model mode must still build from the bundled templates.
	Chain->SetProviders({});
	FTASettingsData Settings = SettingsSub->GetSettings();
	Settings.AiProvider = ETAAiProvider::None;
	SettingsSub->UpdateSettings(Settings, false);

	// The widget's outer must be the world (a bare test GameInstance has no world context), so create it before the
	// game instance is attached to the world, like the other panel fixtures do.
	F.World->SetGameInstance(nullptr);
	UTAPanelAiBuilder* Panel = CreateWidget<UTAPanelAiBuilder>(F.World, UTAPanelAiBuilder::StaticClass());
	F.World->SetGameInstance(F.GI);
	if (!TestNotNull(TEXT("panel"), Panel)) { return false; }
	TSharedRef<SWidget> Keep = Panel->TakeWidget();

	UButton* TowerBtn = Panel->GetModeButton(ETAAiBuildMode::Tower);
	UButton* ModelBtn = Panel->GetModeButton(ETAAiBuildMode::Model);
	if (!TestTrue(TEXT("both mode buttons exist"), TowerBtn && ModelBtn)) { return false; }
	TestTrue(TEXT("Tower is the default mode"), Panel->GetBuildMode() == ETAAiBuildMode::Tower);

	UUniformGridPanel* Grid = Cast<UUniformGridPanel>(Panel->WidgetTree->FindWidget(TEXT("FormGrid")));
	UMultiLineEditableTextBox* Prompt = Cast<UMultiLineEditableTextBox>(Panel->WidgetTree->FindWidget(TEXT("PromptInput")));
	UButton* Build = Cast<UButton>(Panel->WidgetTree->FindWidget(TEXT("BuildButton")));
	if (!TestTrue(TEXT("grid, prompt and build button exist"), Grid && Prompt && Build)) { return false; }
	TestTrue(TEXT("the form grid is shown for towers"), Grid->GetVisibility() != ESlateVisibility::Collapsed);
	const FString TowerHint = Prompt->GetHintText().ToString();

	// Click the Model button: the form grid goes, the hint changes.
	ModelBtn->OnClicked.Broadcast();
	TestTrue(TEXT("Model mode"), Panel->GetBuildMode() == ETAAiBuildMode::Model);
	TestTrue(TEXT("the tower form grid is hidden in Model mode"), Grid->GetVisibility() == ESlateVisibility::Collapsed);
	TestTrue(TEXT("the hint now talks about models and scenes"), Prompt->GetHintText().ToString() != TowerHint && Prompt->GetHintText().ToString().Contains(TEXT("palms")));

	// An empty prompt builds nothing.
	Prompt->SetText(FText::GetEmpty());
	Build->OnClicked.Broadcast();
	TestEqual(TEXT("an empty prompt places nothing"), CountModelComponents(F.Project), 0);
	TestFalse(TEXT("and the panel is not left 'building'"), Panel->IsBuilding());

	// "a villa and 2 benches" through the real Build button: no AI, so the templates are placed (1 villa + 2 benches).
	Prompt->SetText(FText::FromString(TEXT("a villa and 2 benches")));
	Build->OnClicked.Broadcast();
	TestEqual(TEXT("3 models placed round the site pin"), CountModelComponents(F.Project), 3);
	TestFalse(TEXT("the panel finished (synchronous fallback)"), Panel->IsBuilding());

	// Back to Tower: the grid returns.
	TowerBtn->OnClicked.Broadcast();
	TestTrue(TEXT("Tower mode again"), Panel->GetBuildMode() == ETAAiBuildMode::Tower);
	TestTrue(TEXT("the form grid is back"), Grid->GetVisibility() != ESlateVisibility::Collapsed);
	TestEqual(TEXT("the tower hint is back"), Prompt->GetHintText().ToString(), TowerHint);
	return true;
}
