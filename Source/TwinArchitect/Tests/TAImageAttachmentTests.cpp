#include "Misc/AutomationTest.h"
#include "AI/TAImageAttachment.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAImageAttachmentTest,
	"TwinArchitect.AI.ImageAttachment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAImageAttachmentTest::RunTest(const FString& Parameters)
{
	FString Err;
	TestTrue(TEXT("png valid"), UTAImageAttachmentLibrary::ValidateFileExtensionAndSize(TEXT("tower.png"), 1024, Err));
	TestTrue(TEXT("webp valid"), UTAImageAttachmentLibrary::ValidateFileExtensionAndSize(TEXT("plan.webp"), 1024, Err));
	TestFalse(TEXT("exe rejected"), UTAImageAttachmentLibrary::ValidateFileExtensionAndSize(TEXT("bad.exe"), 1024, Err));
	TestFalse(TEXT(">20MB rejected"), UTAImageAttachmentLibrary::ValidateFileExtensionAndSize(TEXT("big.jpg"), 25LL * 1024LL * 1024LL, Err));

	int32 OutW = 0, OutH = 0;
	UTAImageAttachmentLibrary::ComputeDownscaledDimensions(3136, 1568, 1568, OutW, OutH);
	TestEqual(TEXT("Downscaled W"), OutW, 1568);
	TestEqual(TEXT("Downscaled H"), OutH, 784);

	UTAImageAttachmentLibrary::ComputeDownscaledDimensions(800, 600, 1568, OutW, OutH);
	TestEqual(TEXT("Never upscale W"), OutW, 800);
	TestEqual(TEXT("Never upscale H"), OutH, 600);

	IImageWrapperModule& ImgMod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> PngWriter = ImgMod.CreateImageWrapper(EImageFormat::PNG);
	if (!TestTrue(TEXT("PngWriter valid"), PngWriter.IsValid())) { return false; }

	TArray<uint8> RawBgra;
	RawBgra.Init(128, 4000 * 3000 * 4);
	if (!TestTrue(TEXT("PngWriter SetRaw"), PngWriter->SetRaw(RawBgra.GetData(), RawBgra.Num(), 4000, 3000, ERGBFormat::BGRA, 8))) { return false; }

	const TArray64<uint8>& PngBytes = PngWriter->GetCompressed();
	const FString TempPng = FPaths::ProjectSavedDir() / TEXT("TempTest_4000x3000.png");
	if (!TestTrue(TEXT("Save TempPng"), FFileHelper::SaveArrayToFile(PngBytes, *TempPng))) { return false; }

	FTAAttachment OutAtt;
	FString OutErr;
	const bool bLoaded = UTAImageAttachmentLibrary::LoadAndPrepareAttachment(TempPng, ETAAttachmentKind::BuildingImage, OutAtt, OutErr);
	IFileManager::Get().Delete(*TempPng);
	if (!TestTrue(TEXT("LoadAndPrepareAttachment 4000x3000"), bLoaded)) { return false; }

	TArray<uint8> JpegBytes;
	if (!TestTrue(TEXT("Base64 decode"), FBase64::Decode(OutAtt.Base64Data, JpegBytes))) { return false; }
	TSharedPtr<IImageWrapper> JpegReader = ImgMod.CreateImageWrapper(EImageFormat::JPEG);
	if (!TestTrue(TEXT("JpegReader valid"), JpegReader.IsValid() && JpegReader->SetCompressed(JpegBytes.GetData(), JpegBytes.Num()))) { return false; }
	TestEqual(TEXT("Decoded JPEG Width == 1568"), JpegReader->GetWidth(), int64(1568));
	TestEqual(TEXT("Decoded JPEG Height == 1176"), JpegReader->GetHeight(), int64(1176));

	return true;
}
