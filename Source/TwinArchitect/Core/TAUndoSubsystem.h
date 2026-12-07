#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "TAUndoSubsystem.generated.h"

/**
 * Interface for undoable commands (e.g., component edits).
 */
class TWINARCHITECT_API ITAUndoCommand
{
public:
	virtual ~ITAUndoCommand() = default;
	virtual void Execute() = 0;
	virtual void Undo() = 0;
	virtual FString GetDescription() const = 0;
};

/**
 * Simple Do/Undo/Redo command stack for component edits.
 */
UCLASS()
class TWINARCHITECT_API UTAUndoSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	void Do(TSharedPtr<ITAUndoCommand> Command);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Undo")
	bool Undo();

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Undo")
	bool Redo();

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Undo")
	bool CanUndo() const { return UndoStack.Num() > 0; }

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Undo")
	bool CanRedo() const { return RedoStack.Num() > 0; }

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Undo")
	void Clear();

private:
	TArray<TSharedPtr<ITAUndoCommand>> UndoStack;
	TArray<TSharedPtr<ITAUndoCommand>> RedoStack;
};
