#pragma once

#include "CoreMinimal.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"

/**
 * BT-52 test helpers: builds small glTF / GLB files in memory so the importer is tested without any asset on disk.
 * All geometry is written in glTF space (metres, Y up, right-handed, counter-clockwise front faces), the way an
 * exporter would, so a test never depends on the importer's own conversion code to prove it right.
 */
namespace TAModelTestKit
{
	struct FMeshData
	{
		TArray<FVector3f> P;
		TArray<uint32> I;
	};

	inline void PutU16(TArray<uint8>& B, uint16 V)
	{
		B.Add(V & 0xFF);
		B.Add((V >> 8) & 0xFF);
	}

	inline void PutU32(TArray<uint8>& B, uint32 V)
	{
		B.Add(V & 0xFF);
		B.Add((V >> 8) & 0xFF);
		B.Add((V >> 16) & 0xFF);
		B.Add((V >> 24) & 0xFF);
	}

	inline void PutF32(TArray<uint8>& B, float F)
	{
		uint32 U = 0;
		FMemory::Memcpy(&U, &F, sizeof(U));
		PutU32(B, U);
	}

	inline void PadTo4(TArray<uint8>& B, uint8 Fill)
	{
		while (B.Num() % 4 != 0)
		{
			B.Add(Fill);
		}
	}

	/** A GLB: JSON chunk (space padded) + optional BIN chunk (zero padded). */
	inline TArray<uint8> MakeGlb(const FString& Json, const TArray<uint8>& Bin)
	{
		FTCHARToUTF8 Utf8(*Json);
		TArray<uint8> JsonBytes(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		PadTo4(JsonBytes, ' ');
		TArray<uint8> BinBytes = Bin;
		PadTo4(BinBytes, 0);
		const uint32 Total = 12 + 8 + JsonBytes.Num() + (BinBytes.Num() > 0 ? 8 + BinBytes.Num() : 0);
		TArray<uint8> Out;
		PutU32(Out, 0x46546C67u); // "glTF"
		PutU32(Out, 2);
		PutU32(Out, Total);
		PutU32(Out, JsonBytes.Num());
		PutU32(Out, 0x4E4F534Au); // "JSON"
		Out.Append(JsonBytes);
		if (BinBytes.Num() > 0)
		{
			PutU32(Out, BinBytes.Num());
			PutU32(Out, 0x004E4942u); // "BIN"
			Out.Append(BinBytes);
		}
		return Out;
	}

	inline TArray<uint8> Utf8Bytes(const FString& Text)
	{
		FTCHARToUTF8 Utf8(*Text);
		return TArray<uint8>(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	}

	/** Adds one triangle, flipped if needed so (B-A)x(C-A) points away from Interior (an outward CCW face in glTF space). */
	inline void AddOutwardTriangle(FMeshData& M, int32 A, int32 B, int32 C, const FVector3f& Interior)
	{
		const FVector3f N = FVector3f::CrossProduct(M.P[B] - M.P[A], M.P[C] - M.P[A]);
		const FVector3f Centroid = (M.P[A] + M.P[B] + M.P[C]) / 3.f - Interior;
		if (FVector3f::DotProduct(N, Centroid) < 0.f)
		{
			Swap(B, C);
		}
		M.I.Add(A);
		M.I.Add(B);
		M.I.Add(C);
	}

	/** A closed box: 8 vertices, 12 triangles. Half-extents are glTF X (width), Y (height), Z (depth / front). */
	inline FMeshData MakeBox(const FVector3f& Half, const FVector3f& Centre = FVector3f::ZeroVector)
	{
		FMeshData M;
		for (int32 i = 0; i < 8; ++i)
		{
			M.P.Add(Centre + FVector3f((i & 1) ? Half.X : -Half.X, (i & 2) ? Half.Y : -Half.Y, (i & 4) ? Half.Z : -Half.Z));
		}
		const int32 Quads[6][4] = { { 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } };
		for (const auto& Q : Quads)
		{
			AddOutwardTriangle(M, Q[0], Q[1], Q[2], Centre);
			AddOutwardTriangle(M, Q[0], Q[2], Q[3], Centre);
		}
		return M;
	}

	/** A square pyramid: base on the XZ plane (width x depth), apex Height above the middle. 5 vertices, 6 triangles. */
	inline FMeshData MakePyramid(float Width, float Depth, float Height)
	{
		FMeshData M;
		const float HX = Width * 0.5f, HZ = Depth * 0.5f;
		M.P = { { -HX, 0, -HZ }, { HX, 0, -HZ }, { HX, 0, HZ }, { -HX, 0, HZ }, { 0, Height, 0 } };
		const FVector3f Inside(0.f, Height * 0.25f, 0.f);
		AddOutwardTriangle(M, 0, 1, 4, Inside);
		AddOutwardTriangle(M, 1, 2, 4, Inside);
		AddOutwardTriangle(M, 2, 3, 4, Inside);
		AddOutwardTriangle(M, 3, 0, 4, Inside);
		AddOutwardTriangle(M, 0, 1, 2, Inside);
		AddOutwardTriangle(M, 0, 2, 3, Inside);
		return M;
	}

	/** Describes a small glTF made of whole meshes (one primitive each). */
	struct FGlbSpec
	{
		TArray<FMeshData> Meshes;
		/** "nodes" array body; default = one node per mesh. */
		FString NodesJson;
		/** "scenes[0].nodes" body; default = every node. */
		FString SceneNodes;
		/** "materials" array text, e.g. [{"pbrMetallicRoughness":{"baseColorFactor":[1,0,0,1]}}]; empty = none. */
		FString MaterialsJson;
		/** Material index put on every primitive, or -1 for none. */
		int32 Material = -1;
		/** Extra top-level members, each starting with a comma. */
		FString Extra;
		/** "images" / "textures" array text. */
		FString ExtraImages;
		FString ExtraTextures;
		/** Bytes appended to the BIN chunk after the meshes; they get their own bufferView, index 2 * Meshes.Num(). */
		TArray<uint8> ExtraBin;
		bool bIndices16 = true;
	};

	/** The JSON + BIN of a spec. */
	inline void BuildGltf(const FGlbSpec& S, FString& OutJson, TArray<uint8>& OutBin)
	{
		TArray<uint8> Bin;
		FString Accessors, Views, MeshesJson, NodesJson, SceneJson;
		int32 View = 0, Acc = 0;
		for (int32 m = 0; m < S.Meshes.Num(); ++m)
		{
			const FMeshData& M = S.Meshes[m];
			FVector3f Min(FLT_MAX), Max(-FLT_MAX);
			const int32 PosOffset = Bin.Num();
			for (const FVector3f& P : M.P)
			{
				PutF32(Bin, P.X);
				PutF32(Bin, P.Y);
				PutF32(Bin, P.Z);
				Min = Min.ComponentMin(P);
				Max = Max.ComponentMax(P);
			}
			const int32 PosBytes = Bin.Num() - PosOffset;
			const int32 IdxOffset = Bin.Num();
			for (const uint32 Index : M.I)
			{
				if (S.bIndices16) { PutU16(Bin, static_cast<uint16>(Index)); } else { PutU32(Bin, Index); }
			}
			const int32 IdxBytes = Bin.Num() - IdxOffset;
			PadTo4(Bin, 0);

			Views += FString::Printf(TEXT("%s{\"buffer\":0,\"byteOffset\":%d,\"byteLength\":%d},{\"buffer\":0,\"byteOffset\":%d,\"byteLength\":%d}"),
				View > 0 ? TEXT(",") : TEXT(""), PosOffset, PosBytes, IdxOffset, IdxBytes);
			Accessors += FString::Printf(
				TEXT("%s{\"bufferView\":%d,\"componentType\":5126,\"count\":%d,\"type\":\"VEC3\",\"min\":[%g,%g,%g],\"max\":[%g,%g,%g]},")
				TEXT("{\"bufferView\":%d,\"componentType\":%d,\"count\":%d,\"type\":\"SCALAR\"}"),
				Acc > 0 ? TEXT(",") : TEXT(""), View, M.P.Num(), Min.X, Min.Y, Min.Z, Max.X, Max.Y, Max.Z,
				View + 1, S.bIndices16 ? 5123 : 5125, M.I.Num());
			MeshesJson += FString::Printf(TEXT("%s{\"primitives\":[{\"attributes\":{\"POSITION\":%d},\"indices\":%d%s}]}"),
				m > 0 ? TEXT(",") : TEXT(""), Acc, Acc + 1,
				S.Material >= 0 ? *FString::Printf(TEXT(",\"material\":%d"), S.Material) : TEXT(""));
			NodesJson += FString::Printf(TEXT("%s{\"mesh\":%d}"), m > 0 ? TEXT(",") : TEXT(""), m);
			SceneJson += FString::Printf(TEXT("%s%d"), m > 0 ? TEXT(",") : TEXT(""), m);
			View += 2;
			Acc += 2;
		}
		if (S.ExtraBin.Num() > 0)
		{
			Views += FString::Printf(TEXT("%s{\"buffer\":0,\"byteOffset\":%d,\"byteLength\":%d}"),
				Views.IsEmpty() ? TEXT("") : TEXT(","), Bin.Num(), S.ExtraBin.Num());
			Bin.Append(S.ExtraBin);
			PadTo4(Bin, 0);
		}

		const FString Nodes = S.NodesJson.IsEmpty() ? NodesJson : S.NodesJson;
		const FString Scene = S.SceneNodes.IsEmpty() ? SceneJson : S.SceneNodes;
		OutJson = FString::Printf(
			TEXT("{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[%s]}],\"nodes\":[%s],\"meshes\":[%s],")
			TEXT("\"accessors\":[%s],\"bufferViews\":[%s],\"buffers\":[{\"byteLength\":%d}]%s%s%s%s%s}"),
			*Scene, *Nodes, *MeshesJson, *Accessors, *Views, Bin.Num(),
			S.MaterialsJson.IsEmpty() ? TEXT("") : *(FString(TEXT(",\"materials\":")) + S.MaterialsJson),
			S.ExtraImages.IsEmpty() ? TEXT("") : *(FString(TEXT(",\"images\":")) + S.ExtraImages),
			S.ExtraTextures.IsEmpty() ? TEXT("") : *(FString(TEXT(",\"textures\":")) + S.ExtraTextures),
			TEXT(""), *S.Extra);
		OutBin = MoveTemp(Bin);
	}

	inline TArray<uint8> BuildGlb(const FGlbSpec& S)
	{
		FString Json;
		TArray<uint8> Bin;
		BuildGltf(S, Json, Bin);
		return MakeGlb(Json, Bin);
	}

	/** The same file as self-contained .gltf text: the buffer is a base64 data URI. */
	inline TArray<uint8> BuildGltfText(const FGlbSpec& S, bool bWithBom = false)
	{
		FString Json;
		TArray<uint8> Bin;
		BuildGltf(S, Json, Bin);
		const FString Needle = FString::Printf(TEXT("\"buffers\":[{\"byteLength\":%d}]"), Bin.Num());
		const FString Replacement = FString::Printf(
			TEXT("\"buffers\":[{\"byteLength\":%d,\"uri\":\"data:application/octet-stream;base64,%s\"}]"), Bin.Num(), *FBase64::Encode(Bin));
		Json = Json.Replace(*Needle, *Replacement);
		TArray<uint8> Out;
		if (bWithBom)
		{
			Out.Add(0xEF);
			Out.Add(0xBB);
			Out.Add(0xBF);
		}
		Out.Append(Utf8Bytes(Json));
		return Out;
	}

	// ---- Minimal one-triangle file with every part overridable (hostile-input cases) ----

	/** 3 vertices (36 bytes) + 3 u16 indices (6 bytes, padded to 8): 44 bytes. */
	inline TArray<uint8> TriBin(uint16 I0 = 0, uint16 I1 = 1, uint16 I2 = 2, float Y2 = 1.f)
	{
		TArray<uint8> B;
		PutF32(B, 0.f); PutF32(B, 0.f); PutF32(B, 0.f);
		PutF32(B, 1.f); PutF32(B, 0.f); PutF32(B, 0.f);
		PutF32(B, 0.f); PutF32(B, Y2); PutF32(B, 0.f);
		PutU16(B, I0); PutU16(B, I1); PutU16(B, I2);
		PadTo4(B, 0);
		return B;
	}

	struct FTriJson
	{
		FString Asset = TEXT("{\"version\":\"2.0\"}");
		FString SceneIndex = TEXT("0");
		FString Nodes = TEXT("[{\"mesh\":0}]");
		FString Scenes = TEXT("[{\"nodes\":[0]}]");
		FString Meshes = TEXT("[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1}]}]");
		FString Accessors = TEXT("[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[1,1,0]},")
			TEXT("{\"bufferView\":1,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}]");
		FString BufferViews = TEXT("[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":6}]");
		FString Buffers = TEXT("[{\"byteLength\":44}]");
		/** Extra top-level members, each starting with a comma. */
		FString Extra;

		FString ToString() const
		{
			return FString::Printf(
				TEXT("{\"asset\":%s,\"scene\":%s,\"scenes\":%s,\"nodes\":%s,\"meshes\":%s,\"accessors\":%s,\"bufferViews\":%s,\"buffers\":%s%s}"),
				*Asset, *SceneIndex, *Scenes, *Nodes, *Meshes, *Accessors, *BufferViews, *Buffers, *Extra);
		}
	};

	/** A 2x2 PNG of one colour (BGRA input). */
	inline TArray<uint8> MakePng(const FColor& Colour, int32 Width = 2, int32 Height = 2)
	{
		TArray<FColor> Pixels;
		Pixels.Init(Colour, Width * Height);
		IImageWrapperModule& Mod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		const TSharedPtr<IImageWrapper> Wrapper = Mod.CreateImageWrapper(EImageFormat::PNG);
		TArray<uint8> Out;
		if (Wrapper.IsValid() && Wrapper->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), Width, Height, ERGBFormat::BGRA, 8))
		{
			const TArray64<uint8>& Compressed = Wrapper->GetCompressed();
			Out.Append(Compressed.GetData(), static_cast<int32>(Compressed.Num()));
		}
		return Out;
	}

	/** A fresh empty folder under Saved/Automation for one test; the caller deletes it. */
	inline FString MakeTempDir(const TCHAR* Label)
	{
		const FString Dir = FPaths::ConvertRelativePathToFull(
			FPaths::ProjectSavedDir() / TEXT("Automation") / FString::Printf(TEXT("TA_%s_%s"), Label, *FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8)));
		IFileManager::Get().MakeDirectory(*Dir, true);
		return Dir;
	}

	inline FString WriteTempFile(const FString& Dir, const FString& Name, const TArray<uint8>& Bytes)
	{
		const FString Path = Dir / Name;
		FFileHelper::SaveArrayToFile(Bytes, *Path);
		return Path;
	}

	/**
	 * True when every triangle of every primitive faces away from the model's centre ((B-A)x(C-A) is the outward normal,
	 * the module's convention) and its vertex normals are unit length (and, with bAgreeWithFaces, point the same way).
	 */
	inline bool IsOutwardAndConsistent(const FTAGltfModel& Model, bool bAgreeWithFaces = true, int32* OutBad = nullptr)
	{
		FVector Sum = FVector::ZeroVector;
		int64 N = 0;
		for (const FTAGltfPrimitive& P : Model.Primitives)
		{
			for (const FVector3f& V : P.Positions)
			{
				Sum += FVector(V);
				++N;
			}
		}
		if (N == 0)
		{
			return false;
		}
		const FVector Centre = Sum / static_cast<double>(N);
		int32 Bad = 0;
		for (const FTAGltfPrimitive& P : Model.Primitives)
		{
			for (int32 t = 0; t + 2 < P.Indices.Num(); t += 3)
			{
				const int32 I0 = static_cast<int32>(P.Indices[t]), I1 = static_cast<int32>(P.Indices[t + 1]), I2 = static_cast<int32>(P.Indices[t + 2]);
				const FVector A(P.Positions[I0]), B(P.Positions[I1]), C(P.Positions[I2]);
				const FVector Face = FVector::CrossProduct(B - A, C - A);
				if (FVector::DotProduct(Face, (A + B + C) / 3.0 - Centre) <= 0.0)
				{
					++Bad;
					continue;
				}
				for (const int32 VertexIndex : { I0, I1, I2 })
				{
					const FVector Normal(P.Normals[VertexIndex]);
					// Every vertex normal is a finite unit vector; on a box (corner normals lean to the faces around them)
					// it also agrees with each face it belongs to.
					const bool bUnit = FMath::Abs(Normal.Size() - 1.0) < 1e-3;
					if (!bUnit || (bAgreeWithFaces && FVector::DotProduct(Face, Normal) <= 0.0))
					{
						++Bad;
						break;
					}
				}
			}
		}
		if (OutBad)
		{
			*OutBad = Bad;
		}
		return Bad == 0;
	}
}
