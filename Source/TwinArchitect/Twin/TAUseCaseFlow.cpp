#include "Twin/TAUseCaseFlow.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

// ---------------------------------------------------------------------------------------------------------------------
// Live feed
// ---------------------------------------------------------------------------------------------------------------------

FLinearColor FTALiveFeed::ColourFor(ETASensorType Type)
{
	switch (Type)
	{
	case ETASensorType::RainGauge: return FLinearColor(0.20f, 0.60f, 0.95f, 1.f);
	case ETASensorType::WaterLevel: return FLinearColor(0.15f, 0.75f, 0.70f, 1.f);
	case ETASensorType::FlowRate: return FLinearColor(0.65f, 0.45f, 0.85f, 1.f);
	}
	return FLinearColor::White;
}

TArray<FTAWizardSensor> FTALiveFeed::PickShowcase(const FTASensorRegistry& Registry)
{
	TArray<FTAWizardSensor> Out;
	TArray<const FTASensor*> Rain, Level;
	for (const FTASensor& S : Registry.GetSensors())
	{
		if (S.Type == ETASensorType::RainGauge) { Rain.Add(&S); }
		else if (S.Type == ETASensorType::WaterLevel) { Level.Add(&S); }
	}
	auto ById = [](const FTASensor& A, const FTASensor& B) { return A.Id < B.Id; };
	Rain.Sort([&](const FTASensor& A, const FTASensor& B) { return ById(A, B); });
	Level.Sort([&](const FTASensor& A, const FTASensor& B) { return ById(A, B); });
	auto Add = [&](const FTASensor& S, const FString& Name, const FString& Phrase, float Bias)
	{
		FTAWizardSensor W;
		W.Id = S.Id; W.Name = Name; W.Type = S.Type; W.Point = S.Point; W.Colour = ColourFor(S.Type);
		W.Unit = S.Type == ETASensorType::WaterLevel ? TEXT("cm") : S.GetUnit();
		W.ObjectivePhrase = Phrase; W.BiasCm = Bias;
		Out.Add(MoveTemp(W));
	};
	// Water-level sensors first (the trigger watches one), then the two rain gauges; the order the wizard lists them in.
	for (int32 i = 0; i < FMath::Min(3, Level.Num()); ++i)
	{
		Add(*Level[i], FString::Printf(TEXT("Water level @ %s"), *Level[i]->Name), FString::Printf(TEXT("water level at %s"), *Level[i]->Name), i * 1.5f);
	}
	for (int32 i = 0; i < FMath::Min(2, Rain.Num()); ++i)
	{
		Add(*Rain[i], Rain[i]->Name, FString::Printf(TEXT("rainfall at %s"), *Rain[i]->Name), 0.f);
	}
	return Out;
}

float FTALiveFeed::WaterLevelCm(const FTAScenario& Scenario, float TimeMin, float BiasCm)
{
	const float Base = 6.f + BiasCm;
	if (!(TimeMin > 0.f) || !FMath::IsFinite(TimeMin))
	{
		return Base;
	}
	// Rain that fell in the last 60 minutes, summed minute by minute (mm).
	const int32 To = FMath::FloorToInt(TimeMin);
	float Rain = 0.f;
	for (int32 M = FMath::Max(0, To - 60); M < To; ++M)
	{
		Rain += Scenario.RainAt(static_cast<float>(M) + 0.5f) / 60.f;
	}
	return Base + 0.9f * Rain;
}

float FTALiveFeed::Value(const FTAWizardSensor& Sensor, const FTAScenario& Scenario, float TimeMin)
{
	switch (Sensor.Type)
	{
	case ETASensorType::RainGauge: return Scenario.RainAt(TimeMin);
	case ETASensorType::WaterLevel: return WaterLevelCm(Scenario, TimeMin, Sensor.BiasCm);
	case ETASensorType::FlowRate: return Scenario.RainAt(TimeMin) * 4.f;
	}
	return 0.f;
}

FString FTALiveFeed::FormatValue(const FTAWizardSensor& Sensor, float Value)
{
	return FString::Printf(TEXT("%.1f %s"), Value, *Sensor.Unit);
}

// ---------------------------------------------------------------------------------------------------------------------
// Watch meter
// ---------------------------------------------------------------------------------------------------------------------

bool FTAWatchMeter::SetThreshold(float ThresholdCm, float WindowMin, FString* OutError)
{
	if (!FMath::IsFinite(ThresholdCm) || !(ThresholdCm > 0.f))
	{
		if (OutError) { *OutError = TEXT("Threshold must be greater than 0"); }
		return false;
	}
	if (!FMath::IsFinite(WindowMin) || WindowMin < 1.f || WindowMin > 180.f)
	{
		if (OutError) { *OutError = TEXT("Window must be 1-180 min"); }
		return false;
	}
	Threshold = ThresholdCm;
	Window = WindowMin;
	Reset(); // a new rule starts afresh
	return true;
}

void FTAWatchMeter::SetArmed(bool bInArmed)
{
	if (bArmed != bInArmed)
	{
		bArmed = bInArmed;
		Reset();
	}
}

void FTAWatchMeter::Reset()
{
	Samples.Reset();
	bBreached = false;
}

void FTAWatchMeter::Feed(float TimeMin, float ValueCm)
{
	if (!bArmed || !FMath::IsFinite(TimeMin) || !FMath::IsFinite(ValueCm))
	{
		return;
	}
	if (Samples.Num() > 0 && TimeMin < Samples.Last().TimeMin)
	{
		return; // time never goes backwards
	}
	Samples.Add({ TimeMin, ValueCm });
	while (Samples.Num() > 1 && Samples[0].TimeMin < TimeMin - Window) { Samples.RemoveAt(0); }
	if (GetRiseCm() >= Threshold) { bBreached = true; }
}

float FTAWatchMeter::GetRiseCm() const
{
	if (Samples.Num() < 2)
	{
		return 0.f;
	}
	float Lowest = Samples[0].ValueCm;
	for (const FSample& S : Samples) { Lowest = FMath::Min(Lowest, S.ValueCm); }
	return FMath::Max(0.f, Samples.Last().ValueCm - Lowest);
}

float FTAWatchMeter::GetFraction() const
{
	if (bBreached) { return 1.f; }
	return Threshold > 0.f ? FMath::Clamp(GetRiseCm() / Threshold, 0.f, 1.f) : 0.f;
}

ETAWatchState FTAWatchMeter::GetState() const
{
	if (!bArmed) { return ETAWatchState::Disarmed; }
	return bBreached ? ETAWatchState::Breached : ETAWatchState::Watching;
}

FString FTAWatchMeter::FormatThreshold(float ThresholdCm, float WindowMin)
{
	return FString::Printf(TEXT("≥ %.0f cm in %.0f min"), ThresholdCm, WindowMin);
}

FString FTAWatchMeter::FormatProgress(float RiseCm, float WindowMin)
{
	return RiseCm < 10.f ? FString::Printf(TEXT("+%.1f cm / %.0f min"), RiseCm, WindowMin) : FString::Printf(TEXT("+%.0f cm / %.0f min"), RiseCm, WindowMin);
}

FString FTAWatchMeter::StatusText(ETAWatchState State)
{
	switch (State)
	{
	case ETAWatchState::Watching: return TEXT("watching the live gauge…");
	case ETAWatchState::Breached: return TEXT("threshold breached — ready to run");
	default: return TEXT("Switch on the watched sensor to arm the trigger");
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Flow
// ---------------------------------------------------------------------------------------------------------------------

const TCHAR* FTAUseCaseFlow::StepTitle(ETAFlowStep S)
{
	switch (S)
	{
	case ETAFlowStep::Build: return TEXT("Build");
	case ETAFlowStep::ViewSensors: return TEXT("View sensors");
	case ETAFlowStep::Configure: return TEXT("Configure");
	case ETAFlowStep::Simulate: return TEXT("Simulate");
	case ETAFlowStep::Decide: return TEXT("Decide");
	}
	return TEXT("");
}

const TCHAR* FTAUseCaseFlow::StepText(ETAFlowStep S)
{
	switch (S)
	{
	case ETAFlowStep::Build: return TEXT("A live ArcGIS scene of West Bay on ESRI imagery — 3D buildings, your road network, traffic signals and street lights with sun-accurate shadows.");
	case ETAFlowStep::ViewSensors: return TEXT("The sensors are wired into the twin — switch each one on individually. Toggling a sensor places it on the map, highlights its location and starts its live feed. (All values are simulated.)");
	case ETAFlowStep::Configure: return TEXT("No-code design. Declare the objective and the trigger the twin should watch.");
	case ETAFlowStep::Simulate: return TEXT("Cloudburst over West Bay. Water rises over the real surface; flooded buildings turn amber to red, the closed roads show and traffic reroutes. SIMULATION - not an official alert.");
	case ETAFlowStep::Decide: return TEXT("Model to decision on one screen. One run becomes a tailored insight for each authority.");
	}
	return TEXT("");
}

const TCHAR* FTAUseCaseFlow::CtaLabel(ETAFlowStep S)
{
	switch (S)
	{
	case ETAFlowStep::Build: return TEXT("View IoT sensors →");
	case ETAFlowStep::ViewSensors: return TEXT("Configure use case →");
	case ETAFlowStep::Configure: return TEXT("Run simulation →");
	case ETAFlowStep::Simulate: return TEXT("Decide →");
	case ETAFlowStep::Decide: return TEXT("Open Decide");
	}
	return TEXT("");
}

FString FTAUseCaseFlow::CounterText(int32 Total) const
{
	return FString::Printf(TEXT("IOT SENSORS %d/%d"), EnabledSensors.Num(), Total);
}

bool FTAUseCaseFlow::CanAdvance() const
{
	switch (Step)
	{
	case ETAFlowStep::Build: return true;
	case ETAFlowStep::ViewSensors: return EnabledSensors.Num() > 0;
	case ETAFlowStep::Configure: return bBreached;
	case ETAFlowStep::Simulate: return true;
	case ETAFlowStep::Decide: return false;
	}
	return false;
}

bool FTAUseCaseFlow::Advance()
{
	if (!CanAdvance())
	{
		return false;
	}
	Step = static_cast<ETAFlowStep>(static_cast<int32>(Step) + 1);
	return true;
}

void FTAUseCaseFlow::Back()
{
	if (Step != ETAFlowStep::Build) { Step = static_cast<ETAFlowStep>(static_cast<int32>(Step) - 1); }
}

void FTAUseCaseFlow::GoTo(ETAFlowStep NewStep)
{
	Step = NewStep;
}

// ---------------------------------------------------------------------------------------------------------------------
// Saved state
// ---------------------------------------------------------------------------------------------------------------------

FString FTAUseCaseFlow::GetStateDir()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("UseCase"));
}

FString FTAUseCaseFlow::GetStatePath(const FString& ProjectId)
{
	FString Safe;
	for (const TCHAR C : ProjectId) { if ((FChar::IsAlnum(C) && C < 128) || C == TEXT('-')) { Safe.AppendChar(C); } }
	return GetStateDir() / (Safe.IsEmpty() ? FString(TEXT("none")) : Safe) + TEXT(".json");
}

FString FTAUseCaseFlow::ToJson(const FString& ProjectId) const
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("projectId"), ProjectId);
	Root->SetStringField(TEXT("useCase"), TEXT("flood_resilience"));
	Root->SetNumberField(TEXT("step"), static_cast<int32>(Step));
	TArray<TSharedPtr<FJsonValue>> On;
	TArray<int32> Sorted = EnabledSensors.Array();
	Sorted.Sort();
	for (const int32 I : Sorted) { On.Add(MakeShared<FJsonValueNumber>(I)); }
	Root->SetArrayField(TEXT("enabledSensors"), On);
	Root->SetNumberField(TEXT("watchedSensor"), WatchedSensor);
	Root->SetNumberField(TEXT("thresholdCm"), ThresholdCm);
	Root->SetNumberField(TEXT("windowMin"), WindowMin);
	FString Out;
	TSharedRef<TJsonWriter<>> W = TJsonWriterFactory<>::Create(&Out);
	FJsonSerializer::Serialize(Root, W);
	return Out;
}

bool FTAUseCaseFlow::FromJson(const FString& Json, FString& OutProjectId, FTAUseCaseFlow& Out)
{
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		return false;
	}
	FString UseCase;
	if (!Root->TryGetStringField(TEXT("useCase"), UseCase) || UseCase != TEXT("flood_resilience"))
	{
		return false;
	}
	FTAUseCaseFlow F;
	Root->TryGetStringField(TEXT("projectId"), OutProjectId);
	int32 Step = 0;
	Root->TryGetNumberField(TEXT("step"), Step);
	F.Step = static_cast<ETAFlowStep>(FMath::Clamp(Step, 0, static_cast<int32>(ETAFlowStep::Decide)));
	const TArray<TSharedPtr<FJsonValue>>* On = nullptr;
	if (Root->TryGetArrayField(TEXT("enabledSensors"), On))
	{
		for (const TSharedPtr<FJsonValue>& V : *On) { const int32 I = static_cast<int32>(V->AsNumber()); if (I >= 0 && I < 50) { F.EnabledSensors.Add(I); } }
	}
	int32 Watched = INDEX_NONE;
	if (Root->TryGetNumberField(TEXT("watchedSensor"), Watched)) { F.WatchedSensor = Watched; }
	double T = FTAWatchMeter::DefaultThresholdCm, W = FTAWatchMeter::DefaultWindowMin;
	Root->TryGetNumberField(TEXT("thresholdCm"), T);
	Root->TryGetNumberField(TEXT("windowMin"), W);
	FTAWatchMeter Check;
	if (Check.SetThreshold(static_cast<float>(T), static_cast<float>(W))) { F.ThresholdCm = static_cast<float>(T); F.WindowMin = static_cast<float>(W); }
	// The breach is runtime only: a reopened project watches again from the start.
	F.bBreached = false;
	if (F.Step == ETAFlowStep::Simulate || F.Step == ETAFlowStep::Decide) { F.Step = ETAFlowStep::Configure; } // there is no run to resume
	Out = F;
	return true;
}

bool FTAUseCaseFlow::Save(const FString& ProjectId, const FString& Dir) const
{
	const FString Path = Dir.IsEmpty() ? GetStatePath(ProjectId) : Dir / FPaths::GetCleanFilename(GetStatePath(ProjectId));
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	const FString Tmp = Path + TEXT(".tmp");
	if (!FFileHelper::SaveStringToFile(ToJson(ProjectId), *Tmp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) { return false; }
	if (!IFileManager::Get().Move(*Path, *Tmp, true)) { IFileManager::Get().Delete(*Tmp); return false; }
	return true;
}

bool FTAUseCaseFlow::Load(const FString& ProjectId, FTAUseCaseFlow& Out, const FString& Dir)
{
	const FString Path = Dir.IsEmpty() ? GetStatePath(ProjectId) : Dir / FPaths::GetCleanFilename(GetStatePath(ProjectId));
	FString Json, Id;
	return FFileHelper::LoadFileToString(Json, *Path) && FromJson(Json, Id, Out);
}

bool FTAUseCaseFlow::MarkProject(const FString& ProjectId, const FString& Dir)
{
	return FTAUseCaseFlow().Save(ProjectId, Dir);
}

bool FTAUseCaseFlow::HasUseCase(const FString& ProjectId, const FString& Dir)
{
	FTAUseCaseFlow F;
	return Load(ProjectId, F, Dir);
}
