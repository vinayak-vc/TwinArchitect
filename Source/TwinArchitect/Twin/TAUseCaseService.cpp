#include "Twin/TAUseCaseService.h"
#include "Twin/TADesignerLink.h"
#include "Camera/TAMapPawn.h"
#include "Core/TAConsoleHome.h"
#include "Core/TALog.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Geo/TAElevationService.h"
#include "Geo/TAGeoSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Twin/TASensorPinActor.h"
#include "Twin/TATwinSimService.h"
#include "UI/TADepthLabelWidget.h"
#include "UI/TAToastSubsystem.h"

void UTAUseCaseService::Deinitialize()
{
	if (UTAStepCardWidget* C = Card.Get()) { C->RemoveFromParent(); }
	if (UTADepthLabelWidget* L = Labels.Get()) { L->RemoveFromParent(); }
	Super::Deinitialize();
}

bool UTAUseCaseService::EnsureData(FString* OutError)
{
	if (Data.IsValid() && Sensors.Num() > 0)
	{
		return true;
	}
	FString Error;
	TSharedPtr<FTATwinDataset> Loaded = MakeShared<FTATwinDataset>();
	if (!FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), *Loaded, Error))
	{
		if (OutError) { *OutError = Error; }
		return false;
	}
	const FTASensorRegistry Registry = FTASensorRegistry::MakeDefault(*Loaded);
	TArray<FTAWizardSensor> Picked = FTALiveFeed::PickShowcase(Registry);
	if (Picked.Num() == 0)
	{
		if (OutError) { *OutError = TEXT("The data has no sensors."); }
		return false;
	}
	Data = Loaded;
	Sensors = MoveTemp(Picked);
	Scenario = FTAScenarios::MakeDohaFlashFlood();
	return true;
}

double UTAUseCaseService::GroundAlt(double Lat, double Lon) const
{
	if (const UTAElevationService* E = GetWorld() ? GetWorld()->GetSubsystem<UTAElevationService>() : nullptr)
	{
		double A = 0.0;
		if (E->TryGetGroundAlt(Lat, Lon, A)) { return A; }
	}
	return 0.0;
}

void UTAUseCaseService::Notify(const FString& Text) const
{
	if (bHeadless || !GetWorld()) { return; }
	if (UGameInstance* GI = GetWorld()->GetGameInstance())
	{
		if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>()) { Toast->Show(Text, ETAToastKind::Info, 3.5f); }
	}
}

bool UTAUseCaseService::Open(const FString& InProjectId, FString* OutError)
{
	if (!EnsureData(OutError))
	{
		return false;
	}
	// A different project: forget the previous one's pins and state first.
	if (bOpen && ProjectId != InProjectId) { Close(); }
	ProjectId = InProjectId;
	Flow = FTAUseCaseFlow();
	if (!FTAUseCaseFlow::Load(ProjectId, Flow))
	{
		Flow = FTAUseCaseFlow();
	}
	LiveMinute = FTALiveFeed::StartMinute;
	SinceSample = 0.f;
	bBreachAnnounced = false;
	Meter.SetArmed(false);
	{
		FString E;
		Meter.SetThreshold(Flow.ThresholdCm, Flow.WindowMin, &E);
	}
	bOpen = true;
	for (const int32 I : Flow.EnabledSensors) { if (Sensors.IsValidIndex(I)) { SpawnPin(I); } }
	ApplyWatchState();
	if (!bHeadless && GetWorld())
	{
		APlayerController* PC = GetWorld()->GetFirstPlayerController();
		if (!Card.IsValid() && PC)
		{
			if (UTAStepCardWidget* C = CreateWidget<UTAStepCardWidget>(PC, UTAStepCardWidget::StaticClass()))
			{
				C->OnToggleSensor = [this](int32 I) { ToggleSensor(I); };
				C->OnWatchChosen = [this](int32 I) { SetWatched(I); };
				C->OnCta = [this]() { Advance(); };
				C->OnClose = [this]() { /* closing the card keeps the wizard and the pins; ta.flow open brings it back */ };
				C->OnApplyThreshold = [this](float V, float W) { return ApplyThreshold(V, W); };
				C->OnOpenDesigner = [this]() { OpenDesigner(); };
				C->AddToViewport(140);
				C->SetAnchorsInViewport(FAnchors(1.f, 0.f, 1.f, 0.f));
				C->SetAlignmentInViewport(FVector2D(1.f, 0.f));
				C->SetPositionInViewport(FVector2D(-16.f, 64.f), false);
				Card = C;
			}
		}
		if (!Labels.IsValid() && PC)
		{
			if (UTADepthLabelWidget* L = CreateWidget<UTADepthLabelWidget>(PC, UTADepthLabelWidget::StaticClass()))
			{
				L->AddToViewport(118);
				Labels = L;
			}
		}
	}
	EnterStep();
	PushToCard();
	return true;
}

void UTAUseCaseService::Close()
{
	if (!bOpen) { return; }
	Persist();
	bOpen = false;
	for (const TPair<int32, TWeakObjectPtr<ATASensorPinActor>>& P : Pins) { if (ATASensorPinActor* A = P.Value.Get()) { A->Destroy(); } }
	Pins.Reset();
	if (UTAStepCardWidget* C = Card.Get())
	{
		C->OnClose = nullptr; // no callback loop
		C->HideCard();
		C->OnClose = [this]() {};
	}
	if (UTADepthLabelWidget* L = Labels.Get()) { L->PresentSensorLabels({}); }
}

ATASensorPinActor* UTAUseCaseService::GetPin(int32 SensorIndex) const
{
	const TWeakObjectPtr<ATASensorPinActor>* P = Pins.Find(SensorIndex);
	return P ? P->Get() : nullptr;
}

void UTAUseCaseService::SpawnPin(int32 Index)
{
	if (Pins.Contains(Index) || !Sensors.IsValidIndex(Index)) { return; }
	TWeakObjectPtr<ATASensorPinActor> Pin;
	if (!bHeadless && GetWorld())
	{
		if (UTAGeoSubsystem* Geo = GetWorld()->GetSubsystem<UTAGeoSubsystem>())
		{
			if (Geo->IsMapReady())
			{
				const FTAWizardSensor& S = Sensors[Index];
				FActorSpawnParameters Params;
				Params.ObjectFlags |= RF_Transient;
				const FVector At = Geo->GeoToWorld(FTAGeoPoint{ S.Point.Lat, S.Point.Lon, GroundAlt(S.Point.Lat, S.Point.Lon) });
				if (ATASensorPinActor* A = GetWorld()->SpawnActor<ATASensorPinActor>(At, FRotator::ZeroRotator, Params))
				{
					A->SetBaseColour(S.Colour);
					A->PlaySpawnPulse();
					Pin = A;
				}
			}
		}
	}
	Pins.Add(Index, Pin);
}

void UTAUseCaseService::DespawnPin(int32 Index)
{
	if (TWeakObjectPtr<ATASensorPinActor>* P = Pins.Find(Index))
	{
		if (ATASensorPinActor* A = P->Get()) { A->Destroy(); }
		Pins.Remove(Index);
	}
}

void UTAUseCaseService::SetSensorEnabled(int32 Index, bool bOn)
{
	if (!bOpen || !Sensors.IsValidIndex(Index)) { return; }
	if (bOn == Flow.EnabledSensors.Contains(Index)) { return; }
	if (bOn)
	{
		Flow.EnabledSensors.Add(Index);
		SpawnPin(Index);
		// Fly to the sensor (1.2 s), keeping the camera's own heading, pitch and distance.
		if (!bHeadless && GetWorld())
		{
			APlayerController* PC = GetWorld()->GetFirstPlayerController();
			if (ATAMapPawn* Pawn = PC ? Cast<ATAMapPawn>(PC->GetPawn()) : nullptr)
			{
				FVector Target; float H = 0.f, P = 0.f, D = 0.f;
				Pawn->GetPose(Target, H, P, D);
				Pawn->FlyTo(Sensors[Index].Point, D, H, P, 1.2f);
			}
		}
		Notify(FString::Printf(TEXT("%s sensor online."), *Sensors[Index].Name));
	}
	else
	{
		Flow.EnabledSensors.Remove(Index);
		DespawnPin(Index);
	}
	ApplyWatchState();
	Persist();
	PushToCard();
}

void UTAUseCaseService::ToggleSensor(int32 Index)
{
	SetSensorEnabled(Index, !Flow.EnabledSensors.Contains(Index));
}

int32 UTAUseCaseService::ResolveWatched() const
{
	auto Ok = [this](int32 I) { return Sensors.IsValidIndex(I) && Flow.EnabledSensors.Contains(I) && Sensors[I].Type == ETASensorType::WaterLevel; };
	if (Ok(Flow.WatchedSensor)) { return Flow.WatchedSensor; }
	for (int32 I = 0; I < Sensors.Num(); ++I) { if (Ok(I)) { return I; } }
	return INDEX_NONE;
}

void UTAUseCaseService::SetWatched(int32 Index)
{
	if (!bOpen || !Sensors.IsValidIndex(Index) || !Flow.EnabledSensors.Contains(Index) || Sensors[Index].Type != ETASensorType::WaterLevel) { return; }
	Flow.WatchedSensor = Index;
	Meter.Reset();
	Flow.bBreached = false;
	bBreachAnnounced = false;
	ApplyWatchState();
	Persist();
	PushToCard();
}

void UTAUseCaseService::ApplyWatchState()
{
	const int32 W = ResolveWatched();
	const bool bArmed = W != INDEX_NONE;
	if (Meter.IsArmed() != bArmed)
	{
		Meter.SetArmed(bArmed);
		Flow.bBreached = false;
		bBreachAnnounced = false;
	}
	for (const TPair<int32, TWeakObjectPtr<ATASensorPinActor>>& P : Pins)
	{
		if (ATASensorPinActor* A = P.Value.Get()) { A->SetBreached(Meter.GetState() == ETAWatchState::Breached && P.Key == W); }
	}
}

FString UTAUseCaseService::ApplyThreshold(float ThresholdCm, float WindowMin)
{
	FString Error;
	if (!Meter.SetThreshold(ThresholdCm, WindowMin, &Error))
	{
		return Error;
	}
	Flow.ThresholdCm = ThresholdCm;
	Flow.WindowMin = WindowMin;
	Flow.bBreached = false;
	bBreachAnnounced = false;
	ApplyWatchState();
	Persist();
	PushToCard();
	return FString();
}

bool UTAUseCaseService::Advance()
{
	if (!bOpen || !Flow.Advance())
	{
		return false;
	}
	EnterStep();
	Persist();
	PushToCard();
	return true;
}

void UTAUseCaseService::Back()
{
	if (!bOpen) { return; }
	Flow.Back();
	EnterStep();
	Persist();
	PushToCard();
}

void UTAUseCaseService::EnterStep()
{
	// The later steps hand over to the flood simulation's own cards; the pins and their labels stay on the map.
	const bool bHandOver = Flow.Step == ETAFlowStep::Simulate || Flow.Step == ETAFlowStep::Decide;
	if (!bHeadless && GetWorld())
	{
		if (UTAStepCardWidget* C = Card.Get())
		{
			if (bHandOver) { C->OnClose = nullptr; C->HideCard(); C->OnClose = [this]() {}; }
			else if (!C->IsShowing()) { C->ShowCard(); }
		}
		if (UTATwinSimService* Sim = GetWorld()->GetSubsystem<UTATwinSimService>())
		{
			FString E;
			if (Flow.Step == ETAFlowStep::Simulate) { Sim->Restart(); Sim->Play(&E); }
			else if (Flow.Step == ETAFlowStep::Decide) { Sim->OpenDecide(); }
		}
	}
}

void UTAUseCaseService::ResetFlow()
{
	for (const int32 I : TArray<int32>(Flow.EnabledSensors.Array())) { DespawnPin(I); }
	Flow = FTAUseCaseFlow();
	Meter.SetArmed(false);
	{ FString E; Meter.SetThreshold(Flow.ThresholdCm, Flow.WindowMin, &E); }
	LiveMinute = FTALiveFeed::StartMinute;
	bBreachAnnounced = false;
	Persist();
	EnterStep();
	PushToCard();
}

void UTAUseCaseService::SetDemoSpeed(float MinPerSec)
{
	static const float Allowed[] = { 1.f, 10.f, 30.f, 60.f };
	float Best = Allowed[0];
	for (const float A : Allowed) { if (FMath::Abs(A - MinPerSec) < FMath::Abs(Best - MinPerSec)) { Best = A; } }
	DemoSpeed = Best;
}

void UTAUseCaseService::Persist() const
{
	if (!bHeadless && !ProjectId.IsEmpty())
	{
		Flow.Save(ProjectId);
	}
}

float UTAUseCaseService::GetSensorValue(int32 Index) const
{
	return Sensors.IsValidIndex(Index) ? FTALiveFeed::Value(Sensors[Index], Scenario, LiveMinute) : 0.f;
}

void UTAUseCaseService::TickLive(float DeltaSeconds)
{
	if (!bOpen || !(DeltaSeconds > 0.f))
	{
		return;
	}
	const float Dt = FMath::Min(DeltaSeconds, 1.f);
	// Past the end of the storm the clock stops (nothing more to watch).
	LiveMinute = FMath::Min(LiveMinute + Dt * DemoSpeed, Scenario.DurationMin);
	SinceSample += Dt;
	bool bChanged = false;
	// One reading per second of real time. At the fast demo speeds (up to 60 storm minutes a second) one reading can span many minutes of
	// storm, so the meter is fed at 1-minute steps in between to keep the rise window honest.
	if (SinceSample >= 1.f)
	{
		SinceSample = 0.f;
		const int32 W = ResolveWatched();
		if (W != INDEX_NONE && Meter.IsArmed())
		{
			const float From = FMath::Max(FTALiveFeed::StartMinute, LiveMinute - DemoSpeed);
			for (float T = From; T <= LiveMinute + 0.001f; T += 1.f)
			{
				Meter.Feed(T, FTALiveFeed::WaterLevelCm(Scenario, T, Sensors[W].BiasCm));
			}
			if (Meter.GetState() == ETAWatchState::Breached && !Flow.bBreached)
			{
				Flow.bBreached = true;
				if (!bBreachAnnounced)
				{
					bBreachAnnounced = true;
					Notify(FString::Printf(TEXT("%s: threshold breached - ready to run (simulated)"), *Sensors[W].Name));
				}
				ApplyWatchState();
			}
		}
		bChanged = true;
	}
	if (bChanged) { PushToCard(); }
	SinceLabels += Dt;
	if (SinceLabels >= 0.1f) { SinceLabels = 0.f; UpdateScreenLabels(); }
}

void UTAUseCaseService::Tick(float DeltaTime)
{
	TickLive(DeltaTime);
}

void UTAUseCaseService::UpdateScreenLabels()
{
	UTADepthLabelWidget* L = Labels.Get();
	APlayerController* PC = (!bHeadless && GetWorld()) ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!L || !PC) { return; }
	int32 SizeX = 0, SizeY = 0;
	PC->GetViewportSize(SizeX, SizeY);
	const float Scale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(PC), 0.1f);
	TArray<FTASensorLabel> Out;
	for (const TPair<int32, TWeakObjectPtr<ATASensorPinActor>>& P : Pins)
	{
		const ATASensorPinActor* A = P.Value.Get();
		if (!A || !Sensors.IsValidIndex(P.Key)) { continue; }
		FVector2D Px;
		if (!PC->ProjectWorldLocationToScreen(A->GetActorLocation() + FVector(0, 0, 3400.0), Px, false)) { continue; }
		if (Px.X < 0 || Px.Y < 0 || Px.X > SizeX || Px.Y > SizeY) { continue; }
		const FTAWizardSensor& S = Sensors[P.Key];
		Out.Add({ FString::Printf(TEXT("%s  %s"), *S.Name, *FTALiveFeed::FormatValue(S, GetSensorValue(P.Key))), Px / Scale, A->GetShownColour() });
	}
	L->PresentSensorLabels(Out);
}

FTAStepCardModel UTAUseCaseService::BuildCardModel() const
{
	FTAStepCardModel M;
	M.Step = Flow.Step;
	M.bDesignerLink = FTADesignerLink::IsAvailable();
	M.Title = FTAUseCaseFlow::StepTitle(Flow.Step);
	M.Text = FTAUseCaseFlow::StepText(Flow.Step);
	M.CtaLabel = FTAUseCaseFlow::CtaLabel(Flow.Step);
	M.bCtaEnabled = Flow.CanAdvance();
	M.ThresholdCm = Meter.GetThreshold();
	M.WindowMin = Meter.GetWindow();
	if (Flow.Step == ETAFlowStep::ViewSensors)
	{
		for (int32 I = 0; I < Sensors.Num(); ++I)
		{
			FTAStepSensorRow R;
			R.Name = Sensors[I].Name;
			R.bOn = Flow.EnabledSensors.Contains(I);
			R.ValueText = R.bOn ? FTALiveFeed::FormatValue(Sensors[I], GetSensorValue(I)) : FString(TEXT("–"));
			R.Colour = Sensors[I].Colour;
			M.Sensors.Add(R);
		}
		M.CounterText = Flow.CounterText(Sensors.Num());
		M.Hint = TEXT("Switch on at least one sensor to arm the trigger watch in the next step.");
		M.CtaTooltip = TEXT("Switch on at least one sensor");
	}
	else if (Flow.Step == ETAFlowStep::Configure)
	{
		const int32 W = ResolveWatched();
		M.ObjectiveText = W != INDEX_NONE ? FString::Printf(TEXT("Watching the %s (simulated feed)."), *Sensors[W].ObjectivePhrase) : FString(TEXT("Switch on a water-level sensor in the previous step."));
		for (int32 I = 0; I < Sensors.Num(); ++I)
		{
			if (Sensors[I].Type != ETASensorType::WaterLevel) { continue; }
			const bool bOn = Flow.EnabledSensors.Contains(I);
			M.WatchOptions.Add({ bOn ? Sensors[I].Name : FString::Printf(TEXT("%s (off)"), *Sensors[I].Name), bOn, I == W });
		}
		M.ThresholdText = FTAWatchMeter::FormatThreshold(Meter.GetThreshold(), Meter.GetWindow());
		M.OnTriggerText = TEXT("Run flood simulation + reroute traffic");
		M.MeterFraction = Meter.GetFraction();
		M.ProgressText = FTAWatchMeter::FormatProgress(Meter.GetRiseCm(), Meter.GetWindow());
		M.WatchState = Meter.GetState();
		M.StatusText = FTAWatchMeter::StatusText(M.WatchState);
		M.CtaTooltip = TEXT("Waits for the trigger to breach");
		M.bCtaEnabled = Meter.GetState() == ETAWatchState::Breached;
	}
	return M;
}

void UTAUseCaseService::PushToCard()
{
	if (UTAStepCardWidget* C = Card.Get())
	{
		C->SetModel(BuildCardModel());
	}
}

FString UTAUseCaseService::DescribeStatus() const
{
	if (!bOpen) { return TEXT("Use case: not open (ta.flow open)."); }
	return FString::Printf(TEXT("Use case step %s, %d/%d sensors on, live storm minute %.0f (x%.0f), watch %s, rise %.1f cm of %.0f. All values simulated."),
		FTAUseCaseFlow::StepTitle(Flow.Step), Flow.EnabledSensors.Num(), Sensors.Num(), LiveMinute, DemoSpeed,
		*FTAWatchMeter::StatusText(Meter.GetState()), Meter.GetRiseCm(), Meter.GetThreshold());
}

// ---------------------------------------------------------------------------------------------------------------------
// Console: ta.flow
// ---------------------------------------------------------------------------------------------------------------------
static FAutoConsoleCommandWithWorldAndArgs GTAFlowCmd(
	TEXT("ta.flow"),
	TEXT("Flood use-case wizard. ta.flow open | close | sensor <1-5> | watch <1-5> | threshold <cm> <min> | next | back | speed <1|10|30|60> | reset | status"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UTAUseCaseService* Svc = World ? World->GetSubsystem<UTAUseCaseService>() : nullptr;
		if (!Svc) { UE_LOG(LogTwinArchitect, Warning, TEXT("ta.flow: no service in this world")); return; }
		const FString Cmd = Args.Num() > 0 ? Args[0].ToLower() : TEXT("status");
		FString Error;
		if (Cmd == TEXT("open")) { if (!Svc->Open(TEXT("console"), &Error)) { UE_LOG(LogTwinArchitect, Warning, TEXT("ta.flow open: %s"), *Error); } }
		else if (Cmd == TEXT("close")) { Svc->Close(); }
		else if (Cmd == TEXT("sensor") && Args.Num() > 1) { Svc->ToggleSensor(FCString::Atoi(*Args[1]) - 1); }
		else if (Cmd == TEXT("watch") && Args.Num() > 1) { Svc->SetWatched(FCString::Atoi(*Args[1]) - 1); }
		else if (Cmd == TEXT("threshold") && Args.Num() > 2) { const FString E = Svc->ApplyThreshold(FCString::Atof(*Args[1]), FCString::Atof(*Args[2])); if (!E.IsEmpty()) { UE_LOG(LogTwinArchitect, Warning, TEXT("ta.flow threshold: %s"), *E); } }
		else if (Cmd == TEXT("next")) { if (!Svc->Advance()) { UE_LOG(LogTwinArchitect, Log, TEXT("ta.flow: the step cannot advance yet")); } }
		else if (Cmd == TEXT("back")) { Svc->Back(); }
		else if (Cmd == TEXT("speed") && Args.Num() > 1) { Svc->SetDemoSpeed(FCString::Atof(*Args[1])); }
		else if (Cmd == TEXT("reset")) { Svc->ResetFlow(); }
		UE_LOG(LogTwinArchitect, Log, TEXT("%s"), *Svc->DescribeStatus());
	}));

bool UTAUseCaseService::OpenDesigner()
{
	if (!bOpen || ProjectId.IsEmpty() || !FTADesignerLink::IsAvailable())
	{
		return false;
	}
	if (!FTADesignerLink::OpenFor(ProjectId, ETADesignerReturn::FloodWorkflow))
	{
		Notify(TEXT("The Use Case Designer could not be opened."));
		return false;
	}
	if (UTAStepCardWidget* C = Card.Get()) { C->HideCard(); } // the designer takes the screen; closing it brings the card back
	return true;
}

void UTAUseCaseService::ShowWizardCard()
{
	++CardShowCount;
	if (bHeadless || !bOpen) { return; }
	if (UTAStepCardWidget* C = Card.Get())
	{
		if (!C->IsShowing()) { C->ShowCard(); }
	}
	PushToCard();
}
