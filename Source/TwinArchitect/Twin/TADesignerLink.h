#pragma once

#include "CoreMinimal.h"

class UWorld;

/** Where the Use Case Designer should return the user to when they are done. */
enum class ETADesignerReturn : uint8
{
	None,
	FloodWorkflow
};

/**
 * BT-74: the hand-off between the flood wizard and the Use Case Designer (G2). The designer itself does not exist yet, so this is only the
 * wizard's side: a registry the designer fills in when it is built. While nothing is registered the wizard shows no link (it says the
 * designer is not built yet). When a designer is registered:
 *  - the Configure card shows "Open in Use Case Designer" and calls OpenFor(ProjectId, FloodWorkflow);
 *  - the designer calls NotifyTriggerEdited when the user changes the trigger, which flows into the wizard's chip and meter;
 *  - the designer shows BackLabel(Return) on its back button and calls NotifyDesignerClosed, which brings the wizard card back.
 */
struct TWINARCHITECT_API FTADesignerLink
{
	/** Opens the designer for a project; returns false when it could not. */
	using FOpenFn = TFunction<bool(const FString& /*ProjectId*/, ETADesignerReturn /*Return*/)>;

	static void Register(FOpenFn InOpen);
	static void Unregister();
	static bool IsAvailable();
	/** Opens the designer and remembers where to return to. False (and nothing remembered) when there is no designer or it refused. */
	static bool OpenFor(const FString& ProjectId, ETADesignerReturn Return);
	static ETADesignerReturn GetPendingReturn();
	/** "← Back to flood workflow" (empty for None). */
	static FString BackLabel(ETADesignerReturn Return);
	/** The designer edited the trigger: updates the wizard (chip text, meter reset). Returns the error text, empty when accepted. */
	static FString NotifyTriggerEdited(UWorld* World, float ThresholdCm, float WindowMin);
	/** The designer closed: clears the pending return and shows the wizard card again. */
	static void NotifyDesignerClosed(UWorld* World);
};
