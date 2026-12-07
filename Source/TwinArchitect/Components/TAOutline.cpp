#include "Components/TAOutline.h"
#include "Components/PrimitiveComponent.h"
#include "Materials/MaterialInterface.h"

int32 FTAOutline::StencilFor(ETAOutlineLevel Level)
{
	switch (Level)
	{
	case ETAOutlineLevel::Hover: return HoverStencil;
	case ETAOutlineLevel::Selected: return SelectedStencil;
	default: return 0;
	}
}

void FTAOutline::Apply(UPrimitiveComponent* Component, ETAOutlineLevel Level)
{
	if (!Component) { return; }
	if (Level == ETAOutlineLevel::None)
	{
		Component->SetRenderCustomDepth(false);
		Component->SetCustomDepthStencilValue(0);
		return;
	}
	Component->SetCustomDepthStencilValue(StencilFor(Level));
	Component->SetRenderCustomDepth(true);
}

ETAOutlineLevel FTAOutline::GetLevel(const UPrimitiveComponent* Component)
{
	if (!Component || !Component->bRenderCustomDepth) { return ETAOutlineLevel::None; }
	switch (Component->CustomDepthStencilValue)
	{
	case HoverStencil: return ETAOutlineLevel::Hover;
	case SelectedStencil: return ETAOutlineLevel::Selected;
	default: return ETAOutlineLevel::None;
	}
}

void FTAOutline::ApplyAll(const TArray<UPrimitiveComponent*>& Components, ETAOutlineLevel Level)
{
	for (UPrimitiveComponent* C : Components) { Apply(C, Level); }
}

UMaterialInterface* FTAOutline::LoadOutlineMaterial()
{
	return LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_TA_Outline.M_TA_Outline"), nullptr, LOAD_NoWarn | LOAD_Quiet);
}
