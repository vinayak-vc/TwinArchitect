#include "AI/TAModelSpec.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace TAModelSpecPrivate
{
	struct FTemplateEntry
	{
		const TCHAR* Keyword;
		const TCHAR* LibraryId;
	};

	/** The 16 bundled demo models (Demo/TADemoPreset.cpp ids), the templates a scene may name. */
	static const FTemplateEntry GTemplates[] = {
		{ TEXT("palm"), TEXT("demopalm") },
		{ TEXT("ghaf"), TEXT("demoghaf") },
		{ TEXT("lamp"), TEXT("demolamp") },
		{ TEXT("bench"), TEXT("demobench") },
		{ TEXT("pavilion"), TEXT("demopavilion") },
		{ TEXT("fountain"), TEXT("demofountain") },
		{ TEXT("kiosk"), TEXT("demokiosk") },
		{ TEXT("mosque"), TEXT("demomosque") },
		{ TEXT("villa"), TEXT("demovilla") },
		{ TEXT("apartment"), TEXT("demoapartment") },
		{ TEXT("tower"), TEXT("demotower") },
		{ TEXT("turbine"), TEXT("demoturbine") },
		{ TEXT("solar"), TEXT("demosolar") },
		{ TEXT("bus"), TEXT("demobus") },
		{ TEXT("watertower"), TEXT("demowatertower") },
		{ TEXT("shelter"), TEXT("demoshelter") },
	};

	/** Extra words that mean one of the keywords above (used for a model's template name and for the no-key prompt matching). */
	struct FAlias
	{
		const TCHAR* Word;
		const TCHAR* Keyword;
	};
	static const FAlias GAliases[] = {
		{ TEXT("palms"), TEXT("palm") }, { TEXT("tree"), TEXT("ghaf") }, { TEXT("trees"), TEXT("ghaf") },
		{ TEXT("lamps"), TEXT("lamp") }, { TEXT("streetlight"), TEXT("lamp") }, { TEXT("benches"), TEXT("bench") },
		{ TEXT("house"), TEXT("villa") }, { TEXT("home"), TEXT("villa") }, { TEXT("villas"), TEXT("villa") },
		{ TEXT("houses"), TEXT("villa") }, { TEXT("apartments"), TEXT("apartment") }, { TEXT("flats"), TEXT("apartment") },
		{ TEXT("office"), TEXT("tower") }, { TEXT("skyscraper"), TEXT("tower") }, { TEXT("towers"), TEXT("tower") },
		{ TEXT("wind"), TEXT("turbine") }, { TEXT("turbines"), TEXT("turbine") }, { TEXT("panels"), TEXT("solar") },
		{ TEXT("cafe"), TEXT("kiosk") }, { TEXT("shop"), TEXT("kiosk") }, { TEXT("kiosks"), TEXT("kiosk") },
		{ TEXT("buses"), TEXT("bus") }, { TEXT("pavilions"), TEXT("pavilion") }, { TEXT("fountains"), TEXT("fountain") },
		{ TEXT("mosques"), TEXT("mosque") }, { TEXT("shelters"), TEXT("shelter") },
	};

	static FString Clean(const FString& In, int32 MaxLen, const TCHAR* Fallback)
	{
		FString Out;
		for (const TCHAR C : In)
		{
			if (C >= 32 && C != 127 && C != TEXT('"') && C != TEXT('\\'))
			{
				Out.AppendChar(C);
			}
		}
		Out = Out.TrimStartAndEnd();
		if (Out.Len() > MaxLen)
		{
			Out.LeftInline(MaxLen);
		}
		return Out.IsEmpty() ? FString(Fallback) : Out;
	}

	/** The canonical template keyword for a word ("palms" -> "palm"), or empty. */
	static FString CanonicalKeyword(const FString& Word)
	{
		for (const FTemplateEntry& E : GTemplates)
		{
			if (Word == E.Keyword)
			{
				return E.Keyword;
			}
		}
		for (const FAlias& A : GAliases)
		{
			if (Word == A.Word)
			{
				return A.Keyword;
			}
		}
		return FString();
	}

	static bool GetNum(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, double& Out)
	{
		return O->TryGetNumberField(Key, Out) && FMath::IsFinite(Out);
	}

	/** A JSON array of exactly N finite numbers. Missing key = false with bBad untouched; wrong shape sets bBad. */
	static bool GetVec(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, int32 N, double* Out, bool& bBad)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!O->TryGetArrayField(Key, Arr))
		{
			return false;
		}
		if (Arr->Num() != N)
		{
			bBad = true;
			return false;
		}
		for (int32 i = 0; i < N; ++i)
		{
			double V = 0;
			if (!(*Arr)[i]->TryGetNumber(V) || !FMath::IsFinite(V))
			{
				bBad = true;
				return false;
			}
			Out[i] = V;
		}
		return true;
	}

	static double ClampW(double V, double Lo, double Hi, const FString& Where, const TCHAR* What, TArray<FString>& Warnings)
	{
		const double C = FMath::Clamp(V, Lo, Hi);
		if (C != V && Warnings.Num() < 20)
		{
			Warnings.Add(FString::Printf(TEXT("%s: %s %.2f clamped to %.2f"), *Where, What, V, C));
		}
		return C;
	}

	static bool ParseColour(const TSharedPtr<FJsonObject>& O, FLinearColor& Out)
	{
		FString Hex;
		if (O->TryGetStringField(TEXT("color"), Hex) || O->TryGetStringField(TEXT("colour"), Hex))
		{
			Hex = Hex.TrimStartAndEnd();
			if (Hex.StartsWith(TEXT("#")))
			{
				Hex.RightChopInline(1);
			}
			if (Hex.Len() == 6 || Hex.Len() == 8)
			{
				for (const TCHAR C : Hex)
				{
					if (!FChar::IsHexDigit(C))
					{
						return false;
					}
				}
				Out = FLinearColor::FromSRGBColor(FColor::FromHex(Hex));
				Out.A = 1.f;
				return true;
			}
			return false;
		}
		bool bBad = false;
		double V[3];
		if (GetVec(O, TEXT("color"), 3, V, bBad))
		{
			Out = FLinearColor::FromSRGBColor(FColor(
				(uint8)FMath::Clamp(V[0] * 255.0, 0.0, 255.0), (uint8)FMath::Clamp(V[1] * 255.0, 0.0, 255.0), (uint8)FMath::Clamp(V[2] * 255.0, 0.0, 255.0)));
			Out.A = 1.f;
			return true;
		}
		return false;
	}

	static bool ParseModel(const TSharedPtr<FJsonObject>& Obj, const FTAModelSpecLimits& L, const FString& Where, FTAModelSpec& Out,
		FString& Error, TArray<FString>& Warnings)
	{
		FString Name;
		Obj->TryGetStringField(TEXT("name"), Name);
		Out.Name = Clean(Name, 40, TEXT("AI model"));

		const TArray<TSharedPtr<FJsonValue>>* Mats = nullptr;
		if (Obj->TryGetArrayField(TEXT("materials"), Mats))
		{
			for (int32 i = 0; i < Mats->Num(); ++i)
			{
				const TSharedPtr<FJsonObject>* MObj = nullptr;
				if (!(*Mats)[i]->TryGetObject(MObj))
				{
					Error = FString::Printf(TEXT("%s: materials[%d] is not an object"), *Where, i);
					return false;
				}
				if (Out.Materials.Num() >= L.MaxMaterials)
				{
					Warnings.Add(FString::Printf(TEXT("%s: more than %d materials, extra ones dropped"), *Where, L.MaxMaterials));
					break;
				}
				FTAModelMaterialSpec M;
				FString MName;
				(*MObj)->TryGetStringField(TEXT("name"), MName);
				M.Name = Clean(MName, 30, TEXT("Material"));
				if (((*MObj)->HasField(TEXT("color")) || (*MObj)->HasField(TEXT("colour"))) && !ParseColour(*MObj, M.Colour))
				{
					Error = FString::Printf(TEXT("%s: materials[%d].color must be a hex string like \"#C8B58A\""), *Where, i);
					return false;
				}
				Out.Materials.Add(M);
			}
		}
		if (Out.Materials.Num() == 0)
		{
			Out.Materials.Add(FTAModelMaterialSpec());
		}

		const TArray<TSharedPtr<FJsonValue>>* Parts = nullptr;
		if (!Obj->TryGetArrayField(TEXT("parts"), Parts) || Parts->Num() == 0)
		{
			Error = FString::Printf(TEXT("%s: \"parts\" must be a non-empty array"), *Where);
			return false;
		}
		if (Parts->Num() > L.MaxParts)
		{
			Error = FString::Printf(TEXT("%s: too many parts (%d, the limit is %d)"), *Where, Parts->Num(), L.MaxParts);
			return false;
		}

		const double Ext = L.MaxExtentM;
		for (int32 i = 0; i < Parts->Num(); ++i)
		{
			const FString PWhere = FString::Printf(TEXT("%s part %d"), *Where, i);
			const TSharedPtr<FJsonObject>* PObj = nullptr;
			if (!(*Parts)[i]->TryGetObject(PObj))
			{
				Error = FString::Printf(TEXT("%s is not an object"), *PWhere);
				return false;
			}
			const TSharedPtr<FJsonObject>& P = *PObj;
			FTAModelPart Part;

			FString ShapeText;
			bool bShapeOk = false;
			if (P->TryGetStringField(TEXT("shape"), ShapeText))
			{
				Part.Shape = FTAModelSpecs::ShapeFromString(ShapeText, bShapeOk);
			}
			if (!bShapeOk)
			{
				Error = FString::Printf(TEXT("%s: unknown or missing shape (use box, cylinder, cone, dome, prism, lathe)"), *PWhere);
				return false;
			}

			double MatIdx = 0;
			if (GetNum(P, TEXT("material"), MatIdx))
			{
				Part.Material = (int32)MatIdx;
			}
			if (Part.Material < 0 || Part.Material >= Out.Materials.Num())
			{
				if (Warnings.Num() < 20)
				{
					Warnings.Add(FString::Printf(TEXT("%s: material %d does not exist, using 0"), *PWhere, Part.Material));
				}
				Part.Material = 0;
			}

			bool bBad = false;
			double V3[3] = { 0, 0, 0 };
			if (GetVec(P, TEXT("pos"), 3, V3, bBad))
			{
				Part.Pos = FVector(ClampW(V3[0], -Ext, Ext, PWhere, TEXT("pos x"), Warnings), ClampW(V3[1], -Ext, Ext, PWhere, TEXT("pos y"), Warnings),
					ClampW(V3[2], -Ext, Ext, PWhere, TEXT("pos z"), Warnings));
			}
			double R3[3] = { 0, 0, 0 };
			if (GetVec(P, TEXT("rot"), 3, R3, bBad))
			{
				Part.RotDeg = FVector(R3[0], R3[1], R3[2]);
			}
			if (bBad)
			{
				Error = FString::Printf(TEXT("%s: \"pos\" and \"rot\" must be arrays of 3 numbers"), *PWhere);
				return false;
			}

			double N = 0;
			double Seg = 0;
			if (GetNum(P, TEXT("segments"), Seg))
			{
				Part.Segments = (int32)FMath::Clamp(Seg, 6.0, (double)L.MaxSides);
			}
			else
			{
				Part.Segments = 16;
			}

			auto NeedPositive = [&](const TCHAR* Key, float& Dest, bool bRequired) -> bool
			{
				if (GetNum(P, Key, N))
				{
					Dest = (float)ClampW(N, 0.01, Ext, PWhere, Key, Warnings);
					return true;
				}
				if (bRequired)
				{
					Error = FString::Printf(TEXT("%s: \"%s\" (a number in metres) is required for a %s"), *PWhere, Key, FTAModelSpecs::ShapeToString(Part.Shape));
					return false;
				}
				return true;
			};

			switch (Part.Shape)
			{
			case ETAPartShape::Box:
			{
				double S[3];
				if (!GetVec(P, TEXT("size"), 3, S, bBad))
				{
					Error = FString::Printf(TEXT("%s: a box needs \"size\": [width, height, depth] in metres"), *PWhere);
					return false;
				}
				Part.Size = FVector(ClampW(S[0], 0.01, Ext, PWhere, TEXT("size x"), Warnings), ClampW(S[1], 0.01, Ext, PWhere, TEXT("size y"), Warnings),
					ClampW(S[2], 0.01, Ext, PWhere, TEXT("size z"), Warnings));
				break;
			}
			case ETAPartShape::Cylinder:
				if (!NeedPositive(TEXT("radius"), Part.Radius, true) || !NeedPositive(TEXT("height"), Part.Height, true))
				{
					return false;
				}
				break;
			case ETAPartShape::Cone:
				if (!NeedPositive(TEXT("radius"), Part.Radius, true) || !NeedPositive(TEXT("height"), Part.Height, true))
				{
					return false;
				}
				if (GetNum(P, TEXT("radius_top"), N))
				{
					Part.RadiusTop = (float)ClampW(N, 0.0, Ext, PWhere, TEXT("radius_top"), Warnings);
				}
				break;
			case ETAPartShape::Dome:
				if (!NeedPositive(TEXT("radius"), Part.Radius, true))
				{
					return false;
				}
				Part.Height = Part.Radius;
				if (!NeedPositive(TEXT("height"), Part.Height, false))
				{
					return false;
				}
				break;
			case ETAPartShape::Prism:
				if (!NeedPositive(TEXT("radius"), Part.Radius, true) || !NeedPositive(TEXT("height"), Part.Height, true))
				{
					return false;
				}
				Part.Sides = 6;
				if (GetNum(P, TEXT("sides"), N))
				{
					Part.Sides = (int32)ClampW(N, 3.0, (double)L.MaxSides, PWhere, TEXT("sides"), Warnings);
				}
				break;
			case ETAPartShape::Lathe:
			{
				const TArray<TSharedPtr<FJsonValue>>* Prof = nullptr;
				if (!P->TryGetArrayField(TEXT("profile"), Prof) || Prof->Num() < 2)
				{
					Error = FString::Printf(TEXT("%s: a lathe needs \"profile\": [[radius, y], ...] with at least 2 points"), *PWhere);
					return false;
				}
				if (Prof->Num() > L.MaxProfilePoints)
				{
					Error = FString::Printf(TEXT("%s: the profile has %d points, the limit is %d"), *PWhere, Prof->Num(), L.MaxProfilePoints);
					return false;
				}
				for (int32 k = 0; k < Prof->Num(); ++k)
				{
					const TArray<TSharedPtr<FJsonValue>>* Pt = nullptr;
					double R = 0, Y = 0;
					if (!(*Prof)[k]->TryGetArray(Pt) || Pt->Num() != 2 || !(*Pt)[0]->TryGetNumber(R) || !(*Pt)[1]->TryGetNumber(Y)
						|| !FMath::IsFinite(R) || !FMath::IsFinite(Y))
					{
						Error = FString::Printf(TEXT("%s: profile point %d must be [radius, y]"), *PWhere, k);
						return false;
					}
					Part.Profile.Add(FVector2D(ClampW(R, 0.0, Ext, PWhere, TEXT("profile radius"), Warnings), ClampW(Y, -Ext, Ext, PWhere, TEXT("profile y"), Warnings)));
				}
				break;
			}
			}
			Out.Parts.Add(Part);
		}
		return true;
	}
}

ETAPartShape FTAModelSpecs::ShapeFromString(const FString& S, bool& bOk)
{
	bOk = true;
	const FString L = S.TrimStartAndEnd().ToLower();
	if (L == TEXT("box") || L == TEXT("cube")) { return ETAPartShape::Box; }
	if (L == TEXT("cylinder")) { return ETAPartShape::Cylinder; }
	if (L == TEXT("cone")) { return ETAPartShape::Cone; }
	if (L == TEXT("dome") || L == TEXT("sphere") || L == TEXT("hemisphere")) { return ETAPartShape::Dome; }
	if (L == TEXT("prism")) { return ETAPartShape::Prism; }
	if (L == TEXT("lathe")) { return ETAPartShape::Lathe; }
	bOk = false;
	return ETAPartShape::Box;
}

const TCHAR* FTAModelSpecs::ShapeToString(ETAPartShape Shape)
{
	switch (Shape)
	{
	case ETAPartShape::Box: return TEXT("box");
	case ETAPartShape::Cylinder: return TEXT("cylinder");
	case ETAPartShape::Cone: return TEXT("cone");
	case ETAPartShape::Dome: return TEXT("dome");
	case ETAPartShape::Prism: return TEXT("prism");
	case ETAPartShape::Lathe: return TEXT("lathe");
	}
	return TEXT("box");
}

TArray<FString> FTAModelSpecs::GetTemplateKeywords()
{
	TArray<FString> Out;
	for (const TAModelSpecPrivate::FTemplateEntry& E : TAModelSpecPrivate::GTemplates)
	{
		Out.Add(E.Keyword);
	}
	return Out;
}

FString FTAModelSpecs::TemplateIdForKeyword(const FString& Keyword)
{
	const FString K = Keyword.TrimStartAndEnd().ToLower();
	for (const TAModelSpecPrivate::FTemplateEntry& E : TAModelSpecPrivate::GTemplates)
	{
		if (K == E.Keyword)
		{
			return E.LibraryId;
		}
	}
	for (const TAModelSpecPrivate::FAlias& A : TAModelSpecPrivate::GAliases)
	{
		if (K == A.Word)
		{
			return TemplateIdForKeyword(A.Keyword);
		}
	}
	return FString();
}

void FTAModelSpecs::OffsetToLatLon(double Lat, double Lon, const FVector2D& OffsetM, double& OutLat, double& OutLon)
{
	constexpr double MetresPerDegLat = 111320.0;
	const double CosLat = FMath::Max(0.05, FMath::Cos(FMath::DegreesToRadians(Lat)));
	OutLat = Lat + OffsetM.Y / MetresPerDegLat;
	OutLon = Lon + OffsetM.X / (MetresPerDegLat * CosLat);
}

FString FTAModelSpecs::ExtractJsonObject(const FString& Text)
{
	const int32 Start = Text.Find(TEXT("{"));
	if (Start == INDEX_NONE)
	{
		return FString();
	}
	int32 Depth = 0;
	bool bInString = false;
	bool bEscape = false;
	for (int32 i = Start; i < Text.Len(); ++i)
	{
		const TCHAR C = Text[i];
		if (bInString)
		{
			if (bEscape) { bEscape = false; }
			else if (C == TEXT('\\')) { bEscape = true; }
			else if (C == TEXT('"')) { bInString = false; }
			continue;
		}
		if (C == TEXT('"')) { bInString = true; }
		else if (C == TEXT('{')) { ++Depth; }
		else if (C == TEXT('}'))
		{
			if (--Depth == 0)
			{
				return Text.Mid(Start, i - Start + 1);
			}
		}
	}
	return FString();
}

FTASceneParseResult FTAModelSpecs::Parse(const FString& Text, const FTAModelSpecLimits& L)
{
	using namespace TAModelSpecPrivate;
	FTASceneParseResult R;
	if (Text.Len() > L.MaxJsonChars)
	{
		R.Error = FString::Printf(TEXT("The reply is too large (%d characters, the limit is %d)"), Text.Len(), L.MaxJsonChars);
		return R;
	}
	const FString Json = ExtractJsonObject(Text);
	if (Json.IsEmpty())
	{
		R.Error = TEXT("The reply contains no JSON object");
		return R;
	}
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		R.Error = TEXT("The reply is not valid JSON");
		return R;
	}

	FString Name;
	Root->TryGetStringField(TEXT("name"), Name);
	R.Scene.Name = Clean(Name, 40, TEXT("AI scene"));

	const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
	if (Root->TryGetArrayField(TEXT("items"), Items))
	{
		if (Items->Num() == 0)
		{
			R.Error = TEXT("\"items\" is empty");
			return R;
		}
		if (Items->Num() > L.MaxSceneItems)
		{
			R.Error = FString::Printf(TEXT("Too many scene items (%d, the limit is %d)"), Items->Num(), L.MaxSceneItems);
			return R;
		}
		for (int32 i = 0; i < Items->Num(); ++i)
		{
			const FString Where = FString::Printf(TEXT("item %d"), i);
			const TSharedPtr<FJsonObject>* IObj = nullptr;
			if (!(*Items)[i]->TryGetObject(IObj))
			{
				R.Error = FString::Printf(TEXT("%s is not an object"), *Where);
				return R;
			}
			FTASceneItem Item;
			FString Tmpl;
			const TSharedPtr<FJsonObject>* ModelObj = nullptr;
			if ((*IObj)->TryGetObjectField(TEXT("model"), ModelObj))
			{
				Item.bHasModel = true;
				if (!ParseModel(*ModelObj, L, Where, Item.Model, R.Error, R.Warnings))
				{
					return R;
				}
			}
			else if ((*IObj)->TryGetStringField(TEXT("template"), Tmpl))
			{
				if (TemplateIdForKeyword(Tmpl).IsEmpty())
				{
					R.Error = FString::Printf(TEXT("%s: unknown template '%s' (known: %s)"), *Where, *Clean(Tmpl, 30, TEXT("?")),
						*FString::Join(GetTemplateKeywords(), TEXT(", ")));
					return R;
				}
				// Store the canonical keyword so later code needs only the id lookup.
				Item.Template = Tmpl.TrimStartAndEnd().ToLower();
			}
			else
			{
				R.Error = FString::Printf(TEXT("%s needs a \"template\" name or a \"model\" object"), *Where);
				return R;
			}

			bool bBad = false;
			double Off[2] = { 0, 0 };
			if (GetVec(*IObj, TEXT("offset"), 2, Off, bBad))
			{
				Item.OffsetM = FVector2D(ClampW(Off[0], -L.MaxSceneExtentM, L.MaxSceneExtentM, Where, TEXT("offset east"), R.Warnings),
					ClampW(Off[1], -L.MaxSceneExtentM, L.MaxSceneExtentM, Where, TEXT("offset north"), R.Warnings));
			}
			if (bBad)
			{
				R.Error = FString::Printf(TEXT("%s: \"offset\" must be [east, north] in metres"), *Where);
				return R;
			}
			double V = 0;
			if (GetNum(*IObj, TEXT("yaw"), V))
			{
				Item.YawDeg = (float)FMath::Fmod(V, 360.0);
			}
			if (GetNum(*IObj, TEXT("scale"), V))
			{
				Item.Scale = (float)ClampW(V, 0.1, 10.0, Where, TEXT("scale"), R.Warnings);
			}
			R.Scene.Items.Add(MoveTemp(Item));
		}
	}
	else if (Root->HasField(TEXT("parts")))
	{
		FTASceneItem Item;
		Item.bHasModel = true;
		if (!ParseModel(Root, L, TEXT("model"), Item.Model, R.Error, R.Warnings))
		{
			return R;
		}
		R.Scene.Name = Item.Model.Name;
		R.Scene.Items.Add(MoveTemp(Item));
	}
	else
	{
		R.Error = TEXT("The JSON needs \"parts\" (one model) or \"items\" (a scene)");
		return R;
	}
	R.bOk = true;
	return R;
}

FString FTAModelSpecs::GetSystemPrompt(const FTAModelSpecLimits& L)
{
	return FString::Printf(TEXT(
		"You design 3D models for a city digital twin. Reply with ONE JSON object and nothing else (no prose, no code).\n"
		"\n"
		"A MODEL is assembled from simple parts. Units are metres, Y is up, X and Z are horizontal. Every part's \"pos\" [x,y,z] is the CENTRE OF ITS BASE; "
		"put things on top of each other by raising y. Keep the whole model within %.0f m and at most %d parts and %d materials.\n"
		"Model JSON: {\"name\":\"...\",\"materials\":[{\"name\":\"wall\",\"color\":\"#E8DCC8\"}],\"parts\":[ ... ]}\n"
		"Part shapes (\"material\" is an index into materials, \"rot\" [rx,ry,rz] degrees is optional):\n"
		"- box: {\"shape\":\"box\",\"pos\":[x,y,z],\"size\":[width,height,depth]}\n"
		"- cylinder: {\"shape\":\"cylinder\",\"pos\":[..],\"radius\":r,\"height\":h}\n"
		"- cone: {\"shape\":\"cone\",\"pos\":[..],\"radius\":base,\"radius_top\":0,\"height\":h}  (radius_top > 0 gives a tapered cylinder)\n"
		"- dome: {\"shape\":\"dome\",\"pos\":[..],\"radius\":r,\"height\":h}  (half sphere; height defaults to radius)\n"
		"- prism: {\"shape\":\"prism\",\"pos\":[..],\"sides\":6,\"radius\":r,\"height\":h}  (3-%d sides)\n"
		"- lathe: {\"shape\":\"lathe\",\"pos\":[..],\"profile\":[[radius,y],...]}  (surface of revolution, points listed from the bottom to the top, at most %d points)\n"
		"\n"
		"A SCENE places several things round the site pin: {\"name\":\"...\",\"items\":[{\"template\":\"villa\",\"offset\":[east,north],\"yaw\":0,\"scale\":1},"
		"{\"model\":{...a model...},\"offset\":[east,north]}]}. At most %d items, within %.0f m of the pin, offsets in metres. "
		"Ready-made templates you may name: %s. Prefer a template when one fits; build a custom \"model\" when none does.\n"
		"\n"
		"Example (a bus stop bench):\n"
		"{\"name\":\"Bench\",\"materials\":[{\"name\":\"wood\",\"color\":\"#8B5A2B\"},{\"name\":\"steel\",\"color\":\"#555555\"}],\"parts\":["
		"{\"shape\":\"box\",\"material\":0,\"pos\":[0,0.45,0],\"size\":[1.8,0.06,0.45]},"
		"{\"shape\":\"box\",\"material\":1,\"pos\":[-0.8,0,0],\"size\":[0.06,0.45,0.4]},"
		"{\"shape\":\"box\",\"material\":1,\"pos\":[0.8,0,0],\"size\":[0.06,0.45,0.4]}]}\n"
		"Example (a scene): {\"name\":\"Villa with palms\",\"items\":[{\"template\":\"villa\",\"offset\":[0,0]},"
		"{\"template\":\"palm\",\"offset\":[-14,6]},{\"template\":\"palm\",\"offset\":[14,8]}]}\n"
		"Use real proportions and several materials. If an image is attached, copy its shapes and colours."),
		L.MaxExtentM, L.MaxParts, L.MaxMaterials, L.MaxSides, L.MaxProfilePoints, L.MaxSceneItems, L.MaxSceneExtentM,
		*FString::Join(GetTemplateKeywords(), TEXT(", ")));
}

FTASceneSpec FTAModelSpecs::GuessSceneFromPrompt(const FString& Prompt, const FTAModelSpecLimits& L)
{
	using namespace TAModelSpecPrivate;
	FTASceneSpec Scene;
	Scene.Name = Clean(Prompt, 40, TEXT("AI scene"));

	// Lower-case tokens of letters / digits.
	TArray<FString> Tokens;
	FString Cur;
	for (const TCHAR C : Prompt.ToLower())
	{
		if (FChar::IsAlnum(C))
		{
			Cur.AppendChar(C);
		}
		else if (!Cur.IsEmpty())
		{
			Tokens.Add(Cur);
			Cur.Reset();
		}
	}
	if (!Cur.IsEmpty())
	{
		Tokens.Add(Cur);
	}

	static const TCHAR* NumberWords[] = { TEXT("one"), TEXT("two"), TEXT("three"), TEXT("four"), TEXT("five"), TEXT("six"), TEXT("seven"), TEXT("eight") };
	TArray<FString> Order;
	TMap<FString, int32> Counts;
	for (int32 i = 0; i < Tokens.Num(); ++i)
	{
		const FString Keyword = CanonicalKeyword(Tokens[i]);
		if (Keyword.IsEmpty())
		{
			continue;
		}
		int32 Count = (Tokens[i] != Keyword) && Tokens[i].EndsWith(TEXT("s")) ? 4 : 1; // a plural word = a handful
		if (i > 0)
		{
			if (Tokens[i - 1].IsNumeric())
			{
				Count = FMath::Clamp(FCString::Atoi(*Tokens[i - 1]), 1, 8);
			}
			else
			{
				for (int32 n = 0; n < UE_ARRAY_COUNT(NumberWords); ++n)
				{
					if (Tokens[i - 1] == NumberWords[n])
					{
						Count = n + 1;
					}
				}
			}
		}
		if (!Counts.Contains(Keyword))
		{
			Order.Add(Keyword);
		}
		Counts.FindOrAdd(Keyword) = FMath::Max(Counts.FindRef(Keyword), Count);
	}

	TArray<FString> Instances;
	for (const FString& K : Order)
	{
		for (int32 n = 0; n < Counts[K]; ++n)
		{
			Instances.Add(K);
		}
	}
	if (Instances.Num() > L.MaxSceneItems)
	{
		Instances.SetNum(L.MaxSceneItems);
	}
	for (int32 i = 0; i < Instances.Num(); ++i)
	{
		FTASceneItem Item;
		Item.Template = Instances[i];
		if (i > 0)
		{
			// Deterministic ring round the first (main) item: 22 m out, a wider ring for every further 8.
			const int32 Ring = (i - 1) / 8;
			const int32 InRing = FMath::Min(8, Instances.Num() - 1 - Ring * 8);
			const float Angle = FMath::DegreesToRadians(30.f + 360.f * ((i - 1) % 8) / FMath::Max(1, InRing));
			const float Radius = 22.f + 12.f * Ring;
			Item.OffsetM = FVector2D(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius);
		}
		Scene.Items.Add(Item);
	}
	return Scene;
}
