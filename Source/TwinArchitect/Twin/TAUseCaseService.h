#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Twin/TAUseCaseFlow.h"
#include "UI/TAStepCardWidget.h"
#include "TAUseCaseService.generated.h"

class ATASensorPinActor;
class UTADepthLabelWidget;

/**
 * The flood use-case wizard in the world (BT-70, BT-71, BT-73). Holds the flow (Build, View sensors, Configure, Simulate, Decide), the five
 * showcase sensors with their SIMULATED live values and pins on the map, the trigger watch meter, and the step card.
 *
 * Console: ta.flow open | close | sensor <1-5> | watch <1-5> | threshold <cm> <min> | next | back | speed <1|10|30|60> | reset | status.
 * Opens by itself for a project made from the flood template (and when such a project is opened again).
 */
UCLASS()
class TWINARCHITECT_API UTAUseCaseService : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override { return bOpen && !IsTemplate(); }
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UTAUseCaseService, STATGROUP_Tickables); }
	virtual void Deinitialize() override;

	/** Starts the wizard for a project: resumes its saved step and switched-on sensors. False (OutError says why) when the data is missing. */
	bool Open(const FString& ProjectId, FString* OutError = nullptr);
	void Close();
	bool IsOpen() const { return bOpen; }

	const FTAUseCaseFlow& GetFlow() const { return Flow; }
	const TArray<FTAWizardSensor>& GetSensors() const { return Sensors; }
	const FTAWatchMeter& GetMeter() const { return Meter; }
	float GetLiveMinute() const { return LiveMinute; }
	int32 GetPinCount() const { return Pins.Num(); }
	ATASensorPinActor* GetPin(int32 SensorIndex) const;

	void SetSensorEnabled(int32 Index, bool bOn);
	void ToggleSensor(int32 Index);
	void SetWatched(int32 Index);
	/** Changes the trigger (undoable in the Use Case Designer later); resets the meter. The error text is empty when accepted. */
	FString ApplyThreshold(float ThresholdCm, float WindowMin);
	bool Advance();
	/** BT-74: opens the Use Case Designer (when one is registered) and remembers to come back to this card. */
	bool OpenDesigner();
	/** Brings the step card back (after the designer closes). Does nothing without a card (headless). */
	void ShowWizardCard();
	int32 GetCardShowCount() const { return CardShowCount; }
	void Back();
	/** Back to the Build step with every sensor off and the live clock at its start. */
	void ResetFlow();
	/** Minutes of storm time per real second: 1, 10, 30 or 60 (the nearest allowed value). */
	void SetDemoSpeed(float MinPerSec);
	float GetDemoSpeed() const { return DemoSpeed; }

	/** The simulated value of sensor i right now (in its unit). */
	float GetSensorValue(int32 Index) const;
	FTAStepCardModel BuildCardModel() const;
	UTAStepCardWidget* GetCard() const { return Card.Get(); }
	FString DescribeStatus() const;

	/** Advances the live clock and the meter by real seconds (Tick calls this; tests call it directly). */
	void TickLive(float DeltaSeconds);
	/** Tests: no map, no actors, no widgets, no toasts. */
	void SetHeadlessForTest() { bHeadless = true; }

private:
	bool EnsureData(FString* OutError);
	int32 ResolveWatched() const;
	void ApplyWatchState();
	void SpawnPin(int32 Index);
	void DespawnPin(int32 Index);
	void Persist() const;
	void PushToCard();
	void UpdateScreenLabels();
	void EnterStep();
	double GroundAlt(double Lat, double Lon) const;
	void Notify(const FString& Text) const;

	TSharedPtr<FTATwinDataset> Data;
	TArray<FTAWizardSensor> Sensors;
	FTAScenario Scenario;
	FTAUseCaseFlow Flow;
	FTAWatchMeter Meter;
	FString ProjectId;
	bool bOpen = false;
	bool bHeadless = false;
	float LiveMinute = FTALiveFeed::StartMinute;
	float DemoSpeed = 1.f;
	float SinceSample = 0.f;
	float SinceLabels = 0.f;
	bool bBreachAnnounced = false;
	int32 CardShowCount = 0;
	TMap<int32, TWeakObjectPtr<ATASensorPinActor>> Pins;

	UPROPERTY(Transient) TWeakObjectPtr<UTAStepCardWidget> Card;
	UPROPERTY(Transient) TWeakObjectPtr<UTADepthLabelWidget> Labels;
};
