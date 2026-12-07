#include "AI/TAStaticTwinProvider.h"

FTABuildingSpec UTAStaticTwinProvider::GetFixedSpec()
{
	FTABuildingSpec Spec;
	Spec.Form = ETABuildingForm::Twin;
	Spec.Floors = 18;
	Spec.FloorHeight = 4.6f;
	Spec.FootprintWidth = 24.f;
	Spec.FootprintDepth = 22.f;
	Spec.PodiumFloors = 3;
	Spec.PodiumScale = 1.45f;
	Spec.TowerCount = 2;
	Spec.TowerSpacing = 6.f;
	Spec.SkyGardenFloors = { 9, 13 };
	Spec.bHelipad = true;
	Spec.Facade = ETAFacadePreset::SilverGlass;
	Spec.Summary = TEXT("Twin · 18 fl · 83 m");
	return Spec;
}
