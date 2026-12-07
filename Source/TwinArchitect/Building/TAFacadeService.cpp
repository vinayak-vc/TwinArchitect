#include "Building/TAFacadeService.h"
#include "Building/TABuildingActor.h"
#include "Building/TABuildingService.h"
#include "Building/TAFacadeLibrary.h"
#include "Building/TAFloorComponent.h"
#include "Engine/World.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"

UMaterialInstanceDynamic* UTAFacadeService::GetOrCreateSharedMID()
{
	if (!SharedFacadeMID)
	{
		UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_TA_Facade.M_TA_Facade"));
		if (!BaseMat)
		{
			BaseMat = LoadObject<UMaterial>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		}
		if (BaseMat)
		{
			SharedFacadeMID = UMaterialInstanceDynamic::Create(BaseMat, this);
		}
	}
	return SharedFacadeMID;
}

void UTAFacadeService::ApplyPreset(ETAFacadePreset Preset)
{
	CurrentPreset = Preset;
	UMaterialInstanceDynamic* MID = GetOrCreateSharedMID();
	UTAFacadeLibrary::ApplyPresetToMID(MID, CurrentPreset, CurrentOpacity, CurrentNightEmissive);
	if (UWorld* World = GetWorld())
	{
		if (UTABuildingService* BldgSvc = World->GetSubsystem<UTABuildingService>())
		{
			if (ATABuildingActor* Bldg = BldgSvc->GetActiveBuilding())
			{
				for (UTAFloorComponent* Comp : Bldg->GetFloorComponents())
				{
					if (Comp && MID)
					{
						Comp->SetMaterial(0, MID);
					}
				}
			}
		}
	}
}

void UTAFacadeService::SetOpacity(float Opacity)
{
	CurrentOpacity = FMath::Clamp(Opacity, 0.f, 1.f);
	UTAFacadeLibrary::ApplyPresetToMID(GetOrCreateSharedMID(), CurrentPreset, CurrentOpacity, CurrentNightEmissive);
}

void UTAFacadeService::SetNightEmissive(float Emissive)
{
	CurrentNightEmissive = FMath::Clamp(Emissive, 0.f, 1.f);
	UTAFacadeLibrary::ApplyPresetToMID(GetOrCreateSharedMID(), CurrentPreset, CurrentOpacity, CurrentNightEmissive);
}
