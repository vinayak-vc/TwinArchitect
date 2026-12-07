#include "Semantic/TAIfcParser.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

// =====================================================================================================================
// Categories
// =====================================================================================================================

const TArray<FTAIfcCategoryDef>& FTAIfcCategories::GetAll()
{
	static const TArray<FTAIfcCategoryDef> All = {
		{ TEXT("Walls"), FLinearColor(0.85f, 0.82f, 0.75f) },
		{ TEXT("Slabs & Floors"), FLinearColor(0.60f, 0.62f, 0.66f) },
		{ TEXT("Roofs"), FLinearColor(0.72f, 0.35f, 0.30f) },
		{ TEXT("Structural"), FLinearColor(0.88f, 0.55f, 0.20f) },
		{ TEXT("Doors & Windows"), FLinearColor(0.35f, 0.62f, 0.85f) },
		{ TEXT("Stairs & Railings"), FLinearColor(0.55f, 0.75f, 0.45f) },
		{ TEXT("Coverings & Finishes"), FLinearColor(0.80f, 0.70f, 0.85f) },
		{ TEXT("MEP & Distribution"), FLinearColor(0.25f, 0.75f, 0.70f) },
		{ TEXT("Furniture & Equipment"), FLinearColor(0.90f, 0.80f, 0.30f) },
		{ TEXT("Site & Other"), FLinearColor(0.45f, 0.58f, 0.35f) },
	};
	return All;
}

namespace TAIfcPrivate
{
	/** A string from a byte range (no NUL needed, no scan past the end). */
	static FString AsciiToString(const char* S, int32 Len)
	{
		FString Out;
		Out.Reserve(Len);
		for (int32 I = 0; I < Len; ++I) { Out.AppendChar(static_cast<TCHAR>(static_cast<uint8>(S[I]))); }
		return Out;
	}

	struct FKnown { const TCHAR* Upper; const TCHAR* Pretty; int32 Category; };

	static const FKnown KnownClasses[] = {
		{ TEXT("IFCWALL"), TEXT("IfcWall"), 0 }, { TEXT("IFCWALLSTANDARDCASE"), TEXT("IfcWallStandardCase"), 0 },
		{ TEXT("IFCCURTAINWALL"), TEXT("IfcCurtainWall"), 0 }, { TEXT("IFCWALLELEMENTEDCASE"), TEXT("IfcWallElementedCase"), 0 },
		{ TEXT("IFCSLAB"), TEXT("IfcSlab"), 1 }, { TEXT("IFCSLABSTANDARDCASE"), TEXT("IfcSlabStandardCase"), 1 }, { TEXT("IFCSLABELEMENTEDCASE"), TEXT("IfcSlabElementedCase"), 1 },
		{ TEXT("IFCROOF"), TEXT("IfcRoof"), 2 },
		{ TEXT("IFCBEAM"), TEXT("IfcBeam"), 3 }, { TEXT("IFCBEAMSTANDARDCASE"), TEXT("IfcBeamStandardCase"), 3 },
		{ TEXT("IFCCOLUMN"), TEXT("IfcColumn"), 3 }, { TEXT("IFCCOLUMNSTANDARDCASE"), TEXT("IfcColumnStandardCase"), 3 },
		{ TEXT("IFCMEMBER"), TEXT("IfcMember"), 3 }, { TEXT("IFCMEMBERSTANDARDCASE"), TEXT("IfcMemberStandardCase"), 3 },
		{ TEXT("IFCPLATE"), TEXT("IfcPlate"), 3 }, { TEXT("IFCPLATESTANDARDCASE"), TEXT("IfcPlateStandardCase"), 3 },
		{ TEXT("IFCFOOTING"), TEXT("IfcFooting"), 3 }, { TEXT("IFCPILE"), TEXT("IfcPile"), 3 },
		{ TEXT("IFCREINFORCINGBAR"), TEXT("IfcReinforcingBar"), 3 }, { TEXT("IFCREINFORCINGMESH"), TEXT("IfcReinforcingMesh"), 3 },
		{ TEXT("IFCDOOR"), TEXT("IfcDoor"), 4 }, { TEXT("IFCDOORSTANDARDCASE"), TEXT("IfcDoorStandardCase"), 4 },
		{ TEXT("IFCWINDOW"), TEXT("IfcWindow"), 4 }, { TEXT("IFCWINDOWSTANDARDCASE"), TEXT("IfcWindowStandardCase"), 4 },
		{ TEXT("IFCSTAIR"), TEXT("IfcStair"), 5 }, { TEXT("IFCSTAIRFLIGHT"), TEXT("IfcStairFlight"), 5 },
		{ TEXT("IFCRAMP"), TEXT("IfcRamp"), 5 }, { TEXT("IFCRAMPFLIGHT"), TEXT("IfcRampFlight"), 5 }, { TEXT("IFCRAILING"), TEXT("IfcRailing"), 5 },
		{ TEXT("IFCCOVERING"), TEXT("IfcCovering"), 6 }, { TEXT("IFCCHIMNEY"), TEXT("IfcChimney"), 6 }, { TEXT("IFCSHADINGDEVICE"), TEXT("IfcShadingDevice"), 6 },
		{ TEXT("IFCFURNISHINGELEMENT"), TEXT("IfcFurnishingElement"), 8 }, { TEXT("IFCFURNITURE"), TEXT("IfcFurniture"), 8 },
		{ TEXT("IFCSYSTEMFURNITUREELEMENT"), TEXT("IfcSystemFurnitureElement"), 8 }, { TEXT("IFCTRANSPORTELEMENT"), TEXT("IfcTransportElement"), 8 },
		{ TEXT("IFCBUILDINGELEMENTPROXY"), TEXT("IfcBuildingElementProxy"), 9 }, { TEXT("IFCELEMENTASSEMBLY"), TEXT("IfcElementAssembly"), 9 },
		{ TEXT("IFCGEOGRAPHICELEMENT"), TEXT("IfcGeographicElement"), 9 }, { TEXT("IFCCIVILELEMENT"), TEXT("IfcCivilElement"), 9 },
		{ TEXT("IFCSANITARYTERMINAL"), TEXT("IfcSanitaryTerminal"), 7 }, { TEXT("IFCFLOWSEGMENT"), TEXT("IfcFlowSegment"), 7 },
		{ TEXT("IFCFLOWTERMINAL"), TEXT("IfcFlowTerminal"), 7 }, { TEXT("IFCFLOWFITTING"), TEXT("IfcFlowFitting"), 7 },
		{ TEXT("IFCPIPESEGMENT"), TEXT("IfcPipeSegment"), 7 }, { TEXT("IFCDUCTSEGMENT"), TEXT("IfcDuctSegment"), 7 },
		{ TEXT("IFCAIRTERMINAL"), TEXT("IfcAirTerminal"), 7 }, { TEXT("IFCLIGHTFIXTURE"), TEXT("IfcLightFixture"), 7 },
		{ TEXT("IFCCABLESEGMENT"), TEXT("IfcCableSegment"), 7 }, { TEXT("IFCDISTRIBUTIONELEMENT"), TEXT("IfcDistributionElement"), 7 },
	};

	static const TCHAR* MepPrefixes[] = {
		TEXT("IFCFLOW"), TEXT("IFCDUCT"), TEXT("IFCPIPE"), TEXT("IFCCABLE"), TEXT("IFCAIR"), TEXT("IFCVALVE"), TEXT("IFCPUMP"), TEXT("IFCFAN"),
		TEXT("IFCBOILER"), TEXT("IFCCHILLER"), TEXT("IFCSENSOR"), TEXT("IFCACTUATOR"), TEXT("IFCALARM"), TEXT("IFCLAMP"), TEXT("IFCLIGHT"),
		TEXT("IFCSANITARY"), TEXT("IFCELECTRIC"), TEXT("IFCOUTLET"), TEXT("IFCSWITCHING"), TEXT("IFCTANK"), TEXT("IFCDISTRIBUTION"),
		TEXT("IFCENERGY"), TEXT("IFCJUNCTIONBOX"), TEXT("IFCCOMMUNICATIONS"), TEXT("IFCAUDIOVISUAL"), TEXT("IFCCONTROLLER"), TEXT("IFCUNITARY"),
		TEXT("IFCHEATEXCHANGER"), TEXT("IFCCOIL"), TEXT("IFCDAMPER"), TEXT("IFCFILTER"), TEXT("IFCFIRESUPPRESSION"), TEXT("IFCINTERCEPTOR"),
		TEXT("IFCSTACK"), TEXT("IFCWASTE"), TEXT("IFCMOTOR"), TEXT("IFCTRANSFORMER"), TEXT("IFCPROTECTIVE"), TEXT("IFCSOLARDEVICE"),
		TEXT("IFCCOMPRESSOR"), TEXT("IFCCONDENSER"), TEXT("IFCEVAPORATOR"), TEXT("IFCHUMIDIFIER"), TEXT("IFCMEDICALDEVICE"), TEXT("IFCBURNER"),
		TEXT("IFCGENERATOR"), TEXT("IFCCOOLED"), TEXT("IFCCOOLING"), TEXT("IFCSPACEHEATER"), TEXT("IFCTUBEBUNDLE"), TEXT("IFCEVAPORATIVE"),
	};
}

int32 FTAIfcCategories::Classify(const FString& Upper)
{
	using namespace TAIfcPrivate;
	if (Upper.EndsWith(TEXT("TYPE")) || !Upper.StartsWith(TEXT("IFC"))) { return INDEX_NONE; }
	for (const FKnown& K : KnownClasses) { if (Upper == K.Upper) { return K.Category; } }
	if (Upper == TEXT("IFCOPENINGELEMENT") || Upper == TEXT("IFCVIRTUALELEMENT") || Upper == TEXT("IFCOPENINGSTANDARDCASE")) { return INDEX_NONE; }
	if (Upper.StartsWith(TEXT("IFCREL"))) { return INDEX_NONE; }
	for (const TCHAR* P : MepPrefixes) { if (Upper.StartsWith(P)) { return 7; } }
	if (Upper.EndsWith(TEXT("ELEMENT"))) { return 9; }
	return INDEX_NONE;
}

FString FTAIfcCategories::PrettyClass(const FString& Upper)
{
	using namespace TAIfcPrivate;
	for (const FKnown& K : KnownClasses) { if (Upper == K.Upper) { return K.Pretty; } }
	if (Upper.StartsWith(TEXT("IFC")) && Upper.Len() > 3)
	{
		return TEXT("Ifc") + Upper.Mid(3, 1).ToUpper() + Upper.Mid(4).ToLower();
	}
	return Upper;
}

// =====================================================================================================================
// STEP basics
// =====================================================================================================================

FString FTAIfcParser::DecodeStepString(const FString& Raw)
{
	FString Out;
	Out.Reserve(Raw.Len());
	const int32 N = Raw.Len();
	for (int32 I = 0; I < N; ++I)
	{
		const TCHAR C = Raw[I];
		if (C == TEXT('\'') && I + 1 < N && Raw[I + 1] == TEXT('\'')) { Out.AppendChar(TEXT('\'')); ++I; continue; }
		if (C != TEXT('\\')) { Out.AppendChar(C); continue; }
		// \X2\ hhhh... \X0\  (UTF-16 code units)
		if (Raw.Mid(I, 4) == TEXT("\\X2\\"))
		{
			const int32 End = Raw.Find(TEXT("\\X0\\"), ESearchCase::CaseSensitive, ESearchDir::FromStart, I + 4);
			if (End != INDEX_NONE)
			{
				for (int32 J = I + 4; J + 4 <= End; J += 4)
				{
					const uint32 Code = FParse::HexNumber(*Raw.Mid(J, 4));
					Out.AppendChar(static_cast<TCHAR>(Code));
				}
				I = End + 3;
				continue;
			}
		}
		// \X\hh  (ISO 8859-1)
		if (Raw.Mid(I, 3) == TEXT("\\X\\") && I + 4 < N)
		{
			Out.AppendChar(static_cast<TCHAR>(FParse::HexNumber(*Raw.Mid(I + 3, 2))));
			I += 4;
			continue;
		}
		// \S\c and \P?\ (code page selectors) are dropped; a lone backslash stays.
		if (Raw.Mid(I, 3) == TEXT("\\S\\") && I + 3 < N) { I += 3; continue; }
		if (I + 3 < N && Raw[I + 1] == TEXT('P') && Raw[I + 3] == TEXT('\\')) { I += 3; continue; }
		Out.AppendChar(C);
	}
	return Out;
}

double FTAIfcParser::CompoundAngleToDegrees(const TArray<int32>& Parts)
{
	if (Parts.Num() < 1) { return 0.0; }
	const double Sign = Parts[0] < 0 || (Parts.Num() > 1 && Parts[0] == 0 && (Parts[1] < 0 || (Parts.Num() > 2 && Parts[2] < 0))) ? -1.0 : 1.0;
	double Deg = FMath::Abs(static_cast<double>(Parts[0]));
	if (Parts.Num() > 1) { Deg += FMath::Abs(static_cast<double>(Parts[1])) / 60.0; }
	if (Parts.Num() > 2) { Deg += FMath::Abs(static_cast<double>(Parts[2])) / 3600.0; }
	if (Parts.Num() > 3) { Deg += FMath::Abs(static_cast<double>(Parts[3])) / 3.6e9; }
	return Sign * Deg;
}

void FTAIfcParser::TriangulatePolygon(const TArray<FVector2D>& P, TArray<int32>& Out)
{
	const int32 N = P.Num();
	if (N < 3) { return; }
	// Orientation
	double Area = 0.0;
	for (int32 I = 0; I < N; ++I) { const FVector2D& A = P[I]; const FVector2D& B = P[(I + 1) % N]; Area += A.X * B.Y - B.X * A.Y; }
	TArray<int32> V;
	V.Reserve(N);
	if (Area >= 0.0) { for (int32 I = 0; I < N; ++I) { V.Add(I); } }
	else { for (int32 I = N - 1; I >= 0; --I) { V.Add(I); } }
	auto Cross = [&P](int32 A, int32 B, int32 C) { return (P[B].X - P[A].X) * (P[C].Y - P[A].Y) - (P[B].Y - P[A].Y) * (P[C].X - P[A].X); };
	auto Inside = [&P, &Cross](int32 A, int32 B, int32 C, int32 T)
	{
		return Cross(A, B, T) >= 0.0 && Cross(B, C, T) >= 0.0 && Cross(C, A, T) >= 0.0;
	};
	int32 Guard = 0;
	const int32 MaxGuard = N * N + 16;
	while (V.Num() > 3 && Guard++ < MaxGuard)
	{
		bool bClipped = false;
		for (int32 I = 0; I < V.Num(); ++I)
		{
			const int32 A = V[(I + V.Num() - 1) % V.Num()], B = V[I], C = V[(I + 1) % V.Num()];
			if (Cross(A, B, C) <= 1.0e-12) { continue; } // reflex or degenerate
			bool bEmpty = true;
			for (int32 T : V) { if (T != A && T != B && T != C && Inside(A, B, C, T)) { bEmpty = false; break; } }
			if (!bEmpty) { continue; }
			Out.Add(A); Out.Add(B); Out.Add(C);
			V.RemoveAt(I);
			bClipped = true;
			break;
		}
		if (!bClipped)
		{
			break; // not a simple polygon: fan the rest
		}
	}
	for (int32 I = 1; I + 1 < V.Num(); ++I) { Out.Add(V[0]); Out.Add(V[I]); Out.Add(V[I + 1]); }
}

bool FTAIfcParser::LooksLikeIfc(const TArray<uint8>& Head)
{
	int32 I = 0;
	if (Head.Num() >= 3 && Head[0] == 0xEF && Head[1] == 0xBB && Head[2] == 0xBF) { I = 3; } // BOM
	while (I < Head.Num() && (Head[I] == ' ' || Head[I] == '\t' || Head[I] == '\r' || Head[I] == '\n')) { ++I; }
	static const char Magic[] = "ISO-10303-21;";
	for (int32 K = 0; K < 13; ++K)
	{
		if (I + K >= Head.Num() || Head[I + K] != static_cast<uint8>(Magic[K])) { return false; }
	}
	return true;
}

namespace TAIfcPrivate
{
	/** A parsed STEP value (arguments of an entity). */
	struct FValue
	{
		enum class EType : uint8 { Null, Derived, Int, Real, String, Enum, Ref, List, Typed };
		EType Type = EType::Null;
		int64 Int = 0;
		double Real = 0.0;
		FString Str;
		int32 Ref = 0;
		TArray<FValue> List;

		bool IsNull() const { return Type == EType::Null || Type == EType::Derived; }
		bool IsRef() const { return Type == EType::Ref; }
		bool IsList() const { return Type == EType::List; }
		double AsDouble() const
		{
			switch (Type)
			{
			case EType::Int: return static_cast<double>(Int);
			case EType::Real: return Real;
			case EType::Typed: return List.Num() > 0 ? List[0].AsDouble() : 0.0;
			default: return 0.0;
			}
		}
		FString AsText() const
		{
			switch (Type)
			{
			case EType::String: return Str;
			case EType::Enum: return Str;
			case EType::Int: return FString::Printf(TEXT("%lld"), Int);
			case EType::Real: return FString::SanitizeFloat(Real);
			case EType::Typed: return List.Num() > 0 ? List[0].AsText() : FString();
			default: return FString();
			}
		}
	};

	static const FValue& NullValue() { static const FValue V; return V; }
	static const FValue& At(const FValue& L, int32 I) { return (L.Type == FValue::EType::List && L.List.IsValidIndex(I)) ? L.List[I] : NullValue(); }

	class FTokenizer
	{
	public:
		FTokenizer(const char* InBegin, const char* InEnd) : P(InBegin), End(InEnd) {}
		FValue ParseValue(int32 Depth = 0)
		{
			SkipWs();
			FValue V;
			if (P >= End || Depth > 40) { return V; }
			const char C = *P;
			if (C == '$') { ++P; return V; }
			if (C == '*') { ++P; V.Type = FValue::EType::Derived; return V; }
			if (C == '\'') { return ParseString(); }
			if (C == '.') { return ParseEnum(); }
			if (C == '#') { return ParseRef(); }
			if (C == '(') { return ParseList(Depth); }
			if ((C >= '0' && C <= '9') || C == '-' || C == '+') { return ParseNumber(); }
			if ((C >= 'A' && C <= 'Z') || (C >= 'a' && C <= 'z')) { return ParseTyped(Depth); }
			++P; // unknown byte: skip it
			return V;
		}
		/** Parses "a, b, c" (the inside of an entity's parentheses) as a list. */
		FValue ParseArgs(int32 Depth = 0)
		{
			FValue L;
			L.Type = FValue::EType::List;
			SkipWs();
			while (P < End)
			{
				L.List.Add(ParseValue(Depth + 1));
				SkipWs();
				if (P < End && *P == ',') { ++P; continue; }
				break;
			}
			return L;
		}
	private:
		const char* P;
		const char* End;
		void SkipWs() { while (P < End && (*P == ' ' || *P == '\t' || *P == '\r' || *P == '\n')) { ++P; } }
		FValue ParseString()
		{
			FValue V;
			V.Type = FValue::EType::String;
			++P; // opening quote
			const char* S = P;
			while (P < End)
			{
				if (*P == '\'')
				{
					if (P + 1 < End && P[1] == '\'') { P += 2; continue; }
					break;
				}
				++P;
			}
			const FUTF8ToTCHAR Conv(S, static_cast<int32>(P - S));
			V.Str = DecodeRaw(FString(Conv.Length(), Conv.Get()));
			if (P < End) { ++P; }
			return V;
		}
		static FString DecodeRaw(const FString& S) { return S.Contains(TEXT("\\")) || S.Contains(TEXT("''")) ? FTAIfcParser::DecodeStepString(S) : S; }
		FValue ParseEnum()
		{
			FValue V;
			V.Type = FValue::EType::Enum;
			++P;
			const char* S = P;
			while (P < End && *P != '.') { ++P; }
			V.Str = AsciiToString(S, static_cast<int32>(P - S));
			if (P < End) { ++P; }
			return V;
		}
		FValue ParseRef()
		{
			FValue V;
			V.Type = FValue::EType::Ref;
			++P;
			int64 N = 0;
			while (P < End && *P >= '0' && *P <= '9') { N = N * 10 + (*P - '0'); ++P; }
			V.Ref = static_cast<int32>(FMath::Min<int64>(N, MAX_int32));
			return V;
		}
		FValue ParseNumber()
		{
			FValue V;
			const char* S = P;
			bool bReal = false;
			if (*P == '-' || *P == '+') { ++P; }
			while (P < End && ((*P >= '0' && *P <= '9') || *P == '.' || *P == 'E' || *P == 'e' || *P == '-' || *P == '+'))
			{
				if (*P == '.' || *P == 'E' || *P == 'e') { bReal = true; }
				++P;
			}
			char Buf[64];
			const int32 Len = FMath::Min<int32>(static_cast<int32>(P - S), 63);
			FMemory::Memcpy(Buf, S, Len);
			Buf[Len] = 0;
			if (bReal) { V.Type = FValue::EType::Real; V.Real = FCStringAnsi::Atod(Buf); }
			else { V.Type = FValue::EType::Int; V.Int = FCStringAnsi::Atoi64(Buf); }
			return V;
		}
		FValue ParseList(int32 Depth)
		{
			FValue V;
			V.Type = FValue::EType::List;
			++P; // '('
			SkipWs();
			if (P < End && *P == ')') { ++P; return V; }
			while (P < End)
			{
				V.List.Add(ParseValue(Depth + 1));
				SkipWs();
				if (P < End && *P == ',') { ++P; continue; }
				break;
			}
			SkipWs();
			if (P < End && *P == ')') { ++P; }
			return V;
		}
		FValue ParseTyped(int32 Depth)
		{
			FValue V;
			V.Type = FValue::EType::Typed;
			const char* S = P;
			while (P < End && ((*P >= 'A' && *P <= 'Z') || (*P >= 'a' && *P <= 'z') || (*P >= '0' && *P <= '9') || *P == '_')) { ++P; }
			V.Str = AsciiToString(S, static_cast<int32>(P - S)).ToUpper();
			SkipWs();
			if (P < End && *P == '(')
			{
				FValue Inner = ParseList(Depth + 1);
				V.List = MoveTemp(Inner.List);
			}
			return V;
		}
	};

	/** The indexed file: entity id -> where its argument text is. */
	struct FEntityLoc { uint32 ArgsStart = 0; uint32 ArgsLen = 0; uint16 TypeIdx = 0; };

	class FStepFile
	{
	public:
		const char* Data = nullptr;
		int64 Size = 0;
		TMap<int32, FEntityLoc> Entities;
		TArray<FString> TypeNames;
		TMap<FString, uint16> TypeLookup;
		int32 Skipped = 0;
		FString HeaderText;

		uint16 InternType(const FString& Upper)
		{
			if (const uint16* T = TypeLookup.Find(Upper)) { return *T; }
			const uint16 Idx = static_cast<uint16>(TypeNames.Num());
			TypeNames.Add(Upper);
			TypeLookup.Add(Upper, Idx);
			return Idx;
		}
		const FString& TypeOf(int32 Id) const
		{
			static const FString Empty;
			const FEntityLoc* L = Entities.Find(Id);
			return L ? TypeNames[L->TypeIdx] : Empty;
		}
		bool Has(int32 Id) const { return Entities.Contains(Id); }
		FValue Args(int32 Id) const
		{
			const FEntityLoc* L = Entities.Find(Id);
			if (!L) { return FValue(); }
			FTokenizer T(Data + L->ArgsStart, Data + L->ArgsStart + L->ArgsLen);
			return T.ParseArgs();
		}

		/** Returns false when the cancel / timeout hook says stop. */
		bool Index(const TFunction<bool(float)>& KeepGoing)
		{
			const char* B = Data;
			const char* E = Data + Size;
			// The header is everything before "DATA;".
			const char* DataStart = nullptr;
			for (const char* P = B; P + 5 <= E; ++P)
			{
				if (P[0] == 'D' && P[1] == 'A' && P[2] == 'T' && P[3] == 'A' && P[4] == ';' && (P == B || P[-1] == '\n' || P[-1] == '\r' || P[-1] == ' '))
				{
					DataStart = P + 5;
					break;
				}
			}
			if (!DataStart) { return true; }
			{
				const FUTF8ToTCHAR Conv(B, static_cast<int32>(DataStart - B));
				HeaderText = FString(Conv.Length(), Conv.Get());
			}
			const char* P = DataStart;
			int32 Counter = 0;
			while (P < E)
			{
				while (P < E && (*P == ' ' || *P == '\t' || *P == '\r' || *P == '\n')) { ++P; }
				if (P >= E) { break; }
				if (E - P >= 7 && FMemory::Memcmp(P, "ENDSEC;", 7) == 0) { break; }
				if (*P == '/' && P + 1 < E && P[1] == '*') // comment
				{
					P += 2;
					while (P + 1 < E && !(P[0] == '*' && P[1] == '/')) { ++P; }
					P += 2;
					continue;
				}
				// statement: find its end ';' (outside strings)
				const char* S = P;
				const char* Q = P;
				bool bInString = false;
				while (Q < E)
				{
					if (bInString) { if (*Q == '\'') { if (Q + 1 < E && Q[1] == '\'') { ++Q; } else { bInString = false; } } }
					else if (*Q == '\'') { bInString = true; }
					else if (*Q == ';') { break; }
					++Q;
				}
				if (Q >= E) { ++Skipped; break; } // truncated file
				P = Q + 1;
				// "#123 = IFCWALL ( ... )"
				if (*S != '#') { ++Skipped; continue; }
				const char* C = S + 1;
				int64 Id = 0;
				while (C < Q && *C >= '0' && *C <= '9') { Id = Id * 10 + (*C - '0'); ++C; }
				while (C < Q && (*C == ' ' || *C == '\t' || *C == '\r' || *C == '\n')) { ++C; }
				if (C >= Q || *C != '=' || Id <= 0 || Id > MAX_int32) { ++Skipped; continue; }
				++C;
				while (C < Q && (*C == ' ' || *C == '\t' || *C == '\r' || *C == '\n')) { ++C; }
				if (C < Q && *C == '(') { ++Skipped; continue; } // a complex entity instance: not used
				const char* TS = C;
				while (C < Q && *C != '(' && *C != ' ' && *C != '\t' && *C != '\r' && *C != '\n') { ++C; }
				if (C == TS) { ++Skipped; continue; }
				FString Type = AsciiToString(TS, static_cast<int32>(C - TS)).ToUpper();
				while (C < Q && *C != '(') { ++C; }
				if (C >= Q) { ++Skipped; continue; }
				const char* AS = C + 1;
				const char* AE = Q;
				while (AE > AS && (AE[-1] == ' ' || AE[-1] == '\t' || AE[-1] == '\r' || AE[-1] == '\n')) { --AE; }
				if (AE > AS && AE[-1] == ')') { --AE; }
				FEntityLoc Loc;
				Loc.ArgsStart = static_cast<uint32>(AS - B);
				Loc.ArgsLen = static_cast<uint32>(AE - AS);
				Loc.TypeIdx = InternType(Type);
				Entities.Add(static_cast<int32>(Id), Loc);
				if ((++Counter & 0x3FFF) == 0 && !KeepGoing(static_cast<float>(P - B) / static_cast<float>(Size))) { return false; }
			}
			return true;
		}
	};
}

// =====================================================================================================================
// The parser
// =====================================================================================================================

namespace TAIfcPrivate
{
	struct FTriBuffer
	{
		TArray<FVector> V;
		TArray<int32> I;
		bool bUnsupported = false;
	};

	class FBuilder
	{
	public:
		FBuilder(const FStepFile& InFile, const FTAIfcParseOptions& InOpt, FTAIfcModel& InModel) : File(InFile), Opt(InOpt), Model(InModel) {}

		FString Error;
		bool Run(double StartTime);

	private:
		const FStepFile& File;
		const FTAIfcParseOptions& Opt;
		FTAIfcModel& Model;
		TMap<int32, FMatrix> PlacementCache;
		TArray<FVector> RawPositions;

		bool Stop(double StartTime, FString& Why) const
		{
			if (Opt.Cancel.IsValid() && static_cast<bool>(*Opt.Cancel)) { Why = TEXT("The import was cancelled."); return true; }
			if (Opt.TimeoutSeconds > 0.0 && FPlatformTime::Seconds() - StartTime > Opt.TimeoutSeconds)
			{
				Why = FString::Printf(TEXT("The import took longer than %.0f s and was stopped."), Opt.TimeoutSeconds);
				return true;
			}
			return false;
		}
		void Report(float F, const TCHAR* Text) const { if (Opt.Progress) { Opt.Progress(F, Text); } }

		FVector Point(int32 Id) const
		{
			const FValue A = File.Args(Id);
			const FValue& C = At(A, 0);
			return FVector(At(C, 0).AsDouble(), At(C, 1).AsDouble(), At(C, 2).AsDouble());
		}
		FVector Direction(int32 Id, const FVector& Fallback) const
		{
			if (Id <= 0) { return Fallback; }
			const FValue A = File.Args(Id);
			const FValue& C = At(A, 0);
			const FVector D(At(C, 0).AsDouble(), At(C, 1).AsDouble(), At(C, 2).AsDouble());
			return D.IsNearlyZero() ? Fallback : D.GetSafeNormal();
		}
		FMatrix Axis2Placement3D(int32 Id) const
		{
			if (Id <= 0 || !File.Has(Id)) { return FMatrix::Identity; }
			const FValue A = File.Args(Id);
			const FVector Loc = At(A, 0).IsRef() ? Point(At(A, 0).Ref) : FVector::ZeroVector;
			FVector Z = Direction(At(A, 1).IsRef() ? At(A, 1).Ref : 0, FVector(0, 0, 1));
			FVector X = Direction(At(A, 2).IsRef() ? At(A, 2).Ref : 0, FVector(1, 0, 0));
			if (FMath::Abs(FVector::DotProduct(X, Z)) > 0.999) { X = FMath::Abs(Z.X) < 0.9 ? FVector(1, 0, 0) : FVector(0, 1, 0); }
			X = (X - Z * FVector::DotProduct(X, Z)).GetSafeNormal();
			const FVector Y = FVector::CrossProduct(Z, X);
			return FMatrix(X, Y, Z, Loc);
		}
		FMatrix Placement(int32 Id, int32 Depth)
		{
			if (Id <= 0 || Depth > 64 || !File.Has(Id)) { return FMatrix::Identity; }
			if (const FMatrix* C = PlacementCache.Find(Id)) { return *C; }
			FMatrix Result = FMatrix::Identity;
			if (File.TypeOf(Id) == TEXT("IFCLOCALPLACEMENT"))
			{
				const FValue A = File.Args(Id);
				const FMatrix Rel = At(A, 1).IsRef() ? Axis2Placement3D(At(A, 1).Ref) : FMatrix::Identity;
				const FMatrix Parent = At(A, 0).IsRef() ? Placement(At(A, 0).Ref, Depth + 1) : FMatrix::Identity;
				Result = Rel * Parent;
			}
			PlacementCache.Add(Id, Result);
			return Result;
		}

		// ---- profiles ----
		bool ProfilePolygon(int32 Id, TArray<FVector2D>& Out) const
		{
			Out.Reset();
			if (Id <= 0 || !File.Has(Id)) { return false; }
			const FString& T = File.TypeOf(Id);
			const FValue A = File.Args(Id);
			FVector2D Offset(0, 0);
			double Rot = 0.0;
			if (At(A, 2).IsRef() && File.TypeOf(At(A, 2).Ref) == TEXT("IFCAXIS2PLACEMENT2D"))
			{
				const FValue P = File.Args(At(A, 2).Ref);
				if (At(P, 0).IsRef()) { const FVector L = Point(At(P, 0).Ref); Offset = FVector2D(L.X, L.Y); }
				if (At(P, 1).IsRef()) { const FVector D = Direction(At(P, 1).Ref, FVector(1, 0, 0)); Rot = FMath::Atan2(D.Y, D.X); }
			}
			if (T == TEXT("IFCRECTANGLEPROFILEDEF") || T == TEXT("IFCRECTANGLEHOLLOWPROFILEDEF") || T == TEXT("IFCROUNDEDRECTANGLEPROFILEDEF")
				|| T == TEXT("IFCISHAPEPROFILEDEF") || T == TEXT("IFCTSHAPEPROFILEDEF") || T == TEXT("IFCUSHAPEPROFILEDEF") || T == TEXT("IFCCSHAPEPROFILEDEF")
				|| T == TEXT("IFCLSHAPEPROFILEDEF") || T == TEXT("IFCZSHAPEPROFILEDEF") || T == TEXT("IFCASYMMETRICISHAPEPROFILEDEF"))
			{
				// Shaped steel profiles are approximated by their bounding rectangle.
				const double X = FMath::Max(0.001, FMath::Abs(At(A, 3).AsDouble())), Y = FMath::Max(0.001, FMath::Abs(At(A, 4).AsDouble()));
				const bool bSwap = T == TEXT("IFCISHAPEPROFILEDEF") || T == TEXT("IFCASYMMETRICISHAPEPROFILEDEF") || T == TEXT("IFCTSHAPEPROFILEDEF")
					|| T == TEXT("IFCUSHAPEPROFILEDEF") || T == TEXT("IFCCSHAPEPROFILEDEF") || T == TEXT("IFCZSHAPEPROFILEDEF");
				const double W = bSwap ? X : X, D = Y; // OverallWidth, OverallDepth
				Out = { FVector2D(-W / 2, -D / 2), FVector2D(W / 2, -D / 2), FVector2D(W / 2, D / 2), FVector2D(-W / 2, D / 2) };
			}
			else if (T == TEXT("IFCCIRCLEPROFILEDEF") || T == TEXT("IFCCIRCLEHOLLOWPROFILEDEF"))
			{
				const double R = FMath::Max(0.001, FMath::Abs(At(A, 3).AsDouble()));
				for (int32 I = 0; I < 16; ++I) { const double Ang = 2.0 * PI * I / 16; Out.Add(FVector2D(R * FMath::Cos(Ang), R * FMath::Sin(Ang))); }
			}
			else if (T == TEXT("IFCARBITRARYCLOSEDPROFILEDEF") || T == TEXT("IFCARBITRARYPROFILEDEFWITHVOIDS"))
			{
				const int32 Curve = At(A, 2).IsRef() ? At(A, 2).Ref : 0;
				if (Curve > 0 && File.TypeOf(Curve) == TEXT("IFCPOLYLINE"))
				{
					const FValue C = File.Args(Curve);
					for (const FValue& R : At(C, 0).List)
					{
						if (R.IsRef()) { const FVector P = Point(R.Ref); Out.Add(FVector2D(P.X, P.Y)); }
					}
					if (Out.Num() > 1 && Out.Last().Equals(Out[0], 1.0e-9)) { Out.Pop(); }
				}
				Offset = FVector2D::ZeroVector; // arbitrary profiles have no Position
				Rot = 0.0;
			}
			if (Out.Num() < 3) { Out.Reset(); return false; }
			if (Rot != 0.0 || !Offset.IsZero())
			{
				const double C = FMath::Cos(Rot), S = FMath::Sin(Rot);
				for (FVector2D& P : Out) { P = FVector2D(P.X * C - P.Y * S, P.X * S + P.Y * C) + Offset; }
			}
			return true;
		}

		// ---- items ----
		void EmitTriangles(const TArray<FVector>& Pts, const TArray<int32>& Tris, const FMatrix& M, FTriBuffer& Out) const
		{
			const int32 Base = Out.V.Num();
			for (const FVector& P : Pts) { Out.V.Add(M.TransformPosition(P)); }
			for (int32 T : Tris) { Out.I.Add(Base + T); }
		}

		void EmitItem(int32 ItemId, const FMatrix& M, int32 Depth, FTriBuffer& Out) const
		{
			if (ItemId <= 0 || Depth > 4 || !File.Has(ItemId)) { return; }
			const FString& T = File.TypeOf(ItemId);
			const FValue A = File.Args(ItemId);
			if (T == TEXT("IFCTRIANGULATEDFACESET") || T == TEXT("IFCPOLYGONALFACESET"))
			{
				const int32 CoordId = At(A, 0).IsRef() ? At(A, 0).Ref : 0;
				if (CoordId <= 0) { return; }
				const FValue CL = File.Args(CoordId);
				TArray<FVector> Pts;
				for (const FValue& Row : At(CL, 0).List) { Pts.Add(FVector(At(Row, 0).AsDouble(), At(Row, 1).AsDouble(), At(Row, 2).AsDouble())); }
				TArray<int32> Tris;
				if (T == TEXT("IFCTRIANGULATEDFACESET"))
				{
					for (const FValue& Tri : At(A, 3).List)
					{
						const int32 I0 = static_cast<int32>(At(Tri, 0).Int) - 1, I1 = static_cast<int32>(At(Tri, 1).Int) - 1, I2 = static_cast<int32>(At(Tri, 2).Int) - 1;
						if (Pts.IsValidIndex(I0) && Pts.IsValidIndex(I1) && Pts.IsValidIndex(I2)) { Tris.Add(I0); Tris.Add(I1); Tris.Add(I2); }
					}
				}
				else
				{
					for (const FValue& FaceRef : At(A, 2).List)
					{
						if (!FaceRef.IsRef()) { continue; }
						const FValue Face = File.Args(FaceRef.Ref);
						TArray<int32> Ring;
						for (const FValue& Ix : At(Face, 0).List) { const int32 I = static_cast<int32>(Ix.Int) - 1; if (Pts.IsValidIndex(I)) { Ring.Add(I); } }
						AppendPolygon3D(Pts, Ring, Tris);
					}
				}
				EmitTriangles(Pts, Tris, M, Out);
			}
			else if (T == TEXT("IFCEXTRUDEDAREASOLID"))
			{
				TArray<FVector2D> Profile;
				if (!At(A, 0).IsRef() || !ProfilePolygon(At(A, 0).Ref, Profile)) { Out.bUnsupported = true; return; }
				const FMatrix Pos = At(A, 1).IsRef() ? Axis2Placement3D(At(A, 1).Ref) : FMatrix::Identity;
				const FVector Dir = Direction(At(A, 2).IsRef() ? At(A, 2).Ref : 0, FVector(0, 0, 1));
				const double Depth_ = At(A, 3).AsDouble();
				if (!(Depth_ > 0.0) || !FMath::IsFinite(Depth_)) { return; }
				const int32 N = Profile.Num();
				TArray<FVector> Pts;
				for (const FVector2D& P : Profile) { Pts.Add(FVector(P.X, P.Y, 0.0)); }
				for (const FVector2D& P : Profile) { Pts.Add(FVector(P.X, P.Y, 0.0) + Dir * Depth_); }
				TArray<int32> Tris;
				TArray<int32> Cap;
				FTAIfcParser::TriangulatePolygon(Profile, Cap);
				double Area = 0.0;
				for (int32 I = 0; I < N; ++I) { const FVector2D& P0 = Profile[I]; const FVector2D& P1 = Profile[(I + 1) % N]; Area += P0.X * P1.Y - P1.X * P0.Y; }
				const bool bCcw = Area >= 0.0;
				for (int32 I = 0; I + 2 < Cap.Num(); I += 3)
				{
					Tris.Add(Cap[I]); Tris.Add(Cap[I + 2]); Tris.Add(Cap[I + 1]);           // bottom (faces down)
					Tris.Add(N + Cap[I]); Tris.Add(N + Cap[I + 1]); Tris.Add(N + Cap[I + 2]); // top
				}
				for (int32 I = 0; I < N; ++I)
				{
					const int32 J = (I + 1) % N;
					if (bCcw) { Tris.Add(I); Tris.Add(J); Tris.Add(N + J); Tris.Add(I); Tris.Add(N + J); Tris.Add(N + I); }
					else { Tris.Add(I); Tris.Add(N + J); Tris.Add(J); Tris.Add(I); Tris.Add(N + I); Tris.Add(N + J); }
				}
				EmitTriangles(Pts, Tris, Pos * M, Out);
			}
			else if (T == TEXT("IFCFACETEDBREP"))
			{
				const int32 Shell = At(A, 0).IsRef() ? At(A, 0).Ref : 0;
				if (Shell <= 0) { return; }
				const FValue SA = File.Args(Shell);
				TArray<FVector> Pts;
				TArray<int32> Tris;
				TMap<int32, int32> PointIndex;
				for (const FValue& FaceRef : At(SA, 0).List)
				{
					if (!FaceRef.IsRef()) { continue; }
					const FValue Face = File.Args(FaceRef.Ref);
					for (const FValue& BoundRef : At(Face, 0).List)
					{
						if (!BoundRef.IsRef() || File.TypeOf(BoundRef.Ref) != TEXT("IFCFACEOUTERBOUND")) { continue; } // holes are not cut
						const FValue Bound = File.Args(BoundRef.Ref);
						if (!At(Bound, 0).IsRef()) { continue; }
						const FValue Loop = File.Args(At(Bound, 0).Ref);
						TArray<int32> Ring;
						for (const FValue& PR : At(Loop, 0).List)
						{
							if (!PR.IsRef()) { continue; }
							int32* Existing = PointIndex.Find(PR.Ref);
							if (!Existing) { Existing = &PointIndex.Add(PR.Ref, Pts.Add(Point(PR.Ref))); }
							Ring.Add(*Existing);
						}
						AppendPolygon3D(Pts, Ring, Tris);
					}
				}
				EmitTriangles(Pts, Tris, M, Out);
			}
			else if (T == TEXT("IFCMAPPEDITEM"))
			{
				const int32 Source = At(A, 0).IsRef() ? At(A, 0).Ref : 0;
				if (Source <= 0) { return; }
				const FValue Map = File.Args(Source);
				const int32 Rep = At(Map, 1).IsRef() ? At(Map, 1).Ref : 0;
				FMatrix Target = FMatrix::Identity;
				if (At(A, 1).IsRef() && File.Has(At(A, 1).Ref))
				{
					const FValue Op = File.Args(At(A, 1).Ref);
					const FVector Org = At(Op, 2).IsRef() ? Point(At(Op, 2).Ref) : FVector::ZeroVector;
					const double S = At(Op, 3).IsNull() ? 1.0 : FMath::Max(1.0e-6, At(Op, 3).AsDouble());
					const FVector X = Direction(At(Op, 0).IsRef() ? At(Op, 0).Ref : 0, FVector(1, 0, 0));
					const FVector Yd = Direction(At(Op, 1).IsRef() ? At(Op, 1).Ref : 0, FVector(0, 1, 0));
					const FVector Z = At(Op, 4).IsRef() ? Direction(At(Op, 4).Ref, FVector(0, 0, 1)) : FVector::CrossProduct(X, Yd).GetSafeNormal();
					Target = FMatrix(X * S, Yd * S, Z * S, Org);
				}
				if (Rep > 0 && File.Has(Rep))
				{
					const FValue RA = File.Args(Rep);
					for (const FValue& It : At(RA, 3).List) { if (It.IsRef()) { EmitItem(It.Ref, Target * M, Depth + 1, Out); } }
				}
			}
			else if (T == TEXT("IFCBOOLEANCLIPPINGRESULT") || T == TEXT("IFCBOOLEANRESULT"))
			{
				// Only the first operand is drawn: openings and clipping are NOT cut (see docs/IFC_STRATEGY.md).
				if (At(A, 1).IsRef()) { EmitItem(At(A, 1).Ref, M, Depth + 1, Out); }
			}
			else if (T != TEXT("IFCBOUNDINGBOX") && T != TEXT("IFCPOLYLINE") && T != TEXT("IFCINDEXEDPOLYCURVE") && T != TEXT("IFCTRIMMEDCURVE")
				&& T != TEXT("IFCCOMPOSITECURVE") && T != TEXT("IFCGEOMETRICCURVESET") && T != TEXT("IFCTEXTLITERALWITHEXTENT"))
			{
				Out.bUnsupported = true; // swept disks, CSG, advanced breps...: not drawn
			}
		}

		/** A 3D polygon (indices into Pts) is projected onto its dominant plane and ear-clipped. */
		void AppendPolygon3D(const TArray<FVector>& Pts, const TArray<int32>& Ring, TArray<int32>& OutTris) const
		{
			if (Ring.Num() < 3) { return; }
			if (Ring.Num() == 3) { OutTris.Add(Ring[0]); OutTris.Add(Ring[1]); OutTris.Add(Ring[2]); return; }
			FVector N = FVector::ZeroVector; // Newell
			for (int32 I = 0; I < Ring.Num(); ++I)
			{
				const FVector& A = Pts[Ring[I]];
				const FVector& B = Pts[Ring[(I + 1) % Ring.Num()]];
				N.X += (A.Y - B.Y) * (A.Z + B.Z);
				N.Y += (A.Z - B.Z) * (A.X + B.X);
				N.Z += (A.X - B.X) * (A.Y + B.Y);
			}
			const FVector AbsN = N.GetAbs();
			TArray<FVector2D> P2;
			for (int32 Ix : Ring)
			{
				const FVector& P = Pts[Ix];
				if (AbsN.Z >= AbsN.X && AbsN.Z >= AbsN.Y) { P2.Add(FVector2D(P.X, P.Y)); }
				else if (AbsN.X >= AbsN.Y) { P2.Add(FVector2D(P.Y, P.Z)); }
				else { P2.Add(FVector2D(P.X, P.Z)); }
			}
			TArray<int32> Local;
			FTAIfcParser::TriangulatePolygon(P2, Local);
			for (int32 L : Local) { OutTris.Add(Ring[L]); }
		}

		bool ElementGeometry(const FValue& ProductArgs, const FMatrix& World, FTriBuffer& Out) const
		{
			const FValue& RepRef = At(ProductArgs, 6);
			if (!RepRef.IsRef() || !File.Has(RepRef.Ref)) { return false; }
			const FValue PDS = File.Args(RepRef.Ref); // IfcProductDefinitionShape(Name, Description, Representations)
			TArray<int32> Reps;
			for (const FValue& R : At(PDS, 2).List) { if (R.IsRef()) { Reps.Add(R.Ref); } }
			bool bAny = false;
			for (const int32 R : Reps)
			{
				const FValue RA = File.Args(R); // IfcShapeRepresentation(Context, Identifier, Type, Items)
				const FString Ident = At(RA, 1).AsText();
				if (Ident == TEXT("Axis") || Ident == TEXT("Box") || Ident == TEXT("FootPrint") || Ident == TEXT("Annotation") || Ident == TEXT("Clearance")) { continue; }
				for (const FValue& It : At(RA, 3).List)
				{
					if (It.IsRef()) { EmitItem(It.Ref, World, 0, Out); bAny = true; }
				}
			}
			return bAny && Out.I.Num() >= 3;
		}

		FString ClassName(int32 Id) const { return File.TypeOf(Id); }
	};

	bool FBuilder::Run(double StartTime)
	{
		FString Why;
		// ---- bucket entities by type, ascending ids (deterministic) ----
		Report(0.30f, TEXT("Reading the model structure..."));
		TArray<int32> Ids;
		Ids.Reserve(File.Entities.Num());
		for (const TPair<int32, FEntityLoc>& P : File.Entities) { Ids.Add(P.Key); }
		Ids.Sort();
		Model.EntityCount = Ids.Num();
		TMap<FString, TArray<int32>> ByType;
		for (const int32 Id : Ids)
		{
			const FString& T = File.TypeOf(Id);
			if (T == TEXT("IFCPROJECT") || T == TEXT("IFCSITE") || T == TEXT("IFCBUILDING") || T == TEXT("IFCBUILDINGSTOREY") || T == TEXT("IFCMAPCONVERSION")
				|| T == TEXT("IFCRELCONTAINEDINSPATIALSTRUCTURE") || T == TEXT("IFCRELDEFINESBYPROPERTIES"))
			{
				ByType.FindOrAdd(T).Add(Id);
			}
		}
		if (Stop(StartTime, Why)) { Error = Why; return false; }

		// ---- units ----
		if (const TArray<int32>* Projects = ByType.Find(TEXT("IFCPROJECT")))
		{
			const FValue PA = File.Args((*Projects)[0]);
			Model.ProjectName = At(PA, 2).AsText();
			if (Model.ProjectName.IsEmpty()) { Model.ProjectName = At(PA, 5).AsText(); }
			const FValue& UnitsRef = At(PA, 8);
			if (UnitsRef.IsRef() && File.TypeOf(UnitsRef.Ref) == TEXT("IFCUNITASSIGNMENT"))
			{
				const FValue UA = File.Args(UnitsRef.Ref);
				for (const FValue& U : At(UA, 0).List)
				{
					if (!U.IsRef()) { continue; }
					const FString& UT = File.TypeOf(U.Ref);
					const FValue Un = File.Args(U.Ref);
					if (UT == TEXT("IFCSIUNIT") && At(Un, 1).AsText() == TEXT("LENGTHUNIT"))
					{
						const FString Prefix = At(Un, 2).AsText();
						Model.LengthUnitToMetres = Prefix == TEXT("MILLI") ? 0.001 : Prefix == TEXT("CENTI") ? 0.01 : Prefix == TEXT("DECI") ? 0.1 : Prefix == TEXT("KILO") ? 1000.0 : 1.0;
					}
					else if (UT == TEXT("IFCCONVERSIONBASEDUNIT") && At(Un, 1).AsText() == TEXT("LENGTHUNIT") && At(Un, 3).IsRef())
					{
						const FValue MW = File.Args(At(Un, 3).Ref); // IfcMeasureWithUnit(ValueComponent, UnitComponent)
						double Base = 1.0;
						if (At(MW, 1).IsRef() && File.TypeOf(At(MW, 1).Ref) == TEXT("IFCSIUNIT"))
						{
							const FString Prefix = At(File.Args(At(MW, 1).Ref), 2).AsText();
							Base = Prefix == TEXT("MILLI") ? 0.001 : Prefix == TEXT("CENTI") ? 0.01 : 1.0;
						}
						Model.LengthUnitToMetres = FMath::Max(1.0e-6, At(MW, 0).AsDouble()) * Base;
					}
				}
			}
		}
		const double Scale = Model.LengthUnitToMetres;

		// ---- site, building, storeys, map conversion ----
		if (const TArray<int32>* Sites = ByType.Find(TEXT("IFCSITE")))
		{
			const FValue SA = File.Args((*Sites)[0]);
			Model.SiteName = At(SA, 2).AsText();
			auto Parts = [](const FValue& V) { TArray<int32> P; for (const FValue& X : V.List) { P.Add(static_cast<int32>(X.Int)); } return P; };
			if (At(SA, 9).IsList() && At(SA, 10).IsList() && At(SA, 9).List.Num() >= 2 && At(SA, 10).List.Num() >= 2)
			{
				const double Lat = FTAIfcParser::CompoundAngleToDegrees(Parts(At(SA, 9)));
				const double Lon = FTAIfcParser::CompoundAngleToDegrees(Parts(At(SA, 10)));
				if (FMath::Abs(Lat) <= 90.0 && FMath::Abs(Lon) <= 180.0 && !(Lat == 0.0 && Lon == 0.0))
				{
					Model.bHasGeolocation = true;
					Model.Latitude = Lat;
					Model.Longitude = Lon;
					Model.Elevation = At(SA, 11).AsDouble() * Scale;
				}
			}
		}
		Model.bHasMapConversion = ByType.Contains(TEXT("IFCMAPCONVERSION"));
		if (const TArray<int32>* Buildings = ByType.Find(TEXT("IFCBUILDING")))
		{
			const FValue BA = File.Args((*Buildings)[0]);
			Model.BuildingGlobalId = At(BA, 0).AsText();
			Model.BuildingName = At(BA, 2).AsText();
			if (Model.BuildingName.IsEmpty()) { Model.BuildingName = At(BA, 7).AsText(); }
		}
		TMap<int32, FString> StoreyName;
		{
			TArray<TPair<double, FString>> Storeys;
			if (const TArray<int32>* Ss = ByType.Find(TEXT("IFCBUILDINGSTOREY")))
			{
				for (const int32 S : *Ss)
				{
					const FValue SA = File.Args(S);
					FString Name = At(SA, 2).AsText();
					if (Name.IsEmpty()) { Name = FString::Printf(TEXT("Storey %d"), Storeys.Num() + 1); }
					StoreyName.Add(S, Name);
					Storeys.Add(TPair<double, FString>(At(SA, 9).AsDouble(), Name));
				}
			}
			Storeys.Sort([](const TPair<double, FString>& A, const TPair<double, FString>& B) { return A.Key < B.Key; });
			for (const TPair<double, FString>& S : Storeys) { Model.Storeys.Add(S.Value); }
		}

		// ---- elements ----
		Report(0.40f, TEXT("Collecting elements..."));
		TMap<int32, int32> ElementOfId;
		for (const int32 Id : Ids)
		{
			const int32 Cat = FTAIfcCategories::Classify(File.TypeOf(Id));
			if (Cat == INDEX_NONE) { continue; }
			const FValue A = File.Args(Id);
			FTAIfcElement E;
			E.StepId = Id;
			E.GlobalId = At(A, 0).AsText();
			E.Name = At(A, 2).AsText();
			E.IfcClass = FTAIfcCategories::PrettyClass(File.TypeOf(Id));
			E.Category = Cat;
			ElementOfId.Add(Id, Model.Elements.Num());
			Model.Elements.Add(MoveTemp(E));
			Model.CountByClass.FindOrAdd(Model.Elements.Last().IfcClass) += 1;
			if ((Model.Elements.Num() & 0x1FFF) == 0 && Stop(StartTime, Why)) { Error = Why; return false; }
		}
		Model.Categories.SetNum(FTAIfcCategories::Count);
		for (const FTAIfcElement& E : Model.Elements)
		{
			FTAIfcCategorySummary& C = Model.Categories[E.Category];
			C.Elements += 1;
			C.Classes.FindOrAdd(E.IfcClass) += 1;
		}

		// ---- storeys of elements ----
		if (const TArray<int32>* Rels = ByType.Find(TEXT("IFCRELCONTAINEDINSPATIALSTRUCTURE")))
		{
			for (const int32 R : *Rels)
			{
				const FValue RA = File.Args(R);
				const FValue& Structure = At(RA, 5);
				const FString* Name = Structure.IsRef() ? StoreyName.Find(Structure.Ref) : nullptr;
				if (!Name) { continue; }
				for (const FValue& Ref : At(RA, 4).List)
				{
					if (const int32* Ix = Ref.IsRef() ? ElementOfId.Find(Ref.Ref) : nullptr) { Model.Elements[*Ix].Storey = *Name; }
				}
			}
		}

		// ---- property sets and quantities ----
		Report(0.50f, TEXT("Reading properties..."));
		if (const TArray<int32>* Rels = ByType.Find(TEXT("IFCRELDEFINESBYPROPERTIES")))
		{
			TMap<int32, TArray<TPair<FString, FString>>> PsetCache;
			for (const int32 R : *Rels)
			{
				const FValue RA = File.Args(R);
				const FValue& Def = At(RA, 5);
				if (!Def.IsRef()) { continue; }
				TArray<TPair<FString, FString>>* Props = PsetCache.Find(Def.Ref);
				if (!Props)
				{
					TArray<TPair<FString, FString>> Parsed;
					const FString& DT = File.TypeOf(Def.Ref);
					const FValue DA = File.Args(Def.Ref);
					const FString SetName = At(DA, 2).AsText();
					const FValue& List = DT == TEXT("IFCPROPERTYSET") ? At(DA, 4) : DT == TEXT("IFCELEMENTQUANTITY") ? At(DA, 5) : NullValue();
					for (const FValue& PRef : List.List)
					{
						if (!PRef.IsRef()) { continue; }
						const FString& PT = File.TypeOf(PRef.Ref);
						const FValue PA = File.Args(PRef.Ref);
						const FString Key = SetName + TEXT(".") + At(PA, 0).AsText();
						FString Val;
						if (PT == TEXT("IFCPROPERTYSINGLEVALUE"))
						{
							const FValue& V = At(PA, 2);
							Val = V.Type == FValue::EType::Typed && V.List.Num() > 0 && V.List[0].Type == FValue::EType::Enum
								? (V.List[0].Str == TEXT("T") ? TEXT("TRUE") : V.List[0].Str == TEXT("F") ? TEXT("FALSE") : V.List[0].Str) : V.AsText();
						}
						else if (PT.StartsWith(TEXT("IFCQUANTITY")))
						{
							Val = FString::Printf(TEXT("%.3f"), At(PA, 3).AsDouble());
						}
						else { continue; }
						if (!Val.IsEmpty()) { Parsed.Add(TPair<FString, FString>(Key, Val.Left(200))); }
					}
					Props = &PsetCache.Add(Def.Ref, MoveTemp(Parsed));
				}
				for (const FValue& Ref : At(RA, 4).List)
				{
					const int32* Ix = Ref.IsRef() ? ElementOfId.Find(Ref.Ref) : nullptr;
					if (!Ix) { continue; }
					TMap<FString, FString>& Dest = Model.Elements[*Ix].Properties;
					for (const TPair<FString, FString>& KV : *Props)
					{
						if (Dest.Num() >= 200) { break; }
						Dest.Add(KV.Key, KV.Value);
					}
				}
			}
		}

		// ---- geometry ----
		if (!Opt.bBuildGeometry) { return true; }
		Report(0.60f, TEXT("Building 3D geometry..."));
		const int32 N = Model.Elements.Num();
		for (int32 E = 0; E < N; ++E)
		{
			FTAIfcElement& El = Model.Elements[E];
			if ((E & 0xFF) == 0)
			{
				if (Stop(StartTime, Why)) { Error = Why; return false; }
				Report(0.60f + 0.35f * E / FMath::Max(1, N), TEXT("Building 3D geometry..."));
			}
			if (Model.TotalTriangles >= Opt.MaxTriangles) { Model.bTriangleCapReached = true; Model.ElementsWithoutGeometry += 1; continue; }
			const FValue A = File.Args(El.StepId);
			const FMatrix World = At(A, 5).IsRef() ? Placement(At(A, 5).Ref, 0) : FMatrix::Identity;
			FTriBuffer Buf;
			if (!ElementGeometry(A, World, Buf) || Buf.V.Num() == 0)
			{
				Model.ElementsWithoutGeometry += 1;
				continue;
			}
			El.FirstIndex = Model.Indices.Num();
			const uint32 Base = static_cast<uint32>(RawPositions.Num());
			FBox Box(ForceInit);
			for (const FVector& V : Buf.V)
			{
				const FVector P = V * Scale;
				RawPositions.Add(P);
				Box += P;
			}
			for (const int32 I : Buf.I) { Model.Indices.Add(Base + static_cast<uint32>(I)); }
			El.IndexCount = Buf.I.Num();
			El.Bounds = Box; // raw (un-centred) bounds; centred below
			Model.TotalTriangles += Buf.I.Num() / 3;
			Model.Categories[El.Category].Triangles += Buf.I.Num() / 3;
			Model.Bounds += Box;
		}

		// ---- centre on the bounds (x, y: centre; z: bottom): precision survives projected coordinates with 6-digit offsets ----
		if (Model.Bounds.IsValid)
		{
			const FVector C = Model.Bounds.GetCenter();
			Model.Origin = FVector(C.X, C.Y, Model.Bounds.Min.Z);
			Model.Positions.Reserve(RawPositions.Num());
			for (const FVector& P : RawPositions) { Model.Positions.Add(FVector3f(P - Model.Origin)); }
			for (FTAIfcElement& E : Model.Elements)
			{
				if (E.IndexCount > 0) { E.Bounds = FBox(E.Bounds.Min - Model.Origin, E.Bounds.Max - Model.Origin); }
			}
			Model.Bounds = FBox(Model.Bounds.Min - Model.Origin, Model.Bounds.Max - Model.Origin);
		}
		return true;
	}
}

// =====================================================================================================================
// Entry points
// =====================================================================================================================

FTAIfcResult FTAIfcParser::ParseBytes(const TArray<uint8>& Bytes, const FTAIfcParseOptions& Options)
{
	using namespace TAIfcPrivate;
	FTAIfcResult R;
	R.FileBytes = Bytes.Num();
	const double Start = FPlatformTime::Seconds();
	if (Bytes.Num() > Options.MaxBytes) { R.Error = FString::Printf(TEXT("The file is larger than %lld MB."), Options.MaxBytes / (1024 * 1024)); return R; }
	if (!LooksLikeIfc(Bytes)) { R.Error = TEXT("This does not look like an IFC file (it does not start with ISO-10303-21;)."); return R; }

	FStepFile File;
	File.Data = reinterpret_cast<const char*>(Bytes.GetData());
	File.Size = Bytes.Num();
	if (Options.Progress) { Options.Progress(0.02f, TEXT("Parsing the file...")); }
	const bool bFinished = File.Index([&](float F)
	{
		if (Options.Progress) { Options.Progress(0.02f + 0.25f * F, TEXT("Parsing the file...")); }
		if (Options.Cancel.IsValid() && static_cast<bool>(*Options.Cancel)) { return false; }
		return Options.TimeoutSeconds <= 0.0 || FPlatformTime::Seconds() - Start <= Options.TimeoutSeconds;
	});
	if (!bFinished)
	{
		R.Error = (Options.Cancel.IsValid() && static_cast<bool>(*Options.Cancel)) ? TEXT("The import was cancelled.")
			: FString::Printf(TEXT("The import took longer than %.0f s and was stopped."), Options.TimeoutSeconds);
		return R;
	}
	if (File.Entities.Num() == 0) { R.Error = TEXT("No IFC entities could be read from this file."); return R; }

	// Schema from the header: FILE_SCHEMA(('IFC4'));
	{
		const int32 At0 = File.HeaderText.Find(TEXT("FILE_SCHEMA"), ESearchCase::IgnoreCase);
		if (At0 != INDEX_NONE)
		{
			const int32 Q0 = File.HeaderText.Find(TEXT("'"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At0);
			const int32 Q1 = Q0 == INDEX_NONE ? INDEX_NONE : File.HeaderText.Find(TEXT("'"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Q0 + 1);
			if (Q0 != INDEX_NONE && Q1 != INDEX_NONE) { R.Model.Schema = File.HeaderText.Mid(Q0 + 1, Q1 - Q0 - 1).ToUpper(); }
		}
		const int32 N0 = File.HeaderText.Find(TEXT("FILE_NAME"), ESearchCase::IgnoreCase);
		if (N0 != INDEX_NONE)
		{
			const int32 P0 = File.HeaderText.Find(TEXT("("), ESearchCase::CaseSensitive, ESearchDir::FromStart, N0);
			const int32 P1 = File.HeaderText.Find(TEXT(");"), ESearchCase::CaseSensitive, ESearchDir::FromStart, N0);
			if (P0 != INDEX_NONE && P1 != INDEX_NONE && P1 > P0)
			{
				const FTCHARToUTF8 U(*File.HeaderText.Mid(P0 + 1, P1 - P0 - 1));
				FTokenizer T(U.Get(), U.Get() + U.Length());
				const FValue Args = T.ParseArgs();
				R.Model.Application = At(Args, 5).AsText();
			}
		}
	}
	if (R.Model.Schema.IsEmpty()) { R.Error = TEXT("The file has no FILE_SCHEMA in its header."); return R; }
	if (!(R.Model.Schema.StartsWith(TEXT("IFC2X3")) || R.Model.Schema.StartsWith(TEXT("IFC4"))))
	{
		R.Error = FString::Printf(TEXT("Unsupported schema %s (IFC2X3, IFC4 and IFC4X3 are supported)."), *R.Model.Schema);
		return R;
	}
	R.Model.SkippedStatements = File.Skipped;
	R.ParseSeconds = FPlatformTime::Seconds() - Start;

	const double MeshStart = FPlatformTime::Seconds();
	FBuilder Builder(File, Options, R.Model);
	if (!Builder.Run(Start))
	{
		R.Error = Builder.Error.IsEmpty() ? TEXT("The model could not be read.") : Builder.Error;
		return R;
	}
	R.MeshSeconds = FPlatformTime::Seconds() - MeshStart;
	if (Options.Progress) { Options.Progress(1.0f, TEXT("Done")); }
	R.bOk = true;
	return R;
}

FTAIfcResult FTAIfcParser::ParseFile(const FString& Path, const FTAIfcParseOptions& Options)
{
	FTAIfcResult R;
	if (Path.IsEmpty() || !FPaths::FileExists(Path)) { R.Error = TEXT("The file does not exist."); return R; }
	if (!FPaths::GetExtension(Path).Equals(TEXT("ifc"), ESearchCase::IgnoreCase))
	{
		R.Error = (FPaths::GetExtension(Path).Equals(TEXT("ifcxml"), ESearchCase::IgnoreCase) || FPaths::GetExtension(Path).Equals(TEXT("ifczip"), ESearchCase::IgnoreCase))
			? TEXT("IFC-XML and zipped IFC files are not supported yet: export a plain .ifc file.") : TEXT("Choose an IFC file (.ifc).");
		return R;
	}
	const int64 Size = IFileManager::Get().FileSize(*Path);
	if (Size < 0) { R.Error = TEXT("The file could not be read."); return R; }
	if (Size > Options.MaxBytes) { R.FileBytes = Size; R.Error = FString::Printf(TEXT("The file is larger than %lld MB."), Options.MaxBytes / (1024 * 1024)); return R; }
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path)) { R.Error = TEXT("The file could not be read."); return R; }
	return ParseBytes(Bytes, Options);
}
