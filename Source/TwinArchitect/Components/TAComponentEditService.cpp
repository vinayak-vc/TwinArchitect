#include "Components/TAComponentEditService.h"
#include "Components/TAComponentActor.h"
#include "Components/TAComponentService.h"
#include "Components/TAPointComponentParts.h"
#include "Camera/TAMapPawn.h"
#include "Core/TALog.h"
#include "Core/TAProjectSubsystem.h"
#include "Geo/TAGeoSubsystem.h"
#include "UI/TAToastSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

namespace TAComponentEditServicePrivate
{
	static constexpr double MetresPerDegLat = 110540.0;
	static constexpr double MetresPerDegLonAtEquator = 111320.0;

	static double MetresPerDegLon(double LatDeg)
	{
		return FMath::Max(MetresPerDegLonAtEquator * FMath::Cos(FMath::DegreesToRadians(LatDeg)), 1.0);
	}

	static FTAGeoPoint Centroid(const TArray<FTAGeoPoint>& Points)
	{
		FTAGeoPoint C;
		if (Points.Num() == 0)
		{
			return C;
		}
		for (const FTAGeoPoint& P : Points)
		{
			C.Lat += P.Lat;
			C.Lon += P.Lon;
			C.Alt += P.Alt;
		}
		C.Lat /= Points.Num();
		C.Lon /= Points.Num();
		C.Alt /= Points.Num();
		return C;
	}

	static float WrapDeg(float Deg)
	{
		return FMath::Fmod(FMath::Fmod(Deg, 360.f) + 360.f, 360.f);
	}
}

// PIE check before the card 38 rows exist: ta.comp.tool select|focus|rotate|move|delete|undo|redo [name]
static FAutoConsoleCommandWithWorldAndArgs GTACompToolCmd(
	TEXT("ta.comp.tool"),
	TEXT("Component tools: ta.comp.tool select <name> | focus | rotate | move | delete | undo | redo | none"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		UTAComponentEditService* Edit = World ? World->GetSubsystem<UTAComponentEditService>() : nullptr;
		UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
		UTAProjectSubsystem* Project = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
		if (!Edit || !Project || Args.Num() == 0)
		{
			return;
		}
		const FString Verb = Args[0].ToLower();
		FGuid Target = Edit->GetSelectedId();
		if (Args.Num() > 1)
		{
			const FString Name = FString::Join(TArrayView<const FString>(Args).Slice(1, Args.Num() - 1), TEXT(" "));
			for (const FTAPlacedComponent& C : Project->GetProject().Components)
			{
				if (C.Name.Equals(Name, ESearchCase::IgnoreCase))
				{
					Target = C.Id;
					break;
				}
			}
		}
		if (Verb == TEXT("select"))       { Edit->Select(Target); }
		else if (Verb == TEXT("none"))    { Edit->ClearSelection(); }
		else if (Verb == TEXT("focus"))   { Edit->FocusComponent(Target); }
		else if (Verb == TEXT("rotate"))  { Edit->BeginRotate(Target); }
		else if (Verb == TEXT("move"))    { Edit->BeginMove(Target); }
		else if (Verb == TEXT("delete"))  { Edit->DeleteComponent(Target); }
		else if (Verb == TEXT("undo"))    { Edit->Undo(); }
		else if (Verb == TEXT("redo"))    { Edit->Redo(); }
		UE_LOG(LogTwinArchitect, Log, TEXT("ta.comp.tool %s -> selected %s, undo %d, redo %d"), *Verb,
			*Edit->GetSelectedId().ToString(), Edit->GetUndoCount(), Edit->GetRedoCount());
	}));

// ---------------------------------------------------------------------------------------------------------------
// Pure helpers

TArray<FTAGeoPoint> UTAComponentEditService::RotateGeoPoints(const TArray<FTAGeoPoint>& Points, double AngleDeg)
{
	using namespace TAComponentEditServicePrivate;
	const FTAGeoPoint C = Centroid(Points);
	const double LonScale = MetresPerDegLon(C.Lat);
	const double A = FMath::DegreesToRadians(AngleDeg);
	const double CosA = FMath::Cos(A);
	const double SinA = FMath::Sin(A);
	TArray<FTAGeoPoint> Out;
	Out.Reserve(Points.Num());
	for (const FTAGeoPoint& P : Points)
	{
		const double E = (P.Lon - C.Lon) * LonScale;
		const double N = (P.Lat - C.Lat) * MetresPerDegLat;
		// Clockwise seen from above (north up), like a positive UE yaw.
		const double E2 = E * CosA + N * SinA;
		const double N2 = -E * SinA + N * CosA;
		Out.Add({ C.Lat + N2 / MetresPerDegLat, C.Lon + E2 / LonScale, P.Alt });
	}
	return Out;
}

TArray<FTAGeoPoint> UTAComponentEditService::TranslateGeoPoints(const TArray<FTAGeoPoint>& Points, double EastM, double NorthM)
{
	using namespace TAComponentEditServicePrivate;
	const double LonScale = MetresPerDegLon(Centroid(Points).Lat);
	TArray<FTAGeoPoint> Out;
	Out.Reserve(Points.Num());
	for (const FTAGeoPoint& P : Points)
	{
		// Alt is kept; the scene re-samples the ground under the moved shape (lines / points snap, areas sit on it).
		Out.Add({ P.Lat + NorthM / MetresPerDegLat, P.Lon + EastM / LonScale, P.Alt });
	}
	return Out;
}

FVector2D UTAComponentEditService::GeoOffsetM(const FTAGeoPoint& A, const FTAGeoPoint& B)
{
	using namespace TAComponentEditServicePrivate;
	return FVector2D((B.Lon - A.Lon) * MetresPerDegLon(A.Lat), (B.Lat - A.Lat) * MetresPerDegLat);
}

float UTAComponentEditService::SnapAngle(float AngleDeg, float StepDeg)
{
	return StepDeg > 0.f ? FMath::RoundToFloat(AngleDeg / StepDeg) * StepDeg : AngleDeg;
}

bool UTAComponentEditService::AreEqual(const FTAPlacedComponent& A, const FTAPlacedComponent& B)
{
	return FTAPlacedComponent::StaticStruct()->CompareScriptStruct(&A, &B, PPF_None);
}

TArray<FTAComponentChange> UTAComponentEditService::DiffComponents(const TArray<FTAPlacedComponent>& Before,
	const TArray<FTAPlacedComponent>& After)
{
	TMap<FGuid, int32> BeforeIdx;
	TMap<FGuid, int32> AfterIdx;
	for (int32 i = 0; i < Before.Num(); ++i)
	{
		BeforeIdx.Add(Before[i].Id, i);
	}
	for (int32 i = 0; i < After.Num(); ++i)
	{
		AfterIdx.Add(After[i].Id, i);
	}

	TArray<FTAComponentChange> Changes;
	// Removed (ascending old index), then modified, then added (ascending new index).
	for (int32 i = 0; i < Before.Num(); ++i)
	{
		if (!AfterIdx.Contains(Before[i].Id))
		{
			FTAComponentChange& C = Changes.AddDefaulted_GetRef();
			C.Id = Before[i].Id;
			C.Before = Before[i];
			C.BeforeIndex = i;
		}
	}
	for (int32 i = 0; i < After.Num(); ++i)
	{
		if (const int32* Old = BeforeIdx.Find(After[i].Id))
		{
			if (!AreEqual(Before[*Old], After[i]))
			{
				FTAComponentChange& C = Changes.AddDefaulted_GetRef();
				C.Id = After[i].Id;
				C.Before = Before[*Old];
				C.After = After[i];
				C.BeforeIndex = *Old;
				C.AfterIndex = i;
			}
		}
	}
	for (int32 i = 0; i < After.Num(); ++i)
	{
		if (!BeforeIdx.Contains(After[i].Id))
		{
			FTAComponentChange& C = Changes.AddDefaulted_GetRef();
			C.Id = After[i].Id;
			C.After = After[i];
			C.AfterIndex = i;
		}
	}
	return Changes;
}

// ---------------------------------------------------------------------------------------------------------------
// Subsystem plumbing

void UTAComponentEditService::Deinitialize()
{
	if (UTAProjectSubsystem* Project = BoundProject.Get())
	{
		Project->OnProjectChanged.Remove(ProjectChangedHandle);
		Project->OnProjectLoaded.Remove(ProjectLoadedHandle);
	}
	ProjectChangedHandle.Reset();
	ProjectLoadedHandle.Reset();
	BoundProject.Reset();
	Super::Deinitialize();
}

void UTAComponentEditService::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	GetProjectSubsystem(); // record from the first edit on
}

TStatId UTAComponentEditService::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UTAComponentEditService, STATGROUP_Tickables);
}

UTAProjectSubsystem* UTAComponentEditService::GetProjectSubsystem()
{
	if (UTAProjectSubsystem* Bound = BoundProject.Get())
	{
		return Bound;
	}
	UWorld* World = GetWorld();
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	UTAProjectSubsystem* Project = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
	if (Project)
	{
		BoundProject = Project;
		ProjectChangedHandle = Project->OnProjectChanged.AddUObject(this, &UTAComponentEditService::HandleProjectChanged);
		// Load / New fire OnProjectLoaded, then the per-kind changes (Components included) in load order.
		ProjectLoadedHandle = Project->OnProjectLoaded.AddUObject(this, &UTAComponentEditService::HandleProjectLoaded);
		Snapshot = Project->GetProject().Components;
	}
	return Project;
}

UTAComponentService* UTAComponentEditService::GetComponentService() const
{
	UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UTAComponentService>() : nullptr;
}

const FTAPlacedComponent* UTAComponentEditService::FindComponent(const FGuid& Id)
{
	UTAProjectSubsystem* Project = GetProjectSubsystem();
	if (!Project || !Id.IsValid())
	{
		return nullptr;
	}
	return Project->GetProject().Components.FindByPredicate([&Id](const FTAPlacedComponent& C) { return C.Id == Id; });
}

void UTAComponentEditService::HandleProjectLoaded()
{
	// Card 39: the stack belongs to one loaded project. Drop the mode without writing anything back.
	const bool bHadMode = Mode != ETAComponentEditMode::None;
	Mode = ETAComponentEditMode::None;
	ModeTargetId.Invalidate();
	InteractionDepth = 0;
	bInteractionStepOpen = false;
	ClearSelection();
	ClearHistory(); // also re-takes the snapshot, so the Components broadcast that follows records nothing
	if (bHadMode)
	{
		OnModeChanged.Broadcast(Mode);
	}
}

void UTAComponentEditService::HandleProjectChanged(ETAChangeKind Kind)
{
	UTAProjectSubsystem* Project = BoundProject.Get();
	if (!Project)
	{
		return;
	}
	if (Kind == ETAChangeKind::ProjectLoaded)
	{
		HandleProjectLoaded();
		return;
	}
	if (Kind != ETAChangeKind::Components)
	{
		return;
	}
	const TArray<FTAPlacedComponent>& Now = Project->GetProject().Components;
	if (!bApplyingHistory)
	{
		RecordChanges(DiffComponents(Snapshot, Now));
	}
	Snapshot = Now;

	if (SelectedId.IsValid() && !FindComponent(SelectedId))
	{
		ClearSelection();
	}
	if (Mode != ETAComponentEditMode::None && !FindComponent(ModeTargetId))
	{
		EndMode();
	}
}

// ---------------------------------------------------------------------------------------------------------------
// Undo / redo

void UTAComponentEditService::RecordChanges(TArray<FTAComponentChange>&& Changes)
{
	if (Changes.Num() == 0)
	{
		return;
	}
	if (InteractionDepth > 0 && bInteractionStepOpen && UndoStack.Num() > 0)
	{
		TArray<FTAComponentChange>& Open = UndoStack.Last().Changes;
		for (FTAComponentChange& C : Changes)
		{
			const int32 Existing = Open.IndexOfByPredicate([&C](const FTAComponentChange& E) { return E.Id == C.Id; });
			if (Existing == INDEX_NONE)
			{
				Open.Add(MoveTemp(C));
				continue;
			}
			FTAComponentChange& E = Open[Existing];
			E.After = C.After;
			E.AfterIndex = C.AfterIndex;
			const bool bNoOp = (E.Before.IsSet() && E.After.IsSet() && AreEqual(E.Before.GetValue(), E.After.GetValue()))
				|| (!E.Before.IsSet() && !E.After.IsSet());
			if (bNoOp)
			{
				Open.RemoveAt(Existing);
			}
		}
	}
	else
	{
		FTAComponentUndoStep& Step = UndoStack.AddDefaulted_GetRef();
		Step.Changes = MoveTemp(Changes);
		bInteractionStepOpen = InteractionDepth > 0;
		if (UndoStack.Num() > MaxUndoSteps)
		{
			UndoStack.RemoveAt(0, UndoStack.Num() - MaxUndoSteps);
		}
	}
	RedoStack.Reset();
	OnHistoryChanged.Broadcast();
}

void UTAComponentEditService::BeginInteraction()
{
	GetProjectSubsystem();
	++InteractionDepth;
}

void UTAComponentEditService::EndInteraction()
{
	if (InteractionDepth <= 0)
	{
		return;
	}
	if (--InteractionDepth == 0)
	{
		if (bInteractionStepOpen && UndoStack.Num() > 0 && UndoStack.Last().Changes.Num() == 0)
		{
			UndoStack.Pop(); // a drag that ended where it started
		}
		bInteractionStepOpen = false;
		OnHistoryChanged.Broadcast();
	}
}

void UTAComponentEditService::ApplyStep(const FTAComponentUndoStep& Step, bool bForward)
{
	UTAProjectSubsystem* Project = GetProjectSubsystem();
	if (!Project)
	{
		return;
	}
	TGuardValue<bool> Guard(bApplyingHistory, true);

	// Forward: drop the deleted, apply the edits, insert the added (ascending index). Backward mirrors it.
	TArray<const FTAComponentChange*> Inserts;
	for (const FTAComponentChange& C : Step.Changes)
	{
		const TOptional<FTAPlacedComponent>& From = bForward ? C.Before : C.After;
		const TOptional<FTAPlacedComponent>& To = bForward ? C.After : C.Before;
		if (From.IsSet() && !To.IsSet())
		{
			Project->RemoveComponent(C.Id);
		}
	}
	for (const FTAComponentChange& C : Step.Changes)
	{
		const TOptional<FTAPlacedComponent>& From = bForward ? C.Before : C.After;
		const TOptional<FTAPlacedComponent>& To = bForward ? C.After : C.Before;
		if (From.IsSet() && To.IsSet())
		{
			Project->UpdateComponent(To.GetValue());
		}
		else if (!From.IsSet() && To.IsSet())
		{
			Inserts.Add(&C);
		}
	}
	Inserts.Sort([bForward](const FTAComponentChange& A, const FTAComponentChange& B)
	{
		return bForward ? A.AfterIndex < B.AfterIndex : A.BeforeIndex < B.BeforeIndex;
	});
	for (const FTAComponentChange* C : Inserts)
	{
		Project->InsertComponent(bForward ? C->AfterIndex : C->BeforeIndex, bForward ? C->After.GetValue() : C->Before.GetValue());
	}
	Snapshot = Project->GetProject().Components;
}

bool UTAComponentEditService::Undo()
{
	if (Mode != ETAComponentEditMode::None)
	{
		CancelMode();
		return true; // Ctrl+Z during a drag only cancels it
	}
	if (UndoStack.Num() == 0)
	{
		return false;
	}
	const FTAComponentUndoStep Step = UndoStack.Pop();
	ApplyStep(Step, false);
	RedoStack.Add(Step);
	OnHistoryChanged.Broadcast();
	return true;
}

bool UTAComponentEditService::Redo()
{
	if (Mode != ETAComponentEditMode::None || RedoStack.Num() == 0)
	{
		return false;
	}
	const FTAComponentUndoStep Step = RedoStack.Pop();
	ApplyStep(Step, true);
	UndoStack.Add(Step);
	OnHistoryChanged.Broadcast();
	return true;
}

void UTAComponentEditService::ClearHistory()
{
	UndoStack.Reset();
	RedoStack.Reset();
	bInteractionStepOpen = false;
	if (UTAProjectSubsystem* Project = GetProjectSubsystem())
	{
		Snapshot = Project->GetProject().Components;
	}
	OnHistoryChanged.Broadcast();
}

// ---------------------------------------------------------------------------------------------------------------
// Selection / focus / delete

bool UTAComponentEditService::Select(const FGuid& Id)
{
	if (!FindComponent(Id))
	{
		return false;
	}
	if (SelectedId != Id)
	{
		SelectedId = Id;
		if (const FTAPlacedComponent* Data = FindComponent(Id))
		{
			UE_LOG(LogTwinArchitect, Log, TEXT("Selected %s (%s)"), *Data->Name, *UEnum::GetValueAsString(Data->Type));
		}
		if (UTAComponentService* Components = GetComponentService())
		{
			Components->SetHighlightedId(Id);
		}
		OnSelectionChanged.Broadcast(SelectedId);
	}
	return true;
}

void UTAComponentEditService::ClearSelection()
{
	if (!SelectedId.IsValid())
	{
		return;
	}
	SelectedId.Invalidate();
	if (UTAComponentService* Components = GetComponentService())
	{
		Components->SetHighlightedId(FGuid());
	}
	OnSelectionChanged.Broadcast(SelectedId);
}

FGuid UTAComponentEditService::PickAlongRay(const FVector& Origin, const FVector& Direction) const
{
	const UWorld* World = GetWorld();
	const UTAComponentService* Components = GetComponentService();
	if (!World || !Components)
	{
		return FGuid();
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(TAComponentPick), true);
	FHitResult Hit;
	FGuid Id;
	if (World->LineTraceSingleByChannel(Hit, Origin, Origin + Direction.GetSafeNormal() * 10000000.0,
		TA_COMPONENT_TRACE_CHANNEL, Params) && Components->FindComponentIdFromHit(Hit, Id))
	{
		return Id;
	}
	return FGuid();
}

bool UTAComponentEditService::SelectAtScreen(const FVector2D& ScreenPos)
{
	const UWorld* World = GetWorld();
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	FVector Origin, Dir;
	if (!PC || !PC->DeprojectScreenPositionToWorld(ScreenPos.X, ScreenPos.Y, Origin, Dir))
	{
		return false;
	}
	const FGuid Hit = PickAlongRay(Origin, Dir);
	if (Hit.IsValid() && Select(Hit))
	{
		return true;
	}
	ClearSelection(); // clicking empty space deselects
	return false;
}

bool UTAComponentEditService::FocusComponent(const FGuid& Id)
{
	UTAComponentService* Components = GetComponentService();
	FBox Bounds(ForceInit);
	if (!Components || !FindComponent(Id) || !Components->GetComponentBounds(Id, Bounds))
	{
		return false;
	}
	Select(Id);
	const UWorld* World = GetWorld();
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (ATAMapPawn* Pawn = PC ? Cast<ATAMapPawn>(PC->GetPawn()) : nullptr)
	{
		Pawn->FrameBounds(Bounds);
	}
	return true;
}

bool UTAComponentEditService::DeleteComponent(const FGuid& Id)
{
	const FTAPlacedComponent* Data = FindComponent(Id);
	UTAProjectSubsystem* Project = GetProjectSubsystem();
	if (!Data || !Project)
	{
		return false;
	}
	if (Mode != ETAComponentEditMode::None)
	{
		CancelMode();
	}
	const FString Name = Data->Name;
	if (!Project->RemoveComponent(Id)) // -> recorded as one undo step
	{
		return false;
	}
	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UTAToastSubsystem* Toasts = GI->GetSubsystem<UTAToastSubsystem>())
			{
				Toasts->Show(FString::Printf(TEXT("Deleted %s — Undo (Ctrl+Z)"), *Name), ETAToastKind::Info, DeleteToastSeconds);
			}
		}
	}
	return true;
}

bool UTAComponentEditService::DeleteSelected()
{
	return SelectedId.IsValid() && DeleteComponent(SelectedId);
}

// ---------------------------------------------------------------------------------------------------------------
// Rotate / move

bool UTAComponentEditService::BeginMode(ETAComponentEditMode InMode, const FGuid& Id)
{
	const FTAPlacedComponent* Data = FindComponent(Id);
	if (!Data)
	{
		return false;
	}
	if (Mode != ETAComponentEditMode::None)
	{
		CancelMode();
		Data = FindComponent(Id);
		if (!Data)
		{
			return false;
		}
	}
	ModeStart = *Data;
	Select(Id);
	BeginInteraction();
	Mode = InMode;
	ModeTargetId = Id;
	bModeHasStartGeo = false;
	ModeStartMouse = FVector2D::ZeroVector;
	if (const UWorld* World = GetWorld())
	{
		if (const APlayerController* PC = World->GetFirstPlayerController())
		{
			PC->GetMousePosition(ModeStartMouse.X, ModeStartMouse.Y);
		}
	}
	OnModeChanged.Broadcast(Mode);
	return true;
}

bool UTAComponentEditService::BeginRotate(const FGuid& Id)
{
	return BeginMode(ETAComponentEditMode::Rotate, Id);
}

bool UTAComponentEditService::BeginMove(const FGuid& Id)
{
	return BeginMode(ETAComponentEditMode::Move, Id);
}

void UTAComponentEditService::ApplyPreview(const FTAPlacedComponent& Preview)
{
	if (UTAProjectSubsystem* Project = GetProjectSubsystem())
	{
		const FTAPlacedComponent* Current = FindComponent(Preview.Id);
		if (Current && !AreEqual(*Current, Preview))
		{
			Project->UpdateComponent(Preview);
		}
	}
}

void UTAComponentEditService::UpdateRotate(float AngleDeg)
{
	using namespace TAComponentEditServicePrivate;
	if (Mode != ETAComponentEditMode::Rotate)
	{
		return;
	}
	FTAPlacedComponent Preview = ModeStart;
	if (FTAPointComponentParts::IsPointType(Preview.Type) || Preview.Type == ETAComponentType::Model) // BT-52: a model turns about its own pivot
	{
		Preview.YawDeg = WrapDeg(ModeStart.YawDeg + AngleDeg);
	}
	else
	{
		Preview.Points = RotateGeoPoints(ModeStart.Points, AngleDeg);
	}
	ApplyPreview(Preview);
}

void UTAComponentEditService::UpdateMove(double EastM, double NorthM)
{
	if (Mode != ETAComponentEditMode::Move)
	{
		return;
	}
	FTAPlacedComponent Preview = ModeStart;
	Preview.Points = TranslateGeoPoints(ModeStart.Points, EastM, NorthM);
	ApplyPreview(Preview);
}

void UTAComponentEditService::EndMode()
{
	if (Mode == ETAComponentEditMode::None)
	{
		return;
	}
	Mode = ETAComponentEditMode::None;
	ModeTargetId.Invalidate();
	EndInteraction();
	OnModeChanged.Broadcast(Mode);
}

bool UTAComponentEditService::ConfirmMode()
{
	if (Mode == ETAComponentEditMode::None)
	{
		return false;
	}
	EndMode();
	return true;
}

void UTAComponentEditService::CancelMode()
{
	if (Mode == ETAComponentEditMode::None)
	{
		return;
	}
	ApplyPreview(ModeStart); // merges back to "no change", so the open step is dropped
	EndMode();
}

bool UTAComponentEditService::HandleEscape()
{
	if (Mode != ETAComponentEditMode::None)
	{
		CancelMode();
		return true;
	}
	if (SelectedId.IsValid())
	{
		ClearSelection();
		return true;
	}
	return false;
}

void UTAComponentEditService::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC || Mode == ETAComponentEditMode::None)
	{
		return;
	}
	FVector2D Mouse;
	if (!PC->GetMousePosition(Mouse.X, Mouse.Y))
	{
		return;
	}

	if (Mode == ETAComponentEditMode::Rotate)
	{
		float Angle = static_cast<float>(Mouse.X - ModeStartMouse.X) * RotateDegPerPixel;
		if (PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift))
		{
			Angle = SnapAngle(Angle, RotateSnapDeg);
		}
		UpdateRotate(Angle);
		return;
	}

	// Move: the ground under the cursor, ignoring our own scene, relative to where the move started.
	const UTAGeoSubsystem* Geo = World->GetSubsystem<UTAGeoSubsystem>();
	const UTAComponentService* Components = GetComponentService();
	FVector Origin, Dir;
	if (!Geo || !Geo->IsMapReady() || !Components || !PC->DeprojectScreenPositionToWorld(Mouse.X, Mouse.Y, Origin, Dir))
	{
		return;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(TAComponentMove), true);
	Params.AddIgnoredActors(Components->GetGroundIgnoreActors());
	FHitResult Hit;
	if (!World->LineTraceSingleByChannel(Hit, Origin, Origin + Dir * 10000000.0, ECC_Visibility, Params))
	{
		return;
	}
	const FTAGeoPoint Under = Geo->WorldToGeo(Hit.Location);
	if (!UTAGeoSubsystem::IsValidLatLon(Under.Lat, Under.Lon))
	{
		return;
	}
	if (!bModeHasStartGeo)
	{
		ModeStartGeo = Under;
		bModeHasStartGeo = true;
		return;
	}
	const FVector2D Offset = GeoOffsetM(ModeStartGeo, Under);
	UpdateMove(Offset.X, Offset.Y);
}
