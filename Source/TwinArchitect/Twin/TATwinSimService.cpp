#include "Twin/TATwinSimService.h"
#include "Blueprint/UserWidget.h"
#include "Core/TALog.h"
#include "Engine/World.h"
#include "Environment/TAEnvironmentService.h"
#include "GameFramework/PlayerController.h"
#include "Geo/TAElevationService.h"
#include "Geo/TAGeoSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Twin/TAFloodVisualActor.h"
#include "UI/TAConfirmDialogWidget.h"
#include "Core/TAConsoleHome.h"
#include "UI/TAAgencyDashboard.h"
#include "UI/TADecideDrawer.h"
#include "UI/TAMapLegendWidget.h"
#include "UI/TADecideDrawer.h"
#include "UI/TADepthLabelWidget.h"
#include "Twin/TAFocusActor.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "UI/TAFloodInsightsDrawer.h"
#include "Camera/TAMapPawn.h"
#include "UI/TASimPanelWidget.h"
#include "UI/TAToastSubsystem.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Core/TASettingsSubsystem.h"

void UTATwinSimService::SetHeadlessForTest(TFunction<bool(double, double, double&)> InAltFn)
{
	bHeadless = true;
	TestAltFn = MoveTemp(InAltFn);
}

bool UTATwinSimService::QueryAlt(double Lat, double Lon, double& OutAlt)
{
	if (bHeadless)
	{
		return TestAltFn ? TestAltFn(Lat, Lon, OutAlt) : false;
	}
	if (UTAElevationService* Elevation = GetWorld() ? GetWorld()->GetSubsystem<UTAElevationService>() : nullptr)
	{
		Elevation->Request(Lat, Lon);
		return Elevation->TryGetGroundAlt(Lat, Lon, OutAlt);
	}
	return false;
}

double UTATwinSimService::GroundAlt(double Lat, double Lon) const
{
	if (bHeadless)
	{
		double A = 0.0;
		return TestAltFn && TestAltFn(Lat, Lon, A) ? A : 0.0;
	}
	if (const UTAElevationService* Elevation = GetWorld() ? GetWorld()->GetSubsystem<UTAElevationService>() : nullptr)
	{
		double A = 0.0;
		if (Elevation->TryGetGroundAlt(Lat, Lon, A))
		{
			return A;
		}
	}
	return 0.0;
}

bool UTATwinSimService::EnsureSetup(FString* OutError)
{
	if (Driver.IsReady())
	{
		return true;
	}
	auto Fail = [&](const FString& Why)
	{
		if (OutError) { *OutError = Why; }
		UE_LOG(LogTwinArchitect, Warning, TEXT("Twin simulation: %s"), *Why);
		return false;
	};
	if (!bHeadless)
	{
		const UTAGeoSubsystem* Geo = GetWorld() ? GetWorld()->GetSubsystem<UTAGeoSubsystem>() : nullptr;
		if (!Geo || !Geo->IsMapReady())
		{
			return Fail(TEXT("The map is not ready yet."));
		}
	}
	FString Error;
	TSharedPtr<FTATwinDataset> Loaded = MakeShared<FTATwinDataset>();
	if (!FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), *Loaded, Error))
	{
		return Fail(Error);
	}
	FTASimTerrain Terrain;
	if (!Terrain.Build(Loaded->Manifest, TerrainMaxCells, [this](double Lat, double Lon, double& Alt) { return QueryAlt(Lat, Lon, Alt); }, Error))
	{
		return Fail(Error);
	}
	Data = Loaded;
	if (!Driver.Setup(Data, Terrain, FTAScenarios::MakeDohaFlashFlood(), Error))
	{
		Data.Reset();
		return Fail(Error);
	}
	UE_LOG(LogTwinArchitect, Log, TEXT("Twin simulation ready: %d x %d cells of %.0f m, %d with real elevation%s, %d buildings, %d road links"),
		Terrain.Nx, Terrain.Ny, Terrain.CellM, Terrain.RealCells, Terrain.bEstimated ? TEXT(" (terrain ESTIMATED)") : TEXT(""),
		Loaded->Buildings.Num(), Driver.GetGraph().GetLinkCount());

	if (!bHeadless)
	{
		const FTATwinManifest& M = Loaded->Manifest;
		const UTAGeoSubsystem* Geo = GetWorld()->GetSubsystem<UTAGeoSubsystem>();
		AnchorCm = Geo->GeoToWorld(FTAGeoPoint{ 0.5 * (M.South + M.North), 0.5 * (M.West + M.East), 0.0 });
	}
	return true;
}

bool UTATwinSimService::Start(FString* OutError)
{
	if (!EnsureSetup(OutError))
	{
		return false;
	}
	bRunning = true;
	DrawnRoadRevision = MAX_uint32;
	SinceViewRefresh = 0.f;
	if (!bHeadless)
	{
		UWorld* World = GetWorld();
		if (!Visuals.IsValid())
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags |= RF_Transient;
			Visuals = World->SpawnActor<ATAFloodVisualActor>(AnchorCm, FRotator::ZeroRotator, Params);
		}
		if (ATAFloodVisualActor* V = Visuals.Get())
		{
			V->SetAnchor(AnchorCm);
			V->ShowAll(true);
		}
		ShowPanel(true);
		if (!MapLegend.IsValid())
		{
			APlayerController* PC = World->GetFirstPlayerController();
			if (UTAMapLegendWidget* L = PC ? CreateWidget<UTAMapLegendWidget>(PC, UTAMapLegendWidget::StaticClass()) : nullptr)
			{
				L->OnShowReroutes = [this](bool bShow) { SetShowReroutes(bShow); };
				L->OnInsights = [this]() { OpenInsights(); };
				L->AddToViewport(105);
				MapLegend = L;
			}
		}
		if (UTAMapLegendWidget* L = MapLegend.Get()) { L->SetVisibility(ESlateVisibility::SelfHitTestInvisible); L->SetInsightsButtonVisible(true); }
		EnsureFocusVisual(); // also creates the labels widget
	}
	RefreshViews(/*bForce=*/true);
	return true;
}

bool UTATwinSimService::Play(FString* OutError)
{
	if (!bRunning && !Start(OutError))
	{
		return false;
	}
	if (Driver.GetSnapshot().bFinished)
	{
		Driver.Restart();
	}
	Driver.Play();
	RefreshViews(true);
	return true;
}

void UTATwinSimService::Pause()
{
	Driver.Pause();
	RefreshViews(true);
}

void UTATwinSimService::Restart()
{
	if (!Driver.IsReady())
	{
		return;
	}
	ClearInsightsFilter(); // a re-run starts unfiltered (the tab stays)
	bFinishNotified = false;
	Driver.Restart();
	DrawnRoadRevision = MAX_uint32;
	if (bWeatherDriven && !bHeadless)
	{
		if (UTAEnvironmentService* Env = GetWorld()->GetSubsystem<UTAEnvironmentService>())
		{
			Env->ClearScenarioRain();
		}
		bWeatherDriven = false;
	}
	RefreshViews(true);
}

void UTATwinSimService::Stop()
{
	CloseDashboard();
	CloseDecide();
	CloseInsights();
	ClearFocus();
	if (UTADepthLabelWidget* W = LabelsWidget.Get()) { W->HideAll(); }
	Driver.Pause();
	bRunning = false;
	if (!bHeadless)
	{
		if (bWeatherDriven)
		{
			if (UTAEnvironmentService* Env = GetWorld() ? GetWorld()->GetSubsystem<UTAEnvironmentService>() : nullptr)
			{
				Env->ClearScenarioRain();
			}
		}
		if (ATAFloodVisualActor* V = Visuals.Get())
		{
			V->ShowAll(false);
		}
		ShowPanel(false);
		if (UTAMapLegendWidget* L = MapLegend.Get()) { L->SetInsightsButtonVisible(false); L->SetOpen(false); L->SetVisibility(ESlateVisibility::Collapsed); }
	}
	bWeatherDriven = false;
}

void UTATwinSimService::Deinitialize()
{
	if (UTASimPanelWidget* P = Panel.Get())
	{
		P->RemoveFromParent();
	}
	Super::Deinitialize();
}

void UTATwinSimService::SetRainfallTotal(float TotalMm)
{
	if (!Driver.IsReady()) { return; }
	const bool bWasPlaying = Driver.IsPlaying();
	RainDebounce.Cancel(); // a new run supersedes a waiting one
	ClearInsightsFilter(); // a re-run starts unfiltered
	Driver.SetRainfallTotal(TotalMm);
	bFinishNotified = false;
	DrawnRoadRevision = MAX_uint32;
	if (bWasPlaying) { Driver.Play(); }
	RefreshViews(true);
	UE_LOG(LogTwinArchitect, Log, TEXT("Simulation re-run with %.0f mm of rain (x%.2f)"), Driver.GetRainfallTotalMm(), Driver.GetRainMultiplier());
}

void UTATwinSimService::RequestRainfall(float TotalMm)
{
	RainDebounce.Request(TotalMm);
}

void UTATwinSimService::ScrubToFraction(float Fraction)
{
	if (!Driver.IsReady()) { return; }
	ScrubDebounce.Cancel();
	Driver.SeekTo(FMath::Clamp(Fraction, 0.f, 1.f) * Driver.GetScenario().DurationMin);
	RefreshViews(true);
}

void UTATwinSimService::RequestScrub(float Fraction)
{
	ScrubDebounce.Request(Fraction);
}

void UTATwinSimService::SetShowReroutes(bool bShow)
{
	bShowReroutes = bShow;
	if (ATAFloodVisualActor* V = Visuals.Get()) { V->SetReroutesVisible(bShow); }
	if (UTAMapLegendWidget* L = MapLegend.Get()) { L->SetShowReroutes(bShow); }
}

void UTATwinSimService::SetSpeed(float MinPerSec)
{
	Driver.SetSpeed(MinPerSec);
	PushToPanel();
}

void UTATwinSimService::SeekTo(float TimeMin)
{
	if (!bRunning && !Start())
	{
		return;
	}
	Driver.SeekTo(TimeMin);
	RefreshViews(true);
}

void UTATwinSimService::SetCarsVisible(bool bVisible)
{
	if (ATAFloodVisualActor* V = Visuals.Get())
	{
		V->SetCarsVisible(bVisible);
	}
}

void UTATwinSimService::TogglePanel()
{
	if (bRunning)
	{
		Stop();
	}
	else
	{
		FString Error;
		if (!Start(&Error))
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("Simulate: %s"), *Error);
		}
	}
}

void UTATwinSimService::Tick(float DeltaTime)
{
	SinceScrubInput += DeltaTime;
	float Value = 0.f;
	if (RainDebounce.Poll(DeltaTime, Value)) { SetRainfallTotal(Value); }
	if (ScrubDebounce.Poll(DeltaTime, Value, 0.05f)) { ScrubToFraction(Value); }
	const bool bMoved = Driver.Advance(DeltaTime);
	SinceViewRefresh += DeltaTime;
	SinceTerrainCheck += DeltaTime;

	// While the clock is at 0 and the terrain is only an estimate, take the map's real elevation as soon as it has loaded.
	if (!bHeadless && SinceTerrainCheck > 2.f)
	{
		SinceTerrainCheck = 0.f;
		RebuildTerrainIfBetter();
	}
	if (Driver.GetSnapshot().bFinished && !bFinishNotified && Driver.GetSnapshot().TimeMin > 0.f)
	{
		bFinishNotified = true;
		const FTASimSnapshot& Done = Driver.GetSnapshot();
		FString SavePath;
		if (UGameInstance* GI2 = GetWorld() ? GetWorld()->GetGameInstance() : nullptr)
		{
			if (const UTAProjectSubsystem* Project = GI2->GetSubsystem<UTAProjectSubsystem>()) { SavePath = Project->GetCurrentSavePath(); }
		}
		FTANotifications::Add(FString::Printf(TEXT("Flood simulation finished: %d buildings affected, %d road links closed, peak %.1f m (SIMULATION - not an official alert)"),
			Done.Impact.BuildingsAffected, Done.ClosedLinks, Done.MaxDepthM), SavePath);
	}
	SinceLabelUpdate += DeltaTime;
	if (SinceLabelUpdate >= 0.1f)
	{
		SinceLabelUpdate = 0.f;
		UpdateScreenLabels();
	}
	if (bMoved && SinceViewRefresh >= ViewRefreshSec)
	{
		RefreshViews(false);
	}
	else if (!Driver.IsPlaying() && SinceViewRefresh >= 1.f)
	{
		SinceViewRefresh = 0.f; // nothing moving: no redraw
	}
}

void UTATwinSimService::RebuildTerrainIfBetter()
{
	const FTASimSnapshot& S = Driver.GetSnapshot();
	if (!Driver.IsReady() || Driver.IsPlaying() || S.TimeMin > 0.f || !Driver.GetTerrain().bEstimated)
	{
		return;
	}
	UTAElevationService* Elevation = GetWorld() ? GetWorld()->GetSubsystem<UTAElevationService>() : nullptr;
	if (!Elevation || Elevation->GetRevision() == LastElevationRevision)
	{
		return;
	}
	LastElevationRevision = Elevation->GetRevision();
	FString Error;
	FTASimTerrain Terrain;
	if (!Data.IsValid() || !Terrain.Build(Data->Manifest, TerrainMaxCells, [this](double Lat, double Lon, double& Alt) { return QueryAlt(Lat, Lon, Alt); }, Error) || Terrain.bEstimated)
	{
		return;
	}
	const float Speed = Driver.GetSpeed();
	if (Driver.Setup(Data, Terrain, FTAScenarios::MakeDohaFlashFlood(), Error))
	{
		Driver.SetSpeed(Speed);
		UE_LOG(LogTwinArchitect, Log, TEXT("Twin simulation: real elevation arrived (%d of %d cells), terrain is no longer an estimate"), Terrain.RealCells, Terrain.Nx * Terrain.Ny);
		DrawnRoadRevision = MAX_uint32;
		RefreshViews(true);
	}
}

void UTATwinSimService::RefreshViews(bool bForce)
{
	SinceViewRefresh = 0.f;
	if (!Driver.IsReady())
	{
		return;
	}
	if (!bHeadless)
	{
		if (ATAFloodVisualActor* V = Visuals.Get())
		{
			UTAGeoSubsystem* Geo = GetWorld()->GetSubsystem<UTAGeoSubsystem>();
			auto ToWorld = [Geo](const FTAGeoPoint& P) { return Geo->GeoToWorld(P); };
			auto Ground = [this](double Lat, double Lon) { return GroundAlt(Lat, Lon); };
			RefreshInsightFilterSets();
			V->UpdateFlood(Driver, ToWorld, Ground, InsightsFilter.IsActive() && InsightsFilter.Tab == ETAInsightsTab::Buildings ? &InsightsBuildingIds : nullptr);
			RefreshRoadsIfChanged(bForce);
		}
		ApplyWeather();
	}
	PushToPanel();
	PushToInsights();
	RebuildLabelCandidates();
}

void UTATwinSimService::RefreshRoadsIfChanged(bool bForce)
{
	ATAFloodVisualActor* V = Visuals.Get();
	if (!V || (!bForce && Driver.GetRoadRevision() == DrawnRoadRevision))
	{
		return;
	}
	UTAGeoSubsystem* Geo = GetWorld()->GetSubsystem<UTAGeoSubsystem>();
	auto ToWorld = [Geo](const FTAGeoPoint& P) { return Geo->GeoToWorld(P); };
	auto Ground = [this](double Lat, double Lon) { return GroundAlt(Lat, Lon); };
	V->UpdateRoads(Driver, ToWorld, Ground, InsightsFilter.IsActive() && InsightsFilter.Tab == ETAInsightsTab::Roads ? &InsightsLinkIds : nullptr);
	DrawnRoadRevision = Driver.GetRoadRevision();
}

void UTATwinSimService::ApplyWeather()
{
	UTAEnvironmentService* Env = GetWorld() ? GetWorld()->GetSubsystem<UTAEnvironmentService>() : nullptr;
	if (!Env)
	{
		return;
	}
	const FTASimSnapshot& S = Driver.GetSnapshot();
	// The storm drives the weather while it is running or still on screen; at minute 0 the user's weather stays.
	if (S.TimeMin > 0.f && S.RainMmPerHour > 0.f)
	{
		Env->SetScenarioRain(S.RainMmPerHour);
		bWeatherDriven = true;
	}
	else if (bWeatherDriven && S.RainMmPerHour <= 0.f)
	{
		Env->ClearScenarioRain();
		bWeatherDriven = false;
	}
}

void UTATwinSimService::ShowPanel(bool bShow)
{
	if (!bShow)
	{
		if (UTASimPanelWidget* P = Panel.Get())
		{
			P->SetVisibility(ESlateVisibility::Collapsed);
		}
		return;
	}
	if (!Panel.IsValid())
	{
		APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
		if (!PC)
		{
			return;
		}
		UTASimPanelWidget* P = CreateWidget<UTASimPanelWidget>(PC, UTASimPanelWidget::StaticClass());
		if (!P)
		{
			return;
		}
		P->OnPlayPause = [this]()
		{
			if (Driver.IsPlaying()) { Pause(); } else { FString Err; Play(&Err); }
		};
		P->OnRestart = [this]() { Restart(); };
		P->OnSpeed = [this]() { SetSpeed(UTASimPanelWidget::NextSpeed(Driver.GetSpeed())); };
		P->OnClose = [this]() { Stop(); };
		P->OnDecide = [this]() { OpenDecide(); };
		P->OnInsights = [this]() { OpenInsights(); };
		P->OnLabels = [this]() { SetDepthLabels(!bDepthLabels); };
		P->OnRainfallMoved = [this](float) { bRainDragging = true; };
		P->OnRainfallReleased = [this](float Mm) { bRainDragging = false; RequestRainfall(Mm); };
		P->OnScrubbed = [this](float F) { SinceScrubInput = 0.f; RequestScrub(F); };
		P->SetLabelsOn(bDepthLabels);
		P->AddToViewport(150);
		P->SetAnchorsInViewport(FAnchors(1.f, 0.f, 1.f, 0.f));
		P->SetAlignmentInViewport(FVector2D(1.f, 0.f));
		P->SetPositionInViewport(FVector2D(-16.f, 96.f), /*bRemoveDPIScale=*/false);
		Panel = P;
	}
	if (UTASimPanelWidget* P = Panel.Get())
	{
		P->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
}

void UTATwinSimService::PushToPanel()
{
	if (UTASimPanelWidget* P = Panel.Get())
	{
		P->Refresh(Driver.GetSnapshot(), Driver.IsPlaying(), Driver.GetSpeed());
		// The sliders follow the simulation, except while you are dragging them (or just let go and the re-run is waiting).
		if (!bRainDragging && !RainDebounce.IsPending())
		{
			P->SetRainfall(Driver.GetRainfallTotalMm(), Driver.GetRainMultiplier(), FTASimDriver::MinRainfallMm, FTASimDriver::MaxRainfallMm);
		}
		if (SinceScrubInput > 0.6f && !ScrubDebounce.IsPending())
		{
			P->SetScrub(Driver.GetSnapshot().TimeMin, Driver.GetSnapshot().DurationMin);
		}
	}
}

bool UTATwinSimService::GenerateBriefs(TArray<FTAAgencyBrief>& OutBriefs, FString* OutError)
{
	auto Fail = [&](const FString& Why) { if (OutError) { *OutError = Why; } return false; };
	if (!Driver.IsReady())
	{
		return Fail(TEXT("There is no simulation run yet. Start it first (F6)."));
	}
	TArray<FTAAgencyDef> Defs;
	FString Error;
	if (!FTAAgencyInsights::LoadDefsFile(FTAAgencyInsights::GetDefaultDefsPath(), Defs, Error))
	{
		return Fail(Error);
	}
	FTAAgencyContext Ctx;
	Ctx.Snapshot = Driver.GetSnapshot();
	Ctx.Data = Driver.GetData();
	Ctx.Model = &Driver.GetModel();
	Ctx.Graph = &Driver.GetGraph();
	Ctx.Closed = &Driver.GetClosedLinks();
	Ctx.Sensors = &Driver.GetSensors();
	for (const FTAAgencyDef& D : Defs) { if (D.bEnabled) { ++Ctx.AgenciesNotified; } }
	const FString RunId = FDateTime::UtcNow().ToString(TEXT("%Y%m%d-%H%M%S"));
	const FString RunLabel = FString::Printf(TEXT("%s - t+%.0f min of %.0f"), *Driver.GetScenario().Name, Ctx.Snapshot.TimeMin, Ctx.Snapshot.DurationMin);
	OutBriefs = FTAAgencyInsights::Generate(Defs, Ctx, RunId, RunLabel);
	return OutBriefs.Num() > 0 || Fail(TEXT("No agency is enabled in agencies.json."));
}

void UTATwinSimService::RequestDisseminate()
{
	UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	UTAToastSubsystem* Toast = GI ? GI->GetSubsystem<UTAToastSubsystem>() : nullptr;
	TArray<FTAAgencyBrief> Briefs;
	FString Error;
	if (!GenerateBriefs(Briefs, &Error))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Disseminate: %s"), *Error);
		if (Toast) { Toast->Show(Error, ETAToastKind::Warning); }
		return;
	}
	const bool bMailbox = FTADisseminator::IsMailboxConfigured(GI);
	FString App = TEXT("twinarchitect");
	if (const UTASettingsSubsystem* Settings = GI ? GI->GetSubsystem<UTASettingsSubsystem>() : nullptr) { App = Settings->GetSettings().MailSocketApp; }
	TArray<FString> Names;
	for (const FTAAgencyBrief& B : Briefs) { Names.Add(B.AgencyName); }
	const FString Delivery = bMailbox
		? FString::Printf(TEXT("One text message per agency is sent to the MailSocket assistant as app '%s'."), *App)
		: FString(TEXT("The mailbox is not configured, so the files are saved only."));
	const FString Message = FString::Printf(TEXT("%s\n\nAgencies: %s.\n\n%s\n\n%s\n\nThe briefs are written as files first. Nothing goes to any agency system."),
		*FTAAgencyBrief::SimulationLabel(), *FString::Join(Names, TEXT(", ")), *Briefs[0].RunLabel, *Delivery);

	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC)
	{
		return;
	}
	if (!Confirm.IsValid())
	{
		UTAConfirmDialogWidget* Dialog = CreateWidget<UTAConfirmDialogWidget>(PC, UTAConfirmDialogWidget::StaticClass());
		if (!Dialog) { return; }
		Dialog->AddToViewport(300);
		Confirm = Dialog;
	}
	const FString RunId = Briefs[0].RunId;
	Confirm->ShowDialog(FText::FromString(TEXT("Disseminate flood briefs")), FText::FromString(Message),
		{ FText::FromString(FString::Printf(TEXT("Send to %d agencies"), Briefs.Num())), FText::FromString(TEXT("Cancel")) },
		[this, Briefs, RunId, bMailbox, GI](int32 Choice)
		{
			if (Choice != 0) { return; }
			FString Err;
			if (!ExecuteDisseminate(Briefs, RunId, bMailbox, FTADisseminator::MakeGatewaySender(GI), &Err))
			{
				UE_LOG(LogTwinArchitect, Warning, TEXT("Disseminate: %s"), *Err);
				if (UTAToastSubsystem* T = GI ? GI->GetSubsystem<UTAToastSubsystem>() : nullptr) { T->Show(Err, ETAToastKind::Error); }
			}
		});
}

bool UTATwinSimService::ExecuteDisseminate(const TArray<FTAAgencyBrief>& Briefs, const FString& RunId, bool bMailbox, FTADisseminator::FSendFn Sender, FString* OutError)
{
	UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	FString ProjectName = TEXT("project");
	if (const UTAProjectSubsystem* Project = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr) { ProjectName = Project->GetProject().Name; }
	const FString RunLabel = Briefs.Num() > 0 ? Briefs[0].RunLabel : FString();
	const FString Dir = FTABriefExport::MakeRunDir(ProjectName, RunId);
	TMap<FString, FString> JsonPaths;
	FString Error;
	if (!FTABriefExport::WriteRunFiles(Dir, Briefs, RunId, RunLabel, JsonPaths, Error))
	{
		if (OutError) { *OutError = Error; }
		return false;
	}
	LastExportDir = Dir;
	TArray<FTADisseminateItem> Items;
	for (const FTAAgencyBrief& B : Briefs)
	{
		FTADisseminateItem Item;
		Item.AgencyId = B.AgencyId;
		Item.AgencyName = B.AgencyName;
		const FString Json = JsonPaths.FindRef(B.AgencyId);
		Item.Body = FTABriefExport::BuildMessage(B, Json, FPaths::ChangeExtension(Json, TEXT("md")));
		Items.Add(MoveTemp(Item));
	}
	Disseminator = MakeShared<FTADisseminator>();
	bDisseminateReported = false;
	Disseminator->OnChanged = [this]() { ReportDisseminate(); PushToDecide(); };
	Disseminator->Begin(Items, bMailbox, MoveTemp(Sender));
	UE_LOG(LogTwinArchitect, Log, TEXT("Disseminate: briefs written to %s"), *Dir);
	return true;
}

void UTATwinSimService::RetryDisseminate()
{
	if (Disseminator.IsValid())
	{
		bDisseminateReported = false;
		Disseminator->RetryFailed();
	}
}

void UTATwinSimService::ReportDisseminate()
{
	if (!Disseminator.IsValid() || bDisseminateReported || !Disseminator->IsFinished())
	{
		return;
	}
	bDisseminateReported = true;
	const int32 Total = Disseminator->GetItems().Num();
	const int32 Sent = Disseminator->CountWithStatus(ETADisseminateStatus::Sent);
	const int32 Failed = Disseminator->CountWithStatus(ETADisseminateStatus::Failed);
	const int32 Saved = Disseminator->CountWithStatus(ETADisseminateStatus::Saved);
	FString Text;
	ETAToastKind Kind = ETAToastKind::Success;
	if (Saved == Total) { Text = FString::Printf(TEXT("Briefs saved (mailbox not configured): %s"), *LastExportDir); Kind = ETAToastKind::Info; }
	else if (Failed == 0) { Text = FString::Printf(TEXT("Disseminated to %d/%d agencies"), Sent, Total); }
	else { Text = FString::Printf(TEXT("%d/%d sent - %d failed (ta.sim retry)"), Sent, Total, Failed); Kind = ETAToastKind::Warning; }
	UE_LOG(LogTwinArchitect, Log, TEXT("Disseminate: %s"), *Text);
	{
		// The Console's notification bell lists it (SIMULATION data, so it says so).
		FString SavePath;
		if (UGameInstance* GI2 = GetWorld() ? GetWorld()->GetGameInstance() : nullptr)
		{
			if (const UTAProjectSubsystem* Project = GI2->GetSubsystem<UTAProjectSubsystem>()) { SavePath = Project->GetCurrentSavePath(); }
		}
		FTANotifications::Add(Text + TEXT(" (SIMULATION)"), SavePath);
	}
	if (UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr)
	{
		if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>()) { Toast->Show(Text, Kind, 6.f); }
	}
}

FTAAgencyContext UTATwinSimService::MakeContext() const
{
	FTAAgencyContext Ctx;
	Ctx.Snapshot = Driver.GetSnapshot();
	Ctx.Data = Driver.GetData();
	Ctx.Model = &Driver.GetModel();
	Ctx.Graph = &Driver.GetGraph();
	Ctx.Closed = &Driver.GetClosedLinks();
	Ctx.Sensors = &Driver.GetSensors();
	return Ctx;
}

FTAInsightsModel UTATwinSimService::BuildInsightsModel() const
{
	return Driver.IsReady() ? FTAInsightsModelBuilder::Build(MakeContext()) : FTAInsightsModel();
}

bool UTATwinSimService::IsInsightsOpen() const
{
	return bInsightsOpen;
}

void UTATwinSimService::RefreshInsightFilterSets()
{
	InsightsBuildingIds.Reset();
	InsightsLinkIds.Reset();
	if (!InsightsFilter.IsActive() || !Driver.IsReady())
	{
		return;
	}
	const FTAAgencyContext Ctx = MakeContext();
	if (InsightsFilter.Tab == ETAInsightsTab::Buildings)
	{
		InsightsBuildingIds.Append(FTAInsightsModelBuilder::BuildingIdsForSlice(Ctx, InsightsFilter.SliceIndex));
	}
	else if (InsightsFilter.Tab == ETAInsightsTab::Roads)
	{
		InsightsLinkIds.Append(FTAInsightsModelBuilder::RoadLinkIdsForSlice(Ctx, InsightsFilter.SliceIndex));
	}
}

void UTATwinSimService::PushToInsights()
{
	if (bInsightsOpen)
	{
		if (UTAFloodInsightsDrawer* D = Insights.Get())
		{
			D->SetModel(BuildInsightsModel(), InsightsFilter);
		}
	}
}

void UTATwinSimService::OpenInsights()
{
	CloseDecide();
	if (!bRunning && !Start())
	{
		return;
	}
	bInsightsOpen = true;
	if (!bHeadless)
	{
		if (!Insights.IsValid())
		{
			APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
			UTAFloodInsightsDrawer* D = PC ? CreateWidget<UTAFloodInsightsDrawer>(PC, UTAFloodInsightsDrawer::StaticClass()) : nullptr;
			if (!D)
			{
				bInsightsOpen = false;
				return;
			}
			D->OnTabChosen = [this](ETAInsightsTab Tab) { SetInsightsTab(Tab); };
			D->OnSliceChosen = [this](int32 Slice) { SelectInsightsSlice(Slice); };
			D->OnShowAll = [this]() { ClearInsightsFilter(); };
			D->OnRowChosen = [this](const FTAInsightsRow& Row) { FocusInsightsRow(Row); };
			D->OnClosed = [this]() { CloseInsights(); };
			D->AddToViewport(160);
			D->SetAnchorsInViewport(FAnchors(1.f, 0.f, 1.f, 0.f));
			D->SetAlignmentInViewport(FVector2D(1.f, 0.f));
			D->SetPositionInViewport(FVector2D(-16.f, 64.f), /*bRemoveDPIScale=*/false);
			Insights = D;
		}
		if (UTASimPanelWidget* P = Panel.Get())
		{
			P->SetVisibility(ESlateVisibility::Collapsed); // the drawer replaces the card while open
		}
		if (UTAFloodInsightsDrawer* D = Insights.Get())
		{
			D->SetModel(BuildInsightsModel(), InsightsFilter);
			D->OpenDrawer();
		}
	}
}

void UTATwinSimService::CloseInsights()
{
	if (!bInsightsOpen)
	{
		return;
	}
	bInsightsOpen = false;
	ClearInsightsFilter();
	if (!bHeadless)
	{
		if (UTAFloodInsightsDrawer* D = Insights.Get())
		{
			if (D->IsDrawerOpen())
			{
				D->OnClosed = nullptr; // do not come back here
				D->CloseDrawer();
				D->OnClosed = [this]() { CloseInsights(); };
			}
		}
		if (bRunning)
		{
			if (UTASimPanelWidget* P = Panel.Get()) { P->SetVisibility(ESlateVisibility::SelfHitTestInvisible); }
		}
	}
}

void UTATwinSimService::ToggleInsights()
{
	if (bInsightsOpen) { CloseInsights(); } else { OpenInsights(); }
}

void UTATwinSimService::SetInsightsTab(ETAInsightsTab Tab)
{
	if (InsightsFilter.Tab != Tab)
	{
		const bool bHadFilter = InsightsFilter.IsActive();
		InsightsFilter.Tab = Tab;
		InsightsFilter.SliceIndex = INDEX_NONE;
		if (bHadFilter)
		{
			RefreshViews(true); // the old tab's isolation ends
		}
	}
	PushToInsights();
}

void UTATwinSimService::SelectInsightsSlice(int32 SliceIndex)
{
	if (InsightsFilter.Tab != ETAInsightsTab::Buildings && InsightsFilter.Tab != ETAInsightsTab::Roads)
	{
		return;
	}
	const FTAInsightsModel Model = BuildInsightsModel();
	const FTAInsightsTabModel& T = InsightsFilter.Tab == ETAInsightsTab::Buildings ? Model.Buildings : Model.Roads;
	if (!T.Slices.IsValidIndex(SliceIndex) || T.Slices[SliceIndex].Count <= 0)
	{
		return; // an empty class does nothing
	}
	if (InsightsFilter.SliceIndex == SliceIndex)
	{
		ClearInsightsFilter();
		return;
	}
	InsightsFilter.SliceIndex = SliceIndex;
	RefreshInsightFilterSets();
	RefreshViews(true);
	if (!bHeadless)
	{
		double S = 0, W = 0, N = 0, E = 0;
		const FTAAgencyContext Ctx = MakeContext();
		bool bHave = false;
		if (InsightsFilter.Tab == ETAInsightsTab::Buildings)
		{
			bHave = Ctx.Data && FTAInsightsModelBuilder::BoundsOfBuildings(*Ctx.Data, InsightsBuildingIds, S, W, N, E);
		}
		else
		{
			bHave = Ctx.Graph && FTAInsightsModelBuilder::BoundsOfLinks(*Ctx.Graph, InsightsLinkIds.Array(), S, W, N, E);
		}
		if (bHave) { FrameOnBounds(S, W, N, E); }
	}
	PushToInsights();
}

void UTATwinSimService::ClearInsightsFilter()
{
	if (!InsightsFilter.IsActive())
	{
		return;
	}
	InsightsFilter.SliceIndex = INDEX_NONE;
	InsightsBuildingIds.Reset();
	InsightsLinkIds.Reset();
	RefreshViews(true);
}

void UTATwinSimService::FrameOnBounds(double South, double West, double North, double East)
{
	UWorld* World = GetWorld();
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	ATAMapPawn* Pawn = PC ? Cast<ATAMapPawn>(PC->GetPawn()) : nullptr;
	if (!Geo || !Pawn)
	{
		return;
	}
	const FVector A = Geo->GeoToWorld(FTAGeoPoint{ South, West, GroundAlt(South, West) });
	const FVector B = Geo->GeoToWorld(FTAGeoPoint{ North, East, GroundAlt(North, East) });
	FBox Box(ForceInit);
	Box += A;
	Box += B;
	// At least 300 m across so a single building does not put the camera on its roof.
	const FVector Centre = Box.GetCenter();
	const FVector Min(FMath::Min(Box.Min.X, Centre.X - 15000.0), FMath::Min(Box.Min.Y, Centre.Y - 15000.0), Box.Min.Z);
	const FVector Max(FMath::Max(Box.Max.X, Centre.X + 15000.0), FMath::Max(Box.Max.Y, Centre.Y + 15000.0), Box.Max.Z);
	Pawn->FrameBounds(FBox(Min, Max));
}

// ---------------------------------------------------------------------------------------------------------------------
// Depth labels (BT-81)
// ---------------------------------------------------------------------------------------------------------------------

bool UTATwinSimService::LabelsWanted() const
{
	return bDepthLabels || (InsightsFilter.IsActive() && InsightsFilter.Tab == ETAInsightsTab::Buildings);
}

void UTATwinSimService::SetDepthLabels(bool bOn)
{
	bDepthLabels = bOn;
	RebuildLabelCandidates();
	UpdateScreenLabels();
	if (UTASimPanelWidget* P = Panel.Get()) { P->SetLabelsOn(bOn); }
}

void UTATwinSimService::RebuildLabelCandidates()
{
	LabelWorld.Reset();
	if (!LabelsWanted() || !Driver.IsReady())
	{
		return;
	}
	const FTAAgencyContext Ctx = MakeContext();
	TMap<FString, float> Depths;
	for (const FTAExposedBuilding& E : FTAAgencyInsights::ComputeFacts(Ctx).Exposed) { Depths.Add(E.Id, E.DepthM); }
	const bool bFiltered = InsightsFilter.IsActive() && InsightsFilter.Tab == ETAInsightsTab::Buildings;
	UTAGeoSubsystem* Geo = (!bHeadless && GetWorld()) ? GetWorld()->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	for (const FTATwinBuilding& B : Driver.GetData()->Buildings)
	{
		const float* D = Depths.Find(B.Id);
		if (!D || (bFiltered && !InsightsBuildingIds.Contains(B.Id)))
		{
			continue;
		}
		FLabelWorld L;
		L.Id = B.Id;
		L.Depth = *D;
		if (Geo)
		{
			L.Cm = Geo->GeoToWorld(FTAGeoPoint{ B.Centroid.Lat, B.Centroid.Lon, GroundAlt(B.Centroid.Lat, B.Centroid.Lon) + FMath::Max(B.HeightM, 3.f) });
		}
		LabelWorld.Add(L);
	}
}

void UTATwinSimService::UpdateScreenLabels()
{
	ShownLabels = 0;
	if (bHeadless || !GetWorld())
	{
		return;
	}
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	UTADepthLabelWidget* W = LabelsWidget.Get();
	if (!PC || !W)
	{
		return;
	}
	if (!bRunning)
	{
		W->HideAll();
		return;
	}
	FVector CamLoc;
	FRotator CamRot;
	PC->GetPlayerViewPoint(CamLoc, CamRot);
	int32 SizeX = 0, SizeY = 0;
	PC->GetViewportSize(SizeX, SizeY);
	const float Scale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(PC), 0.1f);

	auto Project = [&](const FVector& WorldCm, FVector2D& OutSlate, float& OutDistM) -> bool
	{
		FVector2D Px;
		OutDistM = static_cast<float>(FVector::Dist(WorldCm, CamLoc) / 100.0);
		if (!PC->ProjectWorldLocationToScreen(WorldCm, Px, /*bPlayerViewportRelative=*/false)) { return false; }
		if (Px.X < 0 || Px.Y < 0 || Px.X > SizeX || Px.Y > SizeY) { return false; }
		OutSlate = Px / Scale;
		return true;
	};

	if (LabelsWanted())
	{
		TArray<FTADepthLabelCandidate> Candidates;
		Candidates.Reserve(LabelWorld.Num());
		for (const FLabelWorld& L : LabelWorld)
		{
			FTADepthLabelCandidate C;
			C.Id = L.Id;
			C.DepthM = L.Depth;
			C.bOnScreen = Project(L.Cm, C.Screen, C.DistanceM);
			Candidates.Add(C);
		}
		const TArray<FTADepthLabelPlaced> Placed = FTADepthLabels::Declutter(Candidates);
		ShownLabels = Placed.Num();
		W->Present(Placed);
	}
	else
	{
		W->Present({});
	}

	// The focus name label.
	if (FocusKind != EFocusKind::None && bFocusAnchorValid)
	{
		FVector2D S;
		float Dist = 0.f;
		const bool bOn = Project(FocusAnchorCm, S, Dist);
		W->SetFocusLabel(FocusLabel, S, bOn);
	}
	else
	{
		W->SetFocusLabel(FString(), FVector2D::ZeroVector, false);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Focus (BT-88)
// ---------------------------------------------------------------------------------------------------------------------

namespace TAFocusService
{
	static void SizeOf(const TArray<FTAGeoPoint>& Pts, float& OutWidthM, float& OutDepthM, FTAGeoPoint& OutCentre)
	{
		double S = 90, N = -90, W = 180, E = -180;
		for (const FTAGeoPoint& P : Pts) { S = FMath::Min(S, P.Lat); N = FMath::Max(N, P.Lat); W = FMath::Min(W, P.Lon); E = FMath::Max(E, P.Lon); }
		const double MidLat = 0.5 * (S + N);
		OutDepthM = static_cast<float>((N - S) * 111320.0);
		OutWidthM = static_cast<float>((E - W) * 111320.0 * FMath::Cos(FMath::DegreesToRadians(MidLat)));
		OutCentre = FTAGeoPoint{ MidLat, 0.5 * (W + E), 0.0 };
	}
}

bool UTATwinSimService::HasFocus() const
{
	return FocusKind != EFocusKind::None;
}

void UTATwinSimService::EnsureFocusVisual()
{
	if (bHeadless || !GetWorld() || FocusVisual.IsValid())
	{
		return;
	}
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	FocusVisual = GetWorld()->SpawnActor<ATAFocusActor>(AnchorCm, FRotator::ZeroRotator, Params);
	if (!LabelsWidget.IsValid())
	{
		APlayerController* PC = GetWorld()->GetFirstPlayerController();
		if (UTADepthLabelWidget* W = PC ? CreateWidget<UTADepthLabelWidget>(PC, UTADepthLabelWidget::StaticClass()) : nullptr)
		{
			W->AddToViewport(120);
			LabelsWidget = W;
		}
	}
}

void UTATwinSimService::FinishFocus(EFocusKind Kind, const FString& Id, const FString& Label, const FVector& AnchorCm_, bool bAnchorValid,
	const FTAGeoPoint& FlyPoint, float DistanceM)
{
	FocusKind = Kind;
	FocusId = Id;
	FocusLabel = Label;
	FocusAnchorCm = AnchorCm_;
	bFocusAnchorValid = bAnchorValid;
	if (!bHeadless && GetWorld())
	{
		APlayerController* PC = GetWorld()->GetFirstPlayerController();
		if (ATAMapPawn* Pawn = PC ? Cast<ATAMapPawn>(PC->GetPawn()) : nullptr)
		{
			Pawn->FlyTo(FlyPoint, DistanceM, 0.f, FTAFocusFraming::PitchDeg);
		}
		if (UGameInstance* GI = GetWorld()->GetGameInstance())
		{
			if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>())
			{
				Toast->Show(FString::Printf(TEXT("Focused %s - Esc to clear"), *Label), ETAToastKind::Info, 4.f);
			}
		}
	}
	UE_LOG(LogTwinArchitect, Log, TEXT("Focus: %s"), *Label);
}

bool UTATwinSimService::FocusBuilding(const FString& Id, FString* OutError)
{
	auto Fail = [&](const FString& Why) { if (OutError) { *OutError = Why; } return false; };
	if (!Driver.IsReady()) { return Fail(TEXT("Start the simulation first (F6).")); }
	const FTATwinBuilding* B = Driver.GetData()->FindBuilding(Id);
	if (!B || B->Footprint.Num() < 3) { return Fail(FString::Printf(TEXT("There is no building '%s'."), *Id)); }

	// The new focus replaces the old one (one at a time); only after the target is known to exist.
	float Depth = Driver.GetModel().DepthAt(B->Centroid.Lat, B->Centroid.Lon);
	for (const FTAGeoPoint& P : B->Footprint) { Depth = FMath::Max(Depth, Driver.GetModel().DepthAt(P.Lat, P.Lon)); }
	const ETAFloodClass Class = FTAImpactAnalysis::ClassifyDepth(Depth);
	float WidthM = 0.f, DepthSizeM = 0.f;
	FTAGeoPoint Centre;
	TAFocusService::SizeOf(B->Footprint, WidthM, DepthSizeM, Centre);
	const float HeightM = FMath::Max(B->HeightM, 3.f);
	const FString Label = B->Name.IsEmpty() ? FString::Printf(TEXT("Building #%s"), *B->Id) : B->Name;
	FVector Anchor = FVector::ZeroVector;
	bool bAnchor = false;

	if (!bHeadless && GetWorld())
	{
		EnsureFocusVisual();
		UTAGeoSubsystem* Geo = GetWorld()->GetSubsystem<UTAGeoSubsystem>();
		if (ATAFocusActor* V = FocusVisual.Get())
		{
			const double BaseAlt = GroundAlt(B->Centroid.Lat, B->Centroid.Lon);
			const FVector Origin = V->GetActorLocation();
			TArray<FVector2D> Ring;
			for (const FTAGeoPoint& P : B->Footprint)
			{
				const FVector L = (Geo->GeoToWorld(FTAGeoPoint{ P.Lat, P.Lon, BaseAlt }) - Origin) / 100.0;
				Ring.Add(FVector2D(L.X, L.Y));
			}
			const FVector C = (Geo->GeoToWorld(FTAGeoPoint{ B->Centroid.Lat, B->Centroid.Lon, BaseAlt }) - Origin) / 100.0;
			static const FLinearColor Bands[4] = { ATAFocusActor::AccentColour(), FLinearColor(0.91f, 0.64f, 0.24f, 1.f), FLinearColor(0.89f, 0.38f, 0.23f, 1.f), FLinearColor(0.78f, 0.13f, 0.23f, 1.f) };
			V->ShowVolume(Ring, static_cast<float>(C.Z), static_cast<float>(C.Z) + HeightM, Bands[static_cast<int32>(Class)]);
			Anchor = Geo->GeoToWorld(FTAGeoPoint{ B->Centroid.Lat, B->Centroid.Lon, BaseAlt + HeightM + 4.0 });
			bAnchor = true;
		}
	}
	FinishFocus(EFocusKind::Building, B->Id, Label, Anchor, bAnchor, B->Centroid, FTAFocusFraming::DistanceFor(WidthM, DepthSizeM, HeightM));
	return true;
}

bool UTATwinSimService::FocusLink(int32 LinkIndex, FString* OutError)
{
	auto Fail = [&](const FString& Why) { if (OutError) { *OutError = Why; } return false; };
	if (!Driver.IsReady()) { return Fail(TEXT("Start the simulation first (F6).")); }
	if (LinkIndex < 0 || LinkIndex >= Driver.GetGraph().GetLinkCount()) { return Fail(FString::Printf(TEXT("There is no road link %d."), LinkIndex)); }
	const FTARoadLink& Link = Driver.GetGraph().GetLink(LinkIndex);
	if (Link.Points.Num() < 2) { return Fail(TEXT("That link has no shape.")); }
	float WidthM = 0.f, DepthSizeM = 0.f;
	FTAGeoPoint Centre;
	TAFocusService::SizeOf(Link.Points, WidthM, DepthSizeM, Centre);
	const FString Label = Link.Name.IsEmpty() ? FString::Printf(TEXT("Road link #%d"), LinkIndex) : FString::Printf(TEXT("%s (link #%d)"), *Link.Name, LinkIndex);
	FVector Anchor = FVector::ZeroVector;
	bool bAnchor = false;
	if (!bHeadless && GetWorld())
	{
		EnsureFocusVisual();
		UTAGeoSubsystem* Geo = GetWorld()->GetSubsystem<UTAGeoSubsystem>();
		if (ATAFocusActor* V = FocusVisual.Get())
		{
			const FVector Origin = V->GetActorLocation();
			TArray<FVector> Pts;
			for (const FTAGeoPoint& P : Link.Points) { Pts.Add((Geo->GeoToWorld(FTAGeoPoint{ P.Lat, P.Lon, GroundAlt(P.Lat, P.Lon) }) - Origin) / 100.0); }
			V->ShowLine(Pts);
			Anchor = Geo->GeoToWorld(FTAGeoPoint{ Centre.Lat, Centre.Lon, GroundAlt(Centre.Lat, Centre.Lon) + 8.0 });
			bAnchor = true;
		}
	}
	FinishFocus(EFocusKind::Link, FString::FromInt(LinkIndex), Label, Anchor, bAnchor, Centre, FTAFocusFraming::DistanceFor(WidthM, DepthSizeM, 0.f));
	return true;
}

bool UTATwinSimService::FocusPointEntity(EFocusKind Kind, const FString& Id, const FString& Label, const FTAGeoPoint& Point)
{
	FVector Anchor = FVector::ZeroVector;
	bool bAnchor = false;
	if (!bHeadless && GetWorld())
	{
		EnsureFocusVisual();
		UTAGeoSubsystem* Geo = GetWorld()->GetSubsystem<UTAGeoSubsystem>();
		if (ATAFocusActor* V = FocusVisual.Get())
		{
			const double Alt = GroundAlt(Point.Lat, Point.Lon);
			const FVector C = (Geo->GeoToWorld(FTAGeoPoint{ Point.Lat, Point.Lon, Alt }) - V->GetActorLocation()) / 100.0;
			V->ShowMarker(C);
			Anchor = Geo->GeoToWorld(FTAGeoPoint{ Point.Lat, Point.Lon, Alt + 46.0 });
			bAnchor = true;
		}
	}
	FinishFocus(Kind, Id, Label, Anchor, bAnchor, Point, FTAFocusFraming::PointDistanceM);
	return true;
}

bool UTATwinSimService::FocusFacility(const FString& Id, FString* OutError)
{
	if (!Driver.IsReady()) { if (OutError) { *OutError = TEXT("Start the simulation first (F6)."); } return false; }
	const FTATwinFacility* F = Driver.GetData()->FindFacility(Id);
	if (!F) { if (OutError) { *OutError = FString::Printf(TEXT("There is no facility '%s'."), *Id); } return false; }
	return FocusPointEntity(EFocusKind::Facility, F->Id, F->Name, F->Point);
}

bool UTATwinSimService::FocusSensor(const FString& Id, FString* OutError)
{
	if (!Driver.IsReady()) { if (OutError) { *OutError = TEXT("Start the simulation first (F6)."); } return false; }
	const FTASensor* S = Driver.GetSensors().Find(Id);
	if (!S) { if (OutError) { *OutError = FString::Printf(TEXT("There is no sensor '%s'."), *Id); } return false; }
	return FocusPointEntity(EFocusKind::Sensor, S->Id, S->Name, S->Point);
}

void UTATwinSimService::ClearFocus()
{
	if (FocusKind == EFocusKind::None)
	{
		return;
	}
	FocusKind = EFocusKind::None;
	FocusId.Reset();
	FocusLabel.Reset();
	bFocusAnchorValid = false;
	if (ATAFocusActor* V = FocusVisual.Get()) { V->Clear(); }
	if (UTADepthLabelWidget* W = LabelsWidget.Get()) { W->SetFocusLabel(FString(), FVector2D::ZeroVector, false); }
}

void UTATwinSimService::FocusInsightsRow(const FTAInsightsRow& Row)
{
	FString Error;
	const bool bOk = InsightsFilter.Tab == ETAInsightsTab::Sensors ? FocusSensor(Row.Id, &Error) : FocusFacility(Row.Id, &Error);
	if (!bOk)
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Focus: %s"), *Error);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Console: ta.focus
// ---------------------------------------------------------------------------------------------------------------------
static FAutoConsoleCommandWithWorldAndArgs GTAFocusCmd(
	TEXT("ta.focus"),
	TEXT("Focus one thing on the map. ta.focus building <id> | link <index> | facility <id> | sensor <id> | clear. Esc clears it."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UTATwinSimService* Sim = World ? World->GetSubsystem<UTATwinSimService>() : nullptr;
		if (!Sim || Args.Num() == 0)
		{
			UE_LOG(LogTwinArchitect, Log, TEXT("ta.focus building <id> | link <index> | facility <id> | sensor <id> | clear"));
			return;
		}
		FString Error;
		const FString Kind = Args[0].ToLower();
		bool bOk = true;
		if (Kind == TEXT("clear")) { Sim->ClearFocus(); }
		else if (Args.Num() < 2) { bOk = false; Error = TEXT("Give an id."); }
		else if (Kind == TEXT("building")) { bOk = Sim->FocusBuilding(Args[1], &Error); }
		else if (Kind == TEXT("link")) { bOk = Sim->FocusLink(FCString::Atoi(*Args[1]), &Error); }
		else if (Kind == TEXT("facility")) { bOk = Sim->FocusFacility(Args[1], &Error); }
		else if (Kind == TEXT("sensor")) { bOk = Sim->FocusSensor(Args[1], &Error); }
		else { bOk = false; Error = TEXT("Unknown kind."); }
		if (!bOk) { UE_LOG(LogTwinArchitect, Warning, TEXT("ta.focus: %s"), *Error); }
	}));

FTADecideModel UTATwinSimService::BuildDecideModel() const
{
	if (!Driver.IsReady())
	{
		return FTADecideModel();
	}
	return FTADecideModelBuilder::Build(DecideBriefs, BuildInsightsModel(), Driver.GetSnapshot(), Disseminator.Get());
}

void UTATwinSimService::PushToDecide()
{
	if (bDecideOpen)
	{
		if (UTADecideDrawer* D = Decide.Get())
		{
			D->SetModel(BuildDecideModel());
		}
	}
}

void UTATwinSimService::OpenDecide()
{
	if (!bRunning && !Start())
	{
		return;
	}
	CloseInsights();
	Driver.Pause(); // the map behind the card shows the flood as it stands
	FString Error;
	DecideBriefs.Reset();
	if (!GenerateBriefs(DecideBriefs, &Error))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Decide: %s"), *Error);
		if (UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr)
		{
			if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>()) { Toast->Show(Error, ETAToastKind::Warning); }
		}
	}
	bDecideOpen = true;
	if (!bHeadless)
	{
		if (!Decide.IsValid())
		{
			APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
			UTADecideDrawer* D = PC ? CreateWidget<UTADecideDrawer>(PC, UTADecideDrawer::StaticClass()) : nullptr;
			if (!D)
			{
				bDecideOpen = false;
				return;
			}
			D->OnDisseminate = [this]() { RequestDisseminate(); };
			D->OnOpenDashboard = [this](const FString& Id) { FString E; if (!OpenDashboard(Id, &E)) { UE_LOG(LogTwinArchitect, Warning, TEXT("Dashboard: %s"), *E); } };
			D->OnClosed = [this]() { CloseDecide(); };
			D->AddToViewport(160);
			D->SetAnchorsInViewport(FAnchors(1.f, 0.f, 1.f, 0.f));
			D->SetAlignmentInViewport(FVector2D(1.f, 0.f));
			D->SetPositionInViewport(FVector2D(-16.f, 48.f), /*bRemoveDPIScale=*/false);
			Decide = D;
		}
		if (UTASimPanelWidget* P = Panel.Get()) { P->SetVisibility(ESlateVisibility::Collapsed); }
		if (UTADecideDrawer* D = Decide.Get())
		{
			D->SetModel(BuildDecideModel());
			D->OpenDrawer();
		}
		PushToPanel();
	}
}

void UTATwinSimService::CloseDecide()
{
	if (!bDecideOpen)
	{
		return;
	}
	bDecideOpen = false;
	if (!bHeadless)
	{
		if (UTADecideDrawer* D = Decide.Get())
		{
			if (D->IsDrawerOpen())
			{
				D->OnClosed = nullptr; // do not come back here
				D->CloseDrawer();
				D->OnClosed = [this]() { CloseDecide(); };
			}
		}
		if (bRunning && !bInsightsOpen)
		{
			if (UTASimPanelWidget* P = Panel.Get()) { P->SetVisibility(ESlateVisibility::SelfHitTestInvisible); }
		}
	}
}

void UTATwinSimService::ToggleDecide()
{
	if (bDecideOpen) { CloseDecide(); } else { OpenDecide(); }
}

FTADashboardModel UTATwinSimService::BuildDashboardModel(const FString& AgencyId) const
{
	// The briefs of this run; when the Decide step was not opened, generate them now.
	TArray<FTAAgencyBrief> Briefs = DecideBriefs;
	if (Briefs.Num() == 0)
	{
		const_cast<UTATwinSimService*>(this)->GenerateBriefs(Briefs, nullptr);
	}
	for (const FTAAgencyBrief& B : Briefs)
	{
		if (B.AgencyId == AgencyId)
		{
			return FTADashboardBuilder::Build(B, Disseminator.Get());
		}
	}
	return FTADashboardModel();
}

bool UTATwinSimService::OpenDashboard(const FString& AgencyId, FString* OutError)
{
	auto Fail = [&](const FString& Why) { if (OutError) { *OutError = Why; } return false; };
	if (!Driver.IsReady())
	{
		return Fail(TEXT("Start the simulation first (F6)."));
	}
	const FTADashboardModel M = BuildDashboardModel(AgencyId);
	if (M.AgencyId.IsEmpty())
	{
		return Fail(FString::Printf(TEXT("There is no agency '%s' (try civil_defense, traffic_police, ashghal_drainage, iccc, mme, mcit)."), *AgencyId));
	}
	bDashboardOpen = true;
	DashboardAgency = AgencyId;
	if (!bHeadless && GetWorld())
	{
		if (!Dashboard.IsValid())
		{
			APlayerController* PC = GetWorld()->GetFirstPlayerController();
			UTAAgencyDashboard* D = PC ? CreateWidget<UTAAgencyDashboard>(PC, UTAAgencyDashboard::StaticClass()) : nullptr;
			if (!D)
			{
				bDashboardOpen = false;
				return Fail(TEXT("The dashboard could not be created."));
			}
			D->OnRowChosen = [this](const FTADashRow& Row) { ExecuteDashRow(Row); };
			D->OnClosed = [this]() { bDashboardOpen = false; };
			D->AddToViewport(220);
			Dashboard = D;
		}
		Dashboard->ShowDashboard(M);
	}
	return true;
}

void UTATwinSimService::CloseDashboard()
{
	if (!bDashboardOpen)
	{
		return;
	}
	bDashboardOpen = false;
	if (UTAAgencyDashboard* D = Dashboard.Get())
	{
		D->HideDashboard();
	}
}

bool UTATwinSimService::FocusPoint(const FString& Label, const FTAGeoPoint& Point)
{
	return FocusPointEntity(EFocusKind::Point, FString::Printf(TEXT("%.5f,%.5f"), Point.Lat, Point.Lon), Label, Point);
}

void UTATwinSimService::ExecuteDashRow(const FTADashRow& Row)
{
	if (Row.Action == ETADashAction::None)
	{
		return;
	}
	CloseDashboard();
	FString Error;
	bool bOk = true;
	switch (Row.Action)
	{
	case ETADashAction::FocusBuilding: bOk = FocusBuilding(Row.TargetId, &Error); break;
	case ETADashAction::FocusFacility: bOk = FocusFacility(Row.TargetId, &Error); break;
	case ETADashAction::FocusSensor: bOk = FocusSensor(Row.TargetId, &Error); break;
	case ETADashAction::FocusPoint:
		bOk = Row.bHasPoint;
		if (bOk) { FocusPoint(Row.Label, FTAGeoPoint{ Row.Lat, Row.Lon, 0.0 }); } else { Error = TEXT("That row has no position."); }
		break;
	case ETADashAction::HighlightRoadClass:
		// Like the Roads tab of the insights: that group stays red, the other closed links dim, the camera frames it.
		SetInsightsTab(ETAInsightsTab::Roads);
		if (!(InsightsFilter.IsActive() && InsightsFilter.SliceIndex == Row.Group)) { SelectInsightsSlice(Row.Group); }
		break;
	default: break;
	}
	if (!bOk)
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Dashboard row: %s"), *Error);
	}
}

FString UTATwinSimService::DescribeStatus() const
{
	if (!Driver.IsReady())
	{
		return TEXT("Simulation: not started (ta.sim start).");
	}
	const FTASimSnapshot& S = Driver.GetSnapshot();
	return FString::Printf(TEXT("Simulation %s, t+%.0f of %.0f min, rain %.0f mm/h, depth max %.2f m, %d buildings affected, %d links closed, %d rerouted / %d cut, terrain %s. SIMULATION - not an official alert."),
		Driver.IsPlaying() ? TEXT("playing") : (bRunning ? TEXT("paused") : TEXT("stopped")), S.TimeMin, S.DurationMin, S.RainMmPerHour,
		S.MaxDepthM, S.Impact.BuildingsAffected, S.ClosedLinks, S.Reroutes.Rerouted, S.Reroutes.Cut, S.bTerrainEstimated ? TEXT("ESTIMATED") : TEXT("from map elevation"));
}

// ---------------------------------------------------------------------------------------------------------------------
// Console: ta.sim
// ---------------------------------------------------------------------------------------------------------------------
static FAutoConsoleCommandWithWorldAndArgs GTASimCmd(
	TEXT("ta.sim"),
	TEXT("Flood simulation. ta.sim start | play | pause | restart | stop | speed <1-60> | seek <minute> | cars on|off | disseminate | retry | insights | decide | rain <25-300 mm> | reroutes on|off | dashboard <agency id> | labels on|off | status. Keys: F6 simulation, F7 insights, F8 decide. See also ta.focus."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UTATwinSimService* Sim = World ? World->GetSubsystem<UTATwinSimService>() : nullptr;
		if (!Sim)
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("ta.sim: no simulation service in this world"));
			return;
		}
		const FString Cmd = Args.Num() > 0 ? Args[0].ToLower() : TEXT("status");
		FString Error;
		if (Cmd == TEXT("start")) { if (!Sim->Start(&Error)) { UE_LOG(LogTwinArchitect, Warning, TEXT("ta.sim start: %s"), *Error); } }
		else if (Cmd == TEXT("play")) { if (!Sim->Play(&Error)) { UE_LOG(LogTwinArchitect, Warning, TEXT("ta.sim play: %s"), *Error); } }
		else if (Cmd == TEXT("pause")) { Sim->Pause(); }
		else if (Cmd == TEXT("restart")) { Sim->Restart(); }
		else if (Cmd == TEXT("stop")) { Sim->Stop(); }
		else if (Cmd == TEXT("speed") && Args.Num() > 1) { Sim->SetSpeed(FCString::Atof(*Args[1])); }
		else if (Cmd == TEXT("seek") && Args.Num() > 1) { Sim->SeekTo(FCString::Atof(*Args[1])); }
		else if (Cmd == TEXT("disseminate")) { Sim->RequestDisseminate(); }
		else if (Cmd == TEXT("retry")) { Sim->RetryDisseminate(); }
		else if (Cmd == TEXT("insights")) { Sim->ToggleInsights(); }
		else if (Cmd == TEXT("decide")) { Sim->ToggleDecide(); }
		else if (Cmd == TEXT("dashboard") && Args.Num() > 1) { if (!Sim->OpenDashboard(Args[1], &Error)) { UE_LOG(LogTwinArchitect, Warning, TEXT("ta.sim dashboard: %s"), *Error); } }
		else if (Cmd == TEXT("labels") && Args.Num() > 1) { Sim->SetDepthLabels(Args[1].ToLower() != TEXT("off")); }
		else if (Cmd == TEXT("rain") && Args.Num() > 1) { Sim->SetRainfallTotal(FCString::Atof(*Args[1])); }
		else if (Cmd == TEXT("reroutes") && Args.Num() > 1) { Sim->SetShowReroutes(Args[1].ToLower() != TEXT("off")); }
		else if (Cmd == TEXT("cars") && Args.Num() > 1) { Sim->SetCarsVisible(Args[1].ToLower() != TEXT("off")); }
		UE_LOG(LogTwinArchitect, Log, TEXT("%s"), *Sim->DescribeStatus());
	}));
