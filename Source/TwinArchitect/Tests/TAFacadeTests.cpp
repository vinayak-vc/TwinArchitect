#include "Misc/AutomationTest.h"
#include "Building/TAFacadeLibrary.h"
#include "Materials/MaterialInstanceConstant.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAFacadePresetsTest,
	"TwinArchitect.Facade.Presets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAFacadePresetsTest::RunTest(const FString& Parameters)
{
	const ETAFacadePreset AllPresets[10] = {
		ETAFacadePreset::BlueGlass,
		ETAFacadePreset::SilverGlass,
		ETAFacadePreset::GreenGlass,
		ETAFacadePreset::BronzeGlass,
		ETAFacadePreset::SmokeGlass,
		ETAFacadePreset::WhiteConcrete,
		ETAFacadePreset::GreyStone,
		ETAFacadePreset::ChampagneMetal,
		ETAFacadePreset::Terracotta,
		ETAFacadePreset::CharcoalPanel
	};

	for (int32 i = 0; i < 10; ++i)
	{
		const FTAFacadePresetData Data = UTAFacadeLibrary::GetPresetData(AllPresets[i]);
		TestFalse(TEXT("Preset has display name"), Data.DisplayName.IsEmpty());
		if (i < 5)
		{
			TestFalse(TEXT("Glass preset is not opaque"), Data.bOpaque);
		}
		else
		{
			TestTrue(TEXT("Concrete/metal/stone preset is opaque"), Data.bOpaque);
		}
	}
	UTAFacadePresetDataAsset* PresetsDA = LoadObject<UTAFacadePresetDataAsset>(nullptr, TEXT("/Game/Materials/DA_FacadePresets.DA_FacadePresets"));
	TestNotNull(TEXT("DA_FacadePresets loads"), PresetsDA);
	if (PresetsDA)
	{
		TestEqual(TEXT("DA_FacadePresets has 10 presets"), PresetsDA->PresetMaterials.Num(), 10);
	}
	return true;
}


// BT-7: DA_FacadePresets maps every enum key to MI_TA_Facade_<SameName>, and each MI carries the library's values.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAFacadePresetAssetsTest,
	"TwinArchitect.Facade.PresetAssets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAFacadePresetAssetsTest::RunTest(const FString& Parameters)
{
	UTAFacadePresetDataAsset* DA = LoadObject<UTAFacadePresetDataAsset>(nullptr, TEXT("/Game/Materials/DA_FacadePresets.DA_FacadePresets"));
	if (!TestNotNull(TEXT("DA_FacadePresets loads"), DA)) { return false; }
	const UEnum* Enum = StaticEnum<ETAFacadePreset>();
	int32 Checked = 0;
	for (int32 i = 0; i < Enum->NumEnums() - 1; ++i)
	{
		const ETAFacadePreset Preset = static_cast<ETAFacadePreset>(Enum->GetValueByIndex(i));
		const FString Name = Enum->GetNameStringByIndex(i);
		const TSoftObjectPtr<UMaterialInterface>* Entry = DA->PresetMaterials.Find(Preset);
		if (!TestNotNull(*FString::Printf(TEXT("%s has an entry"), *Name), Entry)) { continue; }
		const FString Expected = FString::Printf(TEXT("/Game/Materials/MI_TA_Facade_%s.MI_TA_Facade_%s"), *Name, *Name);
		TestEqual(*FString::Printf(TEXT("%s maps to its own MI"), *Name), Entry->ToSoftObjectPath().ToString(), Expected);

		UMaterialInstanceConstant* MI = Cast<UMaterialInstanceConstant>(Entry->LoadSynchronous());
		if (!TestNotNull(*FString::Printf(TEXT("%s MI loads"), *Name), MI)) { continue; }
		const FTAFacadePresetData Data = UTAFacadeLibrary::GetPresetData(Preset);
		FLinearColor Color;
		float Metallic = -1.f, Roughness = -1.f, Opacity = -1.f;
		MI->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("BaseColor")), Color);
		MI->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Metallic")), Metallic);
		MI->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Roughness")), Roughness);
		MI->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Opacity")), Opacity);
		TestTrue(*FString::Printf(TEXT("%s colour == library"), *Name), Color.Equals(Data.BaseColor, 0.001f));
		TestEqual(*FString::Printf(TEXT("%s metallic == library"), *Name), Metallic, Data.Metallic, 0.001f);
		TestEqual(*FString::Printf(TEXT("%s roughness == library"), *Name), Roughness, Data.Roughness, 0.001f);
		TestEqual(*FString::Printf(TEXT("%s opacity == library"), *Name), Opacity, Data.DefaultOpacity, 0.001f);
		++Checked;
	}
	TestEqual(TEXT("all 10 presets checked"), Checked, 10);
	return true;
}
