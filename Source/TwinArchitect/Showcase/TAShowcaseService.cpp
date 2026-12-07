#include "Showcase/TAShowcaseService.h"
#include "Core/TATime.h"
#include "Building/TABuildingService.h"
#include "Camera/TACameraDirector.h"
#include "Core/TALog.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Environment/TAEnvironmentService.h"
#include "GameFramework/PlayerController.h"
#include "Geo/TAElevationService.h"
#include "Geo/TAGeoSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Showcase/TAGlowNetworkActor.h"
#include "Showcase/TAShowcase.h"
#include "Twin/TABuildingIntelService.h"
#include "Twin/TATwinData.h"
#include "Twin/TATwinSimService.h"
#include "UI/TAG2Screens.h"
#include "UI/TASemanticMapperScreen.h"
#include "UI/TAShowcaseHud.h"
#include "UI/TAToastSubsystem.h"
#include "UI/TAUseCaseDesignerScreen.h"

namespace TAShowcaseServicePrivate
{
	template <typename TEnum>
	static bool EnumFromWord(const FString& Word, TEnum& Out)
	{
		const UEnum* E = StaticEnum<TEnum>();
		if (!E) { return false; }
		const int64 V = E->GetValueByNameString(Word, EGetByNameFlags::CaseSensitive);
		if (V != INDEX_NONE) { Out = static_cast<TEnum>(V); return true; }
		// "twist" -> "Twist", "blueglass" -> "BlueGlass": a case-insensitive match on the short name.
		for (int32 i = 0; i < E->NumEnums() - 1; ++i)
		{
			if (E->GetNameStringByIndex(i).Equals(Word, ESearchCase::IgnoreCase)) { Out = static_cast<TEnum>(E->GetValueByIndex(i)); return true; }
		}
		return false;
	}

	static FString TrimId(const FString& S) { return S.TrimStartAndEnd(); }
}

int32 UTAShowcaseService::SimulatedTempC(ETAWeather Weather)
{
	switch (Weather)
	{
	case ETAWeather::Sunny:  return 31;
	case ETAWeather::Cloudy: return 28;
	case ETAWeather::Rainy:  return 22;
	case ETAWeather::Snowy:  return 0;
	case ETAWeather::Foggy:  return 24;
	}
	return 28;
}

FString UTAShowcaseService::WeatherWord(ETAWeather Weather)
{
	switch (Weather)
	{
	case ETAWeather::Sunny:  return TEXT("Clear sky");
	case ETAWeather::Cloudy: return TEXT("Cloudy");
	case ETAWeather::Rainy:  return TEXT("Rain storm");
	case ETAWeather::Snowy:  return TEXT("Snow");
	case ETAWeather::Foggy:  return TEXT("Fog");
	}
	return FString();
}

void UTAShowcaseService::Deinitialize()
{
	UnbindDirector();
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	FTSTicker::GetCoreTicker().RemoveTicker(PendingHandle);
	Super::Deinitialize();
}

void UTAShowcaseService::UnbindDirector()
{
	if (UTACameraDirector* Dir = BoundDirector.Get())
	{
		Dir->OnShotEvent.Remove(ShotHandle);
		Dir->OnStopped.Remove(StopHandle);
	}
	BoundDirector.Reset();
	ShotHandle.Reset();
	StopHandle.Reset();
}

bool UTAShowcaseService::Play(const FString& IdOrPath, FString* OutError)
{
	auto Fail = [OutError](const FString& Why) { if (OutError) { *OutError = Why; } UE_LOG(LogTwinArchitect, Warning, TEXT("Showcase: %s"), *Why); return false; };
	UWorld* World = GetWorld();
	UTACameraDirector* Dir = World ? World->GetSubsystem<UTACameraDirector>() : nullptr;
	if (!Dir) { return Fail(TEXT("There is no camera director (open a project on the map first).")); }
	if (bPlaying) { Stop(); }

	FString Path = IdOrPath;
	if (!FPaths::FileExists(Path)) { Path = FTAShowcase::GetShippedDir() / (IdOrPath + TEXT(".json")); }
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *Path)) { return Fail(FString::Printf(TEXT("Showcase \"%s\" was not found."), *IdOrPath)); }
	FTACineScript Script;
	FString Error;
	if (!FTACineScripts::Parse(Json, Script, Error)) { return Fail(FString::Printf(TEXT("Showcase \"%s\": %s"), *IdOrPath, *Error)); }
	const TArray<FString> Problems = FTAShowcase::Validate(Script);
	if (Problems.Num() > 0) { return Fail(FString::Printf(TEXT("Showcase \"%s\": %s"), *IdOrPath, *Problems[0])); }

	ResetAll();
	UnbindDirector();
	EndActions = Script.EndActions;
	ShotActions.Reset();
	for (const FTACineShot& S : Script.Shots) { ShotActions.Add(S.Actions); }
	BoundDirector = Dir;
	ShotHandle = Dir->OnShotEvent.AddUObject(this, &UTAShowcaseService::HandleShot);
	StopHandle = Dir->OnStopped.AddUObject(this, &UTAShowcaseService::HandleStopped);
	bPlaying = true;
	CurrentId = FPaths::GetBaseFilename(Path);
	if (!Dir->PlayScript(Script, &Error))
	{
		bPlaying = false;
		UnbindDirector();
		return Fail(Error);
	}
	if (!TickHandle.IsValid())
	{
		TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UTAShowcaseService::Tick1s), 1.0f);
	}
	UE_LOG(LogTwinArchitect, Log, TEXT("Showcase \"%s\" started (%d shots)."), *CurrentId, Script.Shots.Num());
	return true;
}

void UTAShowcaseService::PlayWhenReady(const FString& IdOrPath)
{
	PendingId = IdOrPath;
	PendingTries = 0;
	FTSTicker::GetCoreTicker().RemoveTicker(PendingHandle);
	PendingHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		FString Error;
		if (Play(PendingId, &Error)) { return false; }
		const bool bWaiting = Error.Contains(TEXT("not ready")) || Error.Contains(TEXT("no camera director"));
		if (bWaiting && ++PendingTries < 120) { return true; } // try again in half a second, for a minute
		if (UWorld* World = GetWorld())
		{
			if (UTAToastSubsystem* Toast = World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UTAToastSubsystem>() : nullptr)
			{
				Toast->Show(FString::Printf(TEXT("The showcase could not start: %s"), *Error), ETAToastKind::Warning, 6.f);
			}
		}
		return false;
	}), 0.5f);
}

void UTAShowcaseService::Stop()
{
	if (UTACameraDirector* Dir = BoundDirector.Get()) { if (Dir->IsPlaying()) { Dir->Stop(); return; } }
	HandleStopped();
}

void UTAShowcaseService::HandleShot(int32 ShotIndex, bool bArrived)
{
	if (!ShotActions.IsValidIndex(ShotIndex)) { return; }
	for (const FTACineAction& A : ShotActions[ShotIndex])
	{
		if (A.bOnArrive != bArrived) { continue; }
		FString Why;
		if (!Execute(A, &Why)) { UE_LOG(LogTwinArchitect, Warning, TEXT("Showcase %s shot %d: \"%s\" failed: %s"), *CurrentId, ShotIndex, *A.Do, *Why); }
	}
}

void UTAShowcaseService::HandleStopped()
{
	if (!bPlaying) { return; }
	bPlaying = false;
	const TArray<FTACineAction> Ends = EndActions;
	UnbindDirector();
	for (const FTACineAction& A : Ends)
	{
		FString Why;
		if (!Execute(A, &Why)) { UE_LOG(LogTwinArchitect, Warning, TEXT("Showcase %s end: \"%s\" failed: %s"), *CurrentId, *A.Do, *Why); }
	}
	UE_LOG(LogTwinArchitect, Log, TEXT("Showcase \"%s\" ended."), *CurrentId);
}

void UTAShowcaseService::ResetAll()
{
	for (const TCHAR* Name : { TEXT("reset") })
	{
		FTACineAction A;
		A.Do = Name;
		Execute(A);
	}
}

bool UTAShowcaseService::EnsureDataset()
{
	if (Dataset.IsValid()) { return true; }
	TSharedPtr<FTATwinDataset> Loaded = MakeShared<FTATwinDataset>();
	FString Error;
	if (!FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), *Loaded, Error))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Showcase: the West Bay data did not load: %s"), *Error);
		return false;
	}
	Dataset = Loaded;
	return true;
}

bool UTAShowcaseService::BuildGlow()
{
	UWorld* World = GetWorld();
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	if (!Geo || !EnsureDataset()) { return false; }
	if (!Glow)
	{
		const FTATwinManifest& M = Dataset->Manifest;
		const FVector Anchor = Geo->GeoToWorld(FTAGeoPoint{ 0.5 * (M.South + M.North), 0.5 * (M.West + M.East), 0.0 });
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		Glow = World->SpawnActor<ATAGlowNetworkActor>(Anchor, FRotator::ZeroRotator, Params);
	}
	if (!Glow) { return false; }
	UTAElevationService* Elevation = World->GetSubsystem<UTAElevationService>();
	auto GroundAlt = [Elevation](double Lat, double Lon) -> double
	{
		double A = 0.0;
		if (Elevation) { Elevation->Request(Lat, Lon); if (Elevation->TryGetGroundAlt(Lat, Lon, A)) { return A; } }
		return 0.0;
	};
	auto ToWorld = [Geo](const FTAGeoPoint& P) { return Geo->GeoToWorld(P); };
	Glow->Build(*Dataset, ToWorld, GroundAlt, bGlowWater, bGlowDrain);
	return true;
}

UTAShowcaseHud* UTAShowcaseService::EnsureHud()
{
	if (Hud) { return Hud; }
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC) { return nullptr; }
	Hud = CreateWidget<UTAShowcaseHud>(PC, UTAShowcaseHud::StaticClass());
	if (Hud) { Hud->AddToViewport(150); Hud->SetShown(false); }
	return Hud;
}

void UTAShowcaseService::RefreshHud()
{
	UWorld* World = GetWorld();
	if (!Hud || !World) { return; }
	float Hours = 16.f;
	if (const UTAEnvironmentService* Env = World->GetSubsystem<UTAEnvironmentService>()) { Hours = Env->GetTimeOfDay(); }
	const int32 H = FMath::FloorToInt(Hours) % 24;
	const int32 M = FMath::FloorToInt((Hours - FMath::FloorToFloat(Hours)) * 60.f) % 60;
	Hud->SetWeatherCard(FString::Printf(TEXT("%02d:%02d"), H, M), TATime::FormatIstLabel(FDateTime::UtcNow(), false), SimulatedTempC(ShownWeather), WeatherWord(ShownWeather));
	Hud->SetLayers(bGlowWater, bGlowDrain, bRisk);
	Hud->SetRiskLegend(bRisk);
}

bool UTAShowcaseService::Tick1s(float)
{
	if (bHudOn) { RefreshHud(); }
	return bPlaying || bHudOn;
}

bool UTAShowcaseService::DoTower(const FTACineAction& A, FString* Why)
{
	UWorld* World = GetWorld();
	UTABuildingService* Bldg = World ? World->GetSubsystem<UTABuildingService>() : nullptr;
	UTAProjectSubsystem* Proj = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UTAProjectSubsystem>() : nullptr;
	if (!Bldg || !Proj) { if (Why) { *Why = TEXT("no building service"); } return false; }
	ETABuildingForm Form = ETABuildingForm::Twist;
	if (!TAShowcaseServicePrivate::EnumFromWord(A.Arg, Form)) { if (Why) { *Why = TEXT("unknown form"); } return false; }
	FTABuildingInstance Inst;
	Inst.Id = FGuid::NewGuid();
	Inst.Site = Proj->GetBuildSite();
	if (Inst.Site.Lat == 0.0 && Inst.Site.Lon == 0.0) { Inst.Site = FTAGeoPoint{ 25.3060, 51.5216, 0.0 }; Proj->SetBuildSite(Inst.Site); }
	Inst.Spec.Form = Form;
	Inst.Spec.Floors = FMath::Clamp(FMath::RoundToInt(A.Value), 8, 120);
	Inst.Spec.FloorHeight = 4.2f;
	Inst.Spec.FootprintWidth = 36.f;
	Inst.Spec.FootprintDepth = 32.f;
	Inst.Spec.PodiumFloors = 3;
	Inst.Spec.TowerCount = (Form == ETABuildingForm::Twin) ? 2 : 1;
	Inst.Spec.SkyGardenFloors = { Inst.Spec.Floors / 2 };
	Inst.Spec.bHelipad = true;
	Inst.Spec.Facade = ETAFacadePreset::BlueGlass;
	Inst.Spec.Summary = FString::Printf(TEXT("Showcase tower: %s, %d floors"), *A.Arg, Inst.Spec.Floors);
	Bldg->SpawnFromInstance(Inst, true);
	return true;
}

bool UTAShowcaseService::DoSim(const FString& Name, const FTACineAction& A, FString* Why)
{
	UWorld* World = GetWorld();
	UTATwinSimService* Sim = World ? World->GetSubsystem<UTATwinSimService>() : nullptr;
	if (!Sim) { if (Why) { *Why = TEXT("no simulation service"); } return false; }
	FString Error;
	if (Name == TEXT("sim_start")) { const bool bOk = Sim->Start(&Error); if (!bOk && Why) { *Why = Error; } return bOk; }
	if (Name == TEXT("sim_play")) { const bool bOk = Sim->Play(&Error); if (!bOk && Why) { *Why = Error; } return bOk; }
	if (Name == TEXT("sim_pause")) { Sim->Pause(); return true; }
	if (Name == TEXT("sim_stop")) { Sim->Stop(); return true; }
	if (Name == TEXT("sim_seek")) { Sim->ScrubToFraction(A.Value); return true; }
	if (Name == TEXT("sim_speed")) { Sim->SetSpeed(A.Value); return true; }
	if (Name == TEXT("sim_rain")) { Sim->SetRainfallTotal(A.Value); return true; }
	return false;
}

bool UTAShowcaseService::Execute(const FTACineAction& A, FString* OutWhy)
{
	using namespace TAShowcaseServicePrivate;
	auto Fail = [OutWhy](const FString& Why) { if (OutWhy) { *OutWhy = Why; } return false; };
	const FString Problem = FTAShowcase::ValidateAction(A);
	if (!Problem.IsEmpty()) { return Fail(Problem); }
	UWorld* World = GetWorld();
	if (!World) { return Fail(TEXT("no world")); }
	const FString Do = A.Do.ToLower();
	const FString Arg = TrimId(A.Arg);
	bool bOn = false;

	if (Do == TEXT("weather"))
	{
		ETAWeather W = ETAWeather::Sunny;
		if (!EnumFromWord(Arg, W)) { return Fail(TEXT("unknown weather")); }
		ShownWeather = W;
		if (UTAEnvironmentService* Env = World->GetSubsystem<UTAEnvironmentService>()) { Env->SetWeather(W, false); }
		return true;
	}
	if (Do == TEXT("time"))
	{
		UTAEnvironmentService* Env = World->GetSubsystem<UTAEnvironmentService>();
		if (!Env) { return Fail(TEXT("no environment service")); }
		float Hours = A.Value;
		if (!Arg.IsEmpty())
		{
			ETATimePreset P = ETATimePreset::Afternoon;
			if (!EnumFromWord(Arg, P)) { return Fail(TEXT("unknown time")); }
			Hours = UTAEnvironmentService::GetPresetHours(P);
		}
		Env->AnimateToTime(Hours, 4.f);
		return true;
	}
	if (Do == TEXT("site"))
	{
		double Lat = 0.0, Lon = 0.0;
		if (!FTAShowcase::ParseLatLon(Arg, Lat, Lon)) { return Fail(TEXT("bad lat,lon")); }
		if (UTAProjectSubsystem* Proj = World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UTAProjectSubsystem>() : nullptr) { Proj->SetBuildSite(FTAGeoPoint{ Lat, Lon, 0.0 }); return true; }
		return Fail(TEXT("no project"));
	}
	if (Do == TEXT("tower")) { return DoTower(A, OutWhy); }
	if (Do == TEXT("facade"))
	{
		ETAFacadePreset P = ETAFacadePreset::BlueGlass;
		if (!EnumFromWord(Arg, P)) { return Fail(TEXT("unknown facade")); }
		if (UTABuildingService* B = World->GetSubsystem<UTABuildingService>()) { B->SetFacadePreset(P); return true; }
		return Fail(TEXT("no building service"));
	}
	if (Do == TEXT("explode"))
	{
		FTAShowcase::ParseOnOff(Arg, bOn);
		if (UTABuildingService* B = World->GetSubsystem<UTABuildingService>()) { B->SetExploded(bOn); return true; }
		return Fail(TEXT("no building service"));
	}
	if (Do == TEXT("clear_tower"))
	{
		if (UTABuildingService* B = World->GetSubsystem<UTABuildingService>()) { B->Clear(); return true; }
		return Fail(TEXT("no building service"));
	}
	if (Do.StartsWith(TEXT("sim_"))) { return DoSim(Do, A, OutWhy); }

	UTATwinSimService* Sim = World->GetSubsystem<UTATwinSimService>();
	if (Do == TEXT("insights"))
	{
		if (!Sim) { return Fail(TEXT("no simulation service")); }
		if (Arg == TEXT("close")) { Sim->CloseInsights(); return true; }
		if (Arg != TEXT("open"))
		{
			ETAInsightsTab Tab = ETAInsightsTab::Buildings;
			if (Arg.Equals(TEXT("roads"), ESearchCase::IgnoreCase)) { Tab = ETAInsightsTab::Roads; }
			else if (Arg.Equals(TEXT("facilities"), ESearchCase::IgnoreCase)) { Tab = ETAInsightsTab::Facilities; }
			else if (Arg.Equals(TEXT("sensors"), ESearchCase::IgnoreCase)) { Tab = ETAInsightsTab::Sensors; }
			Sim->OpenInsights();
			Sim->SetInsightsTab(Tab);
			return true;
		}
		Sim->OpenInsights();
		return true;
	}
	if (Do == TEXT("decide"))
	{
		if (!Sim) { return Fail(TEXT("no simulation service")); }
		if (Arg == TEXT("close")) { Sim->CloseDecide(); } else { Sim->OpenDecide(); }
		return true;
	}
	if (Do == TEXT("dashboard"))
	{
		if (!Sim) { return Fail(TEXT("no simulation service")); }
		if (Arg.Equals(TEXT("close"), ESearchCase::IgnoreCase)) { Sim->CloseDashboard(); return true; }
		FString Error;
		if (!Sim->OpenDashboard(Arg, &Error)) { return Fail(Error); }
		return true;
	}
	if (Do == TEXT("depth_labels"))
	{
		FTAShowcase::ParseOnOff(Arg, bOn);
		if (!Sim) { return Fail(TEXT("no simulation service")); }
		Sim->SetDepthLabels(bOn);
		return true;
	}
	if (Do == TEXT("intel"))
	{
		UTABuildingIntelService* Intel = World->GetSubsystem<UTABuildingIntelService>();
		if (!Intel) { return Fail(TEXT("no building intelligence service")); }
		if (Arg == TEXT("close")) { Intel->Close(); bRisk = false; return true; }
		FString Error;
		if (!Intel->IsOpen() && !Intel->Open(&Error)) { return Fail(Error); }
		if (Arg == TEXT("height")) { Intel->SetColorBy(ETAIntelGroup::HeightBand); }
		else if (Arg == TEXT("landuse")) { Intel->SetColorBy(ETAIntelGroup::LandUse); }
		else if (Arg == TEXT("approval")) { Intel->SetColorBy(ETAIntelGroup::ApprovalStatus); }
		else if (Arg == TEXT("zone")) { Intel->SetColorBy(ETAIntelGroup::MasterPlanZone); }
		else if (Arg == TEXT("bim")) { Intel->SetColorBy(ETAIntelGroup::Bim); }
		else if (Arg == TEXT("floors")) { Intel->SetColorBy(ETAIntelGroup::FloorBand); }
		bRisk = true;
		return true;
	}
	if (Do == TEXT("glow"))
	{
		if (Arg == TEXT("off"))
		{
			bGlowWater = bGlowDrain = false;
			if (Glow) { Glow->SetReveal(0.f, 1.2f); }
			return true;
		}
		bGlowWater = Arg == TEXT("water") || Arg == TEXT("both") || bGlowWater;
		bGlowDrain = Arg == TEXT("drain") || Arg == TEXT("both") || bGlowDrain;
		if (!BuildGlow()) { return Fail(TEXT("the glow lines could not be built (map or data not ready)")); }
		Glow->SetReveal(1.f, 2.5f);
		// The ground heights of far roads arrive a moment later: build once more so the lines sit on the terrain.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float) { if (IsGlowOn()) { BuildGlow(); } return false; }), 4.0f);
		return true;
	}
	if (Do == TEXT("hud"))
	{
		FTAShowcase::ParseOnOff(Arg, bOn);
		bHudOn = bOn;
		if (UTAShowcaseHud* H = EnsureHud()) { H->SetShown(bOn); RefreshHud(); }
		if (bOn && !TickHandle.IsValid()) { TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UTAShowcaseService::Tick1s), 1.0f); }
		return true;
	}
	if (Do == TEXT("callouts"))
	{
		UTAShowcaseHud* H = EnsureHud();
		if (!H) { return Fail(TEXT("no HUD")); }
		bCalloutsOn = Arg.Equals(TEXT("storm"), ESearchCase::IgnoreCase);
		TArray<UTAShowcaseHud::FCallout> Cards;
		if (bCalloutsOn)
		{
			Cards.Add({ TEXT("Water levels"), { TEXT("Now: 0.3 - 1.0 m"), TEXT("Peak expected: 1.5 - 2.6 m") } });
			Cards.Add({ TEXT("Expected time"), { TEXT("To reach the peak: 2 h"), TEXT("Flooding lasts: about 3 h") } });
			Cards.Add({ TEXT("Affected people"), { TEXT("Illustrative estimate:"), TEXT("2,000 - 3,500 in the area") } });
			Cards.Add({ TEXT("Affected assets"), { TEXT("Hospitals and schools"), TEXT("Power station"), TEXT("Tourist places") } });
		}
		H->SetCallouts(Cards);
		return true;
	}
	if (Do == TEXT("affected"))
	{
		UTAShowcaseHud* H = EnsureHud();
		if (!H) { return Fail(TEXT("no HUD")); }
		FTAShowcase::ParseOnOff(Arg, bOn);
		bAffectedOn = bOn;
		TArray<FString> Names;
		if (bOn && EnsureDataset())
		{
			TArray<const FTATwinRoad*> Named;
			for (const FTATwinRoad& R : Dataset->Roads) { if (!R.Name.IsEmpty()) { Named.Add(&R); } }
			Named.Sort([](const FTATwinRoad& A, const FTATwinRoad& B) { return A.LengthM != B.LengthM ? A.LengthM > B.LengthM : A.Name < B.Name; });
			for (const FTATwinRoad* R : Named) { if (!Names.Contains(R->Name)) { Names.Add(R->Name); } if (Names.Num() >= 4) { break; } }
		}
		H->SetAffectedAreas(Names);
		return true;
	}
	if (Do == TEXT("toast"))
	{
		if (UTAToastSubsystem* Toast = World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UTAToastSubsystem>() : nullptr) { Toast->Show(Arg, ETAToastKind::Info, 4.f); return true; }
		return Fail(TEXT("no toast service"));
	}
	if (Do == TEXT("designer"))
	{
		if (Arg.Equals(TEXT("close"), ESearchCase::IgnoreCase)) { if (Designer) { Designer->HideScreen(); } return true; }
		Designer = TAG2Screens::OpenDesigner(World);
		if (!Designer) { return Fail(TEXT("the Designer could not open")); }
		Designer->ActionNewFromBlueprint(FName(*Arg));
		return true;
	}
	if (Do == TEXT("designer_deploy")) { if (!Designer) { return Fail(TEXT("the Designer is not open")); } Designer->ActionDeployToggle(); return true; }
	if (Do == TEXT("designer_test")) { if (!Designer) { return Fail(TEXT("the Designer is not open")); } Designer->ActionTestRun(); return true; }
	if (Do == TEXT("mapper"))
	{
		if (Arg == TEXT("close")) { if (Mapper) { Mapper->HideScreen(); } return true; }
		Mapper = TAG2Screens::OpenMapper(World);
		return Mapper != nullptr ? true : Fail(TEXT("the Mapper could not open"));
	}
	if (Do == TEXT("mapper_load"))
	{
		if (!Mapper) { return Fail(TEXT("the Mapper is not open")); }
		const FString Path = FPaths::ProjectContentDir() / TEXT("Data/Semantic/samples") / FPaths::GetCleanFilename(Arg);
		if (!FPaths::FileExists(Path)) { return Fail(FString::Printf(TEXT("sample \"%s\" is missing"), *Arg)); }
		Mapper->ActionImport(Path);
		return true;
	}
	if (Do == TEXT("mapper_tab")) { if (!Mapper) { return Fail(TEXT("the Mapper is not open")); } Mapper->SelectTab(FMath::RoundToInt(A.Value)); return true; }
	if (Do == TEXT("mapper_autotag")) { if (!Mapper) { return Fail(TEXT("the Mapper is not open")); } Mapper->ActionRunAutoTag(); return true; }

	if (Do == TEXT("reset"))
	{
		ShownWeather = ETAWeather::Sunny;
		if (UTAEnvironmentService* Env = World->GetSubsystem<UTAEnvironmentService>()) { Env->SetWeather(ETAWeather::Sunny, false); }
		bGlowWater = bGlowDrain = bRisk = bCalloutsOn = bAffectedOn = false;
		if (Glow) { Glow->SetReveal(0.f, 0.8f); }
		bHudOn = false;
		if (Hud) { Hud->SetCallouts({}); Hud->SetAffectedAreas({}); Hud->SetShown(false); }
		if (Sim)
		{
			Sim->CloseInsights();
			Sim->CloseDecide();
			Sim->CloseDashboard();
			Sim->SetDepthLabels(false);
			Sim->Stop();
		}
		if (UTABuildingIntelService* Intel = World->GetSubsystem<UTABuildingIntelService>()) { if (Intel->IsOpen()) { Intel->Close(); } }
		if (Designer) { Designer->HideScreen(); }
		if (Mapper) { Mapper->HideScreen(); }
		return true;
	}
	return Fail(TEXT("not implemented"));
}

// ---------------------------------------------------------------------------------------------
// Console
// ---------------------------------------------------------------------------------------------

static FAutoConsoleCommandWithWorldAndArgs GTAShowcaseCmd(
	TEXT("ta.showcase"),
	TEXT("Plays a showcase: ta.showcase <id> | stop | list. The ids are the files in Content/Data/Showcase."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UTAShowcaseService* S = World ? World->GetSubsystem<UTAShowcaseService>() : nullptr;
		if (!S) { UE_LOG(LogTwinArchitect, Log, TEXT("ta.showcase: only in a running game.")); return; }
		if (Args.Num() == 0 || Args[0].Equals(TEXT("list"), ESearchCase::IgnoreCase))
		{
			for (const FString& N : FTAShowcase::ListShowcases()) { UE_LOG(LogTwinArchitect, Log, TEXT("showcase: %s"), *N); }
			return;
		}
		if (Args[0].Equals(TEXT("stop"), ESearchCase::IgnoreCase)) { S->Stop(); return; }
		FString Error;
		if (!S->Play(Args[0], &Error)) { UE_LOG(LogTwinArchitect, Warning, TEXT("ta.showcase: %s"), *Error); }
	}));
