#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Core/TAProjectTypes.h"
#include "TAGeoJsonLoader.generated.h"

USTRUCT(BlueprintType)
struct TWINARCHITECT_API FTAGeoJsonFeature
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|Geo")
	FString GeometryType;

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|Geo")
	TArray<FTAGeoPoint> Points;
};

UCLASS()
class TWINARCHITECT_API UTAGeoJsonLoader : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	static constexpr int64 MaxGeoJsonBytes = 10LL * 1024LL * 1024LL;
	static constexpr int32 MaxFeatures = 10000;

	static bool ParseGeoJson(const FString& JsonString, TArray<FTAGeoJsonFeature>& OutFeatures, FString& OutError);
	static void LoadLayerAsync(const FString& FilePath, TFunction<void(bool bSuccess, TArray<FTAGeoJsonFeature> Features, FString Error)> Callback);
};
