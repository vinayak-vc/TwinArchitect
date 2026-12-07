#include "Building/TABuildingService.h"
#include "Core/TALog.h"
#include "Building/TAFloorPlanOverlay.h"
#include "GameFramework/PlayerController.h"
#include "Building/TAFloorPlanGenerator.h"
#include "Building/TABuildingActor.h"
#include "Building/TAFacadeLibrary.h"
#include "Building/TAFacadeService.h"
#include "Building/TAFloorComponent.h"
#include "TimerManager.h"
#include "Geo/TAGeoSubsystem.h"
#include "Components/TATerrainField.h"
#include "Building/TAFootprintLibrary.h"

static void FadeOutAndDestroyBuilding(UWorld* World, ATABuildingActor* OldBuilding)
{
	if (!OldBuilding) { return; }
	if (!World || !World->HasBegunPlay())
	{
		OldBuilding->Destroy();
		return;
	}
	TWeakObjectPtr<ATABuildingActor> WeakOld(OldBuilding);
	TSharedRef<float> ElapsedRef = MakeShared<float>(0.f);
	TSharedRef<FTimerHandle> HandleRef = MakeShared<FTimerHandle>();
	World->GetTimerManager().SetTimer(*HandleRef, [WeakOld, ElapsedRef, HandleRef, World]() mutable
	{
		ATABuildingActor* Bldg = WeakOld.Get();
		if (!Bldg)
		{
			if (World) { World->GetTimerManager().ClearTimer(*HandleRef); }
			return;
		}
		*ElapsedRef += 0.016f;
		const float Alpha = FMath::Clamp(1.f - (*ElapsedRef / 0.3f), 0.f, 1.f);
		for (UTAFloorComponent* Comp : Bldg->GetFloorComponents())
		{
			if (Comp)
			{
				Comp->SetScalarParameterValueOnMaterials(TEXT("Opacity"), Alpha);
			}
		}
		if (*ElapsedRef >= 0.3f)
		{
			if (World) { World->GetTimerManager().ClearTimer(*HandleRef); }
			Bldg->Destroy();
		}
	}, 0.016f, true);
}

TArray<FVector2D> UTABuildingService::ComputeGroundFootprintM(const FTABuildingSpec& Spec)
{
	// The podium is the widest part of every form (PodiumScale x the base), but only when there is one.
	const float Scale = Spec.PodiumFloors > 0 ? FMath::Max(1.f, Spec.PodiumScale) : 1.f;
	float Width = Spec.FootprintWidth;
	float Depth = Spec.FootprintDepth;
	if (Spec.Form == ETABuildingForm::Twin)
	{
		Width = Spec.FootprintWidth * 2.f + Spec.TowerSpacing; // both towers stand on one shared podium
	}
	else if (Spec.PodiumFloors <= 0 && Spec.Form == ETABuildingForm::Twist)
	{
		// A twisting rectangle sweeps out its circumscribed square.
		const float Side = FMath::Sqrt(Spec.FootprintWidth * Spec.FootprintWidth + Spec.FootprintDepth * Spec.FootprintDepth);
		Width = Side;
		Depth = Side;
	}
	return UTAFootprintLibrary::Rect(Width * Scale, Depth * Scale);
}

TArray<FTAGeoPoint> UTABuildingService::ComputeFootprintRing(const FTABuildingSpec& Spec, const FVector2D& SiteWorldXY, const FTAGeoFrame& Frame)
{
	TArray<FTAGeoPoint> Ring;
	if (!Frame.bValid || !FMath::IsFinite(SiteWorldXY.X) || !FMath::IsFinite(SiteWorldXY.Y))
	{
		return Ring;
	}
	for (const FVector2D& Corner : ComputeGroundFootprintM(Spec))
	{
		const FTAGeoPoint P = Frame.At(SiteWorldXY.X + Corner.X * 100.0, SiteWorldXY.Y + Corner.Y * 100.0);
		if (!UTAGeoSubsystem::IsValidLatLon(P.Lat, P.Lon))
		{
			Ring.Reset();
			return Ring;
		}
		Ring.Add(P);
	}
	return Ring;
}

void UTABuildingService::PublishTowerFootprint(const FVector& SiteWorld)
{
	UWorld* World = GetWorld();
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	if (!Geo || !ActiveBuilding)
	{
		return;
	}
	const FTAGeoFrame Frame = FTAGeoFrame::Make(ActiveInstance.Site, [Geo](const FTAGeoPoint& P, FVector& OutWorld)
	{
		OutWorld = Geo->GeoToWorld(P);
		return OutWorld.ContainsNaN() == false;
	});
	TArray<TArray<FTAGeoPoint>> Rings;
	const TArray<FTAGeoPoint> Ring = ComputeFootprintRing(ActiveInstance.Spec, FVector2D(SiteWorld.X, SiteWorld.Y), Frame);
	if (Ring.Num() >= 3)
	{
		Rings.Add(Ring);
	}
	Geo->SetFootprintSource(UTAGeoSubsystem::TowerFootprintSource(), Rings);
}

void UTABuildingService::ClearTowerFootprint()
{
	UWorld* World = GetWorld();
	if (UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr)
	{
		Geo->SetFootprintSource(UTAGeoSubsystem::TowerFootprintSource(), TArray<TArray<FTAGeoPoint>>());
	}
}

FVector UTABuildingService::ComputePlinthScale(float FootprintWidthM, float FootprintDepthM, float PlinthHeightCm)
{
	return FVector(FMath::Max(1.f, FootprintWidthM + 2.f), FMath::Max(1.f, FootprintDepthM + 2.f), FMath::Max(0.01f, PlinthHeightCm / 100.f));
}
#include "AI/TAProviderChain.h"
#include "Building/TABuildAnimator.h"
#include "Building/TABuildingActor.h"
#include "Building/TABuildingGenerator.h"
#include "Building/TAFloorComponent.h"
#include "Building/TAFloorPlanGenerator.h"
#include "Building/TAFloorPlanOverlay.h"
#include "Core/TAProjectSubsystem.h"
#include "Geo/TAGeoSubsystem.h"
#include "UI/TAToastSubsystem.h"
#include "Async/Async.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Tasks/Task.h"

static FAutoConsoleCommandWithWorldAndArgs GTABuildCmd(
	TEXT("ta.build"),
	TEXT("Spawn a building at the current origin: ta.build <form> <floors>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		if (World)
		{
			if (UTABuildingService* Service = World->GetSubsystem<UTABuildingService>())
			{
				FTABuildingInstance Instance;
				Instance.Id = FGuid::NewGuid();
				if (UGameInstance* GI = World->GetGameInstance())
				{
					if (UTAProjectSubsystem* ProjSub = GI->GetSubsystem<UTAProjectSubsystem>())
					{
						Instance.Site = ProjSub->GetBuildSite();
					}
				}
				Instance.Spec.Floors = Args.Num() >= 2 ? FMath::Clamp(FCString::Atoi(*Args[1]), 1, 120) : 18;
				if (Args.Num() >= 1 && Args[0].Equals(TEXT("twin"), ESearchCase::IgnoreCase))
				{
					Instance.Spec.Form = ETABuildingForm::Twin;
				}
				Service->SpawnFromInstanceAsync(Instance, true);
			}
		}
	}));

void UTABuildingService::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UTAProjectSubsystem* ProjectSub = GI->GetSubsystem<UTAProjectSubsystem>())
			{
				ProjectChangedHandle = ProjectSub->OnProjectChanged.AddUObject(this, &UTABuildingService::OnProjectChanged);
				// "Hide surroundings" is a temporary override: a loaded project starts with the city visible (BT-38).
				ProjectLoadedHandle = ProjectSub->OnProjectLoaded.AddUObject(this, &UTABuildingService::ResetTemporaryViewOverrides);
			}
		}
	}
}

void UTABuildingService::Deinitialize()
{
	if (ProjectChangedHandle.IsValid())
	{
		if (UWorld* World = GetWorld())
		{
			if (UGameInstance* GI = World->GetGameInstance())
			{
				if (UTAProjectSubsystem* ProjectSub = GI->GetSubsystem<UTAProjectSubsystem>())
				{
					ProjectSub->OnProjectChanged.Remove(ProjectChangedHandle);
					ProjectSub->OnProjectLoaded.Remove(ProjectLoadedHandle);
				}
			}
		}
		ProjectChangedHandle.Reset();
	}
	Super::Deinitialize();
}

void UTABuildingService::OnProjectChanged(ETAChangeKind ChangeKind)
{
	// Only the building itself (or a fresh project) affects the spawned structure. Responding to every
	// kind respawned the tower on renames, layer toggles, etc. (BT-13).
	if (ChangeKind == ETAChangeKind::Facade)
	{
		// Project load / external SetFacade: restyle without respawning (card 33).
		UWorld* FWorld = GetWorld();
		UGameInstance* FGI = FWorld ? FWorld->GetGameInstance() : nullptr;
		UTAProjectSubsystem* FProject = FGI ? FGI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
		if (FProject && ActiveBuilding && FProject->GetProject().Facade != ActiveInstance.Spec.Facade)
		{
			ActiveInstance.Spec.Facade = FProject->GetProject().Facade;
			ApplyFacadeToService();
			OnBuildingViewChanged.Broadcast();
		}
		return;
	}
	if (ChangeKind != ETAChangeKind::AiStructure && ChangeKind != ETAChangeKind::ProjectLoaded)
	{
		return;
	}
	if (bPersistingToProject)
	{
		// Our own write of the freshly spawned building (BT-13): it is already on screen, don't respawn it.
		return;
	}
	UWorld* World = GetWorld();
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	UTAProjectSubsystem* ProjectSub = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
	if (!ProjectSub)
	{
		return;
	}

	const FTAProjectData& Project = ProjectSub->GetProject();
	if (Project.AiStructure.IsSet())
	{
		SpawnFromInstance(Project.AiStructure.GetValue(), /*bAnimate=*/false);
	}
	else if (ActiveBuilding)
	{
		ATABuildingActor* OldBuilding = ActiveBuilding;
		ActiveBuilding = nullptr;
		ClearTowerFootprint(); // the city's building under the old tower comes back
		FadeOutAndDestroyBuilding(GetWorld(), OldBuilding);
		OnBuildingViewChanged.Broadcast(); // facade panel disables its controls
	}
}

void UTABuildingService::HandleBuildConsoleCommand(const TArray<FString>& Args)
{
	FTABuildingInstance Instance;
	Instance.Id = FGuid::NewGuid();
	Instance.Spec.Floors = Args.Num() >= 2 ? FMath::Clamp(FCString::Atoi(*Args[1]), 1, 120) : 18;
	if (Args.Num() >= 1 && Args[0].Equals(TEXT("twin"), ESearchCase::IgnoreCase))
	{
		Instance.Spec.Form = ETABuildingForm::Twin;
	}
	SpawnFromInstanceAsync(Instance, true);
}

void UTABuildingService::SpawnFromInstanceAsync(const FTABuildingInstance& Instance, bool bAnimate)
{
	TWeakObjectPtr<UTABuildingService> WeakThis(this);
	const FTABuildingSpec SpecCopy = Instance.Spec;
	const uint32 Seed = GetTypeHash(Instance.Id);

	UE::Tasks::Launch(UE_SOURCE_LOCATION, [WeakThis, Instance, SpecCopy, Seed, bAnimate]()
	{
		FTABuildingMeshData MeshData = UTABuildingGenerator::Generate(SpecCopy, Seed);
		AsyncTask(ENamedThreads::GameThread, [WeakThis, Instance, MeshData = MoveTemp(MeshData), bAnimate]() mutable
		{
			if (UTABuildingService* Self = WeakThis.Get())
			{
				if (ATABuildingActor* Actor = Self->SpawnFromInstance(Instance, bAnimate))
				{
					Actor->BuildFromMeshData(MoveTemp(MeshData));
				}
			}
		});
	});
}

ATABuildingActor* UTABuildingService::SpawnFromInstance(const FTABuildingInstance& Instance, bool bAnimate)
{
	(void)bAnimate;
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	if (ActiveBuilding)
	{
		ATABuildingActor* OldBuilding = ActiveBuilding;
		ActiveBuilding = nullptr;
		ClearTowerFootprint(); // re-published below once the replacement stands
		FadeOutAndDestroyBuilding(World, OldBuilding);
	}

	FTAGeoPoint EffectiveSite = Instance.Site;
	auto IsZeroSite = [](const FTAGeoPoint& P)
	{
		return FMath::IsNearlyZero(P.Lat) && FMath::IsNearlyZero(P.Lon);
	};

	FVector SpawnLoc = FVector::ZeroVector;
	float PlinthHeightCm = 0.f;
	if (UTAGeoSubsystem* GeoSub = World->GetSubsystem<UTAGeoSubsystem>())
	{
		bool bInvalidSite = IsZeroSite(EffectiveSite);
		if (!bInvalidSite)
		{
			const FVector SiteWorld = GeoSub->GeoToWorld(EffectiveSite);
			if (SiteWorld.Size2D() > 2000000.f) // > 20 km from map origin
			{
				bInvalidSite = true;
			}
		}
		if (bInvalidSite)
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("SpawnFromInstance: invalid or far site (%.4f, %.4f); using GetBuildSite()"), EffectiveSite.Lat, EffectiveSite.Lon);
			if (UGameInstance* GI = World->GetGameInstance())
			{
				if (UTAProjectSubsystem* ProjSub = GI->GetSubsystem<UTAProjectSubsystem>())
				{
					EffectiveSite = ProjSub->GetBuildSite();
				}
			}
		}

		SpawnLoc = GeoSub->GeoToWorld(EffectiveSite);
		const double HalfDeg = 0.0002;
		const float H00 = GeoSub->GetTerrainHeight(EffectiveSite.Lat - HalfDeg, EffectiveSite.Lon - HalfDeg);
		const float H01 = GeoSub->GetTerrainHeight(EffectiveSite.Lat - HalfDeg, EffectiveSite.Lon + HalfDeg);
		const float H10 = GeoSub->GetTerrainHeight(EffectiveSite.Lat + HalfDeg, EffectiveSite.Lon - HalfDeg);
		const float H11 = GeoSub->GetTerrainHeight(EffectiveSite.Lat + HalfDeg, EffectiveSite.Lon + HalfDeg);
		const float MinZ = FMath::Min(FMath::Min(H00, H01), FMath::Min(H10, H11));
		const float MaxZ = FMath::Max(FMath::Max(H00, H01), FMath::Max(H10, H11));
		SpawnLoc.Z = MinZ;
		PlinthHeightCm = FMath::Max(0.f, MaxZ - MinZ);
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ATABuildingActor* Actor = World->SpawnActor<ATABuildingActor>(ATABuildingActor::StaticClass(), SpawnLoc, FRotator::ZeroRotator, Params);
	if (!Actor)
	{
		return nullptr;
	}

	FTABuildingMeshData MeshData = UTABuildingGenerator::Generate(Instance.Spec, GetTypeHash(Instance.Id));
	Actor->BuildFromMeshData(MoveTemp(MeshData));
	if (PlinthHeightCm > 1.f)
	{
		if (UStaticMeshComponent* Plinth = NewObject<UStaticMeshComponent>(Actor, TEXT("PlinthMesh")))
		{
			Plinth->RegisterComponent();
			Plinth->AttachToComponent(Actor->GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
			if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
			{
				Plinth->SetStaticMesh(Cube);
			}
			Plinth->SetRelativeLocation(FVector(0.f, 0.f, PlinthHeightCm * 0.5f));
			Plinth->SetRelativeScale3D(ComputePlinthScale(Instance.Spec.FootprintWidth, Instance.Spec.FootprintDepth, PlinthHeightCm));
		}
	}
	ActiveBuilding = Actor;
	ActiveInstance = Instance;
	ActiveInstance.Site = EffectiveSite; // the site actually used (after the invalid/far-site fallback)
	PublishTowerFootprint(SpawnLoc); // the city's own building under the tower is hidden (Esri OSM layer)
	// Restore the saved explode state without animation (project load / undo respawn).
	Actor->SetExploded(Instance.bExploded, /*bAnimate=*/false);
	ApplyFacadeToService(); // spec.facade + saved opacity (card 33)
	PersistActiveInstanceToProject(); // BT-13: a new build becomes the project's AI structure
	OnBuildingViewChanged.Broadcast(); // facade panel: enable controls, select spec.facade

	if (bAnimate)
	{
		if (UTABuildAnimator* Animator = Actor->FindComponentByClass<UTABuildAnimator>())
		{
			Animator->Play();
		}
		else
		{
			UTABuildAnimator* NewAnim = NewObject<UTABuildAnimator>(Actor);
			NewAnim->RegisterComponent();
			const int32 Floors = Instance.Spec.Floors;
			const FString FormName = UEnum::GetDisplayValueAsText(Instance.Spec.Form).ToString();
			NewAnim->OnBuildAnimationFinished.AddLambda([World, Floors, FormName]()
			{
				if (UGameInstance* GI = World ? World->GetGameInstance() : nullptr)
				{
					if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>())
					{
						FFormatNamedArguments Args;
						Args.Add(TEXT("floors"), FText::AsNumber(Floors));
						Args.Add(TEXT("form"), FText::FromString(FormName));
						const FText Msg = FText::Format(FText::FromStringTable(TEXT("ST_TwinArchitect"), TEXT("AiStructureBuilt")), Args);
						Toast->Show(Msg.ToString(), ETAToastKind::Success, 4.0f);
					}
				}
			});
			NewAnim->Play();
		}
	}
	return ActiveBuilding;
}

void UTABuildingService::PersistActiveInstanceToProject()
{
	UWorld* World = GetWorld();
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	UTAProjectSubsystem* ProjectSub = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
	if (!ProjectSub)
	{
		return;
	}

	// Project load / respawn of the stored structure: the project already holds this instance. Writing it again
	// would mark a freshly loaded project dirty.
	const TOptional<FTABuildingInstance>& Stored = ProjectSub->GetProject().AiStructure;
	if (Stored.IsSet() && Stored->Id == ActiveInstance.Id)
	{
		return;
	}

	TGuardValue<bool> Guard(bPersistingToProject, true);
	ProjectSub->SetAiStructure(ActiveInstance);
	UE_LOG(LogTwinArchitect, Log, TEXT("AI structure stored in project: %d floors at %.4f, %.4f"),
		ActiveInstance.Spec.Floors, ActiveInstance.Site.Lat, ActiveInstance.Site.Lon);
}

void UTABuildingService::SetExploded(bool bExplode)
{
	if (!ActiveBuilding || ActiveBuilding->IsExploded() == bExplode)
	{
		return;
	}
	ActiveBuilding->SetExploded(bExplode, /*bAnimate=*/true);
	ActiveInstance.bExploded = bExplode;
	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UTAProjectSubsystem* ProjectSub = GI->GetSubsystem<UTAProjectSubsystem>())
			{
				ProjectSub->SetBuildingExploded(bExplode);
			}
		}
	}
	OnBuildingViewChanged.Broadcast();
}

bool UTABuildingService::IsExploded() const
{
	return ActiveBuilding && ActiveBuilding->IsExploded();
}

void UTABuildingService::SetSurroundingsHidden(bool bHidden)
{
	UWorld* World = GetWorld();
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	if (!Geo || Geo->AreSurroundingsHidden() == bHidden)
	{
		return;
	}
	Geo->SetSurroundingsHidden(bHidden);
	OnBuildingViewChanged.Broadcast();
}

float UTABuildingService::ComputeEffectiveOpacity(ETAFacadePreset Preset, float Multiplier)
{
	return UTAFacadeLibrary::GetPresetData(Preset).DefaultOpacity * FMath::Clamp(Multiplier, 0.f, 1.f);
}

void UTABuildingService::ApplyFacadeToService()
{
	UWorld* World = GetWorld();
	if (UTAFacadeService* FacadeSvc = World ? World->GetSubsystem<UTAFacadeService>() : nullptr)
	{
		FacadeSvc->ApplyPreset(ActiveInstance.Spec.Facade);
		// After ApplyPreset: the service keeps the last opacity override, which belongs to the old preset.
		FacadeSvc->SetOpacity(ComputeEffectiveOpacity(ActiveInstance.Spec.Facade, ActiveInstance.Opacity));
	}
}

void UTABuildingService::SetFacadePreset(ETAFacadePreset Preset)
{
	if (!ActiveBuilding || ActiveInstance.Spec.Facade == Preset)
	{
		return;
	}
	ActiveInstance.Spec.Facade = Preset;
	ApplyFacadeToService();
	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UTAProjectSubsystem* ProjectSub = GI->GetSubsystem<UTAProjectSubsystem>())
			{
				ProjectSub->SetFacade(Preset); // Facade kind -> OnProjectChanged sees no difference, no re-apply
			}
		}
	}
	OnBuildingViewChanged.Broadcast();
}

void UTABuildingService::SetBuildingOpacity(float Opacity, bool bSave)
{
	const float Clamped = FMath::Clamp(Opacity, 0.f, 1.f);
	if (!ActiveBuilding || FMath::IsNearlyEqual(ActiveInstance.Opacity, Clamped, 1e-4f))
	{
		return;
	}
	ActiveInstance.Opacity = Clamped;
	UWorld* World = GetWorld();
	if (UTAFacadeService* FacadeSvc = World ? World->GetSubsystem<UTAFacadeService>() : nullptr)
	{
		FacadeSvc->SetOpacity(ComputeEffectiveOpacity(ActiveInstance.Spec.Facade, Clamped));
	}
	if (bSave && World)
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UTAProjectSubsystem* ProjectSub = GI->GetSubsystem<UTAProjectSubsystem>())
			{
				ProjectSub->SetBuildingOpacity(Clamped);
			}
		}
	}
	OnBuildingViewChanged.Broadcast();
}

void UTABuildingService::ResetTemporaryViewOverrides()
{
	SetSurroundingsHidden(false);
}

bool UTABuildingService::AreSurroundingsHidden() const
{
	const UWorld* World = GetWorld();
	const UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	return Geo && Geo->AreSurroundingsHidden();
}

static FAutoConsoleCommandWithWorldAndArgs GTAExplodeCmd(
	TEXT("ta.explode"),
	TEXT("Explode / collapse the AI structure: ta.explode [on|off] (no argument toggles)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		UTABuildingService* Service = World ? World->GetSubsystem<UTABuildingService>() : nullptr;
		if (!Service)
		{
			return;
		}
		if (Args.Num() == 0)
		{
			Service->ToggleExploded();
		}
		else
		{
			Service->SetExploded(Args[0].Equals(TEXT("on"), ESearchCase::IgnoreCase) || Args[0] == TEXT("1"));
		}
	}));

static FAutoConsoleCommandWithWorldAndArgs GTASurroundingsCmd(
	TEXT("ta.surroundings"),
	TEXT("Hide / show the ArcGIS 3D buildings + landmarks: ta.surroundings [hide|show] (no argument toggles)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		UTABuildingService* Service = World ? World->GetSubsystem<UTABuildingService>() : nullptr;
		if (!Service)
		{
			return;
		}
		if (Args.Num() == 0)
		{
			Service->ToggleSurroundingsHidden();
		}
		else
		{
			Service->SetSurroundingsHidden(Args[0].Equals(TEXT("hide"), ESearchCase::IgnoreCase));
		}
	}));

void UTABuildingService::Clear()
{
	if (ActiveBuilding)
	{
		ActiveBuilding->Destroy();
		ActiveBuilding = nullptr;
		ClearTowerFootprint();
		OnBuildingViewChanged.Broadcast();
	}

	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UTAProjectSubsystem* ProjectSub = GI->GetSubsystem<UTAProjectSubsystem>())
			{
				ProjectSub->ClearAiStructure();
			}
			if (UTAToastSubsystem* ToastSub = GI->GetSubsystem<UTAToastSubsystem>())
			{
				ToastSub->Show(TEXT("AI structure cleared"), ETAToastKind::Info, 3.5f);
			}
		}
	}
}

int32 UTABuildingService::GetFloorCount(int32 TowerIndex) const
{
	int32 Count = 0;
	if (ActiveBuilding)
	{
		for (const UTAFloorComponent* Comp : ActiveBuilding->GetFloorComponents())
		{
			if (Comp && Comp->TowerIndex == TowerIndex) { Count = FMath::Max(Count, Comp->FloorIndex + 1); }
		}
	}
	return Count;
}

TArray<FString> UTABuildingService::GetFloorLabels(int32 TowerIndex) const
{
	TArray<FString> Out;
	for (int32 i = 1; i <= GetFloorCount(TowerIndex); ++i) { Out.Add(FString::Printf(TEXT("Floor %d"), i)); }
	return Out;
}

int32 UTABuildingService::StepFloor(int32 Delta)
{
	const int32 Tower = SelectedFloor > 0 ? SelectedTower : 0;
	const int32 Count = GetFloorCount(Tower);
	if (Count <= 0 || Delta == 0) { return SelectedFloor; }
	int32 Next;
	if (SelectedFloor <= 0) { Next = Delta > 0 ? 1 : Count; }
	else { Next = FMath::Clamp(SelectedFloor + (Delta > 0 ? 1 : -1), 1, Count); }
	SelectFloor(Tower, Next);
	return Next;
}

void UTABuildingService::SelectFloor(int32 TowerIndex, int32 FloorNumber)
{
	SelectedTower = TowerIndex;
	SelectedFloor = FloorNumber;

	if (ActiveBuilding)
	{
		for (UTAFloorComponent* Comp : ActiveBuilding->GetFloorComponents())
		{
			if (Comp)
			{
				const bool bMatch = (FloorNumber > 0 && (Comp->FloorIndex + 1) == FloorNumber && Comp->TowerIndex == TowerIndex);
				Comp->SetSelectedHighlight(bMatch);
			}
		}
	}

	if (ActiveOverlay)
	{
		ActiveOverlay->Destroy();
		ActiveOverlay = nullptr;
	}
	// BT-36: this service is the only owner of the 3D plan overlay - exactly one while a floor is selected.
	if (FloorNumber > 0 && ActiveBuilding && GetWorld())
	{
		UTAFloorComponent* SelectedComp = nullptr;
		for (UTAFloorComponent* Comp : ActiveBuilding->GetFloorComponents())
		{
			if (Comp && Comp->TowerIndex == TowerIndex && Comp->FloorIndex == FloorNumber - 1)
			{
				SelectedComp = Comp;
				break;
			}
		}
		// Place the overlay to the camera's right, so it never hides behind the tower.
		FVector CamRight = FVector::RightVector;
		if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
		{
			FVector CamLoc;
			FRotator CamRot;
			PC->GetPlayerViewPoint(CamLoc, CamRot);
			const FVector Right = FRotationMatrix(CamRot).GetScaledAxis(EAxis::Y).GetSafeNormal2D();
			if (!Right.IsNearlyZero())
			{
				CamRight = Right;
			}
		}
		const FTABuildingSpec& BldgSpec = ActiveInstance.Spec;
		const FVector BldgLoc = ActiveBuilding->GetActorLocation();
		const FVector OverlayLoc = ATAFloorPlanOverlay::ComputeOverlayLocation(BldgLoc, CamRight, BldgSpec.FootprintWidth, BldgLoc.Z);
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (ATAFloorPlanOverlay* Overlay = GetWorld()->SpawnActor<ATAFloorPlanOverlay>(ATAFloorPlanOverlay::StaticClass(), OverlayLoc, FRotator::ZeroRotator, Params))
		{
			const FTAFloorPlan Plan = UTAFloorPlanGenerator::Generate(BldgSpec, TowerIndex, FloorNumber, ActiveInstance.Id);
			Overlay->BuildFromPlan(Plan);
			Overlay->SetFollowTarget(ActiveBuilding, SelectedComp, CamRight, BldgSpec.FootprintWidth);
			ActiveOverlay = Overlay;
		}
	}

	OnFloorSelected.Broadcast(TowerIndex, FloorNumber);
}

void UTABuildingService::ClearFloorSelection()
{
	SelectFloor(0, 0);
}

static FAutoConsoleCommandWithWorldAndArgs GTAAiBuildCmd(
	TEXT("ta.aibuild"),
	TEXT("Build via AI provider chain: ta.aibuild \"<prompt>\""),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		if (World)
		{
			if (UTABuildingService* Service = World->GetSubsystem<UTABuildingService>())
			{
				FTABuildRequest Req;
				Req.Prompt = FString::Join(Args, TEXT(" "));
				Service->BuildWithAI(Req);
			}
		}
	}));

FTABuildingInstance UTABuildingService::MakeInstanceFromResult(const FTABuildResult& Result, const FTAGeoPoint& RequestedSite)
{
	FTABuildingInstance Instance;
	Instance.Id = FGuid::NewGuid();
	Instance.Site = RequestedSite;
	Instance.Spec = Result.Spec;
	return Instance;
}

void UTABuildingService::BuildWithAI(const FTABuildRequest& Request)
{
	UWorld* World = GetWorld();
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	UTAProviderChain* Chain = GI ? GI->GetSubsystem<UTAProviderChain>() : nullptr;
	if (!Chain)
	{
		return;
	}

	TWeakObjectPtr<UTABuildingService> WeakThis(this);
	const FTAGeoPoint RequestedSite = Request.Site;
	Chain->Build(Request, [WeakThis, RequestedSite](const FTABuildResult& Result)
	{
		UTABuildingService* Self = WeakThis.Get();
		if (!Self || Result.Status != ETABuildResultStatus::Success)
		{
			return;
		}

		Self->SpawnFromInstanceAsync(MakeInstanceFromResult(Result, RequestedSite), true);

		if (UWorld* W = Self->GetWorld())
		{
			if (UGameInstance* G = W->GetGameInstance())
			{
				if (UTAToastSubsystem* Toast = G->GetSubsystem<UTAToastSubsystem>())
				{
					if (Result.Source == ETASpecSource::StaticFallback)
					{
						UTAProviderChain* C = G->GetSubsystem<UTAProviderChain>();
						if (C && C->GetSelectedProvider() == ETAAiProvider::None)
						{
							// The user chose "None" in Settings > AI: nothing failed, so don't blame the network.
							Toast->Show(TEXT("AI is set to None — built the default twin"), ETAToastKind::Info, 3.5f);
						}
						else
						{
							const FString Reason = !Result.Reason.IsEmpty() ? Result.Reason : (C ? C->GetActiveTierDescription() : TEXT("AI offline"));
							Toast->Show(FString::Printf(TEXT("No AI reachable (%s) — built the default twin"), *Reason), ETAToastKind::Info, 4.5f);
						}
					}
					else
					{
						const FString Tier = (Result.Source == ETASpecSource::ClaudeApi) ? TEXT("Claude API")
							: (Result.Source == ETASpecSource::OpenAiApi) ? TEXT("OpenAI")
							: TEXT("MailSocket");
						Toast->Show(FString::Printf(TEXT("Built with %s"), *Tier), ETAToastKind::Success, 3.5f);
					}
				}
			}
		}
	});
}
