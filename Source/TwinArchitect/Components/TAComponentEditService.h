#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Core/TAProjectTypes.h"
#include "TAComponentEditService.generated.h"

class UTAComponentService;
class UTAProjectSubsystem;

UENUM(BlueprintType)
enum class ETAComponentEditMode : uint8
{
	None,
	Rotate,
	Move
};

/** One component's change inside an undo step. Unset Before = it was added; unset After = it was deleted. */
struct FTAComponentChange
{
	FGuid Id;
	TOptional<FTAPlacedComponent> Before;
	TOptional<FTAPlacedComponent> After;
	int32 BeforeIndex = INDEX_NONE;
	int32 AfterIndex = INDEX_NONE;
};

/** One undo step: every component that changed in it. */
struct FTAComponentUndoStep
{
	TArray<FTAComponentChange> Changes;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FTAOnComponentSelectionChanged, const FGuid& /*SelectedId, invalid = none*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FTAOnComponentEditModeChanged, ETAComponentEditMode);
DECLARE_MULTICAST_DELEGATE(FTAOnComponentHistoryChanged);

/**
 * Component tools (BT-43, card 39): select in the scene, Focus, Rotate, Move, Delete, Undo / Redo.
 *
 * Undo / redo observes the project: every Components change (from any caller: draw tool, row controls, tools here)
 * is diffed against the last snapshot and stored as one step, so nothing has to register its edits. Changes
 * between BeginInteraction / EndInteraction merge into one step (slider drags, rotate / move previews).
 * Depth MaxUndoSteps; cleared on project load / new.
 *
 * Input hookup lives in ATAPlayerController (click, Enter, Esc, Delete, Ctrl+Z / Ctrl+Y); the row buttons of card 38
 * call FocusComponent / BeginRotate / BeginMove / DeleteComponent directly.
 */
UCLASS()
class TWINARCHITECT_API UTAComponentEditService : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxUndoSteps = 50;
	/** Rotate: degrees per pixel of horizontal mouse travel, and the Shift snap. */
	static constexpr float RotateDegPerPixel = 0.5f;
	static constexpr float RotateSnapDeg = 15.f;
	static constexpr float DeleteToastSeconds = 6.f;

	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return Mode != ETAComponentEditMode::None; }

	// ---- Selection ----
	bool Select(const FGuid& Id);
	void ClearSelection();
	const FGuid& GetSelectedId() const { return SelectedId; }
	/** Click in the scene: selects the component under the cursor, or clears the selection. True if one was hit. */
	bool SelectAtScreen(const FVector2D& ScreenPos);
	/** The component a world ray hits on the TAComponent channel. */
	FGuid PickAlongRay(const FVector& Origin, const FVector& Direction) const;

	/** Camera flies to frame the component. */
	bool FocusComponent(const FGuid& Id);

	// ---- Rotate / Move ----
	bool BeginRotate(const FGuid& Id);
	bool BeginMove(const FGuid& Id);
	/** Rotate preview: absolute angle from the start (clockwise seen from above). */
	void UpdateRotate(float AngleDeg);
	/** Move preview: absolute offset from the start, in metres east / north. */
	void UpdateMove(double EastM, double NorthM);
	bool ConfirmMode();
	void CancelMode();
	ETAComponentEditMode GetMode() const { return Mode; }
	const FGuid& GetModeTargetId() const { return ModeTargetId; }
	/** Esc: cancels a mode, else clears the selection. True if it did either. */
	bool HandleEscape();

	// ---- Delete ----
	bool DeleteComponent(const FGuid& Id);
	bool DeleteSelected();

	// ---- Undo / redo ----
	/** Merge every change until the matching EndInteraction into one undo step (nests). */
	void BeginInteraction();
	void EndInteraction();
	bool Undo();
	bool Redo();
	bool CanUndo() const { return UndoStack.Num() > 0; }
	bool CanRedo() const { return RedoStack.Num() > 0; }
	int32 GetUndoCount() const { return UndoStack.Num(); }
	int32 GetRedoCount() const { return RedoStack.Num(); }
	void ClearHistory();

	FTAOnComponentSelectionChanged OnSelectionChanged;
	FTAOnComponentEditModeChanged OnModeChanged;
	FTAOnComponentHistoryChanged OnHistoryChanged;

	// ---- Pure helpers (tests) ----
	/** Rotates geo points around their centroid by AngleDeg clockwise (local east/north metres). */
	static TArray<FTAGeoPoint> RotateGeoPoints(const TArray<FTAGeoPoint>& Points, double AngleDeg);
	/** Moves geo points by metres east / north (one scale for the whole shape, so it keeps its form). */
	static TArray<FTAGeoPoint> TranslateGeoPoints(const TArray<FTAGeoPoint>& Points, double EastM, double NorthM);
	/** Offset in metres east / north from A to B. */
	static FVector2D GeoOffsetM(const FTAGeoPoint& A, const FTAGeoPoint& B);
	static float SnapAngle(float AngleDeg, float StepDeg);
	/** Component-by-component diff (order kept in the indices). */
	static TArray<FTAComponentChange> DiffComponents(const TArray<FTAPlacedComponent>& Before, const TArray<FTAPlacedComponent>& After);
	static bool AreEqual(const FTAPlacedComponent& A, const FTAPlacedComponent& B);

private:
	UTAProjectSubsystem* GetProjectSubsystem();
	UTAComponentService* GetComponentService() const;
	void HandleProjectChanged(ETAChangeKind Kind);
	void HandleProjectLoaded();
	void RecordChanges(TArray<FTAComponentChange>&& Changes);
	void ApplyStep(const FTAComponentUndoStep& Step, bool bForward);
	const FTAPlacedComponent* FindComponent(const FGuid& Id);
	bool BeginMode(ETAComponentEditMode InMode, const FGuid& Id);
	void EndMode();
	void ApplyPreview(const FTAPlacedComponent& Preview);

	TWeakObjectPtr<UTAProjectSubsystem> BoundProject;
	FDelegateHandle ProjectChangedHandle;
	FDelegateHandle ProjectLoadedHandle;

	TArray<FTAPlacedComponent> Snapshot;
	TArray<FTAComponentUndoStep> UndoStack;
	TArray<FTAComponentUndoStep> RedoStack;
	int32 InteractionDepth = 0;
	bool bInteractionStepOpen = false;
	bool bApplyingHistory = false;

	FGuid SelectedId;

	ETAComponentEditMode Mode = ETAComponentEditMode::None;
	FGuid ModeTargetId;
	FTAPlacedComponent ModeStart;
	FVector2D ModeStartMouse = FVector2D::ZeroVector;
	FTAGeoPoint ModeStartGeo;
	bool bModeHasStartGeo = false;
};
