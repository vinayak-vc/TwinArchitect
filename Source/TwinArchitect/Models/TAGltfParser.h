#pragma once

#include "CoreMinimal.h"

/**
 * Our own glTF 2.0 / GLB reader (BT-52). No plugin, no third-party code.
 *
 * Scope (owner decision on BT-52, "own parser, no plugin"):
 *  - static triangle meshes only: node hierarchy flattened into one set of triangles, base-colour factor per material
 *    (plus the average colour of an embedded base-colour texture, so a textured model is not a white blob);
 *  - NOT supported and ignored with a warning: animations, skins, morph targets, cameras, lights, UV mapping of textures;
 *  - NOT supported and rejected: sparse accessors, Draco / meshopt / quantisation and any other REQUIRED extension,
 *    and every external file reference (".bin" / image files next to a .gltf). Only the GLB BIN chunk and data: URIs
 *    are read, so an import can never touch another file on disk.
 *
 * Hostile-input hardening: every size, offset and index is bounds-checked in 64-bit arithmetic before it is used,
 * triangle / vertex / node / instance counts are capped BEFORE memory is allocated, JSON nesting depth is limited,
 * node cycles are detected, and non-finite numbers are rejected. Nothing in a model file is ever executed.
 *
 * Output space: Unreal centimetres, Z up, +X = the front of the model (glTF +Z), handed-ness converted, triangle
 * winding fixed so (B-A)x(C-A) is the outward normal (the convention of the module's other meshes). The pivot is the
 * bottom centre of the bounding box, so a model placed on the ground stands on it.
 */
struct TWINARCHITECT_API FTAGltfLimits
{
	/** Largest file read (card: 200 MB). */
	int64 MaxFileBytes = 200LL * 1024 * 1024;
	/** JSON chunk of a GLB. */
	int32 MaxJsonBytes = 16 * 1024 * 1024;
	/** A .gltf text file (embedded base64 buffers live inside it). */
	int32 MaxGltfTextBytes = 64 * 1024 * 1024;
	/** Deepest [ / { nesting accepted in the JSON text (the JSON reader is recursive). */
	int32 MaxJsonDepth = 64;
	/** Node hierarchy depth. */
	int32 MaxNodeDepth = 64;
	/** Node instances visited while walking the scene (a node can be shared by many parents). */
	int32 MaxNodeVisits = 200000;
	/** Primitive instances emitted. */
	int32 MaxPrimitiveInstances = 50000;
	int32 MaxTriangles = 1000000;
	int32 MaxVertices = 3000000;
	int32 MaxMaterials = 256;
	/** An embedded texture: compressed bytes and decoded pixels (read before decoding, against decompression bombs). */
	int32 MaxTextureBytes = 32 * 1024 * 1024;
	int64 MaxTexturePixels = 16LL * 1024 * 1024;
	/** Largest accepted coordinate after transforms, in centimetres (100 km). */
	double MaxCoordinateCm = 1.0e7;
};

struct TWINARCHITECT_API FTAGltfMaterial
{
	FString Name;
	/** Base colour factor times the average embedded texture colour (linear). */
	FLinearColor BaseColour = FLinearColor::White;
	/** alphaMode BLEND (drawn with the alpha in BaseColour). */
	bool bBlend = false;
	bool bHadTexture = false;
};

struct TWINARCHITECT_API FTAGltfPrimitive
{
	int32 MaterialIndex = 0;
	/** World space, UE centimetres, pivot applied. */
	TArray<FVector3f> Positions;
	/** One unit normal per position (computed from the triangles when the file has none). */
	TArray<FVector3f> Normals;
	/** Triangle list (3 per triangle) into Positions. */
	TArray<uint32> Indices;
};

struct TWINARCHITECT_API FTAGltfModel
{
	/** At least one entry (a default grey material when the file has none). */
	TArray<FTAGltfMaterial> Materials;
	TArray<FTAGltfPrimitive> Primitives;
	/** Bounds after the pivot move: X / Y centred on 0, minimum Z = 0 (centimetres). */
	FBox Bounds = FBox(ForceInit);
	int32 TriangleCount = 0;
	int32 VertexCount = 0;

	/** Size in metres (X = front, Y = side, Z = up). */
	FVector GetSizeM() const { return Bounds.IsValid ? Bounds.GetSize() / 100.0 : FVector::ZeroVector; }
};

struct TWINARCHITECT_API FTAGltfResult
{
	bool bOk = false;
	/** One short, user-readable sentence when bOk is false. */
	FString Error;
	/** Things that were ignored (animations, skins, unused extensions ...). */
	TArray<FString> Warnings;
	FTAGltfModel Model;
};

struct TWINARCHITECT_API FTAGltf
{
	/** Reads a .glb / .gltf from disk: checks the size against the limit BEFORE loading it. */
	static FTAGltfResult ParseFile(const FString& Path, const FTAGltfLimits& Limits = FTAGltfLimits());

	/** Parses the bytes of a .glb (binary container) or a self-contained .gltf (JSON with data: URIs). */
	static FTAGltfResult Parse(TConstArrayView<uint8> Bytes, const FTAGltfLimits& Limits = FTAGltfLimits());

	/** True when the bytes start with the GLB magic. */
	static bool LooksLikeGlb(TConstArrayView<uint8> Bytes);

	/** Deepest [ / { nesting of a JSON text, ignoring strings. Used to refuse "[[[[..." bombs before the recursive reader runs. */
	static int32 MeasureJsonDepth(const FString& Json, int32 StopAbove = INT32_MAX);

	/** Maps a glTF position / direction (metres, Y up, right handed) to Unreal space without the centimetre scale. */
	static FVector3d GltfToUe(const FVector3d& V) { return FVector3d(V.Z, -V.X, V.Y); }
};
