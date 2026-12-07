#include "AI/TAImageAttachment.h"
#include "Async/Async.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "ImageUtils.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Tasks/Task.h"

bool UTAImageAttachmentLibrary::ValidateFileExtensionAndSize(const FString& FilePath, int64 FileSizeBytes, FString& OutError)
{
	const FString Ext = FPaths::GetExtension(FilePath, false).ToLower();
	if (Ext != TEXT("png") && Ext != TEXT("jpg") && Ext != TEXT("jpeg") && Ext != TEXT("webp"))
	{
		OutError = TEXT("Unsupported image format (use PNG, JPG, JPEG, or WEBP)");
		return false;
	}
	if (FileSizeBytes <= 0 || FileSizeBytes > MaxImageBytes)
	{
		OutError = TEXT("Image file must be between 1 byte and 20 MB");
		return false;
	}
	return true;
}

void UTAImageAttachmentLibrary::ComputeDownscaledDimensions(int32 InW, int32 InH, int32 MaxLongEdge, int32& OutW, int32& OutH)
{
	if (InW <= 0 || InH <= 0 || MaxLongEdge <= 0)
	{
		OutW = InW;
		OutH = InH;
		return;
	}
	const int32 LongEdge = FMath::Max(InW, InH);
	if (LongEdge <= MaxLongEdge)
	{
		OutW = InW;
		OutH = InH;
		return;
	}
	const double Scale = static_cast<double>(MaxLongEdge) / static_cast<double>(LongEdge);
	OutW = FMath::Max(1, FMath::RoundToInt(InW * Scale));
	OutH = FMath::Max(1, FMath::RoundToInt(InH * Scale));
}

bool UTAImageAttachmentLibrary::LoadAndPrepareAttachment(const FString& FilePath, ETAAttachmentKind Kind, FTAAttachment& OutAttachment, FString& OutError)
{
	const int64 FileSize = IFileManager::Get().FileSize(*FilePath);
	if (!ValidateFileExtensionAndSize(FilePath, FileSize, OutError))
	{
		return false;
	}

	TArray<uint8> RawBytes;
	if (!FFileHelper::LoadFileToArray(RawBytes, *FilePath))
	{
		OutError = TEXT("Failed to read image file");
		return false;
	}

	IImageWrapperModule& ImgMod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const EImageFormat Format = ImgMod.DetectImageFormat(RawBytes.GetData(), RawBytes.Num());
	if (Format == EImageFormat::Invalid)
	{
		OutError = TEXT("Corrupt or unrecognized image data");
		return false;
	}

	TSharedPtr<IImageWrapper> Wrapper = ImgMod.CreateImageWrapper(Format);
	if (!Wrapper.IsValid() || !Wrapper->SetCompressed(RawBytes.GetData(), RawBytes.Num()))
	{
		OutError = TEXT("Failed to decode image");
		return false;
	}

	TArray<uint8> BgraData;
	if (!Wrapper->GetRaw(ERGBFormat::BGRA, 8, BgraData))
	{
		OutError = TEXT("Failed to extract raw pixels");
		return false;
	}

	const int32 SrcW = Wrapper->GetWidth();
	const int32 SrcH = Wrapper->GetHeight();
	if (static_cast<int64>(SrcW) * static_cast<int64>(SrcH) > 40000000LL)
	{
		OutError = TEXT("Image exceeds 40 MP limit");
		return false;
	}
	int32 DstW = SrcW;
	int32 DstH = SrcH;
	ComputeDownscaledDimensions(SrcW, SrcH, MaxLongEdgePx, DstW, DstH);

	const uint8* EncodeData = BgraData.GetData();
	int32 EncodeBytes = BgraData.Num();
	TArray<FColor> ResizedColors;
	if ((DstW != SrcW || DstH != SrcH) && BgraData.Num() == SrcW * SrcH * 4)
	{
		const FColor* SrcPixels = reinterpret_cast<const FColor*>(BgraData.GetData());
		TArray<FLinearColor, FDefaultAllocator64> SrcLinear;
		SrcLinear.SetNumUninitialized(SrcW * SrcH);
		for (int32 i = 0; i < SrcW * SrcH; ++i)
		{
			SrcLinear[i] = FLinearColor(SrcPixels[i]);
		}
		TArray<FLinearColor, FDefaultAllocator64> DstLinear;
		DstLinear.SetNumUninitialized(DstW * DstH);
		FImageUtils::ImageResize(SrcW, SrcH, SrcLinear, DstW, DstH, DstLinear);
		ResizedColors.SetNumUninitialized(DstW * DstH);
		for (int32 i = 0; i < DstW * DstH; ++i)
		{
			ResizedColors[i] = DstLinear[i].ToFColor(true);
		}
		EncodeData = reinterpret_cast<const uint8*>(ResizedColors.GetData());
		EncodeBytes = ResizedColors.Num() * sizeof(FColor);
	}

	TSharedPtr<IImageWrapper> JpegWriter = ImgMod.CreateImageWrapper(EImageFormat::JPEG);
	if (!JpegWriter.IsValid() || !JpegWriter->SetRaw(EncodeData, EncodeBytes, DstW, DstH, ERGBFormat::BGRA, 8))
	{
		OutError = TEXT("Failed to encode JPEG");
		return false;
	}

	const TArray64<uint8>& JpegBytes = JpegWriter->GetCompressed(85);
	OutAttachment.Kind = Kind;
	OutAttachment.FileName = FPaths::GetCleanFilename(FilePath);
	OutAttachment.LocalPath = FilePath;
	OutAttachment.MediaType = TEXT("image/jpeg");
	OutAttachment.Width = DstW;
	OutAttachment.Height = DstH;
	OutAttachment.Base64Data = FBase64::Encode(JpegBytes.GetData(), static_cast<uint32>(JpegBytes.Num()));
	return true;
}

void UTAImageAttachmentLibrary::LoadAndPrepareAttachmentAsync(const FString& FilePath, ETAAttachmentKind Kind, TFunction<void(bool bSuccess, FTAAttachment Attachment, FString Error)> Callback)
{
	UE::Tasks::Launch(UE_SOURCE_LOCATION, [FilePath, Kind, Callback = MoveTemp(Callback)]() mutable
	{
		FTAAttachment Attachment;
		FString Error;
		const bool bOk = LoadAndPrepareAttachment(FilePath, Kind, Attachment, Error);
		if (Callback)
		{
			AsyncTask(ENamedThreads::GameThread, [Callback = MoveTemp(Callback), bOk, Attachment = MoveTemp(Attachment), Error = MoveTemp(Error)]() mutable
			{
				Callback(bOk, MoveTemp(Attachment), MoveTemp(Error));
			});
		}
	});
}
