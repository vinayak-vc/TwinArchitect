#include "Geo/TAAttributionService.h"

FString UTAAttributionService::BuildAttributionText(const FTALayerState& Layers)
{
	FString Out = TEXT("Sources: Vantor, Airbus DS, USGS, NGA, NASA, CGIAR, GEBCO, N Robinson, NCEAS, NLS, OS, NMA, Geodatastyrelsen and the GIS User Community");
	if (Layers.bBuildings3D)
	{
		Out += TEXT(" | Map data OpenStreetMap contributors, Microsoft Building Footprints, Scene Layer by ESRI");
	}
	// BT-12: the bundled road / signal / light / power layers are synthetic sample data (Tools/GenerateSampleLayers.py).
	if (Layers.bRoadNetwork || Layers.bTrafficSignals || Layers.bStreetLights || Layers.bPowerGrid)
	{
		Out += FString(TEXT(" | ")) + GetSampleLayersAttribution();
	}
	return Out;
}

FString UTAAttributionService::GetSampleLayersAttribution()
{
	return TEXT("City layers: Twin Architect sample data (synthetic, CC0)");
}

FString UTAAttributionService::GetCityLayerAttribution(ETACityLayerKind Kind)
{
	switch (Kind)
	{
	case ETACityLayerKind::GooglePhotorealistic: return TEXT("Photorealistic 3D Tiles \u00A9 Google");
	case ETACityLayerKind::Tiles3D: return TEXT("3D city layer: custom 3D Tiles (see the provider's terms)");
	case ETACityLayerKind::SceneLayer: return TEXT("3D city layer: custom Esri scene layer");
	case ETACityLayerKind::IntegratedMesh: return TEXT("3D city layer: custom Esri integrated mesh");
	default: return FString();
	}
}

FString UTAAttributionService::GetPoweredByEsriText()
{
	return TEXT("Powered by ViitorX");
}
