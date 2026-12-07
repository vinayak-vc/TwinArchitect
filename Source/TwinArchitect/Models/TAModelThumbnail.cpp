#include "Models/TAModelThumbnail.h"

#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"

namespace TAModelThumbnailPrivate
{
	constexpr int32 Supersample = 2;
	/** Camera: looks at the model from front-left, above (UE space: +X is the model's front). */
	constexpr double ViewYawDeg = 35.0;   // towards the model's left (-Y)
	constexpr double ViewPitchDeg = 28.0;
	constexpr float Ambient = 0.38f;
}

void FTAModelThumbnail::Render(const FTAGltfModel& Model, int32 Size, TArray<FColor>& OutPixels)
{
	using namespace TAModelThumbnailPrivate;
	OutPixels.Reset();
	Size = FMath::Clamp(Size, MinSize, MaxSize);
	if (Model.TriangleCount <= 0 || !Model.Bounds.IsValid)
	{
		return;
	}
	const int32 W = Size * Supersample;

	// Orthonormal view basis. UE is left handed: right = up x forward, up' = forward x right.
	const double Yaw = FMath::DegreesToRadians(ViewYawDeg);
	const double Pitch = FMath::DegreesToRadians(ViewPitchDeg);
	const FVector ToCamera(FMath::Cos(Pitch) * FMath::Cos(Yaw), -FMath::Cos(Pitch) * FMath::Sin(Yaw), FMath::Sin(Pitch));
	const FVector Fwd = -ToCamera;
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Fwd).GetSafeNormal();
	const FVector Up = FVector::CrossProduct(Fwd, Right);

	// Fit the projected bounding box into the image with a margin.
	double MinX = TNumericLimits<double>::Max(), MaxX = -MinX, MinY = MinX, MaxY = -MinX;
	for (int32 c = 0; c < 8; ++c)
	{
		const FVector Corner((c & 1) ? Model.Bounds.Max.X : Model.Bounds.Min.X,
			(c & 2) ? Model.Bounds.Max.Y : Model.Bounds.Min.Y,
			(c & 4) ? Model.Bounds.Max.Z : Model.Bounds.Min.Z);
		const double Sx = FVector::DotProduct(Corner, Right);
		const double Sy = FVector::DotProduct(Corner, Up);
		MinX = FMath::Min(MinX, Sx); MaxX = FMath::Max(MaxX, Sx);
		MinY = FMath::Min(MinY, Sy); MaxY = FMath::Max(MaxY, Sy);
	}
	const double Extent = FMath::Max(FMath::Max(MaxX - MinX, MaxY - MinY), 1.0e-3);
	const double Scale = 0.88 * W / Extent;
	const double Cx = (MinX + MaxX) * 0.5;
	const double Cy = (MinY + MaxY) * 0.5;

	TArray<float> Depth;
	Depth.Init(TNumericLimits<float>::Max(), W * W);
	TArray<FLinearColor> Colour;
	Colour.Init(FLinearColor(0, 0, 0, 0), W * W);

	const FVector LightDir = (Up * 0.75 + Right * -0.45 + (-Fwd) * 0.5).GetSafeNormal();

	for (const FTAGltfPrimitive& Prim : Model.Primitives)
	{
		const FLinearColor Base = Model.Materials.IsValidIndex(Prim.MaterialIndex)
			? Model.Materials[Prim.MaterialIndex].BaseColour : FLinearColor(0.7f, 0.7f, 0.7f, 1.f);

		// Project every vertex once.
		TArray<FVector3f> Screen; // x, y in pixels; z = depth along the view direction
		Screen.SetNumUninitialized(Prim.Positions.Num());
		for (int32 i = 0; i < Prim.Positions.Num(); ++i)
		{
			const FVector P(Prim.Positions[i]);
			Screen[i] = FVector3f(
				static_cast<float>((FVector::DotProduct(P, Right) - Cx) * Scale + W * 0.5),
				static_cast<float>(W * 0.5 - (FVector::DotProduct(P, Up) - Cy) * Scale),
				static_cast<float>(FVector::DotProduct(P, Fwd)));
		}

		for (int32 t = 0; t + 2 < Prim.Indices.Num(); t += 3)
		{
			const int32 I0 = Prim.Indices[t], I1 = Prim.Indices[t + 1], I2 = Prim.Indices[t + 2];
			const FVector3f& A = Screen[I0];
			const FVector3f& B = Screen[I1];
			const FVector3f& Cc = Screen[I2];
			const float Area = (B.X - A.X) * (Cc.Y - A.Y) - (B.Y - A.Y) * (Cc.X - A.X);
			if (FMath::Abs(Area) < 1.0e-6f)
			{
				continue;
			}
			const int32 X0 = FMath::Max(0, FMath::FloorToInt(FMath::Min3(A.X, B.X, Cc.X)));
			const int32 X1 = FMath::Min(W - 1, FMath::CeilToInt(FMath::Max3(A.X, B.X, Cc.X)));
			const int32 Y0 = FMath::Max(0, FMath::FloorToInt(FMath::Min3(A.Y, B.Y, Cc.Y)));
			const int32 Y1 = FMath::Min(W - 1, FMath::CeilToInt(FMath::Max3(A.Y, B.Y, Cc.Y)));
			const float InvArea = 1.f / Area;
			for (int32 y = Y0; y <= Y1; ++y)
			{
				for (int32 x = X0; x <= X1; ++x)
				{
					const float Px = x + 0.5f;
					const float Py = y + 0.5f;
					const float W0 = ((B.X - Px) * (Cc.Y - Py) - (B.Y - Py) * (Cc.X - Px)) * InvArea;
					const float W1 = ((Cc.X - Px) * (A.Y - Py) - (Cc.Y - Py) * (A.X - Px)) * InvArea;
					const float W2 = 1.f - W0 - W1;
					if (W0 < 0.f || W1 < 0.f || W2 < 0.f)
					{
						continue;
					}
					const float Z = W0 * A.Z + W1 * B.Z + W2 * Cc.Z;
					const int32 Pix = y * W + x;
					if (Z >= Depth[Pix])
					{
						continue;
					}
					Depth[Pix] = Z;
					FVector N(Prim.Normals[I0] * W0 + Prim.Normals[I1] * W1 + Prim.Normals[I2] * W2);
					N = N.GetSafeNormal(1.0e-8, FVector::UpVector);
					if (FVector::DotProduct(N, ToCamera) < 0.0)
					{
						N = -N; // two-sided shading
					}
					const float Lit = Ambient + (1.f - Ambient) * static_cast<float>(FMath::Max(0.0, FVector::DotProduct(N, LightDir)));
					Colour[Pix] = FLinearColor(Base.R * Lit, Base.G * Lit, Base.B * Lit, 1.f);
				}
			}
		}
	}

	// Box-filter down; colour is averaged by coverage so the silhouette edge stays clean.
	OutPixels.SetNumUninitialized(Size * Size);
	for (int32 y = 0; y < Size; ++y)
	{
		for (int32 x = 0; x < Size; ++x)
		{
			float R = 0.f, G = 0.f, B = 0.f, A = 0.f;
			for (int32 sy = 0; sy < Supersample; ++sy)
			{
				for (int32 sx = 0; sx < Supersample; ++sx)
				{
					const FLinearColor& S = Colour[(y * Supersample + sy) * W + (x * Supersample + sx)];
					R += S.R * S.A; G += S.G * S.A; B += S.B * S.A; A += S.A;
				}
			}
			if (A <= 0.f)
			{
				OutPixels[y * Size + x] = FColor(0, 0, 0, 0);
				continue;
			}
			const FLinearColor Avg(R / A, G / A, B / A, A / (Supersample * Supersample));
			FColor Out = Avg.ToFColorSRGB();
			Out.A = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Avg.A * 255.f), 0, 255));
			OutPixels[y * Size + x] = Out;
		}
	}
}

bool FTAModelThumbnail::RenderPng(const FTAGltfModel& Model, int32 Size, TArray<uint8>& OutPng)
{
	OutPng.Reset();
	Size = FMath::Clamp(Size, MinSize, MaxSize);
	TArray<FColor> Pixels;
	Render(Model, Size, Pixels);
	if (Pixels.Num() != Size * Size)
	{
		return false;
	}
	IImageWrapperModule& ImgMod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const TSharedPtr<IImageWrapper> Png = ImgMod.CreateImageWrapper(EImageFormat::PNG);
	if (!Png.IsValid() || !Png->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), Size, Size, ERGBFormat::BGRA, 8))
	{
		return false;
	}
	const TArray64<uint8>& Compressed = Png->GetCompressed();
	if (Compressed.Num() == 0)
	{
		return false;
	}
	OutPng.Append(Compressed.GetData(), static_cast<int32>(Compressed.Num()));
	return true;
}
