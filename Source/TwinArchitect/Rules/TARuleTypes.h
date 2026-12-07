#pragma once

#include "CoreMinimal.h"
#include "TARuleTypes.generated.h"

/**
 * G2-00 (BT-95): the rule model v2 of the Use Case Designer. A use case reads WHEN <trigger> IF <conditions> THEN <actions>.
 * Saved with the project (schema v3). No secrets, no phone numbers or e-mail addresses: a team is only a NAME here.
 */
UENUM(BlueprintType)
enum class ETARuleTriggerKind : uint8 { SensorThreshold, Schedule, SystemEvent, Manual };

UENUM(BlueprintType)
enum class ETARuleOperator : uint8 { RisesAbove, FallsBelow, Crosses, IsAbove, IsBelow, Equals, Between, RiseInWindow };

UENUM(BlueprintType)
enum class ETAConditionLogic : uint8 { Any /*OR*/, All /*AND*/ };

UENUM(BlueprintType)
enum class ETARuleActionKind : uint8 { SendAlert, RaiseWorkOrder, NotifyTeam, RunSimulation, UpdateDashboard, SendControlCommand, PublicAdvisory };

UENUM(BlueprintType)
enum class ETAUseCaseStatus : uint8 { Draft, Deployed, Paused };

UENUM(BlueprintType)
enum class ETAScheduleKind : uint8 { EveryNMinutes, DailyAt };

UENUM(BlueprintType)
enum class ETAWorkOrderStatus : uint8 { Open, InProgress, Done };

USTRUCT(BlueprintType)
struct FTARuleTrigger
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	ETARuleTriggerKind Kind = ETARuleTriggerKind::SensorThreshold;
	/** The sensor / feed id, e.g. "wl_corniche". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FString SourceId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	ETARuleOperator Operator = ETARuleOperator::RisesAbove;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	double Value = 0.0;
	/** Upper bound for Between. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	double Value2 = 0.0;
	/** Display only, copied from the source. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FString Unit;
	/** RiseInWindow only (1..180). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	int32 WindowMin = 30;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	ETAScheduleKind ScheduleKind = ETAScheduleKind::EveryNMinutes;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	int32 EveryMin = 15;
	/** "HH:MM", project local time. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FString DailyAt = TEXT("05:00");
	/** SystemEvent, e.g. flood.sim.complete */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FName EventName;
};

USTRUCT(BlueprintType)
struct FTARuleCondition
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FString SourceId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	ETARuleOperator Operator = ETARuleOperator::IsAbove;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	double Value = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	double Value2 = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FString Unit;
};

USTRUCT(BlueprintType)
struct FTAConditionGroup
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	ETAConditionLogic Logic = ETAConditionLogic::Any;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	TArray<FTARuleCondition> Conditions;
};

USTRUCT(BlueprintType)
struct FTARuleAction
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FGuid Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	ETARuleActionKind Kind = ETARuleActionKind::SendAlert;
	/** Per-kind parameters (severity, team NAME, rainfallMm, ...). Never a phone number, e-mail address or secret. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	TMap<FString, FString> Params;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	bool bStopOnFailure = false;
};

USTRUCT(BlueprintType)
struct FTATargetKpi
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FString Label;
	/** A declared goal, not a measurement. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FString Target;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FString Unit;
	/** Optional: a measured value the app can show under the target ("sensorUptime", "agenciesAlerted"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FName MeasureKey;
};

USTRUCT(BlueprintType)
struct FTAUseCaseDef
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FGuid Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FString Sector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FString DeployToDistrictId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FString Objective;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FName BlueprintId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FTARuleTrigger Trigger;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FTAConditionGroup Conditions;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	TArray<FTARuleAction> Actions;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	TArray<FTATargetKpi> TargetKpis;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	ETAUseCaseStatus Status = ETAUseCaseStatus::Draft;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	int32 Version = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	int32 CooldownMin = 10;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FDateTime DeployedUtc;
	/** The FTAUseCaseDef JSON at the last deploy (used by "Revert to deployed"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FString DeployedSnapshotJson;
};

USTRUCT(BlueprintType)
struct FTAWorkOrder
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FGuid Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FGuid UseCaseId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FString Title;
	/** A crew NAME from the simple crew list. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FString Crew;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FString Priority;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	double Lat = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	double Lon = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	ETAWorkOrderStatus Status = ETAWorkOrderStatus::Open;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Rules")
	FDateTime CreatedUtc;
};
