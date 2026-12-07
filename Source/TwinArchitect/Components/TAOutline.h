#pragma once

#include "CoreMinimal.h"

class UPrimitiveComponent;

/**
 * BT-126: the selection / hover outline, using the engine's own custom depth stencil. A selected or hovered component writes a stencil
 * value; the post-process material M_TA_Outline (Tools/CreateOutlineMaterial.py) draws an outline where the stencil changes.
 * Stencil 1 = hover (thin, pale), stencil 2 = selected (strong, amber).
 */
enum class ETAOutlineLevel : uint8 { None, Hover, Selected };

struct TWINARCHITECT_API FTAOutline
{
	static constexpr int32 HoverStencil = 1;
	static constexpr int32 SelectedStencil = 2;

	static int32 StencilFor(ETAOutlineLevel Level);
	/** Sets (or clears, for None) the custom depth + stencil of a component. A null component is ignored. */
	static void Apply(UPrimitiveComponent* Component, ETAOutlineLevel Level);
	/** The level a component currently shows (None when custom depth is off or the stencil is not ours). */
	static ETAOutlineLevel GetLevel(const UPrimitiveComponent* Component);
	/** Applies the same level to several components (a tower with many floors, a model with many parts). */
	static void ApplyAll(const TArray<UPrimitiveComponent*>& Components, ETAOutlineLevel Level);
	/** Loads /Game/Materials/M_TA_Outline (null when the asset has not been created yet). */
	static class UMaterialInterface* LoadOutlineMaterial();
};
