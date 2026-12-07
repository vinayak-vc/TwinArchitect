#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Core/TAProjectTypes.h"
#include "TAFacadeLibrary.generated.h"

class UMaterialInstanceDynamic;

USTRUCT(BlueprintType)
struct TWINARCHITECT_API FTAFacadePresetData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|Facade")
	FString DisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|Facade")
	FLinearColor BaseColor = FLinearColor(0.2f, 0.5f, 0.85f, 1.f);

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|Facade")
	float Metallic = 0.8f;

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|Facade")
	float Roughness = 0.1f;

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|Facade")
	bool bOpaque = false;

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|Facade")
	float DefaultOpacity = 0.82f;
};

UCLASS(BlueprintType)
class TWINARCHITECT_API UTAFacadePresetDataAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|Facade")
	TMap<ETAFacadePreset, TSoftObjectPtr<UMaterialInterface>> PresetMaterials;
};

UCLASS()
class TWINARCHITECT_API UTAFacadeLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Facade")
	static FTAFacadePresetData GetPresetData(ETAFacadePreset Preset);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Facade")
	static void ApplyPresetToMID(UMaterialInstanceDynamic* MID, ETAFacadePreset Preset, float OpacityOverride = -1.f, float NightEmissive = 0.f);
};
