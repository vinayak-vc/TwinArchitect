#pragma once

#include "CoreMinimal.h"
#include "UI/TAFriendlyError.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "TAToastSubsystem.generated.h"

UENUM(BlueprintType)
enum class ETAToastKind : uint8
{
	Info,
	Success,
	Warning,
	Error
};

USTRUCT(BlueprintType)
struct FTAToastItem
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|Toast")
	FGuid Id;

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|Toast")
	FString Text;

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|Toast")
	ETAToastKind Kind = ETAToastKind::Info;

	UPROPERTY(BlueprintReadOnly, Category = "TwinArchitect|Toast")
	float DurationSec = 3.5f;

	/** BT-139: the one fix button of a warning / error (none for info and success). */
	ETAToastFix Fix = ETAToastFix::None;
	FString FixLabel;
};

DECLARE_MULTICAST_DELEGATE(FTAOnToastsChanged);

/**
 * Toast notification queue subsystem (max 2 active toasts at once).
 */
UCLASS()
class TWINARCHITECT_API UTAToastSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxActiveToasts = 2;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Toast")
	FGuid Show(const FString& Text, ETAToastKind Kind = ETAToastKind::Info, float DurationSec = 3.5f);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Toast")
	void Dismiss(const FGuid& ToastId);

	/** BT-139: runs the toast's fix (the handler is set by the player controller) and dismisses it. False when the toast is gone or has no fix. */
	bool RequestFix(const FGuid& ToastId);
	TFunction<void(ETAToastFix)> FixHandler;

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Toast")
	const TArray<FTAToastItem>& GetActiveToasts() const { return ActiveToasts; }

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Toast")
	int32 GetPendingCount() const { return PendingQueue.Num(); }

	static void EnsureStringTableRegistered();

	FTAOnToastsChanged OnToastsChanged;

private:
	void PromoteFromQueue();
	void ScheduleAutoDismiss(const FTAToastItem& Item);

	TArray<FTAToastItem> ActiveToasts;
	TArray<FTAToastItem> PendingQueue;
	TMap<FGuid, FTimerHandle> DismissTimers;
};
