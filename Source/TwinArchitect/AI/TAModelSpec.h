#pragma once

#include "CoreMinimal.h"

/**
 * BT-121: the "part assembly" description of a 3D model or a small scene that the AI Builder asks a provider for.
 *
 * The model returns JSON (never code). FTAModelSpecs::Parse turns it into these plain structs, rejecting or clamping
 * everything outside the hard limits; Models/TAModelSpecCompiler turns a FTAModelSpec into a .glb deterministically.
 *
 * Space: metres, Y up, a part's `pos` is the CENTRE OF ITS BASE, X / Z are horizontal. The compiled model is re-centred
 * by the glTF parser (pivot = bottom centre), so the model always stands on the ground.
 */
enum class ETAPartShape : uint8
{
	Box,
	Cylinder,
	Cone,
	Dome,
	Prism,
	Lathe
};

struct TWINARCHITECT_API FTAModelSpecLimits
{
	int32 MaxParts = 200;
	int32 MaxMaterials = 16;
	int32 MaxTriangles = 50000;
	/** Largest side of one compiled model, metres. */
	float MaxExtentM = 300.f;
	int32 MaxSides = 48;
	int32 MaxProfilePoints = 24;
	int32 MaxSceneItems = 30;
	/** Scene items stay within this distance of the site pin, metres. */
	float MaxSceneExtentM = 500.f;
	/** Largest accepted JSON text, characters. */
	int32 MaxJsonChars = 400000;
};

struct TWINARCHITECT_API FTAModelMaterialSpec
{
	FString Name = TEXT("Material");
	/** Linear colour (the model writes sRGB hex; it is converted when parsed). */
	FLinearColor Colour = FLinearColor(0.7f, 0.7f, 0.7f, 1.f);
};

struct TWINARCHITECT_API FTAModelPart
{
	ETAPartShape Shape = ETAPartShape::Box;
	int32 Material = 0;
	/** Centre of the part's base (metres). */
	FVector Pos = FVector::ZeroVector;
	/** Box: width (X), height (Y), depth (Z). */
	FVector Size = FVector(1.0, 1.0, 1.0);
	/** Cylinder / Cone base / Dome / Prism circum-radius. */
	float Radius = 1.f;
	/** Cone only: radius at the top (0 = a point). */
	float RadiusTop = 0.f;
	float Height = 1.f;
	/** Prism: number of sides (3 .. MaxSides). */
	int32 Sides = 6;
	/** Lathe: (radius, y) points, bottom to top, relative to Pos. */
	TArray<FVector2D> Profile;
	/** Lathe / cylinder / cone / dome: segments round the axis. */
	int32 Segments = 20;
	/** Euler degrees: rotated about X, then Y, then Z. */
	FVector RotDeg = FVector::ZeroVector;
};

struct TWINARCHITECT_API FTAModelSpec
{
	FString Name = TEXT("AI model");
	TArray<FTAModelMaterialSpec> Materials;
	TArray<FTAModelPart> Parts;
};

/** One thing in a scene: a template from the bundled library OR a custom model, placed relative to the site pin. */
struct TWINARCHITECT_API FTASceneItem
{
	/** Template keyword ("villa", "palm" ...). Empty when bHasModel. */
	FString Template;
	bool bHasModel = false;
	FTAModelSpec Model;
	/** East / north of the site pin, metres. */
	FVector2D OffsetM = FVector2D::ZeroVector;
	float YawDeg = 0.f;
	float Scale = 1.f;
};

struct TWINARCHITECT_API FTASceneSpec
{
	FString Name = TEXT("AI scene");
	TArray<FTASceneItem> Items;
};

struct TWINARCHITECT_API FTASceneParseResult
{
	bool bOk = false;
	/** One short sentence naming the first problem (also fed back to the model for its single retry). */
	FString Error;
	/** Values that were clamped / dropped. */
	TArray<FString> Warnings;
	FTASceneSpec Scene;
};

struct TWINARCHITECT_API FTAModelSpecs
{
	/**
	 * Parses a model OR a scene JSON text. A model ({"parts":[...]}) becomes a one-item scene at offset 0.
	 * The text may be wrapped in a ```json fence or have prose around the object: the first balanced {...} is used.
	 */
	static FTASceneParseResult Parse(const FString& Text, const FTAModelSpecLimits& Limits = FTAModelSpecLimits());

	static ETAPartShape ShapeFromString(const FString& S, bool& bOk);
	static const TCHAR* ShapeToString(ETAPartShape Shape);

	/** The system prompt for a model / scene request: shape catalogue, limits, template names, worked examples. */
	static FString GetSystemPrompt(const FTAModelSpecLimits& Limits = FTAModelSpecLimits());

	/** The bundled template keywords the model may name in a scene item ("template":"villa"). */
	static TArray<FString> GetTemplateKeywords();

	/** Library id of a template keyword or alias ("villa", "house", "palms" ...). Empty for an unknown word. */
	static FString TemplateIdForKeyword(const FString& Keyword);

	/**
	 * The no-key fallback: picks the templates a prompt names ("a villa compound with palms" -> villa + palms) and lays
	 * them out round the pin. A plural word or a leading number ("3 palms", "four benches") gives several copies (at most 8
	 * of one kind). No match = an empty scene.
	 */
	static FTASceneSpec GuessSceneFromPrompt(const FString& Prompt, const FTAModelSpecLimits& Limits = FTAModelSpecLimits());

	/** Metres east / north of a geo point -> degrees (small distances only). */
	static void OffsetToLatLon(double Lat, double Lon, const FVector2D& OffsetM, double& OutLat, double& OutLon);

	/** The first {...} object in a text, balanced, ignoring braces inside strings. Empty when there is none. */
	static FString ExtractJsonObject(const FString& Text);
};
