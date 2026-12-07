#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Rules/TARuleActions.h"
#include "Rules/TARuleEngine.h"
#include "Rules/TARuleFeeds.h"
#include "Rules/TAUseCaseBlueprints.h"
#include "Rules/TAUseCaseDesigner.h"
#include "TARuleSubsystem.generated.h"

/**
 * G2: the running app's owner of the rule engine. It holds the engine, the SYNTHETIC (SYN) feeds and their history, the advisory queue
 * and ONE designer model that the Use Case Designer screen edits. Once a second of simulated time it records every feed and steps the
 * engine, so DEPLOYED use cases really evaluate while the app runs. The project is the saved truth: use cases are loaded from it on
 * project load and written back whenever the engine or the designer changes them.
 *
 * The action sink is the app's own: alerts become toasts, work orders go into the project, "mail" is a log line (the app has no MailSocket
 * client yet), and Run simulation is refused (the flood model is not callable from rules yet).
 * Demo helpers: SetDemoSpeed (simulated seconds per real second) and ForceSurge (pushes the flood feeds over their thresholds).
 */
UCLASS()
class TWINARCHITECT_API UTARuleSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UTARuleSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return !IsTemplate() && bRunning; }

	FTARuleEngine& GetEngine() { return *Engine; }
	const TSharedRef<FTARuleEngine>& GetEngineRef() const { return Engine; }
	const TSharedRef<FTAFeedHistory>& GetFeeds() const { return Feeds; }
	FTAUseCaseDesigner& GetDesigner() { return Designer; }
	FTAAdvisoryQueue& GetAdvisories() { return *Advisories; }
	const TArray<FTABlueprint>& GetBlueprints() const { return Blueprints; }
	/** Work orders of the open project (for the Deploy & Monitor tab). */
	TArray<FTAWorkOrder> GetWorkOrders() const;
	/** The deploy-to district's display name; "West Bay District - Doha" for the demo district id. */
	static FString DistrictDisplayName(const FString& DistrictId);

	/** Loads the project's use cases into the engine (project load). */
	void ReloadFromProject();
	/** Writes the engine's / designer's copy of a use case into the project (it is the saved truth). */
	void SaveToProject(const FTAUseCaseDef& UseCase);

	void SetDemoSpeed(double SimSecondsPerRealSecond) { DemoSpeed = FMath::Clamp(SimSecondsPerRealSecond, 0.0, 600.0); }
	double GetDemoSpeed() const { return DemoSpeed; }
	/** Forces the flood feeds over their thresholds for the given simulated minutes (for demos and tests). */
	void ForceSurge(double Minutes = 3.0);
	FDateTime GetSimNowUtc() const { return SimNow; }
	double GetLocalOffsetHours() const { return LocalOffsetHours; }
	/** One simulated second: records the feeds and steps the engine. Public for tests. */
	void StepOneSecond();

private:
	class FAppSink;
	void RecordFeeds();

	TSharedRef<FTARuleEngine> Engine = MakeShared<FTARuleEngine>();
	TSharedRef<FTAFeedHistory> Feeds = MakeShared<FTAFeedHistory>();
	TSharedRef<FTAAdvisoryQueue> Advisories = MakeShared<FTAAdvisoryQueue>();
	TSharedPtr<FAppSink> Sink;
	FTAUseCaseDesigner Designer;
	TArray<FTABlueprint> Blueprints;
	FDateTime SimNow;
	double Carry = 0.0;
	double LocalOffsetHours = 3.0;
	double DemoSpeed = 1.0;
	FDateTime SurgeUntil;
	bool bRunning = true;
	FDelegateHandle LoadedHandle;
};
