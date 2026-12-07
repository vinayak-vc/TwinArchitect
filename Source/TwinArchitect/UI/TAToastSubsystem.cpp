#include "UI/TAToastSubsystem.h"
#include "Core/TALog.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "HAL/IConsoleManager.h"
#include "Internationalization/StringTable.h"
#include "Internationalization/StringTableCore.h"
#include "Internationalization/StringTableRegistry.h"
#include "TimerManager.h"

static FAutoConsoleCommand GCmdTAToast(
	TEXT("ta.toast"),
	TEXT("Show a Twin Architect toast notification: ta.toast <message>"),
	FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& Args)
	{
		if (!GEngine)
		{
			return;
		}
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			if (Ctx.World() && Ctx.World()->IsGameWorld())
			{
				if (UGameInstance* GI = Ctx.World()->GetGameInstance())
				{
					if (UTAToastSubsystem* Sub = GI->GetSubsystem<UTAToastSubsystem>())
					{
						const FString Msg = Args.Num() > 0 ? FString::Join(Args, TEXT(" ")) : TEXT("hello");
						Sub->Show(Msg, ETAToastKind::Info, 3.5f);
						return;
					}
				}
			}
		}
	}));

void UTAToastSubsystem::EnsureStringTableRegistered()
{
	if (!FStringTableRegistry::Get().FindStringTable(TEXT("ST_TwinArchitect")))
	{
		LOCTABLE_NEW("ST_TwinArchitect", "TwinArchitect");
		LOCTABLE_SETSTRING("ST_TwinArchitect", "BuildSiteSet", "Build site set → {lat}, {lon}. Now press \"Build with AI\".");
		LOCTABLE_SETSTRING("ST_TwinArchitect", "AiStructureBuilt", "AI structure built — {floors} floors · {form}. Click a floor for its plan.");
		LOCTABLE_SETSTRING("ST_TwinArchitect", "AddedComponent", "Added {type} — tune it under \"Placed components\".");
		LOCTABLE_SETSTRING("ST_TwinArchitect", "ProjectSaved", "Project saved");
		LOCTABLE_SETSTRING("ST_TwinArchitect", "AiOfflineFallback", "AI offline — built the default 18-storey twin tower.");
	}
}

void UTAToastSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	EnsureStringTableRegistered();
}

void UTAToastSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		FTimerManager& TM = World->GetTimerManager();
		for (auto& Pair : DismissTimers)
		{
			TM.ClearTimer(Pair.Value);
		}
	}
	DismissTimers.Empty();
	Super::Deinitialize();
}

void UTAToastSubsystem::ScheduleAutoDismiss(const FTAToastItem& Item)
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld())
	{
		return;
	}
	FTimerHandle Handle;
	const FGuid ToastId = Item.Id;
	World->GetTimerManager().SetTimer(
		Handle,
		FTimerDelegate::CreateWeakLambda(this, [this, ToastId]()
		{
			Dismiss(ToastId);
		}),
		Item.DurationSec,
		false);
	DismissTimers.Add(ToastId, Handle);
}

FGuid UTAToastSubsystem::Show(const FString& Text, ETAToastKind Kind, float DurationSec)
{
	// BT-139: warnings and errors are shown in plain words with at most one fix button; the original goes to the log, redacted.
	FTAFriendlyError Friendly;
	Friendly.Text = Text;
	if (Kind == ETAToastKind::Warning || Kind == ETAToastKind::Error)
	{
		Friendly = FTAFriendlyError::Translate(Text, Kind == ETAToastKind::Error);
		UE_LOG(LogTwinArchitect, Log, TEXT("Toast [%d]: %s"), static_cast<int32>(Kind), *FTAFriendlyError::Redact(Text));
	}
	else
	{
		UE_LOG(LogTwinArchitect, Verbose, TEXT("Toast [%d]: %s"), static_cast<int32>(Kind), *Text);
	}

	FTAToastItem Item;
	Item.Id = FGuid::NewGuid();
	Item.Text = Friendly.Text;
	Item.Fix = Friendly.Fix;
	Item.FixLabel = Friendly.FixLabel;
	Item.Kind = Kind;
	Item.DurationSec = FMath::Max(0.5f, DurationSec);

	if (ActiveToasts.Num() < MaxActiveToasts)
	{
		ActiveToasts.Add(Item);
		ScheduleAutoDismiss(Item);
	}
	else
	{
		PendingQueue.Add(Item);
	}

	OnToastsChanged.Broadcast();
	return Item.Id;
}

bool UTAToastSubsystem::RequestFix(const FGuid& ToastId)
{
	const FTAToastItem* Found = ActiveToasts.FindByPredicate([&ToastId](const FTAToastItem& I) { return I.Id == ToastId; });
	if (!Found) { Found = PendingQueue.FindByPredicate([&ToastId](const FTAToastItem& I) { return I.Id == ToastId; }); }
	if (!Found || Found->Fix == ETAToastFix::None) { return false; }
	const ETAToastFix Fix = Found->Fix;
	Dismiss(ToastId);
	if (FixHandler) { FixHandler(Fix); }
	return true;
}

void UTAToastSubsystem::Dismiss(const FGuid& ToastId)
{
	if (FTimerHandle* Handle = DismissTimers.Find(ToastId))
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(*Handle);
		}
		DismissTimers.Remove(ToastId);
	}

	const int32 Removed = ActiveToasts.RemoveAll([&ToastId](const FTAToastItem& Item)
	{
		return Item.Id == ToastId;
	});

	if (Removed > 0)
	{
		PromoteFromQueue();
		OnToastsChanged.Broadcast();
	}
}

void UTAToastSubsystem::PromoteFromQueue()
{
	while (ActiveToasts.Num() < MaxActiveToasts && PendingQueue.Num() > 0)
	{
		const FTAToastItem Next = PendingQueue[0];
		PendingQueue.RemoveAt(0);
		ActiveToasts.Add(Next);
		ScheduleAutoDismiss(Next);
	}
}
