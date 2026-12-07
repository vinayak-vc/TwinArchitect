#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TAImageAttachment.generated.h"

UENUM(BlueprintType)
enum class ETAAttachmentKind : uint8
{
	BuildingImage,
	Plan2D
};

USTRUCT(BlueprintType)
struct TWINARCHITECT_API FTAAttachment
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|AI")
	ETAAttachmentKind Kind = ETAAttachmentKind::BuildingImage;

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|AI")
	FString FileName;

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|AI")
	FString LocalPath;

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|AI")
	FString MediaType = TEXT("image/jpeg");

	FString Base64Data;

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|AI")
	int32 Width = 0;

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|AI")
	int32 Height = 0;
};

UCLASS()
class TWINARCHITECT_API UTAImageAttachmentLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	static constexpr int64 MaxImageBytes = 20LL * 1024LL * 1024LL;
	static constexpr int32 MaxLongEdgePx = 1568;

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|AI")
	static bool ValidateFileExtensionAndSize(const FString& FilePath, int64 FileSizeBytes, FString& OutError);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|AI")
	static void ComputeDownscaledDimensions(int32 InW, int32 InH, int32 MaxLongEdge, int32& OutW, int32& OutH);

	static bool LoadAndPrepareAttachment(const FString& FilePath, ETAAttachmentKind Kind, FTAAttachment& OutAttachment, FString& OutError);

	static void LoadAndPrepareAttachmentAsync(const FString& FilePath, ETAAttachmentKind Kind, TFunction<void(bool bSuccess, FTAAttachment Attachment, FString Error)> Callback);
};
