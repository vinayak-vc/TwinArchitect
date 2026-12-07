#include "Models/TAGltfParser.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include <cmath>

namespace TAGltfPrivate
{
	constexpr uint32 GlbMagic = 0x46546C67u;   // "glTF"
	constexpr uint32 ChunkJson = 0x4E4F534Au;  // "JSON"
	constexpr uint32 ChunkBin = 0x004E4942u;   // "BIN\0"

	constexpr int32 CompByte = 5120;
	constexpr int32 CompUByte = 5121;
	constexpr int32 CompShort = 5122;
	constexpr int32 CompUShort = 5123;
	constexpr int32 CompUInt = 5125;
	constexpr int32 CompFloat = 5126;

	using FJsonObj = TSharedPtr<FJsonObject>;
	using FJsonArr = TArray<TSharedPtr<FJsonValue>>;

	/** Column-vector 4x4 (glTF convention): world = Parent * Local. */
	struct FMat4
	{
		double M[4][4];

		static FMat4 Identity()
		{
			FMat4 R;
			for (int32 r = 0; r < 4; ++r)
			{
				for (int32 c = 0; c < 4; ++c)
				{
					R.M[r][c] = (r == c) ? 1.0 : 0.0;
				}
			}
			return R;
		}

		static FMat4 Mul(const FMat4& A, const FMat4& B)
		{
			FMat4 R;
			for (int32 r = 0; r < 4; ++r)
			{
				for (int32 c = 0; c < 4; ++c)
				{
					double Sum = 0.0;
					for (int32 k = 0; k < 4; ++k)
					{
						Sum += A.M[r][k] * B.M[k][c];
					}
					R.M[r][c] = Sum;
				}
			}
			return R;
		}

		FVector3d Point(const FVector3d& P) const
		{
			return FVector3d(
				M[0][0] * P.X + M[0][1] * P.Y + M[0][2] * P.Z + M[0][3],
				M[1][0] * P.X + M[1][1] * P.Y + M[1][2] * P.Z + M[1][3],
				M[2][0] * P.X + M[2][1] * P.Y + M[2][2] * P.Z + M[2][3]);
		}

		double Det3() const
		{
			return M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1])
				- M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0])
				+ M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);
		}

		/** Cofactor matrix of the upper 3x3 (= det * inverse-transpose): the normal transform up to a scale. */
		void Cofactor3(double Out[3][3]) const
		{
			for (int32 i = 0; i < 3; ++i)
			{
				for (int32 j = 0; j < 3; ++j)
				{
					const int32 r0 = (i + 1) % 3;
					const int32 r1 = (i + 2) % 3;
					const int32 c0 = (j + 1) % 3;
					const int32 c1 = (j + 2) % 3;
					Out[i][j] = M[r0][c0] * M[r1][c1] - M[r0][c1] * M[r1][c0];
				}
			}
		}
	};

	struct FBuf
	{
		const uint8* Data = nullptr;
		int64 Len = 0;
	};

	struct FAccessorView
	{
		const uint8* Data = nullptr;
		int64 Count = 0;
		int64 Stride = 0;
		int32 ComponentType = 0;
		int32 NumComponents = 0;
		int32 ComponentSize = 0;
	};

	struct FCtx
	{
		FCtx(const FTAGltfLimits& InLimits, FTAGltfResult& InResult) : L(InLimits), R(InResult) {}

		const FTAGltfLimits& L;
		FTAGltfResult& R;
		FJsonObj Root;
		TArray<FBuf> Buffers;
		/** Owns decoded data: URI buffers. Reserved up front so pointers into it never move. */
		TArray<TArray<uint8>> Owned;
		const FJsonArr* Accessors = nullptr;
		const FJsonArr* BufferViews = nullptr;
		const FJsonArr* Meshes = nullptr;
		const FJsonArr* Nodes = nullptr;
		const FJsonArr* Images = nullptr;
		const FJsonArr* Textures = nullptr;
		const FJsonArr* Materials = nullptr;
		TMap<int32, FLinearColor> ImageAverage;

		int64 Triangles = 0;
		int64 Vertices = 0;
		int64 PrimitiveInstances = 0;
		int64 NodeVisits = 0;
		bool bWarnedSkin = false;
		bool bWarnedLines = false;

		bool Fail(const FString& Message)
		{
			if (R.Error.IsEmpty())
			{
				R.Error = Message;
			}
			return false;
		}
		void Warn(const FString& Message)
		{
			if (R.Warnings.Num() < 32)
			{
				R.Warnings.AddUnique(Message);
			}
		}
	};

	static uint32 ReadU32(const uint8* P)
	{
		return static_cast<uint32>(P[0]) | (static_cast<uint32>(P[1]) << 8) | (static_cast<uint32>(P[2]) << 16) | (static_cast<uint32>(P[3]) << 24);
	}

	static int32 ComponentSizeOf(int32 ComponentType)
	{
		switch (ComponentType)
		{
		case CompByte: case CompUByte: return 1;
		case CompShort: case CompUShort: return 2;
		case CompUInt: case CompFloat: return 4;
		default: return 0;
		}
	}

	static int32 ComponentCountOf(const FString& Type)
	{
		if (Type == TEXT("SCALAR")) { return 1; }
		if (Type == TEXT("VEC2")) { return 2; }
		if (Type == TEXT("VEC3")) { return 3; }
		if (Type == TEXT("VEC4")) { return 4; }
		return 0;
	}

	/** A JSON number that is a whole number in [0, Limit). */
	static bool ToIndex(const TSharedPtr<FJsonValue>& V, int64 Limit, int32& Out)
	{
		if (!V.IsValid() || V->Type != EJson::Number)
		{
			return false;
		}
		const double D = V->AsNumber();
		if (!std::isfinite(D) || D < 0.0 || D != std::floor(D) || D >= static_cast<double>(Limit) || D > static_cast<double>(INT32_MAX))
		{
			return false;
		}
		Out = static_cast<int32>(D);
		return true;
	}

	static bool GetIndexField(const FJsonObj& Obj, const TCHAR* Field, int64 Limit, int32& Out)
	{
		return Obj.IsValid() && Obj->HasField(Field) && ToIndex(Obj->TryGetField(Field), Limit, Out);
	}

	static FJsonObj ObjectAt(const FJsonArr* Arr, int32 Index)
	{
		if (!Arr || Index < 0 || Index >= Arr->Num())
		{
			return nullptr;
		}
		const TSharedPtr<FJsonValue>& V = (*Arr)[Index];
		return (V.IsValid() && V->Type == EJson::Object) ? V->AsObject() : nullptr;
	}

	static const FJsonArr* ArrayField(const FJsonObj& Obj, const TCHAR* Field)
	{
		const FJsonArr* Arr = nullptr;
		if (Obj.IsValid() && Obj->TryGetArrayField(Field, Arr))
		{
			return Arr;
		}
		return nullptr;
	}

	/** Reads N finite numbers from a JSON array field. False if missing or wrong size / not finite. */
	static bool ReadNumbers(const FJsonObj& Obj, const TCHAR* Field, int32 N, double* Out)
	{
		const FJsonArr* Arr = ArrayField(Obj, Field);
		if (!Arr || Arr->Num() != N)
		{
			return false;
		}
		for (int32 i = 0; i < N; ++i)
		{
			const TSharedPtr<FJsonValue>& V = (*Arr)[i];
			if (!V.IsValid() || V->Type != EJson::Number || !std::isfinite(V->AsNumber()))
			{
				return false;
			}
			Out[i] = V->AsNumber();
		}
		return true;
	}

	static FString ShortUri(const FString& Uri)
	{
		FString Out;
		for (int32 i = 0; i < Uri.Len() && i < 40; ++i)
		{
			const TCHAR C = Uri[i];
			Out.AppendChar((C >= 32 && C < 127) ? C : TEXT('?'));
		}
		return Uri.Len() > 40 ? Out + TEXT("...") : Out;
	}

	/** data:<mime>;base64,<payload> -> bytes. Anything else (a file name, http:, file:) is an external reference. */
	static bool DecodeDataUri(FCtx& C, const FString& Uri, int64 MaxBytes, TArray<uint8>& Out, FString& OutMime)
	{
		if (!Uri.StartsWith(TEXT("data:"), ESearchCase::IgnoreCase))
		{
			return C.Fail(FString::Printf(
				TEXT("The file references another file (\"%s\"). Only self-contained models are supported - export a single .glb."), *ShortUri(Uri)));
		}
		const int32 Comma = Uri.Find(TEXT(","));
		if (Comma == INDEX_NONE)
		{
			return C.Fail(TEXT("A data URI in the file is malformed."));
		}
		const FString Header = Uri.Mid(5, Comma - 5);
		if (!Header.EndsWith(TEXT(";base64"), ESearchCase::IgnoreCase))
		{
			return C.Fail(TEXT("A data URI in the file is not base64."));
		}
		OutMime = Header.LeftChop(7).ToLower();
		const FString Payload = Uri.Mid(Comma + 1);
		const uint32 Decoded = FBase64::GetDecodedDataSize(Payload);
		if (static_cast<int64>(Decoded) > MaxBytes)
		{
			return C.Fail(TEXT("An embedded buffer in the file is too large."));
		}
		if (!FBase64::Decode(Payload, Out))
		{
			return C.Fail(TEXT("An embedded buffer in the file is not valid base64."));
		}
		return true;
	}

	static bool LoadBuffers(FCtx& C, const FBuf& GlbBin)
	{
		const FJsonArr* Arr = ArrayField(C.Root, TEXT("buffers"));
		if (!Arr)
		{
			return true; // a model without buffers has no geometry; reported later
		}
		C.Owned.Reserve(Arr->Num());
		C.Buffers.Reserve(Arr->Num());
		bool bBinUsed = false;
		for (int32 i = 0; i < Arr->Num(); ++i)
		{
			const FJsonObj Obj = ObjectAt(Arr, i);
			if (!Obj.IsValid())
			{
				return C.Fail(FString::Printf(TEXT("Buffer %d is malformed."), i));
			}
			double Declared = 0.0;
			if (!Obj->TryGetNumberField(TEXT("byteLength"), Declared) || !std::isfinite(Declared) || Declared < 0.0
				|| Declared != std::floor(Declared) || Declared > static_cast<double>(C.L.MaxFileBytes))
			{
				return C.Fail(FString::Printf(TEXT("Buffer %d has a bad byteLength."), i));
			}
			const int64 DeclaredLen = static_cast<int64>(Declared);
			FBuf Buf;
			FString Uri;
			if (Obj->TryGetStringField(TEXT("uri"), Uri))
			{
				TArray<uint8>& Data = C.Owned.AddDefaulted_GetRef();
				FString Mime;
				if (!DecodeDataUri(C, Uri, C.L.MaxFileBytes, Data, Mime))
				{
					return false;
				}
				Buf.Data = Data.GetData();
				Buf.Len = Data.Num();
			}
			else
			{
				if (i != 0 || bBinUsed || !GlbBin.Data)
				{
					return C.Fail(FString::Printf(TEXT("Buffer %d has no data."), i));
				}
				bBinUsed = true;
				Buf = GlbBin;
			}
			if (DeclaredLen > Buf.Len)
			{
				return C.Fail(FString::Printf(TEXT("Buffer %d is shorter than it says (the file is truncated)."), i));
			}
			Buf.Len = DeclaredLen;
			C.Buffers.Add(Buf);
		}
		return true;
	}

	/** Slice of a bufferView, bounds-checked against its buffer. */
	static bool GetViewSlice(FCtx& C, int32 ViewIndex, const uint8*& OutData, int64& OutLen, int64* OutStride = nullptr)
	{
		const FJsonObj View = ObjectAt(C.BufferViews, ViewIndex);
		if (!View.IsValid())
		{
			return C.Fail(FString::Printf(TEXT("bufferView %d is missing."), ViewIndex));
		}
		int32 BufIdx = 0;
		if (!GetIndexField(View, TEXT("buffer"), C.Buffers.Num(), BufIdx))
		{
			return C.Fail(FString::Printf(TEXT("bufferView %d points at a missing buffer."), ViewIndex));
		}
		double Off = 0.0;
		double Len = 0.0;
		View->TryGetNumberField(TEXT("byteOffset"), Off);
		if (!View->TryGetNumberField(TEXT("byteLength"), Len) || !std::isfinite(Off) || !std::isfinite(Len)
			|| Off < 0.0 || Len < 0.0 || Off != std::floor(Off) || Len != std::floor(Len)
			|| Off > 4.0e9 || Len > 4.0e9)
		{
			return C.Fail(FString::Printf(TEXT("bufferView %d has a bad offset or length."), ViewIndex));
		}
		const int64 Start = static_cast<int64>(Off);
		const int64 Size = static_cast<int64>(Len);
		if (Start + Size > C.Buffers[BufIdx].Len)
		{
			return C.Fail(FString::Printf(TEXT("bufferView %d reaches past the end of its buffer."), ViewIndex));
		}
		OutData = C.Buffers[BufIdx].Data + Start;
		OutLen = Size;
		if (OutStride)
		{
			double Stride = 0.0;
			*OutStride = 0;
			if (View->TryGetNumberField(TEXT("byteStride"), Stride))
			{
				if (!std::isfinite(Stride) || Stride < 4.0 || Stride > 252.0 || Stride != std::floor(Stride))
				{
					return C.Fail(FString::Printf(TEXT("bufferView %d has a bad byteStride."), ViewIndex));
				}
				*OutStride = static_cast<int64>(Stride);
			}
		}
		return true;
	}

	static bool GetAccessor(FCtx& C, int32 Index, const TCHAR* ExpectType, std::initializer_list<int32> AllowedComps, FAccessorView& Out)
	{
		const FJsonObj Acc = ObjectAt(C.Accessors, Index);
		if (!Acc.IsValid())
		{
			return C.Fail(FString::Printf(TEXT("Accessor %d is missing."), Index));
		}
		if (Acc->HasField(TEXT("sparse")))
		{
			return C.Fail(TEXT("Sparse accessors are not supported."));
		}
		FString Type;
		Acc->TryGetStringField(TEXT("type"), Type);
		if (Type != ExpectType)
		{
			return C.Fail(FString::Printf(TEXT("Accessor %d has the wrong type (expected %s)."), Index, ExpectType));
		}
		double CompD = 0.0;
		Acc->TryGetNumberField(TEXT("componentType"), CompD);
		const int32 Comp = static_cast<int32>(CompD);
		bool bAllowed = false;
		for (int32 A : AllowedComps)
		{
			bAllowed |= (A == Comp);
		}
		if (!bAllowed || ComponentSizeOf(Comp) == 0)
		{
			return C.Fail(FString::Printf(TEXT("Accessor %d uses a component type this importer does not support (compressed or quantised data?)."), Index));
		}
		double CountD = 0.0;
		if (!Acc->TryGetNumberField(TEXT("count"), CountD) || !std::isfinite(CountD) || CountD < 0.0 || CountD != std::floor(CountD) || CountD > 2.0e9)
		{
			return C.Fail(FString::Printf(TEXT("Accessor %d has a bad count."), Index));
		}
		int32 ViewIdx = 0;
		if (!GetIndexField(Acc, TEXT("bufferView"), C.BufferViews ? C.BufferViews->Num() : 0, ViewIdx))
		{
			return C.Fail(FString::Printf(TEXT("Accessor %d has no data (compressed geometry is not supported)."), Index));
		}
		const uint8* ViewData = nullptr;
		int64 ViewLen = 0;
		int64 ViewStride = 0;
		if (!GetViewSlice(C, ViewIdx, ViewData, ViewLen, &ViewStride))
		{
			return false;
		}
		double AccOff = 0.0;
		Acc->TryGetNumberField(TEXT("byteOffset"), AccOff);
		if (!std::isfinite(AccOff) || AccOff < 0.0 || AccOff != std::floor(AccOff) || AccOff > 4.0e9)
		{
			return C.Fail(FString::Printf(TEXT("Accessor %d has a bad byteOffset."), Index));
		}
		const int32 NumComps = ComponentCountOf(Type);
		const int32 CompSize = ComponentSizeOf(Comp);
		const int64 ElemSize = static_cast<int64>(NumComps) * CompSize;
		const int64 Stride = ViewStride > 0 ? ViewStride : ElemSize;
		if (Stride < ElemSize)
		{
			return C.Fail(FString::Printf(TEXT("Accessor %d: byteStride is smaller than one element."), Index));
		}
		const int64 Count = static_cast<int64>(CountD);
		const int64 Offset = static_cast<int64>(AccOff);
		if (Count > 0)
		{
			const int64 LastEnd = Offset + (Count - 1) * Stride + ElemSize; // Count < 2^31, Stride <= 252: no overflow
			if (LastEnd > ViewLen)
			{
				return C.Fail(FString::Printf(TEXT("Accessor %d reads past the end of its bufferView."), Index));
			}
		}
		Out.Data = ViewData + Offset;
		Out.Count = Count;
		Out.Stride = Stride;
		Out.ComponentType = Comp;
		Out.NumComponents = NumComps;
		Out.ComponentSize = CompSize;
		return true;
	}

	static float ReadFloat(const FAccessorView& V, int64 Index, int32 Comp)
	{
		float F;
		FMemory::Memcpy(&F, V.Data + Index * V.Stride + static_cast<int64>(Comp) * sizeof(float), sizeof(float));
		return F;
	}

	static uint32 ReadIndexValue(const FAccessorView& V, int64 Index)
	{
		const uint8* P = V.Data + Index * V.Stride;
		switch (V.ComponentType)
		{
		case CompUByte: return *P;
		case CompUShort: { uint16 S; FMemory::Memcpy(&S, P, 2); return S; }
		default: { uint32 U; FMemory::Memcpy(&U, P, 4); return U; }
		}
	}

	// ---- Materials ------------------------------------------------------------------------------------------

	static bool AverageImageColour(FCtx& C, int32 ImageIndex, FLinearColor& Out)
	{
		if (const FLinearColor* Cached = C.ImageAverage.Find(ImageIndex))
		{
			Out = *Cached;
			return true;
		}
		const FJsonObj Img = ObjectAt(C.Images, ImageIndex);
		if (!Img.IsValid())
		{
			return false;
		}
		TArray<uint8> OwnedBytes;
		const uint8* Data = nullptr;
		int64 Len = 0;
		FString Uri;
		int32 ViewIdx = 0;
		if (Img->TryGetStringField(TEXT("uri"), Uri))
		{
			FString Mime;
			if (!DecodeDataUri(C, Uri, C.L.MaxTextureBytes, OwnedBytes, Mime)) // external image file -> the whole import is refused
			{
				return false;
			}
			Data = OwnedBytes.GetData();
			Len = OwnedBytes.Num();
		}
		else if (GetIndexField(Img, TEXT("bufferView"), C.BufferViews ? C.BufferViews->Num() : 0, ViewIdx))
		{
			if (!GetViewSlice(C, ViewIdx, Data, Len))
			{
				return false;
			}
		}
		else
		{
			return false;
		}
		if (Len <= 0 || Len > C.L.MaxTextureBytes)
		{
			C.Warn(TEXT("A texture was ignored (empty or too large)."));
			return false;
		}
		IImageWrapperModule& ImgMod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		const EImageFormat Format = ImgMod.DetectImageFormat(Data, Len);
		if (Format != EImageFormat::PNG && Format != EImageFormat::JPEG)
		{
			C.Warn(TEXT("A texture was ignored (only PNG and JPEG are read)."));
			return false;
		}
		const TSharedPtr<IImageWrapper> Wrapper = ImgMod.CreateImageWrapper(Format);
		if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Data, Len))
		{
			C.Warn(TEXT("A texture was ignored (it could not be decoded)."));
			return false;
		}
		const int64 W = Wrapper->GetWidth();
		const int64 H = Wrapper->GetHeight();
		if (W <= 0 || H <= 0 || W * H > C.L.MaxTexturePixels)
		{
			C.Warn(TEXT("A texture was ignored (too many pixels)."));
			return false;
		}
		TArray64<uint8> Raw;
		if (!Wrapper->GetRaw(ERGBFormat::BGRA, 8, Raw) || Raw.Num() < W * H * 4)
		{
			C.Warn(TEXT("A texture was ignored (it could not be decoded)."));
			return false;
		}
		// Average of up to ~16k evenly spread pixels, in linear space.
		const int64 Pixels = W * H;
		const int64 Step = FMath::Max<int64>(1, Pixels / 16384);
		double R = 0, G = 0, B = 0;
		int64 N = 0;
		for (int64 p = 0; p < Pixels; p += Step)
		{
			const uint8* Px = Raw.GetData() + p * 4;
			const FLinearColor Lin = FLinearColor::FromSRGBColor(FColor(Px[2], Px[1], Px[0], 255));
			R += Lin.R;
			G += Lin.G;
			B += Lin.B;
			++N;
		}
		if (N == 0)
		{
			return false;
		}
		Out = FLinearColor(static_cast<float>(R / N), static_cast<float>(G / N), static_cast<float>(B / N), 1.f);
		C.ImageAverage.Add(ImageIndex, Out);
		return true;
	}

	static bool ParseMaterials(FCtx& C)
	{
		FTAGltfMaterial Default;
		Default.Name = TEXT("Default");
		Default.BaseColour = FLinearColor(0.72f, 0.72f, 0.72f, 1.f);
		C.R.Model.Materials.Add(Default); // index 0 = default; file material i -> i + 1
		if (!C.Materials)
		{
			return true;
		}
		if (C.Materials->Num() > C.L.MaxMaterials)
		{
			return C.Fail(FString::Printf(TEXT("The model has too many materials (%d, limit %d)."), C.Materials->Num(), C.L.MaxMaterials));
		}
		for (int32 i = 0; i < C.Materials->Num(); ++i)
		{
			FTAGltfMaterial M = Default;
			M.Name = FString::Printf(TEXT("Material %d"), i + 1);
			const FJsonObj Obj = ObjectAt(C.Materials, i);
			if (Obj.IsValid())
			{
				FString Name;
				if (Obj->TryGetStringField(TEXT("name"), Name) && !Name.IsEmpty())
				{
					M.Name = Name.Left(48);
				}
				FString Mode;
				M.bBlend = Obj->TryGetStringField(TEXT("alphaMode"), Mode) && Mode == TEXT("BLEND");
				const TSharedPtr<FJsonObject>* Pbr = nullptr;
				FLinearColor Colour = FLinearColor::White;
				if (Obj->TryGetObjectField(TEXT("pbrMetallicRoughness"), Pbr) && Pbr)
				{
					double F[4];
					if (ReadNumbers(*Pbr, TEXT("baseColorFactor"), 4, F))
					{
						Colour = FLinearColor(
							static_cast<float>(FMath::Clamp(F[0], 0.0, 1.0)), static_cast<float>(FMath::Clamp(F[1], 0.0, 1.0)),
							static_cast<float>(FMath::Clamp(F[2], 0.0, 1.0)), static_cast<float>(FMath::Clamp(F[3], 0.0, 1.0)));
					}
					const TSharedPtr<FJsonObject>* TexInfo = nullptr;
					int32 TexIdx = 0;
					int32 SrcIdx = 0;
					if ((*Pbr)->TryGetObjectField(TEXT("baseColorTexture"), TexInfo) && TexInfo
						&& GetIndexField(*TexInfo, TEXT("index"), C.Textures ? C.Textures->Num() : 0, TexIdx)
						&& GetIndexField(ObjectAt(C.Textures, TexIdx), TEXT("source"), C.Images ? C.Images->Num() : 0, SrcIdx))
					{
						M.bHadTexture = true;
						FLinearColor Avg;
						if (AverageImageColour(C, SrcIdx, Avg))
						{
							Colour.R *= Avg.R;
							Colour.G *= Avg.G;
							Colour.B *= Avg.B;
						}
						else if (!C.R.Error.IsEmpty())
						{
							return false;
						}
					}
				}
				M.BaseColour = Colour;
				if (!M.bBlend)
				{
					M.BaseColour.A = 1.f;
				}
			}
			C.R.Model.Materials.Add(M);
		}
		return true;
	}

	// ---- Geometry -------------------------------------------------------------------------------------------

	struct FNodeXf
	{
		FMat4 World;
		double Cof[3][3];
		bool bNegative = false; // mirrored: determinant < 0
	};

	static FNodeXf MakeXf(const FMat4& World)
	{
		FNodeXf X;
		X.World = World;
		World.Cofactor3(X.Cof);
		X.bNegative = World.Det3() < 0.0;
		return X;
	}

	static bool EmitPrimitive(FCtx& C, const FJsonObj& Prim, const FNodeXf& X)
	{
		double ModeD = 4.0;
		Prim->TryGetNumberField(TEXT("mode"), ModeD);
		const int32 Mode = static_cast<int32>(ModeD);
		if (Mode < 0 || Mode > 6)
		{
			return C.Fail(TEXT("A mesh uses an unknown primitive mode."));
		}
		if (Mode < 4)
		{
			if (!C.bWarnedLines)
			{
				C.bWarnedLines = true;
				C.Warn(TEXT("Points and lines in the model were ignored."));
			}
			return true;
		}
		const TSharedPtr<FJsonObject>* Ext = nullptr;
		if (Prim->TryGetObjectField(TEXT("extensions"), Ext) && Ext && (*Ext)->HasField(TEXT("KHR_draco_mesh_compression")))
		{
			return C.Fail(TEXT("Draco-compressed geometry is not supported."));
		}
		const TSharedPtr<FJsonObject>* Attrs = nullptr;
		if (!Prim->TryGetObjectField(TEXT("attributes"), Attrs) || !Attrs)
		{
			C.Warn(TEXT("A mesh primitive without attributes was skipped."));
			return true;
		}
		int32 PosIdx = 0;
		if (!GetIndexField(*Attrs, TEXT("POSITION"), C.Accessors ? C.Accessors->Num() : 0, PosIdx))
		{
			C.Warn(TEXT("A mesh primitive without positions was skipped."));
			return true;
		}
		FAccessorView Pos;
		if (!GetAccessor(C, PosIdx, TEXT("VEC3"), { CompFloat }, Pos))
		{
			return false;
		}

		FAccessorView Idx;
		bool bIndexed = false;
		int32 IdxAcc = 0;
		if (Prim->HasField(TEXT("indices")))
		{
			if (!GetIndexField(Prim, TEXT("indices"), C.Accessors ? C.Accessors->Num() : 0, IdxAcc)
				|| !GetAccessor(C, IdxAcc, TEXT("SCALAR"), { CompUByte, CompUShort, CompUInt }, Idx))
			{
				return C.R.Error.IsEmpty() ? C.Fail(TEXT("A mesh has a bad index accessor.")) : false;
			}
			bIndexed = true;
		}
		const int64 IndexCount = bIndexed ? Idx.Count : Pos.Count;
		const int64 TriCount = (Mode == 4) ? IndexCount / 3 : FMath::Max<int64>(0, IndexCount - 2);

		// Budgets are checked before a single byte is allocated for this primitive.
		if (C.PrimitiveInstances + 1 > C.L.MaxPrimitiveInstances)
		{
			return C.Fail(TEXT("The model has too many mesh instances."));
		}
		if (C.Triangles + TriCount > C.L.MaxTriangles)
		{
			return C.Fail(FString::Printf(TEXT("The model is too detailed (over %d triangles)."), C.L.MaxTriangles));
		}
		if (C.Vertices + Pos.Count > C.L.MaxVertices)
		{
			return C.Fail(FString::Printf(TEXT("The model is too detailed (over %d vertices)."), C.L.MaxVertices));
		}

		FTAGltfPrimitive Out;
		int32 MatIdx = 0;
		if (GetIndexField(Prim, TEXT("material"), C.Materials ? C.Materials->Num() : 0, MatIdx))
		{
			Out.MaterialIndex = MatIdx + 1;
		}

		// Positions -> world -> Unreal centimetres.
		const int32 VertexCount = static_cast<int32>(Pos.Count);
		Out.Positions.SetNumUninitialized(VertexCount);
		for (int32 i = 0; i < VertexCount; ++i)
		{
			const FVector3d P(ReadFloat(Pos, i, 0), ReadFloat(Pos, i, 1), ReadFloat(Pos, i, 2));
			if (!FMath::IsFinite(P.X) || !FMath::IsFinite(P.Y) || !FMath::IsFinite(P.Z))
			{
				return C.Fail(TEXT("The model contains an invalid (non-finite) position."));
			}
			const FVector3d U = FTAGltf::GltfToUe(X.World.Point(P)) * 100.0;
			if (!FMath::IsFinite(U.X) || !FMath::IsFinite(U.Y) || !FMath::IsFinite(U.Z)
				|| FMath::Abs(U.X) > C.L.MaxCoordinateCm || FMath::Abs(U.Y) > C.L.MaxCoordinateCm || FMath::Abs(U.Z) > C.L.MaxCoordinateCm)
			{
				return C.Fail(TEXT("The model is far too large (coordinates out of range)."));
			}
			Out.Positions[i] = FVector3f(U);
		}

		// Triangles. The winding is flipped once for the handed-ness change and once more for a mirrored node.
		auto IndexAt = [&](int64 i) -> uint32 { return bIndexed ? ReadIndexValue(Idx, i) : static_cast<uint32>(i); };
		const bool bSwap = !X.bNegative;
		Out.Indices.Reserve(static_cast<int32>(TriCount) * 3);
		bool bBadIndex = false;
		auto AddTri = [&](uint32 A, uint32 B, uint32 Cc)
		{
			if (A >= static_cast<uint32>(VertexCount) || B >= static_cast<uint32>(VertexCount) || Cc >= static_cast<uint32>(VertexCount))
			{
				bBadIndex = true;
				return;
			}
			if (A == B || B == Cc || A == Cc)
			{
				return; // degenerate
			}
			Out.Indices.Add(A);
			Out.Indices.Add(bSwap ? Cc : B);
			Out.Indices.Add(bSwap ? B : Cc);
		};
		for (int64 t = 0; t < TriCount && !bBadIndex; ++t)
		{
			if (Mode == 4)
			{
				AddTri(IndexAt(t * 3), IndexAt(t * 3 + 1), IndexAt(t * 3 + 2));
			}
			else if (Mode == 5) // strip: alternate the winding
			{
				if ((t & 1) == 0) { AddTri(IndexAt(t), IndexAt(t + 1), IndexAt(t + 2)); }
				else { AddTri(IndexAt(t + 1), IndexAt(t), IndexAt(t + 2)); }
			}
			else // fan
			{
				AddTri(IndexAt(0), IndexAt(t + 1), IndexAt(t + 2));
			}
		}
		if (bBadIndex)
		{
			return C.Fail(TEXT("The model has an index that points outside its vertex list."));
		}
		if (Out.Indices.Num() == 0)
		{
			return true; // only degenerate triangles
		}

		// Normals: smooth, area weighted, from the final geometry. The file's own normals replace them where they are sane.
		Out.Normals.SetNumZeroed(VertexCount);
		for (int32 t = 0; t + 2 < Out.Indices.Num(); t += 3)
		{
			const FVector3f& A = Out.Positions[Out.Indices[t]];
			const FVector3f& B = Out.Positions[Out.Indices[t + 1]];
			const FVector3f& Cc = Out.Positions[Out.Indices[t + 2]];
			const FVector3f N = FVector3f::CrossProduct(B - A, Cc - A); // length = 2 * area
			Out.Normals[Out.Indices[t]] += N;
			Out.Normals[Out.Indices[t + 1]] += N;
			Out.Normals[Out.Indices[t + 2]] += N;
		}
		FAccessorView NormAcc;
		bool bFileNormals = false;
		int32 NormIdx = 0;
		if (GetIndexField(*Attrs, TEXT("NORMAL"), C.Accessors ? C.Accessors->Num() : 0, NormIdx))
		{
			const FString SavedError = C.R.Error;
			if (GetAccessor(C, NormIdx, TEXT("VEC3"), { CompFloat }, NormAcc) && NormAcc.Count == Pos.Count)
			{
				bFileNormals = true;
			}
			else
			{
				C.R.Error = SavedError; // bad normals are not fatal: they are computed instead
				C.Warn(TEXT("A mesh had unusable normals; they were recomputed."));
			}
		}
		for (int32 i = 0; i < VertexCount; ++i)
		{
			FVector3f N = Out.Normals[i];
			if (bFileNormals)
			{
				const FVector3d Fn(ReadFloat(NormAcc, i, 0), ReadFloat(NormAcc, i, 1), ReadFloat(NormAcc, i, 2));
				if (FMath::IsFinite(Fn.X) && FMath::IsFinite(Fn.Y) && FMath::IsFinite(Fn.Z) && Fn.SizeSquared() > 1.0e-12)
				{
					// (M^-1)^T n = cofactor * n / det: keep the sign of det so a mirrored node keeps outward normals.
					FVector3d T(
						X.Cof[0][0] * Fn.X + X.Cof[0][1] * Fn.Y + X.Cof[0][2] * Fn.Z,
						X.Cof[1][0] * Fn.X + X.Cof[1][1] * Fn.Y + X.Cof[1][2] * Fn.Z,
						X.Cof[2][0] * Fn.X + X.Cof[2][1] * Fn.Y + X.Cof[2][2] * Fn.Z);
					if (X.bNegative)
					{
						T = -T;
					}
					const FVector3d U = FTAGltf::GltfToUe(T);
					if (FMath::IsFinite(U.X) && FMath::IsFinite(U.Y) && FMath::IsFinite(U.Z) && U.SizeSquared() > 1.0e-18)
					{
						N = FVector3f(U);
					}
				}
			}
			Out.Normals[i] = N.GetSafeNormal(1.0e-12f, FVector3f(0.f, 0.f, 1.f));
		}

		C.Triangles += Out.Indices.Num() / 3;
		C.Vertices += VertexCount;
		C.PrimitiveInstances += 1;
		C.R.Model.Primitives.Add(MoveTemp(Out));
		return true;
	}

	static bool BuildLocal(FCtx& C, const FJsonObj& Node, FMat4& Out)
	{
		Out = FMat4::Identity();
		double M[16];
		if (Node->HasField(TEXT("matrix")))
		{
			if (!ReadNumbers(Node, TEXT("matrix"), 16, M))
			{
				return C.Fail(TEXT("A node has an invalid matrix."));
			}
			for (int32 r = 0; r < 3; ++r)
			{
				for (int32 c = 0; c < 4; ++c)
				{
					Out.M[r][c] = M[c * 4 + r]; // column-major
				}
			}
			return true;
		}
		double T[3] = { 0, 0, 0 };
		double S[3] = { 1, 1, 1 };
		double Q[4] = { 0, 0, 0, 1 };
		if ((Node->HasField(TEXT("translation")) && !ReadNumbers(Node, TEXT("translation"), 3, T))
			|| (Node->HasField(TEXT("scale")) && !ReadNumbers(Node, TEXT("scale"), 3, S))
			|| (Node->HasField(TEXT("rotation")) && !ReadNumbers(Node, TEXT("rotation"), 4, Q)))
		{
			return C.Fail(TEXT("A node has an invalid translation, rotation or scale."));
		}
		const double Len = std::sqrt(Q[0] * Q[0] + Q[1] * Q[1] + Q[2] * Q[2] + Q[3] * Q[3]);
		double x = 0, y = 0, z = 0, w = 1;
		if (Len > 1.0e-12)
		{
			x = Q[0] / Len; y = Q[1] / Len; z = Q[2] / Len; w = Q[3] / Len;
		}
		const double R[3][3] = {
			{ 1 - 2 * (y * y + z * z), 2 * (x * y - z * w),     2 * (x * z + y * w) },
			{ 2 * (x * y + z * w),     1 - 2 * (x * x + z * z), 2 * (y * z - x * w) },
			{ 2 * (x * z - y * w),     2 * (y * z + x * w),     1 - 2 * (x * x + y * y) } };
		for (int32 r = 0; r < 3; ++r)
		{
			for (int32 c = 0; c < 3; ++c)
			{
				Out.M[r][c] = R[r][c] * S[c];
			}
			Out.M[r][3] = T[r];
		}
		return true;
	}

	static bool WalkNode(FCtx& C, int32 NodeIndex, const FMat4& Parent, int32 Depth, TBitArray<>& OnStack)
	{
		if (Depth > C.L.MaxNodeDepth)
		{
			return C.Fail(TEXT("The model's node hierarchy is nested too deeply."));
		}
		if (++C.NodeVisits > C.L.MaxNodeVisits)
		{
			return C.Fail(TEXT("The model has too many nodes."));
		}
		if (OnStack[NodeIndex])
		{
			return C.Fail(TEXT("The model's node hierarchy contains a loop."));
		}
		const FJsonObj Node = ObjectAt(C.Nodes, NodeIndex);
		if (!Node.IsValid())
		{
			return C.Fail(FString::Printf(TEXT("Node %d is malformed."), NodeIndex));
		}
		FMat4 Local;
		if (!BuildLocal(C, Node, Local))
		{
			return false;
		}
		const FMat4 World = FMat4::Mul(Parent, Local);
		OnStack[NodeIndex] = true;

		if (Node->HasField(TEXT("skin")) && !C.bWarnedSkin)
		{
			C.bWarnedSkin = true;
			C.Warn(TEXT("Skinning is ignored (the model is shown in its rest pose)."));
		}
		int32 MeshIdx = 0;
		if (Node->HasField(TEXT("mesh")))
		{
			if (!GetIndexField(Node, TEXT("mesh"), C.Meshes ? C.Meshes->Num() : 0, MeshIdx))
			{
				return C.Fail(FString::Printf(TEXT("Node %d points at a missing mesh."), NodeIndex));
			}
			const FJsonObj Mesh = ObjectAt(C.Meshes, MeshIdx);
			const FJsonArr* Prims = ArrayField(Mesh, TEXT("primitives"));
			const FNodeXf X = MakeXf(World);
			if (Prims && FMath::Abs(World.Det3()) > 1.0e-18)
			{
				for (int32 p = 0; p < Prims->Num(); ++p)
				{
					const FJsonObj Prim = ObjectAt(Prims, p);
					if (Prim.IsValid() && !EmitPrimitive(C, Prim, X))
					{
						return false;
					}
				}
			}
			else if (Prims)
			{
				C.Warn(TEXT("A node with a flattened (zero) scale was skipped."));
			}
		}
		if (const FJsonArr* Children = ArrayField(Node, TEXT("children")))
		{
			for (const TSharedPtr<FJsonValue>& Child : *Children)
			{
				int32 ChildIdx = 0;
				if (!ToIndex(Child, C.Nodes->Num(), ChildIdx))
				{
					return C.Fail(FString::Printf(TEXT("Node %d has a bad child reference."), NodeIndex));
				}
				if (!WalkNode(C, ChildIdx, World, Depth + 1, OnStack))
				{
					return false;
				}
			}
		}
		OnStack[NodeIndex] = false;
		return true;
	}

	static FString JsonFromUtf8(const uint8* Data, int64 Len)
	{
		while (Len > 0 && (Data[Len - 1] == 0 || Data[Len - 1] == 0x20))
		{
			--Len; // GLB pads the JSON chunk with spaces
		}
		FUTF8ToTCHAR Conv(reinterpret_cast<const ANSICHAR*>(Data), static_cast<int32>(Len));
		return FString(Conv.Length(), Conv.Get());
	}
}

// ---------------------------------------------------------------------------------------------------------------

bool FTAGltf::LooksLikeGlb(TConstArrayView<uint8> Bytes)
{
	return Bytes.Num() >= 4 && TAGltfPrivate::ReadU32(Bytes.GetData()) == TAGltfPrivate::GlbMagic;
}

int32 FTAGltf::MeasureJsonDepth(const FString& Json, int32 StopAbove)
{
	int32 Depth = 0;
	int32 Max = 0;
	bool bInString = false;
	bool bEscape = false;
	for (const TCHAR Ch : Json)
	{
		if (bInString)
		{
			if (bEscape) { bEscape = false; }
			else if (Ch == TEXT('\\')) { bEscape = true; }
			else if (Ch == TEXT('"')) { bInString = false; }
			continue;
		}
		if (Ch == TEXT('"'))
		{
			bInString = true;
		}
		else if (Ch == TEXT('[') || Ch == TEXT('{'))
		{
			Max = FMath::Max(Max, ++Depth);
			if (Max > StopAbove)
			{
				return Max;
			}
		}
		else if (Ch == TEXT(']') || Ch == TEXT('}'))
		{
			Depth = FMath::Max(0, Depth - 1);
		}
	}
	return Max;
}

FTAGltfResult FTAGltf::ParseFile(const FString& Path, const FTAGltfLimits& Limits)
{
	FTAGltfResult Result;
	const int64 Size = IFileManager::Get().FileSize(*Path);
	if (Size < 0)
	{
		Result.Error = TEXT("The file could not be found.");
		return Result;
	}
	if (Size == 0)
	{
		Result.Error = TEXT("The file is empty.");
		return Result;
	}
	if (Size > Limits.MaxFileBytes)
	{
		Result.Error = FString::Printf(TEXT("The file is too large (%lld MB, the limit is %lld MB)."),
			Size / (1024 * 1024), Limits.MaxFileBytes / (1024 * 1024));
		return Result;
	}
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path))
	{
		Result.Error = TEXT("The file could not be read.");
		return Result;
	}
	return Parse(Bytes, Limits);
}

FTAGltfResult FTAGltf::Parse(TConstArrayView<uint8> Bytes, const FTAGltfLimits& Limits)
{
	using namespace TAGltfPrivate;
	FTAGltfResult Result;
	FCtx C(Limits, Result);

	if (Bytes.Num() < 12)
	{
		Result.Error = TEXT("This is not a glTF / GLB file.");
		return Result;
	}
	if (Bytes.Num() > Limits.MaxFileBytes)
	{
		Result.Error = TEXT("The file is too large.");
		return Result;
	}

	FString JsonText;
	FBuf GlbBin;
	if (LooksLikeGlb(Bytes))
	{
		const uint8* P = Bytes.GetData();
		const int64 Total = Bytes.Num();
		if (ReadU32(P + 4) != 2)
		{
			Result.Error = TEXT("Only glTF 2.0 files are supported.");
			return Result;
		}
		const int64 Declared = ReadU32(P + 8);
		if (Declared < 20 || Declared > Total)
		{
			Result.Error = TEXT("The GLB header is damaged (bad length).");
			return Result;
		}
		int64 Off = 12;
		bool bHaveJson = false;
		while (Off + 8 <= Declared)
		{
			const int64 ChunkLen = ReadU32(P + Off);
			const uint32 ChunkType = ReadU32(P + Off + 4);
			const int64 DataStart = Off + 8;
			if (DataStart + ChunkLen > Declared)
			{
				Result.Error = TEXT("The GLB is truncated (a chunk reaches past the end).");
				return Result;
			}
			if (!bHaveJson)
			{
				if (ChunkType != ChunkJson)
				{
					Result.Error = TEXT("The GLB does not start with a JSON chunk.");
					return Result;
				}
				if (ChunkLen > Limits.MaxJsonBytes)
				{
					Result.Error = TEXT("The GLB's JSON chunk is too large.");
					return Result;
				}
				JsonText = JsonFromUtf8(P + DataStart, ChunkLen);
				bHaveJson = true;
			}
			else if (ChunkType == ChunkBin && !GlbBin.Data)
			{
				GlbBin.Data = P + DataStart;
				GlbBin.Len = ChunkLen;
			}
			Off = DataStart + ((ChunkLen + 3) & ~static_cast<int64>(3));
		}
		if (!bHaveJson)
		{
			Result.Error = TEXT("The GLB has no JSON chunk.");
			return Result;
		}
	}
	else
	{
		int32 Start = 0;
		if (Bytes.Num() >= 3 && Bytes[0] == 0xEF && Bytes[1] == 0xBB && Bytes[2] == 0xBF)
		{
			Start = 3;
		}
		while (Start < Bytes.Num() && (Bytes[Start] == ' ' || Bytes[Start] == '\t' || Bytes[Start] == '\r' || Bytes[Start] == '\n'))
		{
			++Start;
		}
		if (Start >= Bytes.Num() || Bytes[Start] != '{')
		{
			Result.Error = TEXT("This is not a glTF / GLB file.");
			return Result;
		}
		if (Bytes.Num() > Limits.MaxGltfTextBytes)
		{
			Result.Error = TEXT("This .gltf is too large to read as text - export it as a .glb.");
			return Result;
		}
		JsonText = JsonFromUtf8(Bytes.GetData() + Start, Bytes.Num() - Start);
	}

	if (FTAGltf::MeasureJsonDepth(JsonText, Limits.MaxJsonDepth) > Limits.MaxJsonDepth)
	{
		Result.Error = TEXT("The file's JSON is nested too deeply.");
		return Result;
	}
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
	if (!FJsonSerializer::Deserialize(Reader, C.Root) || !C.Root.IsValid())
	{
		Result.Error = TEXT("The file's JSON could not be read.");
		return Result;
	}
	JsonText.Empty();

	// asset.version, required extensions
	const TSharedPtr<FJsonObject>* Asset = nullptr;
	FString Version;
	if (!C.Root->TryGetObjectField(TEXT("asset"), Asset) || !Asset || !(*Asset)->TryGetStringField(TEXT("version"), Version) || !Version.StartsWith(TEXT("2")))
	{
		Result.Error = TEXT("Only glTF 2.0 files are supported.");
		return Result;
	}
	if (const FJsonArr* Required = ArrayField(C.Root, TEXT("extensionsRequired")))
	{
		if (Required->Num() > 0)
		{
			FString First;
			(*Required)[0]->TryGetString(First);
			Result.Error = FString::Printf(TEXT("The model needs a glTF extension this importer does not support (%s)."), *ShortUri(First));
			return Result;
		}
	}
	if (const FJsonArr* Used = ArrayField(C.Root, TEXT("extensionsUsed")))
	{
		if (Used->Num() > 0)
		{
			C.Warn(TEXT("Optional glTF extensions in the file were ignored."));
		}
	}
	if (const FJsonArr* Anim = ArrayField(C.Root, TEXT("animations")))
	{
		if (Anim->Num() > 0)
		{
			C.Warn(TEXT("Animations are ignored (the model is shown static)."));
		}
	}
	if (const FJsonArr* Skins = ArrayField(C.Root, TEXT("skins")))
	{
		if (Skins->Num() > 0)
		{
			C.Warn(TEXT("Skinning is ignored (the model is shown in its rest pose)."));
		}
	}

	C.Accessors = ArrayField(C.Root, TEXT("accessors"));
	C.BufferViews = ArrayField(C.Root, TEXT("bufferViews"));
	C.Meshes = ArrayField(C.Root, TEXT("meshes"));
	C.Nodes = ArrayField(C.Root, TEXT("nodes"));
	C.Images = ArrayField(C.Root, TEXT("images"));
	C.Textures = ArrayField(C.Root, TEXT("textures"));
	C.Materials = ArrayField(C.Root, TEXT("materials"));

	if (!LoadBuffers(C, GlbBin) || !ParseMaterials(C))
	{
		return Result;
	}

	// Root nodes: the default scene, else the first scene, else every node that is nobody's child.
	TArray<int32> Roots;
	const int32 NodeCount = C.Nodes ? C.Nodes->Num() : 0;
	const FJsonArr* Scenes = ArrayField(C.Root, TEXT("scenes"));
	int32 SceneIdx = 0;
	if (C.Root->HasField(TEXT("scene")) && !GetIndexField(C.Root, TEXT("scene"), Scenes ? Scenes->Num() : 0, SceneIdx))
	{
		Result.Error = TEXT("The model's default scene is missing.");
		return Result;
	}
	if (Scenes && Scenes->Num() > 0)
	{
		const FJsonObj Scene = ObjectAt(Scenes, SceneIdx);
		if (const FJsonArr* SceneNodes = ArrayField(Scene, TEXT("nodes")))
		{
			for (const TSharedPtr<FJsonValue>& V : *SceneNodes)
			{
				int32 N = 0;
				if (!ToIndex(V, NodeCount, N))
				{
					Result.Error = TEXT("The scene points at a missing node.");
					return Result;
				}
				Roots.Add(N);
			}
		}
	}
	else if (NodeCount > 0)
	{
		TBitArray<> IsChild(false, NodeCount);
		for (int32 n = 0; n < NodeCount; ++n)
		{
			if (const FJsonArr* Children = ArrayField(ObjectAt(C.Nodes, n), TEXT("children")))
			{
				for (const TSharedPtr<FJsonValue>& V : *Children)
				{
					int32 Ch = 0;
					if (ToIndex(V, NodeCount, Ch))
					{
						IsChild[Ch] = true;
					}
				}
			}
		}
		for (int32 n = 0; n < NodeCount; ++n)
		{
			if (!IsChild[n])
			{
				Roots.Add(n);
			}
		}
	}

	if (NodeCount > 0)
	{
		TBitArray<> OnStack(false, NodeCount);
		for (const int32 Root : Roots)
		{
			if (!WalkNode(C, Root, FMat4::Identity(), 0, OnStack))
			{
				return Result;
			}
		}
	}
	else if (C.Meshes)
	{
		// No nodes at all: show every mesh at the origin (lenient, with a warning).
		C.Warn(TEXT("The file has no scene nodes; every mesh is shown at the origin."));
		const FNodeXf Identity = MakeXf(FMat4::Identity());
		for (int32 m = 0; m < C.Meshes->Num(); ++m)
		{
			const FJsonArr* Prims = ArrayField(ObjectAt(C.Meshes, m), TEXT("primitives"));
			for (int32 p = 0; Prims && p < Prims->Num(); ++p)
			{
				const FJsonObj Prim = ObjectAt(Prims, p);
				if (Prim.IsValid() && !EmitPrimitive(C, Prim, Identity))
				{
					return Result;
				}
			}
		}
	}

	FTAGltfModel& Model = Result.Model;
	if (C.Triangles <= 0)
	{
		Result.Error = TEXT("The model contains no triangles.");
		return Result;
	}
	Model.TriangleCount = static_cast<int32>(C.Triangles);
	Model.VertexCount = static_cast<int32>(C.Vertices);

	// Pivot: bottom centre of the bounds.
	FBox Bounds(ForceInit);
	for (const FTAGltfPrimitive& P : Model.Primitives)
	{
		for (const FVector3f& V : P.Positions)
		{
			Bounds += FVector(V);
		}
	}
	const FVector Shift(-(Bounds.Min.X + Bounds.Max.X) * 0.5, -(Bounds.Min.Y + Bounds.Max.Y) * 0.5, -Bounds.Min.Z);
	for (FTAGltfPrimitive& P : Model.Primitives)
	{
		for (FVector3f& V : P.Positions)
		{
			V += FVector3f(Shift);
		}
	}
	Model.Bounds = FBox(Bounds.Min + Shift, Bounds.Max + Shift);
	Result.bOk = true;
	return Result;
}
