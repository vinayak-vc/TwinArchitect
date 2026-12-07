#include "Building/TAFacadeLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"

FTAFacadePresetData UTAFacadeLibrary::GetPresetData(ETAFacadePreset Preset)
{
	FTAFacadePresetData Out;
	switch (Preset)
	{
	case ETAFacadePreset::BlueGlass:
		Out = { TEXT("Blue glass"), FLinearColor(0.16f, 0.45f, 0.78f, 1.f), 0.85f, 0.08f, false, 0.80f };
		break;
	case ETAFacadePreset::SilverGlass:
		Out = { TEXT("Silver glass"), FLinearColor(0.68f, 0.73f, 0.78f, 1.f), 0.92f, 0.06f, false, 0.84f };
		break;
	case ETAFacadePreset::GreenGlass:
		Out = { TEXT("Green glass"), FLinearColor(0.18f, 0.52f, 0.42f, 1.f), 0.85f, 0.09f, false, 0.80f };
		break;
	case ETAFacadePreset::BronzeGlass:
		Out = { TEXT("Bronze glass"), FLinearColor(0.54f, 0.36f, 0.22f, 1.f), 0.85f, 0.10f, false, 0.82f };
		break;
	case ETAFacadePreset::SmokeGlass:
		Out = { TEXT("Smoke glass"), FLinearColor(0.22f, 0.24f, 0.28f, 1.f), 0.88f, 0.08f, false, 0.86f };
		break;
	case ETAFacadePreset::WhiteConcrete:
		Out = { TEXT("White concrete"), FLinearColor(0.90f, 0.91f, 0.92f, 1.f), 0.05f, 0.78f, true, 1.0f };
		break;
	case ETAFacadePreset::GreyStone:
		Out = { TEXT("Grey stone"), FLinearColor(0.52f, 0.54f, 0.56f, 1.f), 0.08f, 0.72f, true, 1.0f };
		break;
	case ETAFacadePreset::ChampagneMetal:
		Out = { TEXT("Champagne metal"), FLinearColor(0.76f, 0.68f, 0.55f, 1.f), 0.85f, 0.25f, true, 1.0f };
		break;
	case ETAFacadePreset::Terracotta:
		Out = { TEXT("Terracotta"), FLinearColor(0.68f, 0.34f, 0.22f, 1.f), 0.05f, 0.70f, true, 1.0f };
		break;
	case ETAFacadePreset::CharcoalPanel:
		Out = { TEXT("Charcoal panel"), FLinearColor(0.16f, 0.17f, 0.19f, 1.f), 0.35f, 0.45f, true, 1.0f };
		break;
	default:
		Out = { TEXT("Blue glass"), FLinearColor(0.16f, 0.45f, 0.78f, 1.f), 0.85f, 0.08f, false, 0.80f };
		break;
	}
	return Out;
}

void UTAFacadeLibrary::ApplyPresetToMID(UMaterialInstanceDynamic* MID, ETAFacadePreset Preset, float OpacityOverride, float NightEmissive)
{
	if (!MID)
	{
		return;
	}
	const FTAFacadePresetData Data = GetPresetData(Preset);
	const float Opacity = (OpacityOverride >= 0.f) ? FMath::Clamp(OpacityOverride, 0.f, 1.f) : Data.DefaultOpacity;
	MID->SetVectorParameterValue(TEXT("BaseColor"), Data.BaseColor);
	MID->SetScalarParameterValue(TEXT("Metallic"), Data.Metallic);
	MID->SetScalarParameterValue(TEXT("Roughness"), Data.Roughness);
	MID->SetScalarParameterValue(TEXT("bOpaque"), Data.bOpaque ? 1.f : 0.f);
	MID->SetScalarParameterValue(TEXT("Opacity"), Opacity);
	MID->SetScalarParameterValue(TEXT("NightEmissive"), FMath::Clamp(NightEmissive, 0.f, 1.f));
}
