#include "Misc/AutomationTest.h"
#include "HAL/PlatformTime.h"
#include "Models/TAGltfParser.h"
#include "Models/TAModelThumbnail.h"
#include "Tests/TAModelTestKit.h"

// BT-52 (card 51): our own glTF / GLB reader and the software thumbnail.
// Every file here is built in memory (Tests/TAModelTestKit.h) in glTF space, the way an exporter writes it.

using namespace TAModelTestKit;

namespace TAModelParserTestsPrivate
{
	static FTAGltfResult ParseSpec(const FGlbSpec& Spec, const FTAGltfLimits& Limits = FTAGltfLimits())
	{
		return FTAGltf::Parse(BuildGlb(Spec), Limits);
	}

	static FGlbSpec BoxSpec(const FVector3f& Half = FVector3f(1.f, 1.f, 1.f))
	{
		FGlbSpec S;
		S.Meshes.Add(MakeBox(Half));
		return S;
	}

	static FVector PrimitiveCentre(const FTAGltfPrimitive& P)
	{
		FVector Sum = FVector::ZeroVector;
		for (const FVector3f& V : P.Positions)
		{
			Sum += FVector(V);
		}
		return P.Positions.Num() > 0 ? Sum / static_cast<double>(P.Positions.Num()) : FVector::ZeroVector;
	}

	static bool HasWarning(const FTAGltfResult& R, const TCHAR* Needle)
	{
		return R.Warnings.ContainsByPredicate([Needle](const FString& W) { return W.Contains(Needle); });
	}
}

// ---------------------------------------------------------------------------------------------
// A valid model: size mapping, pivot, winding, normals, materials
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGltfBoxTest, "TwinArchitect.Models.Parser.Box",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAGltfBoxTest::RunTest(const FString& Parameters)
{
	using namespace TAModelParserTestsPrivate;

	// glTF extents: X (width) 4, Y (height) 3, Z (depth, the front) 2 -> Unreal X (front) 2, Y (side) 4, Z (up) 3.
	const FTAGltfResult R = ParseSpec(BoxSpec(FVector3f(2.f, 1.5f, 1.f)));
	if (!TestTrue(TEXT("box parses"), R.bOk)) { AddError(R.Error); return false; }
	TestTrue(TEXT("no error text on success"), R.Error.IsEmpty());
	TestEqual(TEXT("12 triangles"), R.Model.TriangleCount, 12);
	TestEqual(TEXT("8 vertices"), R.Model.VertexCount, 8);
	TestEqual(TEXT("one primitive"), R.Model.Primitives.Num(), 1);

	const FVector Size = R.Model.GetSizeM();
	TestEqual(TEXT("front (glTF Z) -> Unreal X, metres"), Size.X, 2.0, 0.01);
	TestEqual(TEXT("width (glTF X) -> Unreal Y, metres"), Size.Y, 4.0, 0.01);
	TestEqual(TEXT("height (glTF Y) -> Unreal Z, metres"), Size.Z, 3.0, 0.01);

	// Pivot = bottom centre of the bounds: stands on the ground, centred.
	TestEqual(TEXT("minimum Z is the ground"), R.Model.Bounds.Min.Z, 0.0, 0.01);
	TestEqual(TEXT("centred in X"), (R.Model.Bounds.Min.X + R.Model.Bounds.Max.X) * 0.5, 0.0, 0.01);
	TestEqual(TEXT("centred in Y"), (R.Model.Bounds.Min.Y + R.Model.Bounds.Max.Y) * 0.5, 0.0, 0.01);

	int32 Bad = -1;
	TestTrue(TEXT("every triangle faces outward (module winding convention) and normals agree"),
		IsOutwardAndConsistent(R.Model, true, &Bad));
	TestEqual(TEXT("no inward triangles"), Bad, 0);

	// No material in the file -> one default grey material.
	TestEqual(TEXT("default material only"), R.Model.Materials.Num(), 1);
	TestEqual(TEXT("primitive uses the default material"), R.Model.Primitives[0].MaterialIndex, 0);
	TestTrue(TEXT("default is grey"), FMath::IsNearlyEqual(R.Model.Materials[0].BaseColour.R, 0.72f, 0.01f));

	// Pyramid: also outward (its vertex normals lean, so only the winding and unit length are checked).
	FGlbSpec Pyramid;
	Pyramid.Meshes.Add(MakePyramid(6.f, 4.f, 5.f));
	const FTAGltfResult P = ParseSpec(Pyramid);
	if (TestTrue(TEXT("pyramid parses"), P.bOk))
	{
		TestEqual(TEXT("pyramid triangles"), P.Model.TriangleCount, 6);
		TestTrue(TEXT("pyramid faces outward"), IsOutwardAndConsistent(P.Model, false));
		TestEqual(TEXT("pyramid height"), P.Model.GetSizeM().Z, 5.0, 0.01);
	}

	// 32-bit indices give the same model.
	FGlbSpec Wide = BoxSpec();
	Wide.bIndices16 = false;
	const FTAGltfResult W = ParseSpec(Wide);
	TestTrue(TEXT("32-bit indices parse"), W.bOk && W.Model.TriangleCount == 12);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Handedness: one CCW triangle seen from glTF +Z faces Unreal +X
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGltfHandednessTest, "TwinArchitect.Models.Parser.Handedness",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAGltfHandednessTest::RunTest(const FString& Parameters)
{
	using namespace TAModelParserTestsPrivate;

	// (0,0,0) (1,0,0) (0,1,0) is counter-clockwise seen from +Z, so its front faces glTF +Z = Unreal +X.
	const FTAGltfResult R = FTAGltf::Parse(MakeGlb(FTriJson().ToString(), TriBin()));
	if (!TestTrue(TEXT("triangle parses"), R.bOk)) { AddError(R.Error); return false; }
	if (!TestEqual(TEXT("one primitive"), R.Model.Primitives.Num(), 1) || !TestEqual(TEXT("one triangle"), R.Model.TriangleCount, 1)) { return false; }
	const FTAGltfPrimitive& P = R.Model.Primitives[0];
	const FVector A(P.Positions[P.Indices[0]]), B(P.Positions[P.Indices[1]]), C(P.Positions[P.Indices[2]]);
	const FVector Normal = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
	TestTrue(TEXT("front of the triangle faces Unreal +X"), Normal.X > 0.99);

	// glTF +X is Unreal -Y, glTF +Y is Unreal +Z: the triangle's legs are 100 cm long on those axes.
	const FVector Extent = R.Model.Bounds.GetSize();
	TestEqual(TEXT("1 m wide (Unreal Y)"), Extent.Y, 100.0, 0.1);
	TestEqual(TEXT("1 m tall (Unreal Z)"), Extent.Z, 100.0, 0.1);
	TestEqual(TEXT("flat (Unreal X)"), Extent.X, 0.0, 0.1);

	// A triangle strip alternates its winding in the file, a fan shares its first vertex; every triangle must still face +X.
	for (const int32 Mode : { 5, 6 })
	{
		// Strip: zig-zag order. Fan: the corners in a cycle. Both describe the same CCW unit square seen from +Z.
		const float Strip[4][3] = { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { 1, 1, 0 } };
		const float Fan[4][3] = { { 0, 0, 0 }, { 1, 0, 0 }, { 1, 1, 0 }, { 0, 1, 0 } };
		const float (&Quad)[4][3] = (Mode == 5) ? Strip : Fan;
		TArray<uint8> Bin;
		for (const auto& V : Quad) { PutF32(Bin, V[0]); PutF32(Bin, V[1]); PutF32(Bin, V[2]); }
		FTriJson J;
		J.Meshes = FString::Printf(TEXT("[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"mode\":%d}]}]"), Mode);
		J.Accessors = TEXT("[{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"}]");
		J.BufferViews = TEXT("[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":48}]");
		J.Buffers = TEXT("[{\"byteLength\":48}]");
		const FTAGltfResult S = FTAGltf::Parse(MakeGlb(J.ToString(), Bin));
		if (!TestTrue(*FString::Printf(TEXT("mode %d parses"), Mode), S.bOk)) { AddError(S.Error); continue; }
		TestEqual(*FString::Printf(TEXT("mode %d: 2 triangles"), Mode), S.Model.TriangleCount, 2);
		int32 Facing = 0;
		const FTAGltfPrimitive& Q = S.Model.Primitives[0];
		for (int32 t = 0; t + 2 < Q.Indices.Num(); t += 3)
		{
			const FVector QA(Q.Positions[Q.Indices[t]]), QB(Q.Positions[Q.Indices[t + 1]]), QC(Q.Positions[Q.Indices[t + 2]]);
			Facing += FVector::CrossProduct(QB - QA, QC - QA).GetSafeNormal().X > 0.99 ? 1 : 0;
		}
		TestEqual(*FString::Printf(TEXT("mode %d: both triangles face +X"), Mode), Facing, 2);
	}

	// Non-indexed geometry: every 3 positions are a triangle.
	FTriJson Plain;
	Plain.Meshes = TEXT("[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]");
	const FTAGltfResult N = FTAGltf::Parse(MakeGlb(Plain.ToString(), TriBin()));
	TestTrue(TEXT("non-indexed triangle"), N.bOk && N.Model.TriangleCount == 1);

	// Unsigned-byte indices.
	TArray<uint8> ByteBin = TriBin();
	ByteBin[36] = 0; ByteBin[37] = 1; ByteBin[38] = 2; ByteBin[39] = 0;
	FTriJson Bytes;
	Bytes.Accessors = TEXT("[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},{\"bufferView\":1,\"componentType\":5121,\"count\":3,\"type\":\"SCALAR\"}]");
	Bytes.BufferViews = TEXT("[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":3}]");
	const FTAGltfResult U = FTAGltf::Parse(MakeGlb(Bytes.ToString(), ByteBin));
	TestTrue(TEXT("unsigned-byte indices"), U.bOk && U.Model.TriangleCount == 1);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Node transforms (TRS, matrix, hierarchy, mirror, instancing)
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGltfNodesTest, "TwinArchitect.Models.Parser.NodeTransforms",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAGltfNodesTest::RunTest(const FString& Parameters)
{
	using namespace TAModelParserTestsPrivate;

	// Scale: a 2 m cube scaled x2 is 4 m.
	{
		FGlbSpec S = BoxSpec();
		S.NodesJson = TEXT("{\"mesh\":0,\"scale\":[2,2,2]}");
		const FTAGltfResult R = ParseSpec(S);
		if (TestTrue(TEXT("scale node parses"), R.bOk))
		{
			const FVector Size = R.Model.GetSizeM();
			TestTrue(TEXT("cube scaled to 4 m"), FMath::IsNearlyEqual(Size.X, 4.0, 0.01) && FMath::IsNearlyEqual(Size.Y, 4.0, 0.01) && FMath::IsNearlyEqual(Size.Z, 4.0, 0.01));
		}
	}

	// Rotation: 90 degrees about glTF Y (up) turns a 4 (X) x 2 (Y) x 2 (Z) box into 2 x 2 x 4.
	{
		FGlbSpec S = BoxSpec(FVector3f(2.f, 1.f, 1.f));
		S.NodesJson = TEXT("{\"mesh\":0,\"rotation\":[0,0.70710678,0,0.70710678]}");
		const FTAGltfResult R = ParseSpec(S);
		if (TestTrue(TEXT("rotated node parses"), R.bOk))
		{
			const FVector Size = R.Model.GetSizeM(); // Unreal X = glTF Z, Y = glTF X, Z = glTF Y
			TestTrue(TEXT("rotated box is 4 (front) x 2 x 2"), FMath::IsNearlyEqual(Size.X, 4.0, 0.02) && FMath::IsNearlyEqual(Size.Y, 2.0, 0.02) && FMath::IsNearlyEqual(Size.Z, 2.0, 0.02));
			TestTrue(TEXT("still outward after the rotation"), IsOutwardAndConsistent(R.Model, true));
		}
	}

	// Two boxes: the second moved +10 m along glTF X by TRS. glTF +X is Unreal -Y.
	for (const bool bUseMatrix : { false, true })
	{
		FGlbSpec S;
		S.Meshes.Add(MakeBox(FVector3f(1.f, 1.f, 1.f)));
		S.NodesJson = bUseMatrix
			? TEXT("{\"mesh\":0},{\"mesh\":0,\"matrix\":[1,0,0,0, 0,1,0,0, 0,0,1,0, 10,0,0,1]}")
			: TEXT("{\"mesh\":0},{\"mesh\":0,\"translation\":[10,0,0]}");
		S.SceneNodes = TEXT("0,1");
		const FTAGltfResult R = ParseSpec(S);
		const TCHAR* Kind = bUseMatrix ? TEXT("matrix") : TEXT("TRS");
		if (!TestTrue(*FString::Printf(TEXT("%s: two instances parse"), Kind), R.bOk)) { AddError(R.Error); continue; }
		TestEqual(*FString::Printf(TEXT("%s: the mesh is used twice"), Kind), R.Model.TriangleCount, 24);
		if (TestEqual(*FString::Printf(TEXT("%s: two primitives"), Kind), R.Model.Primitives.Num(), 2))
		{
			const double DeltaY = PrimitiveCentre(R.Model.Primitives[1]).Y - PrimitiveCentre(R.Model.Primitives[0]).Y;
			TestEqual(*FString::Printf(TEXT("%s: +10 m on glTF X is -1000 cm on Unreal Y"), Kind), DeltaY, -1000.0, 0.5);
			TestEqual(*FString::Printf(TEXT("%s: nothing moved in X"), Kind),
				PrimitiveCentre(R.Model.Primitives[1]).X - PrimitiveCentre(R.Model.Primitives[0]).X, 0.0, 0.5);
		}
		const FVector Size = R.Model.GetSizeM();
		TestEqual(*FString::Printf(TEXT("%s: 12 m across (Unreal Y)"), Kind), Size.Y, 12.0, 0.01);
	}

	// Hierarchy: the child inherits the parent's scale AND translation. Node 0 (scale 3) -> child translated 1 -> world x = 3,
	// box half-extent 3: spans x 0..6. A second root box at the origin spans -1..1. Union: x 7, y 6, z 6.
	{
		FGlbSpec S = BoxSpec();
		S.NodesJson = TEXT("{\"children\":[1],\"scale\":[3,3,3]},{\"mesh\":0,\"translation\":[1,0,0]},{\"mesh\":0}");
		S.SceneNodes = TEXT("0,2");
		const FTAGltfResult R = ParseSpec(S);
		if (TestTrue(TEXT("hierarchy parses"), R.bOk))
		{
			const FVector Size = R.Model.GetSizeM();
			TestTrue(TEXT("parent transform applies to the child"),
				FMath::IsNearlyEqual(Size.X, 6.0, 0.01) && FMath::IsNearlyEqual(Size.Y, 7.0, 0.01) && FMath::IsNearlyEqual(Size.Z, 6.0, 0.01));
		}
	}

	// Mirrored node (negative scale): the winding is corrected, so faces still point outward.
	for (const TCHAR* Scale : { TEXT("[-1,1,1]"), TEXT("[1,-1,1]"), TEXT("[1,1,-1]"), TEXT("[-1,-1,-1]"), TEXT("[-2,3,1]") })
	{
		FGlbSpec S;
		S.Meshes.Add(MakePyramid(4.f, 2.f, 3.f));
		S.NodesJson = FString::Printf(TEXT("{\"mesh\":0,\"scale\":%s,\"translation\":[1,2,3]}"), Scale);
		const FTAGltfResult R = ParseSpec(S);
		if (TestTrue(*FString::Printf(TEXT("mirror %s parses"), Scale), R.bOk))
		{
			TestTrue(*FString::Printf(TEXT("mirror %s: faces still outward"), Scale), IsOutwardAndConsistent(R.Model, false));
		}
	}

	// Nodes with no mesh (groups) and a scene that lists only some nodes.
	{
		FGlbSpec S = BoxSpec();
		S.NodesJson = TEXT("{\"children\":[1]},{\"mesh\":0},{\"mesh\":0}");
		S.SceneNodes = TEXT("0");
		const FTAGltfResult R = ParseSpec(S);
		TestTrue(TEXT("only the scene's nodes are shown (one box)"), R.bOk && R.Model.TriangleCount == 12);
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Materials, textures, warnings
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGltfMaterialsTest, "TwinArchitect.Models.Parser.Materials",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAGltfMaterialsTest::RunTest(const FString& Parameters)
{
	using namespace TAModelParserTestsPrivate;

	{
		FGlbSpec S = BoxSpec();
		S.Material = 1;
		S.MaterialsJson = TEXT("[{\"pbrMetallicRoughness\":{\"baseColorFactor\":[1,0,0,1]}},")
			TEXT("{\"name\":\"Glass\",\"alphaMode\":\"BLEND\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0,0,1,0.4]}}]");
		const FTAGltfResult R = ParseSpec(S);
		if (TestTrue(TEXT("materials parse"), R.bOk) && TestEqual(TEXT("default + 2 file materials"), R.Model.Materials.Num(), 3))
		{
			TestTrue(TEXT("material 0 of the file is index 1: red"), R.Model.Materials[1].BaseColour.Equals(FLinearColor(1, 0, 0, 1), 0.01f));
			TestFalse(TEXT("opaque"), R.Model.Materials[1].bBlend);
			TestEqual(TEXT("glass name kept"), R.Model.Materials[2].Name, FString(TEXT("Glass")));
			TestTrue(TEXT("blend flag"), R.Model.Materials[2].bBlend);
			TestEqual(TEXT("blend keeps its alpha"), R.Model.Materials[2].BaseColour.A, 0.4f, 0.01f);
			TestEqual(TEXT("primitive points at file material 1 -> index 2"), R.Model.Primitives[0].MaterialIndex, 2);
		}
	}

	// An opaque material ignores the alpha in its colour factor.
	{
		FGlbSpec S = BoxSpec();
		S.Material = 0;
		S.MaterialsJson = TEXT("[{\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.5,0.5,0.5,0.2]}}]");
		const FTAGltfResult R = ParseSpec(S);
		TestTrue(TEXT("opaque material alpha forced to 1"), R.bOk && FMath::IsNearlyEqual(R.Model.Materials[1].BaseColour.A, 1.f));
	}

	// A material index that does not exist falls back to the default material instead of failing.
	{
		FGlbSpec S = BoxSpec();
		S.Material = 7;
		const FTAGltfResult R = ParseSpec(S);
		TestTrue(TEXT("missing material -> default"), R.bOk && R.Model.Primitives[0].MaterialIndex == 0);
	}

	// Embedded PNG (bufferView): the average colour tints the material.
	{
		FGlbSpec S = BoxSpec();
		S.ExtraBin = MakePng(FColor(255, 0, 0, 255));
		S.ExtraImages = TEXT("[{\"bufferView\":2,\"mimeType\":\"image/png\"}]");
		S.ExtraTextures = TEXT("[{\"source\":0}]");
		S.Material = 0;
		S.MaterialsJson = TEXT("[{\"pbrMetallicRoughness\":{\"baseColorFactor\":[1,1,1,1],\"baseColorTexture\":{\"index\":0}}}]");
		if (!TestTrue(TEXT("test PNG was encoded"), S.ExtraBin.Num() > 8)) { return false; }
		const FTAGltfResult R = ParseSpec(S);
		if (TestTrue(TEXT("textured model parses"), R.bOk))
		{
			TestTrue(TEXT("texture noticed"), R.Model.Materials[1].bHadTexture);
			TestTrue(TEXT("red texture -> red material"),
				R.Model.Materials[1].BaseColour.R > 0.9f && R.Model.Materials[1].BaseColour.G < 0.05f && R.Model.Materials[1].BaseColour.B < 0.05f);
		}

		// Decompression-bomb guard: a limit below the image's pixel count ignores the texture (with a warning), the model still imports.
		FTAGltfLimits Tiny;
		Tiny.MaxTexturePixels = 1;
		const FTAGltfResult B = ParseSpec(S, Tiny);
		TestTrue(TEXT("over-limit texture: model still imports"), B.bOk);
		TestTrue(TEXT("over-limit texture: warned"), HasWarning(B, TEXT("pixels")));
		TestTrue(TEXT("over-limit texture: material stays white"), B.bOk && B.Model.Materials[1].BaseColour.G > 0.9f);

		// The same image as a data: URI.
		FGlbSpec D = BoxSpec();
		D.Material = 0;
		D.ExtraImages = FString::Printf(TEXT("[{\"uri\":\"data:image/png;base64,%s\"}]"), *FBase64::Encode(S.ExtraBin));
		D.ExtraTextures = S.ExtraTextures;
		D.MaterialsJson = S.MaterialsJson;
		const FTAGltfResult DR = ParseSpec(D);
		TestTrue(TEXT("data-URI image parses and tints"), DR.bOk && DR.Model.Materials[1].BaseColour.R > 0.9f && DR.Model.Materials[1].BaseColour.G < 0.05f);
	}

	// Garbage where a PNG should be: ignored with a warning, never fatal.
	{
		FGlbSpec S = BoxSpec();
		S.ExtraBin.Init(0x42, 16);
		S.ExtraImages = TEXT("[{\"bufferView\":2}]");
		S.ExtraTextures = TEXT("[{\"source\":0}]");
		S.Material = 0;
		S.MaterialsJson = TEXT("[{\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0}}}]");
		const FTAGltfResult R = ParseSpec(S);
		TestTrue(TEXT("undecodable texture: model imports"), R.bOk);
		TestTrue(TEXT("undecodable texture: warned"), HasWarning(R, TEXT("texture")));
	}

	// Things that are ignored (not rejected) say so.
	{
		FGlbSpec S = BoxSpec();
		S.Extra = TEXT(",\"animations\":[{}],\"skins\":[{}],\"extensionsUsed\":[\"KHR_materials_unlit\"]");
		const FTAGltfResult R = ParseSpec(S);
		TestTrue(TEXT("animated / skinned file still imports (static)"), R.bOk);
		TestTrue(TEXT("animation warning"), HasWarning(R, TEXT("Animations")));
		TestTrue(TEXT("skin warning"), HasWarning(R, TEXT("Skinning")));
		TestTrue(TEXT("extension warning"), HasWarning(R, TEXT("extensions")));
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// .gltf text with data: URIs
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGltfTextTest, "TwinArchitect.Models.Parser.GltfText",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAGltfTextTest::RunTest(const FString& Parameters)
{
	using namespace TAModelParserTestsPrivate;

	const FGlbSpec Spec = BoxSpec(FVector3f(2.f, 1.f, 3.f));
	const FTAGltfResult Glb = FTAGltf::Parse(BuildGlb(Spec));
	const FTAGltfResult Text = FTAGltf::Parse(BuildGltfText(Spec));
	const FTAGltfResult Bom = FTAGltf::Parse(BuildGltfText(Spec, true));
	if (!TestTrue(TEXT("glb parses"), Glb.bOk) || !TestTrue(TEXT(".gltf with a data URI parses"), Text.bOk) || !TestTrue(TEXT(".gltf with a BOM parses"), Bom.bOk))
	{
		AddError(Text.Error + Bom.Error);
		return false;
	}
	TestFalse(TEXT("the .gltf is text, not a GLB"), FTAGltf::LooksLikeGlb(BuildGltfText(Spec)));
	TestTrue(TEXT("the .glb is a GLB"), FTAGltf::LooksLikeGlb(BuildGlb(Spec)));
	TestEqual(TEXT(".gltf = .glb triangles"), Text.Model.TriangleCount, Glb.Model.TriangleCount);
	TestTrue(TEXT(".gltf = .glb size"), Text.Model.GetSizeM().Equals(Glb.Model.GetSizeM(), 1e-6));
	TestTrue(TEXT("BOM .gltf = .glb size"), Bom.Model.GetSizeM().Equals(Glb.Model.GetSizeM(), 1e-6));

	// Whitespace before the JSON is fine.
	TArray<uint8> Padded = Utf8Bytes(TEXT("  \r\n\t"));
	Padded.Append(BuildGltfText(Spec));
	TestTrue(TEXT("leading whitespace"), FTAGltf::Parse(Padded).bOk);

	FString Json;
	TArray<uint8> Bin;
	BuildGltf(Spec, Json, Bin);
	const FString Base = FString::Printf(TEXT("\"buffers\":[{\"byteLength\":%d}]"), Bin.Num());

	// External files are never read: a .bin / image path, a file: URL and an http URL are all refused, and the reason names the problem.
	for (const TCHAR* Uri : { TEXT("model.bin"), TEXT("../../secret.bin"), TEXT("C:\\Windows\\win.ini"), TEXT("file:///C:/Windows/win.ini"),
		TEXT("http://example.invalid/x.bin"), TEXT("\\\\server\\share\\x.bin") })
	{
		const FString Escaped = FString(Uri).Replace(TEXT("\\"), TEXT("\\\\")); // backslashes must be escaped inside a JSON string
		const FString Bad = Json.Replace(*Base, *FString::Printf(TEXT("\"buffers\":[{\"byteLength\":%d,\"uri\":\"%s\"}]"), Bin.Num(), *Escaped));
		const FTAGltfResult R = FTAGltf::Parse(Utf8Bytes(Bad));
		TestFalse(*FString::Printf(TEXT("external uri '%s' refused"), Uri), R.bOk);
		TestTrue(*FString::Printf(TEXT("external uri '%s': the reason says another file"), Uri), R.Error.Contains(TEXT("another file")));
	}
	// External image.
	{
		FGlbSpec S = BoxSpec();
		S.Material = 0;
		S.ExtraImages = TEXT("[{\"uri\":\"texture.png\"}]");
		S.ExtraTextures = TEXT("[{\"source\":0}]");
		S.MaterialsJson = TEXT("[{\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0}}}]");
		const FTAGltfResult R = ParseSpec(S);
		TestFalse(TEXT("external image refused"), R.bOk);
		TestTrue(TEXT("external image: reason says another file"), R.Error.Contains(TEXT("another file")));
	}

	// Broken data URIs.
	const FString Corrupt = FString::Printf(TEXT("\"buffers\":[{\"byteLength\":%d,\"uri\":\"data:application/octet-stream;base64,!!!!not-base64!!!!\"}]"), Bin.Num());
	TestFalse(TEXT("bad base64 refused"), FTAGltf::Parse(Utf8Bytes(Json.Replace(*Base, *Corrupt))).bOk);
	const FString NoBase64 = FString::Printf(TEXT("\"buffers\":[{\"byteLength\":%d,\"uri\":\"data:text/plain,hello\"}]"), Bin.Num());
	TestFalse(TEXT("data URI without base64 refused"), FTAGltf::Parse(Utf8Bytes(Json.Replace(*Base, *NoBase64))).bOk);
	const FString NoComma = FString::Printf(TEXT("\"buffers\":[{\"byteLength\":%d,\"uri\":\"data:application/octet-stream;base64\"}]"), Bin.Num());
	TestFalse(TEXT("data URI without a payload refused"), FTAGltf::Parse(Utf8Bytes(Json.Replace(*Base, *NoComma))).bOk);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Hostile files: every one is refused with a reason, none crashes, none allocates what it claims
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGltfHostileTest, "TwinArchitect.Models.Parser.Hostile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAGltfHostileTest::RunTest(const FString& Parameters)
{
	using namespace TAModelParserTestsPrivate;

	int32 Refused = 0;
	auto Expect = [this, &Refused](const TCHAR* Name, const TArray<uint8>& Bytes, const FTAGltfLimits& Limits = FTAGltfLimits())
	{
		const double Start = FPlatformTime::Seconds();
		const FTAGltfResult R = FTAGltf::Parse(Bytes, Limits);
		const double Took = FPlatformTime::Seconds() - Start;
		TestFalse(*FString::Printf(TEXT("%s: refused"), Name), R.bOk);
		TestFalse(*FString::Printf(TEXT("%s: gives a reason"), Name), R.Error.IsEmpty());
		TestTrue(*FString::Printf(TEXT("%s: refused quickly (%.2fs)"), Name, Took), Took < 5.0);
		Refused += R.bOk ? 0 : 1;
	};
	auto Glb = [](const FTriJson& J, const TArray<uint8>& Bin = TriBin()) { return MakeGlb(J.ToString(), Bin); };

	// ---- Not a model at all ----
	Expect(TEXT("empty"), TArray<uint8>());
	Expect(TEXT("3 bytes"), TArray<uint8>({ 1, 2, 3 }));
	{ TArray<uint8> Junk; Junk.Init(0xFF, 256); Expect(TEXT("0xFF junk"), Junk); }
	{ TArray<uint8> Zero; Zero.Init(0, 256); Expect(TEXT("zeros"), Zero); }
	Expect(TEXT("plain text"), Utf8Bytes(TEXT("this is not a model, it is a sentence of at least twelve bytes")));
	Expect(TEXT("JSON array"), Utf8Bytes(TEXT("[1,2,3,4,5,6,7,8,9,10,11,12]")));
	Expect(TEXT("JSON without asset"), Utf8Bytes(TEXT("{\"nodes\":[],\"meshes\":[],\"scenes\":[]}")));
	Expect(TEXT("glTF 1.0"), Glb([] { FTriJson J; J.Asset = TEXT("{\"version\":\"1.0\"}"); return J; }()));
	Expect(TEXT("asset without version"), Glb([] { FTriJson J; J.Asset = TEXT("{}"); return J; }()));
	Expect(TEXT("truncated JSON"), [&] { FString S = FTriJson().ToString(); return Utf8Bytes(S.LeftChop(12)); }());

	// ---- GLB container damage ----
	{
		const TArray<uint8> Good = Glb(FTriJson());
		TArray<uint8> Half = Good;
		Half.SetNum(Good.Num() / 2);
		Expect(TEXT("GLB cut in half"), Half);

		TArray<uint8> V1 = Good;
		V1[4] = 1;
		Expect(TEXT("GLB version 1"), V1);

		TArray<uint8> LongHeader = Good;
		LongHeader[8] = 0xFF; LongHeader[9] = 0xFF; LongHeader[10] = 0xFF; LongHeader[11] = 0x7F; // declares 2 GB
		Expect(TEXT("GLB declares more bytes than it has"), LongHeader);

		TArray<uint8> ShortHeader = Good;
		ShortHeader[8] = 4; ShortHeader[9] = 0; ShortHeader[10] = 0; ShortHeader[11] = 0; // declares 4 bytes
		Expect(TEXT("GLB declares fewer bytes than its header"), ShortHeader);

		TArray<uint8> HugeChunk = Good;
		HugeChunk[12] = 0xFF; HugeChunk[13] = 0xFF; HugeChunk[14] = 0xFF; HugeChunk[15] = 0xFF; // JSON chunk of 4 GB
		Expect(TEXT("GLB JSON chunk length 0xFFFFFFFF"), HugeChunk);

		TArray<uint8> NotJsonFirst = Good;
		NotJsonFirst[16] = 'B'; NotJsonFirst[17] = 'I'; NotJsonFirst[18] = 'N'; NotJsonFirst[19] = 0;
		Expect(TEXT("GLB whose first chunk is not JSON"), NotJsonFirst);

		TArray<uint8> HeaderOnly;
		PutU32(HeaderOnly, 0x46546C67u); PutU32(HeaderOnly, 2); PutU32(HeaderOnly, 12);
		Expect(TEXT("GLB header only"), HeaderOnly);
	}

	// ---- Bad numbers and offsets ----
	{ FTriJson J; J.Accessors = TEXT("[{\"bufferView\":0,\"componentType\":5126,\"count\":2000000000,\"type\":\"VEC3\"},{\"bufferView\":1,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}]");
	  Expect(TEXT("accessor count 2 billion"), Glb(J)); }
	{ FTriJson J; J.Accessors = TEXT("[{\"bufferView\":0,\"componentType\":5126,\"count\":-5,\"type\":\"VEC3\"},{\"bufferView\":1,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}]");
	  Expect(TEXT("accessor count negative"), Glb(J)); }
	{ FTriJson J; J.Accessors = TEXT("[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"byteOffset\":4294967295},{\"bufferView\":1,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}]");
	  Expect(TEXT("accessor byteOffset 4 GB"), Glb(J)); }
	{ FTriJson J; J.BufferViews = TEXT("[{\"buffer\":0,\"byteOffset\":4294967295,\"byteLength\":4294967295},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":6}]");
	  Expect(TEXT("bufferView offset + length overflow 32 bits"), Glb(J)); }
	{ FTriJson J; J.BufferViews = TEXT("[{\"buffer\":0,\"byteOffset\":-4,\"byteLength\":36},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":6}]");
	  Expect(TEXT("bufferView negative offset"), Glb(J)); }
	{ FTriJson J; J.BufferViews = TEXT("[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36,\"byteStride\":7},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":6}]");
	  Expect(TEXT("bufferView byteStride 7"), Glb(J)); }
	{ FTriJson J; J.BufferViews = TEXT("[{\"buffer\":9,\"byteOffset\":0,\"byteLength\":36},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":6}]");
	  Expect(TEXT("bufferView points at a missing buffer"), Glb(J)); }
	{ FTriJson J; J.Buffers = TEXT("[{\"byteLength\":99999999}]");
	  Expect(TEXT("buffer claims more bytes than the file has"), Glb(J)); }
	{ FTriJson J; J.Buffers = TEXT("[{\"byteLength\":-1}]");
	  Expect(TEXT("buffer byteLength negative"), Glb(J)); }
	{ FTriJson J; J.Buffers = TEXT("[{\"byteLength\":1e30}]");
	  Expect(TEXT("buffer byteLength 1e30"), Glb(J)); }
	{ FTriJson J; J.Buffers = TEXT("[{\"byteLength\":44},{\"byteLength\":44}]");
	  Expect(TEXT("second buffer has no data"), Glb(J)); }
	{ FTriJson J; J.Meshes = TEXT("[{\"primitives\":[{\"attributes\":{\"POSITION\":99},\"indices\":1}]}]");
	  Expect(TEXT("accessor index out of range"), Glb(J)); }
	{ FTriJson J; J.Meshes = TEXT("[{\"primitives\":[{\"attributes\":{\"POSITION\":-1},\"indices\":1}]}]");
	  Expect(TEXT("accessor index -1"), Glb(J)); }
	{ FTriJson J; J.Meshes = TEXT("[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":99}]}]");
	  Expect(TEXT("index accessor out of range"), Glb(J)); }
	{ FTriJson J; J.Meshes = TEXT("[{\"primitives\":[{\"attributes\":{\"POSITION\":1},\"indices\":1}]}]");
	  Expect(TEXT("POSITION points at a SCALAR accessor"), Glb(J)); }
	{ FTriJson J; J.Accessors = TEXT("[{\"bufferView\":0,\"componentType\":5123,\"count\":3,\"type\":\"VEC3\"},{\"bufferView\":1,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}]");
	  Expect(TEXT("POSITION stored as shorts (quantised)"), Glb(J)); }
	{ FTriJson J; J.Accessors = TEXT("[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},{\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"SCALAR\"}]");
	  Expect(TEXT("indices stored as floats"), Glb(J)); }
	{ FTriJson J; J.Accessors = TEXT("[{\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},{\"bufferView\":1,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}]");
	  Expect(TEXT("POSITION accessor without a bufferView (Draco / sparse only)"), Glb(J)); }
	Expect(TEXT("index points past the vertex list"), Glb(FTriJson(), TriBin(0, 1, 7)));
	Expect(TEXT("index 65535"), Glb(FTriJson(), TriBin(0, 1, 65535)));

	// ---- Bad geometry values ----
	{
		TArray<uint8> NaN = TriBin();
		const uint32 NaNBits = 0x7FC00000u;
		FMemory::Memcpy(NaN.GetData() + 28, &NaNBits, 4); // vertex 2, Y
		Expect(TEXT("NaN position"), Glb(FTriJson(), NaN));
		TArray<uint8> Inf = TriBin();
		const uint32 InfBits = 0x7F800000u;
		FMemory::Memcpy(Inf.GetData() + 12, &InfBits, 4); // vertex 1, X
		Expect(TEXT("infinite position"), Glb(FTriJson(), Inf));
		Expect(TEXT("position 1e30"), Glb(FTriJson(), TriBin(0, 1, 2, 1e30f)));
		Expect(TEXT("position 1e9 m (past 100 km)"), Glb(FTriJson(), TriBin(0, 1, 2, 1e9f)));
	}

	// ---- Extensions and unsupported content ----
	{ FTriJson J; J.Accessors = TEXT("[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"sparse\":{\"count\":1,\"indices\":{\"bufferView\":1,\"componentType\":5123},\"values\":{\"bufferView\":0}}},{\"bufferView\":1,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}]");
	  Expect(TEXT("sparse accessor"), Glb(J)); }
	{ FTriJson J; J.Meshes = TEXT("[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1,\"extensions\":{\"KHR_draco_mesh_compression\":{\"bufferView\":0,\"attributes\":{\"POSITION\":0}}}}]}]");
	  Expect(TEXT("Draco primitive"), Glb(J)); }
	{ FTriJson J; J.Extra = TEXT(",\"extensionsRequired\":[\"KHR_draco_mesh_compression\"]");
	  Expect(TEXT("Draco required"), Glb(J)); }
	{ FTriJson J; J.Extra = TEXT(",\"extensionsRequired\":[\"EXT_meshopt_compression\"]");
	  Expect(TEXT("meshopt required"), Glb(J)); }
	{ FTriJson J; J.Extra = TEXT(",\"extensionsRequired\":[\"X_unknown_but_required\"]");
	  Expect(TEXT("unknown required extension"), Glb(J)); }
	{ FTriJson J; J.Meshes = TEXT("[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1,\"mode\":99}]}]");
	  Expect(TEXT("primitive mode 99"), Glb(J)); }
	{ FTriJson J; J.Meshes = TEXT("[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1,\"mode\":0}]}]");
	  Expect(TEXT("points only (no triangles)"), Glb(J)); }
	{ FTriJson J; J.Meshes = TEXT("[{\"primitives\":[]}]");
	  Expect(TEXT("mesh without primitives"), Glb(J)); }
	{ FTriJson J; J.Nodes = TEXT("[]"); J.Scenes = TEXT("[{\"nodes\":[]}]"); J.Meshes = TEXT("[]");
	  Expect(TEXT("empty scene"), Glb(J)); }
	{ FTriJson J; J.Nodes = TEXT("[{\"mesh\":5}]");
	  Expect(TEXT("node points at a missing mesh"), Glb(J)); }
	{ FTriJson J; J.Scenes = TEXT("[{\"nodes\":[9]}]");
	  Expect(TEXT("scene points at a missing node"), Glb(J)); }
	{ FTriJson J; J.SceneIndex = TEXT("4");
	  Expect(TEXT("default scene index out of range"), Glb(J)); }
	{ FTriJson J; J.Nodes = TEXT("[{\"mesh\":0,\"matrix\":[1,2,3]}]");
	  Expect(TEXT("matrix with 3 numbers"), Glb(J)); }
	{ FTriJson J; J.Nodes = TEXT("[{\"mesh\":0,\"scale\":[1,\"x\",1]}]");
	  Expect(TEXT("scale with a string"), Glb(J)); }

	// ---- Node graph attacks ----
	{ FTriJson J; J.Nodes = TEXT("[{\"children\":[0],\"mesh\":0}]");
	  Expect(TEXT("node is its own child"), Glb(J)); }
	{ FTriJson J; J.Nodes = TEXT("[{\"children\":[1]},{\"children\":[2],\"mesh\":0},{\"children\":[0]}]");
	  Expect(TEXT("three-node cycle"), Glb(J)); }
	{ FTriJson J; J.Nodes = TEXT("[{\"children\":[7]},{\"mesh\":0}]");
	  Expect(TEXT("child index out of range"), Glb(J)); }
	{
		FTriJson J; // 100 nodes in a chain, the mesh on the last
		FString Chain = TEXT("[");
		for (int32 i = 0; i < 99; ++i) { Chain += FString::Printf(TEXT("{\"children\":[%d]},"), i + 1); }
		Chain += TEXT("{\"mesh\":0}]");
		J.Nodes = Chain;
		Expect(TEXT("node chain 100 deep"), Glb(J));
	}
	{
		FTriJson J; // each level lists the next level twice: 2^40 paths to the leaf. Must stop at the visit cap, not walk them.
		FString Diamond = TEXT("[");
		for (int32 i = 0; i < 40; ++i) { Diamond += FString::Printf(TEXT("{\"children\":[%d,%d]},"), i + 1, i + 1); }
		Diamond += TEXT("{\"mesh\":0}]");
		J.Nodes = Diamond;
		Expect(TEXT("2^40 instancing bomb (shared children)"), Glb(J));
	}
	{
		FTriJson J; // many nodes using one mesh, with a low instance budget
		FString Many = TEXT("[{\"children\":[");
		for (int32 i = 1; i <= 50; ++i) { Many += FString::Printf(TEXT("%s%d"), i > 1 ? TEXT(",") : TEXT(""), i); }
		Many += TEXT("]}");
		for (int32 i = 0; i < 50; ++i) { Many += TEXT(",{\"mesh\":0}"); }
		Many += TEXT("]");
		J.Nodes = Many;
		FTAGltfLimits L;
		L.MaxPrimitiveInstances = 10;
		Expect(TEXT("50 instances against a budget of 10"), Glb(J), L);
		FTAGltfLimits V;
		V.MaxNodeVisits = 20;
		Expect(TEXT("51 nodes against a visit budget of 20"), Glb(J), V);
	}

	// ---- Budgets ----
	{
		const TArray<uint8> Box = BuildGlb(BoxSpec());
		FTAGltfLimits Tri; Tri.MaxTriangles = 5;
		Expect(TEXT("12 triangles against a limit of 5"), Box, Tri);
		FTAGltfLimits Vert; Vert.MaxVertices = 4;
		Expect(TEXT("8 vertices against a limit of 4"), Box, Vert);
		FTAGltfLimits Bytes; Bytes.MaxFileBytes = 64;
		Expect(TEXT("file bigger than the byte limit"), Box, Bytes);
		FTAGltfLimits Json; Json.MaxJsonBytes = 16;
		Expect(TEXT("JSON chunk bigger than its limit"), Box, Json);
		FTAGltfLimits Text; Text.MaxGltfTextBytes = 64;
		Expect(TEXT(".gltf text bigger than its limit"), BuildGltfText(BoxSpec()), Text);
	}
	{
		FTriJson J; // 300 materials against the default 256
		FString Mats = TEXT("[");
		for (int32 i = 0; i < 300; ++i) { Mats += TEXT("{},"); }
		Mats += TEXT("{}]");
		J.Extra = TEXT(",\"materials\":") + Mats;
		Expect(TEXT("301 materials"), Glb(J));
	}

	// ---- JSON nesting bombs (the JSON reader is recursive: these must be stopped before it runs) ----
	for (const int32 Depth : { 100, 5000, 200000 })
	{
		FString Deep;
		Deep.Reserve(Depth * 2 + 32);
		for (int32 i = 0; i < Depth; ++i) { Deep.AppendChar(TEXT('[')); }
		for (int32 i = 0; i < Depth; ++i) { Deep.AppendChar(TEXT(']')); }
		FTriJson J;
		J.Extra = TEXT(",\"extras\":") + Deep;
		Expect(*FString::Printf(TEXT("JSON nested %d deep (.gltf text)"), Depth), Utf8Bytes(J.ToString()));
		Expect(*FString::Printf(TEXT("JSON nested %d deep (GLB)"), Depth), Glb(J));
	}
	{
		// Brackets inside strings do not count as nesting.
		FTriJson J;
		J.Extra = TEXT(",\"extras\":{\"note\":\"[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[\"}");
		const FTAGltfResult R = FTAGltf::Parse(Glb(J));
		TestTrue(TEXT("brackets in a string are not nesting"), R.bOk);
		TestEqual(TEXT("MeasureJsonDepth ignores strings"), FTAGltf::MeasureJsonDepth(TEXT("{\"a\":\"[[[[\",\"b\":[1,[2]]}")), 3);
		TestEqual(TEXT("MeasureJsonDepth ignores escaped quotes"), FTAGltf::MeasureJsonDepth(TEXT("{\"a\":\"\\\"[[[\"}")), 1);
		TestEqual(TEXT("MeasureJsonDepth stops early"), FTAGltf::MeasureJsonDepth(TEXT("[[[[[[[[[[]]]]]]]]]]"), 3), 4);
	}

	TestTrue(TEXT("a large number of hostile cases were exercised"), Refused >= 70);
	AddInfo(FString::Printf(TEXT("%d hostile files refused"), Refused));
	return true;
}

// ---------------------------------------------------------------------------------------------
// Files on disk
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAGltfFileTest, "TwinArchitect.Models.Parser.File",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAGltfFileTest::RunTest(const FString& Parameters)
{
	using namespace TAModelParserTestsPrivate;

	const FString Dir = MakeTempDir(TEXT("GltfFile"));
	const FString Good = WriteTempFile(Dir, TEXT("box.glb"), BuildGlb(BoxSpec()));
	const FTAGltfResult R = FTAGltf::ParseFile(Good);
	TestTrue(TEXT("file parses"), R.bOk && R.Model.TriangleCount == 12);

	const FTAGltfResult Missing = FTAGltf::ParseFile(Dir / TEXT("nope.glb"));
	TestFalse(TEXT("missing file refused"), Missing.bOk);
	TestTrue(TEXT("missing file: reason"), Missing.Error.Contains(TEXT("could not be found")));

	const FTAGltfResult Folder = FTAGltf::ParseFile(Dir);
	TestFalse(TEXT("a folder is refused"), Folder.bOk);

	const FString Empty = WriteTempFile(Dir, TEXT("empty.glb"), TArray<uint8>());
	const FTAGltfResult E = FTAGltf::ParseFile(Empty);
	TestFalse(TEXT("empty file refused"), E.bOk);

	// The size is checked BEFORE the file is read: a limit below the file's size refuses it without loading it.
	FTAGltfLimits Tiny;
	Tiny.MaxFileBytes = 40;
	const FTAGltfResult Big = FTAGltf::ParseFile(Good, Tiny);
	TestFalse(TEXT("over the byte limit refused"), Big.bOk);
	TestTrue(TEXT("over the byte limit: reason mentions the size"), Big.Error.Contains(TEXT("too large")));

	// The default limit is the card's 200 MB.
	TestEqual(TEXT("default file limit is 200 MB"), FTAGltfLimits().MaxFileBytes, 200LL * 1024 * 1024);

	const FString Gltf = WriteTempFile(Dir, TEXT("box.gltf"), BuildGltfText(BoxSpec()));
	TestTrue(TEXT(".gltf file parses"), FTAGltf::ParseFile(Gltf).bOk);

	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Thumbnail
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAModelThumbnailTest, "TwinArchitect.Models.Thumbnail",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAModelThumbnailTest::RunTest(const FString& Parameters)
{
	using namespace TAModelParserTestsPrivate;

	FGlbSpec Spec;
	Spec.Meshes.Add(MakeBox(FVector3f(2.f, 1.f, 1.f)));
	Spec.MaterialsJson = TEXT("[{\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.9,0.2,0.1,1]}}]");
	Spec.Material = 0;
	const FTAGltfResult R = ParseSpec(Spec);
	if (!TestTrue(TEXT("model parses"), R.bOk)) { return false; }

	TArray<FColor> Pixels;
	FTAModelThumbnail::Render(R.Model, 128, Pixels);
	if (!TestEqual(TEXT("128 x 128 pixels"), Pixels.Num(), 128 * 128)) { return false; }
	int32 Opaque = 0, Transparent = 0, Reddish = 0;
	for (const FColor& C : Pixels)
	{
		Opaque += C.A > 200 ? 1 : 0;
		Transparent += C.A == 0 ? 1 : 0;
		Reddish += (C.A > 200 && C.R > C.B + 20) ? 1 : 0;
	}
	TestTrue(TEXT("the model covers part of the image"), Opaque > 128 * 128 / 20 && Opaque < 128 * 128 * 9 / 10);
	TestTrue(TEXT("the background is transparent"), Transparent > 128 * 128 / 10);
	TestEqual(TEXT("all four corners are background"), Pixels[0].A + Pixels[127].A + Pixels[128 * 127].A + Pixels[128 * 128 - 1].A, 0);
	TestTrue(TEXT("pixels carry the material colour"), Reddish > Opaque / 2);

	// The 3-quarter view shows more than one shade (not a flat silhouette).
	TSet<uint32> Shades;
	for (const FColor& C : Pixels) { if (C.A > 200) { Shades.Add(C.DWColor()); } }
	TestTrue(TEXT("shaded (several tones)"), Shades.Num() >= 3);

	TArray<FColor> Again;
	FTAModelThumbnail::Render(R.Model, 128, Again);
	TestTrue(TEXT("deterministic"), Again.Num() == Pixels.Num() && FMemory::Memcmp(Again.GetData(), Pixels.GetData(), Pixels.Num() * sizeof(FColor)) == 0);

	// Size is clamped; an empty model renders nothing.
	TArray<FColor> Small;
	FTAModelThumbnail::Render(R.Model, 1, Small);
	TestEqual(TEXT("size clamped up to the minimum"), Small.Num(), FTAModelThumbnail::MinSize * FTAModelThumbnail::MinSize);
	TArray<FColor> Large;
	FTAModelThumbnail::Render(R.Model, 100000, Large);
	TestEqual(TEXT("size clamped down to the maximum"), Large.Num(), FTAModelThumbnail::MaxSize * FTAModelThumbnail::MaxSize);
	TArray<FColor> None;
	FTAModelThumbnail::Render(FTAGltfModel(), 128, None);
	TestEqual(TEXT("empty model -> no pixels"), None.Num(), 0);

	TArray<uint8> Png;
	if (TestTrue(TEXT("PNG encodes"), FTAModelThumbnail::RenderPng(R.Model, 64, Png)) && TestTrue(TEXT("PNG has bytes"), Png.Num() > 100))
	{
		TestTrue(TEXT("PNG signature"), Png[0] == 0x89 && Png[1] == 'P' && Png[2] == 'N' && Png[3] == 'G');
	}
	TArray<uint8> NoPng;
	TestFalse(TEXT("empty model -> no PNG"), FTAModelThumbnail::RenderPng(FTAGltfModel(), 64, NoPng));
	return true;
}
