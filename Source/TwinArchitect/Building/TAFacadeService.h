#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Core/TAProjectTypes.h"
#include "TAFacadeService.generated.h"

class UMaterialInstanceDynamic;

UCLASS()
class TWINARCHITECT_API UTAFacadeService : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Facade")
	void ApplyPreset(ETAFacadePreset Preset);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Facade")
	void SetOpacity(float Opacity);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Facade")
	void SetNightEmissive(float Emissive);

private:
	UMaterialInstanceDynamic* GetOrCreateSharedMID();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SharedFacadeMID;

	ETAFacadePreset CurrentPreset = ETAFacadePreset::BlueGlass;
	float CurrentOpacity = -1.f;
	float CurrentNightEmissive = 0.f;
};
