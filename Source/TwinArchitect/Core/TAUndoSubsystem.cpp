#include "Core/TAUndoSubsystem.h"

void UTAUndoSubsystem::Do(TSharedPtr<ITAUndoCommand> Command)
{
	if (!Command.IsValid())
	{
		return;
	}
	Command->Execute();
	UndoStack.Add(Command);
	RedoStack.Reset();
}

bool UTAUndoSubsystem::Undo()
{
	if (UndoStack.Num() == 0)
	{
		return false;
	}
	TSharedPtr<ITAUndoCommand> Command = UndoStack.Pop();
	Command->Undo();
	RedoStack.Add(Command);
	return true;
}

bool UTAUndoSubsystem::Redo()
{
	if (RedoStack.Num() == 0)
	{
		return false;
	}
	TSharedPtr<ITAUndoCommand> Command = RedoStack.Pop();
	Command->Execute();
	UndoStack.Add(Command);
	return true;
}

void UTAUndoSubsystem::Clear()
{
	UndoStack.Reset();
	RedoStack.Reset();
}
