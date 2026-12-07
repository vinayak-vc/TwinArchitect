#include "Rules/TARuleSubsystem.h"

#include "Core/TALog.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Environment/TAEnvironmentService.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "UI/TAToastSubsystem.h"

/** The app's side of the action handlers (see the header). */
class UTARuleSubsystem::FAppSink : public ITARuleActionSink
{
public:
	explicit FAppSink(UTARuleSubsystem* InOwner) : Owner(InOwner) {}

	void PostAlert(const FString& Severity, const FString& Message, const FGuid&) override
	{
		if (!Owner.IsValid()) { return; }
		if (UGameInstance* GI = Owner->GetWorld() ? Owner->GetWorld()->GetGameInstance() : nullptr)
		{
			if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>())
			{
				Toast->Show(FString::Printf(TEXT("%s alert: %s"), *Severity, *Message), Severity == TEXT("High") ? ETAToastKind::Error : ETAToastKind::Info, 6.f);
			}
		}
	}
	void AddWorkOrder(const FTAWorkOrder& Order) override
	{
		if (!Owner.IsValid()) { return; }
		if (UGameInstance* GI = Owner->GetWorld() ? Owner->GetWorld()->GetGameInstance() : nullptr)
		{
			if (UTAProjectSubsystem* P = GI->GetSubsystem<UTAProjectSubsystem>()) { P->UpsertWorkOrder(Order); }
		}
	}
	bool PostMailText(const FString& Text, const FString& AbsoluteFilePath) override
	{
		// The app has no MailSocket client yet: the message is logged, never sent anywhere.
		UE_LOG(LogTwinArchitect, Log, TEXT("Rules: message (not sent: no MailSocket client in the app): %s [%s]"), *Text, *AbsoluteFilePath);
		return true;
	}
	bool StartFloodSimulation(double) override { return false; } // the flood model is not callable from rules yet
	void PushDashboardStatus(const FGuid&, const FString& Status) override { UE_LOG(LogTwinArchitect, Log, TEXT("Rules: dashboard status: %s"), *Status); }
	FString GetExportDir() const override { return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Exports")); }
	FDateTime GetNowUtc() const override { return Owner.IsValid() ? Owner->GetSimNowUtc() : FDateTime::UtcNow(); }

	TWeakObjectPtr<UTARuleSubsystem> Owner;
};

bool UTARuleSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->IsGameWorld() || World->WorldType == EWorldType::Editor || World->WorldType == EWorldType::EditorPreview) && Super::ShouldCreateSubsystem(Outer);
}

FString UTARuleSubsystem::DistrictDisplayName(const FString& DistrictId)
{
	if (DistrictId == TEXT("district:west-bay")) { return TEXT("West Bay District - Doha"); }
	return DistrictId.IsEmpty() ? FString(TEXT("this district")) : DistrictId;
}

void UTARuleSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	SimNow = FDateTime::UtcNow();
	Blueprints = FTABlueprintLibrary::LoadAll();
	Feeds->SetDefinitions(FTAFeeds::GetDefaults());
	Sink = MakeShared<FAppSink>(this);
	Engine->SetDataSource(Feeds);
	Engine->SetActionSink(Sink);
	Engine->SetClock([this]() { return SimNow; });
	Engine->SetDistrictNameResolver([](const FString& Id) { return UTARuleSubsystem::DistrictDisplayName(Id); });
	for (const TSharedRef<ITARuleActionHandler>& H : FTARuleActionHandlers::MakeAll(Sink.ToSharedRef(), Advisories)) { Engine->RegisterActionHandler(H); }
	Designer.SetEngine(Engine);
	Designer.SetFeeds(Feeds);
	Designer.SetBlueprints(Blueprints);
	Designer.SetClock([this]() { return SimNow; });
	// Whatever the engine changes (deploy, undeploy, pause...) is written to the project.
	Engine->OnUseCaseChanged.AddUObject(this, &UTARuleSubsystem::SaveToProject);
	if (UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr)
	{
		if (UTAProjectSubsystem* P = GI->GetSubsystem<UTAProjectSubsystem>())
		{
			LoadedHandle = P->OnProjectLoaded.AddUObject(this, &UTARuleSubsystem::ReloadFromProject);
		}
	}
	// Warm the feeds so the first deploy has a baseline.
	for (int32 I = 0; I < 5; ++I) { SimNow += FTimespan::FromSeconds(1); RecordFeeds(); }
	ReloadFromProject();
}

void UTARuleSubsystem::Deinitialize()
{
	if (UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr)
	{
		if (UTAProjectSubsystem* P = GI->GetSubsystem<UTAProjectSubsystem>()) { P->OnProjectLoaded.Remove(LoadedHandle); }
	}
	Engine->OnUseCaseChanged.RemoveAll(this);
	bRunning = false;
	Super::Deinitialize();
}

TArray<FTAWorkOrder> UTARuleSubsystem::GetWorkOrders() const
{
	if (UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr)
	{
		if (const UTAProjectSubsystem* P = GI->GetSubsystem<UTAProjectSubsystem>()) { return P->GetProject().WorkOrders; }
	}
	return TArray<FTAWorkOrder>();
}

void UTARuleSubsystem::ReloadFromProject()
{
	if (UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr)
	{
		if (const UTAProjectSubsystem* P = GI->GetSubsystem<UTAProjectSubsystem>())
		{
			LocalOffsetHours = UTAEnvironmentService::TimezoneForLongitude(P->GetProject().Location.Lon);
			Engine->SetLocalOffsetHours(LocalOffsetHours);
			Engine->LoadUseCases(P->GetProject().UseCases);
		}
	}
}

void UTARuleSubsystem::SaveToProject(const FTAUseCaseDef& UseCase)
{
	if (UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr)
	{
		if (UTAProjectSubsystem* P = GI->GetSubsystem<UTAProjectSubsystem>()) { P->UpsertUseCase(UseCase); }
	}
}

void UTARuleSubsystem::ForceSurge(double Minutes)
{
	SurgeUntil = SimNow + FTimespan::FromMinutes(FMath::Clamp(Minutes, 0.1, 60.0));
}

void UTARuleSubsystem::RecordFeeds()
{
	const FDateTime Local = SimNow + FTimespan::FromHours(LocalOffsetHours);
	const bool bSurge = SurgeUntil.GetTicks() != 0 && SimNow < SurgeUntil;
	for (const FTAFeedDef& D : FTAFeeds::GetDefaults())
	{
		double V = FTAFeeds::ValueAt(D, Local, 1);
		if (bSurge)
		{
			if (D.Id == TEXT("wl_corniche")) { V = 24.0; }
			else if (D.Id == TEXT("tide_offshore")) { V = 2.1; }
			else if (D.Id == TEXT("wx_forecast_rain")) { V = 75.0; }
		}
		Feeds->Record(D.Id, SimNow, V);
	}
}

void UTARuleSubsystem::StepOneSecond()
{
	SimNow += FTimespan::FromSeconds(1);
	RecordFeeds();
	Engine->Tick();
}

void UTARuleSubsystem::Tick(float DeltaTime)
{
	Carry += DeltaTime * DemoSpeed;
	int32 Steps = 0;
	while (Carry >= 1.0 && Steps < 120)
	{
		Carry -= 1.0;
		++Steps;
		StepOneSecond();
	}
	if (Steps == 120) { Carry = 0.0; } // never spiral after a long frame
}

// ---- console ----

static UTARuleSubsystem* RulesFor(UWorld* World) { return World ? World->GetSubsystem<UTARuleSubsystem>() : nullptr; }

static FAutoConsoleCommandWithWorldAndArgs GTARulesListCmd(
	TEXT("ta.rules.list"), TEXT("Lists the use cases with status, version and counters."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
	{
		UTARuleSubsystem* R = RulesFor(World);
		if (!R) { UE_LOG(LogTwinArchitect, Display, TEXT("ta.rules.list: no rule engine in this world")); return; }
		for (const FTAUseCaseDef& UC : R->GetEngine().GetUseCases())
		{
			UE_LOG(LogTwinArchitect, Display, TEXT("Use case %s: %s v%d, fired %d, actions %d"), *UC.Name,
				UC.Status == ETAUseCaseStatus::Deployed ? TEXT("Deployed") : UC.Status == ETAUseCaseStatus::Paused ? TEXT("Paused") : TEXT("Draft"), UC.Version,
				R->GetEngine().GetTriggersFired(UC.Id), R->GetEngine().GetActionsRun(UC.Id));
		}
	}));

static FAutoConsoleCommandWithWorldAndArgs GTARulesSurgeCmd(
	TEXT("ta.rules.surge"), TEXT("Demo: pushes the water level, tide and rain forecast feeds over the Flood Early Warning thresholds for a few simulated minutes. ta.rules.surge [minutes]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (UTARuleSubsystem* R = RulesFor(World)) { R->ForceSurge(Args.Num() > 0 ? FCString::Atod(*Args[0]) : 3.0); UE_LOG(LogTwinArchitect, Display, TEXT("Rules: surge started")); }
	}));

static FAutoConsoleCommandWithWorldAndArgs GTARulesSpeedCmd(
	TEXT("ta.rules.speed"), TEXT("Demo: simulated seconds per real second for the rule feeds (1 = real time, up to 600). ta.rules.speed 30"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (UTARuleSubsystem* R = RulesFor(World))
		{
			if (Args.Num() > 0) { R->SetDemoSpeed(FCString::Atod(*Args[0])); }
			UE_LOG(LogTwinArchitect, Display, TEXT("Rules: demo speed x%.0f"), R->GetDemoSpeed());
		}
	}));
