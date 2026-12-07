#include "Camera/TAPlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Core/TALog.h"
#include "Camera/TACameraDirector.h"
#include "Twin/TATwinSimService.h"
#include "UI/TAGuideBar.h"
#include "Twin/TABuildingNamesService.h"
#include "Camera/TACameraPaths.h"
#include "UI/TACameraPathPanel.h"
#include "UI/TAModelGallery.h"
#include "Models/TAModelLibrary.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Engine/Texture2D.h"
#include "UI/TAContextBar.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "UI/TAAccordionWidget.h"
#include "UI/TAFloodInsightsDrawer.h"
#include "HAL/IConsoleManager.h"
#include "Twin/TABuildingIntelService.h"
#include "Core/TAProjectSubsystem.h"
#include "Demo/TADemoPreset.h"
#include "UI/TAG2Screens.h"
#include "UI/TAConfirmDialogWidget.h"
#include "Components/TADrawTool.h"
#include "Components/TAComponentEditService.h"
#include "Components/TAComponentService.h" // BT-10
#include "UI/TAPanelComponents.h" // BT-10
#include "UI/TAPanelModels.h"     // BT-52
#include "Building/TABuildAnimator.h"
#include "UI/TAShortcuts.h"
#include "Building/TABuildingActor.h"
#include "Building/TABuildingService.h"
#include "Building/TAFloorComponent.h"
#include "Building/TAFloorPlanOverlay.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/MessageDialog.h"
#include "Components/InputComponent.h"
#include "Engine/World.h"
#include "Geo/TAGeoSubsystem.h"
#include "Geo/TASitePinActor.h"
#include "Camera/TAMapPawn.h"
#include "Geo/TAElevationService.h"
#include "Core/TASettingsSubsystem.h"
#include "Twin/TABuildingHighlightActor.h"
#include "Twin/TABuildingInfo.h"
#include "UI/TABuildingInfoWidget.h"
#include "UI/TAColorPickerWidget.h"
#include "UI/TAFloorPlanPopupWidget.h"
#include "UI/TAFpsOverlayWidget.h"
#include "UI/TAHudWidget.h"
#include "UI/TAPanelLocation.h"
#include "UI/TASplashWidget.h"
#include "UI/TAToastSubsystem.h"

ATAPlayerController::ATAPlayerController()
{
	bShowMouseCursor = true;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;
	HudWidgetClass = UTAHudWidget::StaticClass();
}

void ATAPlayerController::RestoreSitePinFromProject()
{
	UWorld* World = GetWorld();
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	UTAProjectSubsystem* ProjSub = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
	UTAGeoSubsystem* GeoSub = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	if (!ProjSub || !GeoSub)
	{
		return;
	}
	if (!ProjSub->GetProject().BuildSite.IsSet())
	{
		// A project without a picked site (e.g. after New) must not keep the previous project's pin.
		if (SitePinActor)
		{
			SitePinActor->Destroy();
			SitePinActor = nullptr;
		}
		return;
	}
	const FVector WorldHit = GeoSub->GeoToWorld(ProjSub->GetBuildSite());
	if (!SitePinActor)
	{
		SitePinActor = World->SpawnActor<ATASitePinActor>(ATASitePinActor::StaticClass(), WorldHit, FRotator::ZeroRotator);
	}
	else
	{
		SitePinActor->SetActorLocation(WorldHit);
	}
}

void ATAPlayerController::MoveAiStructureTo(UGameInstance* GI, const FTAGeoPoint& NewSite)
{
	if (!GI)
	{
		return;
	}
	if (UTAProjectSubsystem* PS = GI->GetSubsystem<UTAProjectSubsystem>())
	{
		if (PS->GetProject().AiStructure.IsSet())
		{
			FTABuildingInstance Moved = PS->GetProject().AiStructure.GetValue();
			Moved.Site = NewSite;
			PS->SetAiStructure(Moved);
		}
	}
}

bool ATAPlayerController::IsClickWithoutDrag(const FVector2D& PressPos, const FVector2D& ReleasePos, float MaxDragPixels)
{
	return FVector2D::Distance(PressPos, ReleasePos) <= MaxDragPixels;
}

bool ATAPlayerController::IsViewportWidgetType(const FString& SlateType)
{
	// The game view is an SViewport in a game window and an SPIEViewport in the editor's Play window: both are "the map", not a UI widget.
	return SlateType == TEXT("SViewport") || SlateType == TEXT("SPIEViewport") || SlateType == TEXT("SGameLayerManager");
}

void ATAPlayerController::BeginPickSite()
{
	bPickingSite = true;
	bHaveCachedHover = false;
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>()) { Toast->Show(TEXT("Move over the map: the ring is the area. Click to set the site, Esc to cancel."), ETAToastKind::Info, 4.0f); }
	}
}

void ATAPlayerController::CancelPickSite()
{
	bPickingSite = false;
	bHaveCachedHover = false;
}

void ATAPlayerController::DrawSitePickPreview(UWorld* World) const
{
	if (!World) { return; }
	FVector CameraLocation = FVector::ZeroVector;
	if (PlayerCameraManager) { CameraLocation = PlayerCameraManager->GetCameraLocation(); }
	constexpr uint8 Foreground = SDPG_Foreground;
	auto Ring = [&](const FVector& Centre, const FColor& Colour, float Thickness)
	{
		const double Dist = FVector::Dist(CameraLocation, Centre);
		// The ring is the area of a typical building (about 30 m) when you are close, and grows with the distance so it stays visible from high up.
		const float Radius = UTADrawTool::ScreenScaledSize(Dist, 0.03, 3000.f, 200000.f);
		const float Line = UTADrawTool::ScreenScaledSize(Dist, Thickness, 25.f, 900.f);
		DrawDebugCircle(World, Centre, Radius, 64, Colour, false, -1.f, Foreground, Line, FVector(1.0, 0.0, 0.0), FVector(0.0, 1.0, 0.0), false);
		DrawDebugLine(World, Centre - FVector(Radius * 1.25f, 0.0, 0.0), Centre + FVector(Radius * 1.25f, 0.0, 0.0), Colour, false, -1.f, Foreground, Line * 0.6f);
		DrawDebugLine(World, Centre - FVector(0.0, Radius * 1.25f, 0.0), Centre + FVector(0.0, Radius * 1.25f, 0.0), Colour, false, -1.f, Foreground, Line * 0.6f);
		const float Dot = UTADrawTool::ScreenScaledSize(Dist, 0.006, 40.f, 4000.f);
		DrawDebugSphere(World, Centre, Dot, 12, FColor::White, false, -1.f, Foreground, Dot * 0.25f);
	};
	if (bPickingSite && bHaveCachedHover) { Ring(CachedHover, FColor(255, 196, 40), 0.004f); }
	// After a pick the new site stays marked for a moment, in green, so you can see what was set.
	if (!bPickingSite && FPlatformTime::Seconds() < SitePulseUntil && SitePinActor) { Ring(SitePinActor->GetActorLocation(), FColor(60, 220, 120), 0.004f); }
}

void ATAPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	// Drawn every frame from the cached hover: the trace below only runs every 50 ms, and a debug line lasts one frame (that was the blinking).
	if (UWorld* TickWorld = GetWorld())
	{
		if (bDrawModeActive && DrawTool && DrawTool->IsActive()) { DrawTool->DrawWorldPreview(TickWorld, bHaveCachedHover ? &CachedHover : nullptr); }
		DrawSitePickPreview(TickWorld);
	}
	HoverTraceAccum += DeltaTime;
	if (HoverTraceAccum < 0.05f)
	{
		return;
	}
	HoverTraceAccum = 0.f;

	UWorld* World = GetWorld();
	if (!World) { return; }

	FVector WorldOrigin, WorldDir;
	UTAFloorComponent* NewHover = nullptr;
	if (DeprojectMousePositionToWorld(WorldOrigin, WorldDir))
	{
		FHitResult Hit;
		FCollisionQueryParams Params;
		Params.bTraceComplex = false;
		if (World->LineTraceSingleByChannel(Hit, WorldOrigin, WorldOrigin + WorldDir * 500000.f, ECC_GameTraceChannel1, Params))
		{
			NewHover = Cast<UTAFloorComponent>(Hit.GetComponent());
		}
	}
	// BT-36: hover over the 3D plan overlay shows "<TYPE> · <area> m²" on that room.
	if (UTABuildingService* OverlaySvc = World->GetSubsystem<UTABuildingService>())
	{
		if (ATAFloorPlanOverlay* Overlay = OverlaySvc->GetActiveOverlay())
		{
			FVector O, D;
			Overlay->SetHoveredRoom(DeprojectMousePositionToWorld(O, D) ? Overlay->HitTestRoom(O, D) : INDEX_NONE);
		}
	}

	if (NewHover != HoveredFloor.Get())
	{
		if (UTAFloorComponent* Old = HoveredFloor.Get())
		{
			Old->SetHoveredHighlight(false);
		}
		HoveredFloor = NewHover;
		if (NewHover)
		{
			NewHover->SetHoveredHighlight(true);
		}
	}

	UpdateBuildingHover(World);

	if ((bDrawModeActive && DrawTool && DrawTool->IsActive()) || bPickingSite)
	{
		CurrentMouseCursor = EMouseCursor::Crosshairs;
		bHaveCachedHover = false;
		FVector Origin, Dir;
		if (DeprojectMousePositionToWorld(Origin, Dir))
		{
			FHitResult Hit;
			if (World->LineTraceSingleByChannel(Hit, Origin, Origin + Dir * 500000.f, ECC_Visibility))
			{
				CachedHover = Hit.ImpactPoint;
				bHaveCachedHover = true;
			}
		}
	}
	else
	{
		CurrentMouseCursor = EMouseCursor::Default;
	}
}

void ATAPlayerController::BeginPlay()
{
	Super::BeginPlay();

	DrawTool = NewObject<UTADrawTool>(this);
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTAProjectSubsystem* ProjSub = GI->GetSubsystem<UTAProjectSubsystem>())
		{
			ProjSub->OnProjectChanged.AddWeakLambda(this, [this](ETAChangeKind Kind)
			{
				// BT-60: Open/New broadcast ProjectLoaded, not Location, so handle both.
				if (Kind == ETAChangeKind::Location || Kind == ETAChangeKind::ProjectLoaded)
				{
					RestoreSitePinFromProject();
				}
			});
			RestoreSitePinFromProject();
		}
	}
	DrawTool->OnDrawFinished.AddUObject(this, &ATAPlayerController::HandleDrawFinished);

	// The first start puts the demo preset (3D models + the Doha demo project) where the Console lists it. Next tick, so the
	// first frame is not held up by it; never during an automated test (it must not touch the user's folders).
	if (IsLocalController() && !GIsAutomationTesting)
	{
		GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			if (UGameInstance* GI = GetGameInstance())
			{
				if (UTADemoSubsystem* Demo = GI->GetSubsystem<UTADemoSubsystem>())
				{
					Demo->EnsureInstalledOnce();
				}
			}
		}));
	}

	if (IsLocalController() && HudWidgetClass)
	{
		UTAUITheme::LoadSavedThemeMode(); // BT-134: dark glass by default; `ta.theme light` switches back
		HudWidget = CreateWidget<UTAHudWidget>(this, HudWidgetClass);
		if (HudWidget)
		{
			HudWidget->AddToViewport(10);
		}
		if (UTASplashWidget* Splash = CreateWidget<UTASplashWidget>(this, UTASplashWidget::StaticClass()))
		{
			Splash->AddToViewport(100);
		}
		CreateGuide();
		TAG2Screens::RegisterDesignerLink(this); // G2: the flood wizard's "Open in Use Case Designer" opens the designer screen
	}
}

void ATAPlayerController::CreateGuide()
{
	GuideBar = HudWidget ? HudWidget->GetGuideBar() : nullptr; // BT-132: the bar lives in the HUD canvas, under the toasts
	if (GuideBar)
	{
		GuideBar->OnAction = [this](ETAGuideAction Action)
		{
			if (!HudWidget) { return; }
			if (Action == ETAGuideAction::Share) { HudWidget->OnCaptureViewClicked(); return; }
			if (Action == ETAGuideAction::Add && ModelGallery) { ModelGallery->Toggle(); return; } // BT-138: Add opens the model gallery first
			if (UTAAccordionWidget* Acc = HudWidget->GetAccordion()) { Acc->OpenSection(FTAGuide::SectionFor(Action)); }
		};
		GuideBar->StateProvider = [this]()
		{
			FTAHintState S;
			S.bDrawing = IsDrawModeActive();
			S.bPickingSite = IsPickingSite();
			if (UWorld* W = GetWorld())
			{
				if (const UTATwinSimService* Sim = W->GetSubsystem<UTATwinSimService>())
				{
					S.bSimulating = Sim->IsRunning();
					S.bInsightsOpen = Sim->GetInsights() && Sim->GetInsights()->IsDrawerOpen();
				}
				if (const UTAComponentEditService* Edit = W->GetSubsystem<UTAComponentEditService>()) { S.bComponentSelected = Edit->GetSelectedId().IsValid(); }
			}
			return S;
		};
		GuideBar->OnHelp = [this]() { OnShortcutsHelp(); };
		GuideBar->ShouldHide = [this]() { return IsShowcaseMode(); };
		// Building names over the 3D buildings (on by default; the switch is remembered).
		GuideBar->SetNamesMode(static_cast<int32>(UTABuildingNamesService::LoadModeSetting()));
		GuideBar->OnNamesModeChanged = [this](int32 Mode)
		{
			if (UWorld* W = GetWorld()) { if (UTABuildingNamesService* Names = W->GetSubsystem<UTABuildingNamesService>()) { Names->SetMode(static_cast<ETANamesMode>(FMath::Clamp(Mode, 0, 2))); } }
		};
	}
	// BT-140: the camera paths panel.
	CameraPathPanel = CreateWidget<UTACameraPathPanel>(this, UTACameraPathPanel::StaticClass());
	if (CameraPathPanel)
	{
		CameraPathPanel->PathsProvider = [this]()
		{
			const UGameInstance* GI = GetGameInstance();
			const UTAProjectSubsystem* Proj = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
			return Proj ? Proj->GetProject().CameraPaths : TArray<FTACameraPath>();
		};
		CameraPathPanel->OnNewPath = [this]()
		{
			UGameInstance* GI = GetGameInstance();
			UTAProjectSubsystem* Proj = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
			if (!Proj || !CameraPathPanel) { return; }
			// A path needs one keyframe to exist: the first one is taken at the current view.
			RecordingPathId.Invalidate();
			AddCameraKeyframe();
		};
		CameraPathPanel->OnAddKey = [this]() { AddCameraKeyframe(); };
		CameraPathPanel->OnRecordOn = [this](const FGuid& Id) { RecordingPathId = Id; };
		CameraPathPanel->OnPlay = [this](const FGuid& Id) { PlayCameraPath(Id); };
		CameraPathPanel->OnStop = [this]()
		{
			if (UWorld* W = GetWorld()) { if (UTACameraDirector* D = W->GetSubsystem<UTACameraDirector>()) { D->Stop(); } }
		};
		CameraPathPanel->OnDelete = [this](const FGuid& Id)
		{
			UGameInstance* GI = GetGameInstance();
			if (UTAProjectSubsystem* Proj = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr) { Proj->RemoveCameraPath(Id); }
			if (RecordingPathId == Id) { RecordingPathId.Invalidate(); }
			if (CameraPathPanel) { CameraPathPanel->SetRecordingId(RecordingPathId); CameraPathPanel->Refresh(); }
		};
		CameraPathPanel->OnRename = [this](const FGuid& Id, const FString& Name)
		{
			UGameInstance* GI = GetGameInstance();
			UTAProjectSubsystem* Proj = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
			if (!Proj) { return; }
			if (const FTACameraPath* P = Proj->GetProject().CameraPaths.FindByPredicate([&Id](const FTACameraPath& C) { return C.Id == Id; }))
			{
				FTACameraPath Copy = *P;
				Copy.Name = Name;
				Proj->UpsertCameraPath(Copy);
			}
		};
		CameraPathPanel->AddToViewport(46);
	}
	// BT-139: the fix button of a warning / error toast.
	if (UGameInstance* ToastGI = GetGameInstance())
	{
		if (UTAToastSubsystem* Toasts = ToastGI->GetSubsystem<UTAToastSubsystem>())
		{
			Toasts->FixHandler = [WeakThis = TWeakObjectPtr<ATAPlayerController>(this)](ETAToastFix Fix)
			{
				ATAPlayerController* PC = WeakThis.Get();
				if (!PC || !PC->HudWidget) { return; }
				UTAAccordionWidget* Acc = PC->HudWidget->GetAccordion();
				switch (Fix)
				{
				case ETAToastFix::OpenSettings: PC->HudWidget->OnSettingsClicked(); break;
				case ETAToastFix::OpenLayers: if (Acc) { Acc->OpenSection(ETAAccordionSection::Layers); } break;
				case ETAToastFix::OpenModels: if (Acc) { Acc->OpenSection(ETAAccordionSection::My3DModels); } break;
				case ETAToastFix::OpenAiBuilder: if (Acc) { Acc->OpenSection(ETAAccordionSection::AiBuilder); } break;
				default: break;
				}
			};
		}
	}
	// BT-138: the model gallery.
	ModelGallery = CreateWidget<UTAModelGallery>(this, UTAModelGallery::StaticClass());
	if (ModelGallery)
	{
		ModelGallery->ModelProvider = [this]()
		{
			const UGameInstance* GI = GetGameInstance();
			const UTAModelLibrary* Lib = GI ? GI->GetSubsystem<UTAModelLibrary>() : nullptr;
			return Lib ? Lib->GetModels() : TArray<FTAModelEntry>();
		};
		ModelGallery->ThumbnailProvider = [this](const FString& Id) -> UTexture2D*
		{
			if (const TObjectPtr<UTexture2D>* Hit = GalleryThumbs.Find(Id)) { return Hit->Get(); }
			const UGameInstance* GI = GetGameInstance();
			const UTAModelLibrary* Lib = GI ? GI->GetSubsystem<UTAModelLibrary>() : nullptr;
			TArray<uint8> Bytes;
			if (!Lib || !UTAModelLibrary::IsValidId(Id) || !FFileHelper::LoadFileToArray(Bytes, *Lib->GetThumbnailPath(Id)) || Bytes.Num() == 0 || Bytes.Num() > 4 * 1024 * 1024) { return nullptr; }
			UTexture2D* Tex = FImageUtils::ImportBufferAsTexture2D(Bytes);
			if (Tex) { GalleryThumbs.Add(Id, Tex); }
			return Tex;
		};
		ModelGallery->OnPlaceAtSite = [this](const FString& Id) { PlaceGalleryModel(Id, false); };
		ModelGallery->OnDropped = [this](const FString& Id) { PlaceGalleryModel(Id, true); };
		ModelGallery->OnMore = [this]()
		{
			if (ModelGallery) { ModelGallery->Close(); }
			if (HudWidget) { if (UTAAccordionWidget* Acc = HudWidget->GetAccordion()) { Acc->OpenSection(ETAAccordionSection::Components); } }
		};
		ModelGallery->AddToViewport(48);
	}
	// BT-137: the context bar next to the selected component.
	ContextBar = CreateWidget<UTAContextBar>(this, UTAContextBar::StaticClass());
	if (ContextBar)
	{
		ContextBar->SelectionProvider = [this]()
		{
			FTAContextSelection S;
			UWorld* W = GetWorld();
			UGameInstance* GI = GetGameInstance();
			if (!W || !GI) { return S; }
			UTAComponentEditService* Edit = W->GetSubsystem<UTAComponentEditService>();
			UTAComponentService* Svc = W->GetSubsystem<UTAComponentService>();
			UTAProjectSubsystem* Proj = GI->GetSubsystem<UTAProjectSubsystem>();
			if (!Edit || !Svc || !Proj || !Edit->GetSelectedId().IsValid()) { return S; }
			const FGuid Id = Edit->GetSelectedId();
			const FTAPlacedComponent* Data = Proj->GetProject().Components.FindByPredicate([&Id](const FTAPlacedComponent& C) { return C.Id == Id; });
			FBox Bounds;
			if (!Data || !Svc->GetComponentBounds(Id, Bounds)) { return S; }
			FVector2D Screen;
			if (!ProjectWorldLocationToScreen(FVector(Bounds.GetCenter().X, Bounds.GetCenter().Y, Bounds.Max.Z), Screen, false)) { return S; }
			int32 VX = 0, VY = 0;
			GetViewportSize(VX, VY);
			const float Dpi = FMath::Max(0.1f, UWidgetLayoutLibrary::GetViewportScale(this));
			S.bSelected = true;
			S.Type = Data->Type;
			S.bBusy = Edit->GetMode() != ETAComponentEditMode::None;
			S.ScreenAnchor = Screen / Dpi;
			S.Viewport = FVector2D(VX, VY) / Dpi;
			return S;
		};
		ContextBar->OnAction = [this](ETAContextAction Action)
		{
			UWorld* W = GetWorld();
			UGameInstance* GI = GetGameInstance();
			if (!W || !GI) { return; }
			UTAComponentEditService* Edit = W->GetSubsystem<UTAComponentEditService>();
			UTAComponentService* Svc = W->GetSubsystem<UTAComponentService>();
			UTAProjectSubsystem* Proj = GI->GetSubsystem<UTAProjectSubsystem>();
			if (!Edit || !Edit->GetSelectedId().IsValid()) { return; }
			const FGuid Id = Edit->GetSelectedId();
			switch (Action)
			{
			case ETAContextAction::Move: Edit->BeginMove(Id); break;
			case ETAContextAction::Rotate: Edit->BeginRotate(Id); break;
			case ETAContextAction::ScaleUp:
			case ETAContextAction::ScaleDown:
				if (Svc && Proj)
				{
					if (const FTAPlacedComponent* Data = Proj->GetProject().Components.FindByPredicate([&Id](const FTAPlacedComponent& C) { return C.Id == Id; }))
					{
						Edit->BeginInteraction();
						Svc->SetComponentScale(Id, FTAContextBar::StepScale(Data->Scale, Action == ETAContextAction::ScaleUp));
						Edit->EndInteraction();
					}
				}
				break;
			case ETAContextAction::Colour:
				if (HudWidget)
				{
					if (UTAAccordionWidget* Acc = HudWidget->GetAccordion()) { Acc->OpenSection(ETAAccordionSection::Components); }
					if (UTAPanelComponents* Panel = HudWidget->GetPanelComponents()) { Panel->OpenColourPicker(Id); }
				}
				break;
			case ETAContextAction::Delete: Edit->DeleteSelected(); break;
			}
		};
		ContextBar->ShouldHide = [this]() { return IsShowcaseMode(); };
		ContextBar->AddToViewport(45);
	}
	TourOverlay = CreateWidget<UTATourOverlay>(this, UTATourOverlay::StaticClass());
	if (TourOverlay)
	{
		TourOverlay->AddToViewport(260);
		if (!FTATourState::IsDone()) { TourOverlay->StartTour(); } // first run only; `ta.tour` shows it again
	}
}

void ATAPlayerController::OnCameraKeyShortcut()
{
	if (AddCameraKeyframe() && CameraPathPanel) { CameraPathPanel->Refresh(); }
}

void ATAPlayerController::OnCameraPanelShortcut()
{
	if (CameraPathPanel) { CameraPathPanel->SetRecordingId(RecordingPathId); CameraPathPanel->Toggle(); }
}

bool ATAPlayerController::AddCameraKeyframe()
{
	UWorld* W = GetWorld();
	UGameInstance* GI = GetGameInstance();
	UTAProjectSubsystem* Proj = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
	UTACameraDirector* Director = W ? W->GetSubsystem<UTACameraDirector>() : nullptr;
	UTAToastSubsystem* Toast = GI ? GI->GetSubsystem<UTAToastSubsystem>() : nullptr;
	if (!Proj || !Director) { return false; }
	FTACinePose Pose;
	if (!Director->CaptureCurrentPose(Pose))
	{
		if (Toast) { Toast->Show(TEXT("The map is still loading. Wait a moment, then press K again."), ETAToastKind::Warning, 3.0f); }
		return false;
	}
	FTACameraPath Path;
	if (const FTACameraPath* Existing = Proj->GetProject().CameraPaths.FindByPredicate([this](const FTACameraPath& P) { return P.Id == RecordingPathId; })) { Path = *Existing; }
	else { Path.Id = FGuid::NewGuid(); Path.Name = FTACameraPaths::NextName(Proj->GetProject().CameraPaths); }
	FTACinePose Prev;
	const bool bHavePrev = Path.Keys.Num() > 0;
	if (bHavePrev) { const FTACameraPathKey& L = Path.Keys.Last(); Prev.Lat = L.Lat; Prev.Lon = L.Lon; }
	Path.Keys.Add(FTACameraPaths::KeyFromPose(Pose, bHavePrev ? &Prev : nullptr));
	if (!Proj->UpsertCameraPath(Path))
	{
		if (Toast) { Toast->Show(FString::Printf(TEXT("A path holds at most %d keyframes and a project at most %d paths."), FTACameraPaths::MaxKeys, FTACameraPaths::MaxPaths), ETAToastKind::Warning, 4.0f); }
		return false;
	}
	RecordingPathId = Path.Id;
	if (CameraPathPanel) { CameraPathPanel->SetRecordingId(RecordingPathId); }
	if (Toast) { Toast->Show(FString::Printf(TEXT("Keyframe %d added to %s."), Path.Keys.Num(), *Path.Name), ETAToastKind::Success, 2.0f); }
	return true;
}

bool ATAPlayerController::PlayCameraPath(const FGuid& PathId)
{
	UWorld* W = GetWorld();
	UGameInstance* GI = GetGameInstance();
	const UTAProjectSubsystem* Proj = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
	UTACameraDirector* Director = W ? W->GetSubsystem<UTACameraDirector>() : nullptr;
	if (!Proj || !Director) { return false; }
	const FTACameraPath* P = Proj->GetProject().CameraPaths.FindByPredicate([&PathId](const FTACameraPath& C) { return C.Id == PathId; });
	if (!P) { return false; }
	FString Error;
	if (!Director->PlayScript(FTACameraPaths::ToScript(*P), &Error))
	{
		if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>()) { Toast->Show(Error.IsEmpty() ? FString(TEXT("The camera path could not be played.")) : Error, ETAToastKind::Warning, 4.0f); }
		return false;
	}
	return true;
}

bool ATAPlayerController::PlaceGalleryModel(const FString& ModelId, bool bAtCursor)
{
	UWorld* W = GetWorld();
	UGameInstance* GI = GetGameInstance();
	if (!W || !GI || !UTAModelLibrary::IsValidId(ModelId)) { return false; }
	UTAComponentService* Svc = W->GetSubsystem<UTAComponentService>();
	UTAProjectSubsystem* Proj = GI->GetSubsystem<UTAProjectSubsystem>();
	UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>();
	if (!Svc || !Proj) { return false; }
	FTAGeoPoint Point;
	if (bAtCursor)
	{
		UTAGeoSubsystem* Geo = W->GetSubsystem<UTAGeoSubsystem>();
		float MX = 0.f, MY = 0.f;
		FHitResult Hit;
		if (!Geo || !GetMousePosition(MX, MY) || !Geo->PickGeo(FVector2D(MX, MY), Point, Hit))
		{
			if (Toast) { Toast->Show(TEXT("Could not read a location there - drop the model on the map ground."), ETAToastKind::Warning, 3.0f); }
			return false;
		}
	}
	else
	{
		TArray<FTAGeoPoint> Existing;
		const FTAGeoPoint Site = Proj->GetBuildSite();
		for (const FTAPlacedComponent& C : Proj->GetProject().Components)
		{
			if (C.Type == ETAComponentType::Model && C.Points.Num() > 0) { Existing.Add(C.Points[0]); }
		}
		Point = FTAModelGallery::SpiralPoint(Site, FTAModelGallery::CountNear(Existing, Site, 40.0));
	}
	if (!FTAModelGallery::IsPointValid(Point))
	{
		if (Toast) { Toast->Show(TEXT("Pick a place on the map first, then add the model."), ETAToastKind::Warning, 3.0f); }
		return false;
	}
	const FGuid NewId = Svc->CreateModelFromDraw(ModelId, Point);
	if (!NewId.IsValid()) { return false; }
	if (UTAComponentEditService* Edit = W->GetSubsystem<UTAComponentEditService>()) { Edit->Select(NewId); } // the context bar appears on it
	return true;
}

void ATAPlayerController::ShowTour()
{
	if (!TourOverlay) { return; }
	TourOverlay->StartTour();
}

static FAutoConsoleCommandWithWorld GTATourCmd(
	TEXT("ta.tour"),
	TEXT("Shows the guided tour again."),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		if (!World) { return; }
		if (ATAPlayerController* PC = Cast<ATAPlayerController>(World->GetFirstPlayerController())) { PC->ShowTour(); }
	}));

void ATAPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (InputComponent)
	{
		InputComponent->BindKey(FInputChord(EKeys::S, EModifierKey::Control), IE_Pressed, this, &ATAPlayerController::OnSaveShortcut);
		InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &ATAPlayerController::OnEscapeShortcut);
		InputComponent->BindKey(EKeys::F5, IE_Pressed, this, &ATAPlayerController::OnCineTourShortcut);
		InputComponent->BindKey(EKeys::F6, IE_Pressed, this, &ATAPlayerController::OnSimulateShortcut);
		InputComponent->BindKey(EKeys::F7, IE_Pressed, this, &ATAPlayerController::OnInsightsShortcut);
		InputComponent->BindKey(EKeys::F8, IE_Pressed, this, &ATAPlayerController::OnDecideShortcut);
		InputComponent->BindKey(EKeys::F9, IE_Pressed, this, &ATAPlayerController::OnBuildingIntelShortcut);
		InputComponent->BindKey(EKeys::F10, IE_Pressed, this, &ATAPlayerController::OnFpsShortcut);
		InputComponent->BindKey(EKeys::F, IE_Pressed, this, &ATAPlayerController::OnFocusBuildingShortcut);
		InputComponent->BindKey(EKeys::K, IE_Pressed, this, &ATAPlayerController::OnCameraKeyShortcut);
		InputComponent->BindKey(EKeys::P, IE_Pressed, this, &ATAPlayerController::OnCameraPanelShortcut);
		InputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &ATAPlayerController::OnCinePauseShortcut);
		InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &ATAPlayerController::OnLeftMousePressed);
		InputComponent->BindKey(EKeys::LeftMouseButton, IE_Released, this, &ATAPlayerController::OnLeftMouseReleased);
		InputComponent->BindKey(EKeys::LeftMouseButton, IE_DoubleClick, this, &ATAPlayerController::OnDrawFinishShortcut);
		InputComponent->BindKey(EKeys::Enter, IE_Pressed, this, &ATAPlayerController::OnDrawFinishShortcut);
		InputComponent->BindKey(EKeys::BackSpace, IE_Pressed, this, &ATAPlayerController::OnDrawUndoShortcut);
		// BT-43 (card 39): component Delete / Undo / Redo.
		InputComponent->BindKey(EKeys::Delete, IE_Pressed, this, &ATAPlayerController::OnComponentDeleteShortcut);
		InputComponent->BindKey(EKeys::F1, IE_Pressed, this, &ATAPlayerController::OnShortcutsHelp);
		InputComponent->BindKey(EKeys::PageUp, IE_Pressed, this, &ATAPlayerController::OnFloorUpShortcut);
		InputComponent->BindKey(EKeys::PageDown, IE_Pressed, this, &ATAPlayerController::OnFloorDownShortcut);
		InputComponent->BindKey(FInputChord(EKeys::Z, EModifierKey::Control), IE_Pressed, this, &ATAPlayerController::OnComponentUndoShortcut);
		InputComponent->BindKey(FInputChord(EKeys::Y, EModifierKey::Control), IE_Pressed, this, &ATAPlayerController::OnComponentRedoShortcut);
	}
}

void ATAPlayerController::OnLeftMousePressed()
{
	GetMousePosition(PressMousePos.X, PressMousePos.Y);
	bLeftPressedInViewport = true;
}

void ATAPlayerController::OnLeftMouseReleased()
{
	// A press on a UI widget never reaches the game, so a release without a press here is the end of a UI click.
	const bool bPressedHere = bLeftPressedInViewport;
	bLeftPressedInViewport = false;
	if (!bPressedHere)
	{
		UE_LOG(LogTwinArchitect, Verbose, TEXT("Map click ignored: the press was not in the viewport"));
		return;
	}
	if (bDrawModeActive)
	{
		if (DrawTool && DrawTool->IsActive())
		{
			FVector2D ReleasePos = FVector2D::ZeroVector;
			if (GetMousePosition(ReleasePos.X, ReleasePos.Y))
			{
				if (UTAGeoSubsystem* GeoSub = GetWorld() ? GetWorld()->GetSubsystem<UTAGeoSubsystem>() : nullptr)
				{
					FTAGeoPoint GeoPt;
					FHitResult HitRes;
					if (GeoSub->PickGeo(ReleasePos, GeoPt, HitRes))
					{
						if (!DrawTool->AddVertex(GeoPt, HitRes.ImpactPoint))
						{
							if (UGameInstance* GI = GetGameInstance())
							{
								if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>())
								{
									Toast->Show(SelfIntersectMessage, ETAToastKind::Warning);
								}
							}
						}
					}
				}
			}
		}
		return;
	}

	if (FSlateApplication::IsInitialized())
	{
		const FWidgetPath UnderMouse = FSlateApplication::Get().LocateWindowUnderMouse(
			FSlateApplication::Get().GetCursorPos(),
			FSlateApplication::Get().GetInteractiveTopLevelWindows(),
			false);
		if (UnderMouse.IsValid())
		{
			const FString WidgetType = UnderMouse.GetLastWidget()->GetTypeAsString();
			if (!IsViewportWidgetType(WidgetType))
			{
				UE_LOG(LogTwinArchitect, Log, TEXT("Map click ignored: a UI widget (%s) is under the cursor"), *WidgetType);
				return;
			}
		}
	}

	// BT-44: an armed eyedropper consumes the next viewport click and samples the pixel under the cursor.
	if (HudWidget)
	{
		if (UTAColorPickerWidget* Picker = HudWidget->GetColorPicker(); Picker && Picker->IsEyedropperActive())
		{
			Picker->SampleViewportAtCursor();
			return;
		}
	}

	FVector2D ReleasePos = FVector2D::ZeroVector;
	if (!GetMousePosition(ReleasePos.X, ReleasePos.Y) || !IsClickWithoutDrag(PressMousePos, ReleasePos, 5.0f))
	{
		UE_LOG(LogTwinArchitect, Verbose, TEXT("Map click ignored: the pointer moved (a drag, not a click)"));
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// BT-36: a click on a room of the 3D plan overlay opens the 2D plan of that floor.
	if (UTABuildingService* OverlaySvc = World->GetSubsystem<UTABuildingService>())
	{
		ATAFloorPlanOverlay* Overlay = OverlaySvc->GetActiveOverlay();
		FVector O, D;
		if (Overlay && HudWidget && DeprojectMousePositionToWorld(O, D) && Overlay->HitTestRoom(O, D) != INDEX_NONE)
		{
			HudWidget->OpenFloorPlan(OverlaySvc->GetSelectedTower(), OverlaySvc->GetSelectedFloor());
			return;
		}
	}

	// BT-43 (card 39): a click confirms a rotate/move, else selects the component under the cursor (empty = deselect).
	if (UTAComponentEditService* CompEdit = World->GetSubsystem<UTAComponentEditService>())
	{
		if (CompEdit->ConfirmMode() || CompEdit->SelectAtScreen(ReleasePos))
		{
			return;
		}
	}

	if (UTABuildingService* BldgSvc = World->GetSubsystem<UTABuildingService>())
	{
		if (ATABuildingActor* Bldg = BldgSvc->GetActiveBuilding())
		{
			if (UTABuildAnimator* Anim = Bldg->FindComponentByClass<UTABuildAnimator>(); Anim && Anim->IsPlaying())
			{
				Anim->SkipToEnd();
				return;
			}
		}

		FVector WorldOrigin, WorldDir;
		if (DeprojectMousePositionToWorld(WorldOrigin, WorldDir))
		{
			FHitResult FloorHit;
			FCollisionQueryParams QueryParams;
			QueryParams.bTraceComplex = false;
			if (World->LineTraceSingleByChannel(FloorHit, WorldOrigin, WorldOrigin + WorldDir * 500000.f, ECC_GameTraceChannel1, QueryParams))
			{
				if (UTAFloorComponent* FloorComp = Cast<UTAFloorComponent>(FloorHit.GetComponent()))
				{
					BldgSvc->SelectFloor(FloorComp->TowerIndex, FloorComp->FloorIndex + 1);
					return;
				}
			}
		}
	}

	UTAGeoSubsystem* GeoSub = World->GetSubsystem<UTAGeoSubsystem>();
	if (!GeoSub)
	{
		return;
	}

	FTAGeoPoint GeoPoint;
	FHitResult HitResult;
	if (!GeoSub->PickGeo(ReleasePos, GeoPoint, HitResult))
	{
		UE_LOG(LogTwinArchitect, Log, TEXT("Map click: nothing to place the site on under the cursor (no ground hit)"));
		if (UGameInstance* GI = GetGameInstance())
		{
			if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>())
			{
				Toast->Show(TEXT("Could not read a location there - zoom in or click on the map ground."), ETAToastKind::Warning, 3.0f);
			}
		}
		return;
	}
	// Not picking a site: a click on the map says what is there, it never moves the build site (that is what "Pick site on map" is for).
	if (!bPickingSite)
	{
		FString Name;
		UTABuildingNamesService* NamesSvc = World->GetSubsystem<UTABuildingNamesService>();
		const bool bNamed = NamesSvc && NamesSvc->FindNameNear(HitResult.ImpactPoint, 60.0, Name);

		// The West Bay dataset holds the real facts (OpenStreetMap); it is read once, on the first click.
		EnsureInfoDataset();
		UTAGeoSubsystem* Geo = GeoSub;
		FTABuildingInfo::FInfo Info;
		const bool bFromDataset = InfoDataset.IsValid() && FTABuildingInfo::Find(*InfoDataset, GeoPoint, 40.0, Info);
		if (!bFromDataset) { Info = FTABuildingInfo::FInfo(); Info.Where = GeoPoint; }
		// The building under the click: read from the Esri mesh (or the footprints, per the setting): it takes the amber colour and F flies to it. A click on
		// anything else clears the colour.
		FTAResolvedBuilding Resolved;
		FHitResult ClickComplex;
		const bool bGotHit = ComplexTraceAt(ReleasePos, ClickComplex) && ResolveBuilding(ClickComplex, Resolved);
		if (bGotHit)
		{
			SelectResolved(Resolved);
			Info.bMeasured = Resolved.bFromMesh;
			Info.MeasuredHeightM = Resolved.HeightM;
			Info.MeasuredAreaM2 = Resolved.AreaM2;
			if (Resolved.bFromMesh && !bFromDataset && Geo)
			{
				const FTAGeoPoint C = Geo->WorldToGeo(Resolved.CentreCm);
				if (FMath::IsFinite(C.Lat) && FMath::IsFinite(C.Lon)) { Info.Where = C; }
			}
		}
		else { ClearBuildingSelection(); }
		UE_LOG(LogTwinArchitect, Log, TEXT("Building click: %s%s"),
			bGotHit ? (Resolved.bFromMesh ? *FString::Printf(TEXT("Esri mesh, %.0f m tall, %.0f m2, tile prepared in %.0f ms"), Resolved.HeightM, Resolved.AreaM2, MeshCache.GetLastPrepareMs()) : *FString::Printf(TEXT("OpenStreetMap footprint, %.0f m tall"), Resolved.HeightM)) : TEXT("no building"),
			(!bGotHit || !Resolved.bFromMesh) && !MeshCache.GetLastReason().IsEmpty() ? *FString::Printf(TEXT(" (mesh: %s; layer class %d)"), *MeshCache.GetLastReason(), Geo ? Geo->ClassifyHit(ClickComplex) : -1) : TEXT(""));
		LastClickWorld = HitResult.ImpactPoint; // F flies here when the click was not on a building
		bHaveClickPoint = true;
		SelectedLabelName = bNamed ? Name : FString();
		PushFocusNames();
		if (!BuildingInfoWidget)
		{
			BuildingInfoWidget = CreateWidget<UTABuildingInfoWidget>(this, UTABuildingInfoWidget::StaticClass());
			if (BuildingInfoWidget)
			{
				BuildingInfoWidget->AddToViewport(12);
				BuildingInfoWidget->OnClosed = [WeakThis = TWeakObjectPtr<ATAPlayerController>(this)]() { if (ATAPlayerController* Self = WeakThis.Get()) { Self->ClearBuildingSelection(); } };
			}
		}
		if (BuildingInfoWidget)
		{
			BuildingInfoWidget->ShowInfo(FTABuildingInfo::Title(Info, bNamed ? Name : FString(), bFromDataset), FTABuildingInfo::BuildRows(Info, bNamed));
		}
		return;
	}
	const FVector WorldHit = HitResult.ImpactPoint;
	UE_LOG(LogTwinArchitect, Log, TEXT("Map click: site set to %.5f, %.5f"), GeoPoint.Lat, GeoPoint.Lon);
	bPickingSite = false;
	SitePulseUntil = FPlatformTime::Seconds() + 3.0; // the picked area stays marked in green for 3 s

	if (!SitePinActor)
	{
		SitePinActor = World->SpawnActor<ATASitePinActor>(ATASitePinActor::StaticClass(), WorldHit, FRotator::ZeroRotator);
	}
	else
	{
		SitePinActor->SetActorLocation(WorldHit);
	}

	if (UGameInstance* GI = World->GetGameInstance())
	{
		if (UTAProjectSubsystem* ProjSub = GI->GetSubsystem<UTAProjectSubsystem>())
		{
			ProjSub->SetBuildSite(GeoPoint);
		}
	}

	if (UTABuildingService* BldgSvc = World->GetSubsystem<UTABuildingService>())
	{
		if (BldgSvc->GetActiveBuilding())
		{
			if (HudWidget && HudWidget->GetConfirmDialog())
			{
				TWeakObjectPtr<UGameInstance> WeakGI(World->GetGameInstance());
				HudWidget->GetConfirmDialog()->ShowDialog(
					FText::FromString(TEXT("Move AI structure")),
					FText::FromString(TEXT("Move AI structure here?")),
					{ FText::FromString(TEXT("Move")), FText::FromString(TEXT("Cancel")) },
					[WeakGI, GeoPoint](int32 Choice)
					{
						if (Choice == 0)
						{
							ATAPlayerController::MoveAiStructureTo(WeakGI.Get(), GeoPoint);
						}
					});
			}
		}
	}

	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>())
		{
			Toast->Show(UTAPanelLocation::FormatSiteToast(GeoPoint.Lat, GeoPoint.Lon));
		}
	}
}

void ATAPlayerController::OnSaveShortcut()
{
	if (HudWidget)
	{
		HudWidget->OnSaveClicked();
	}
}

void ATAPlayerController::SetShowcaseMode(bool bOn)
{
	if (bCinematicMode == bOn)
	{
		return;
	}
	bCinematicMode = bOn;
	bShowMouseCursor = !bOn;
	if (HudWidget)
	{
		if (bOn)
		{
			HudVisibilityBeforeCinematic = HudWidget->GetVisibility();
			HudWidget->SetVisibility(ESlateVisibility::Collapsed);
		}
		else
		{
			HudWidget->SetVisibility(HudVisibilityBeforeCinematic);
		}
	}
}

void ATAPlayerController::OnBuildingIntelShortcut()
{
	if (UWorld* World = GetWorld())
	{
		if (UTABuildingIntelService* Intel = World->GetSubsystem<UTABuildingIntelService>())
		{
			Intel->Toggle();
		}
	}
}

void ATAPlayerController::OnDecideShortcut()
{
	if (UWorld* World = GetWorld())
	{
		if (UTATwinSimService* Sim = World->GetSubsystem<UTATwinSimService>())
		{
			Sim->ToggleDecide();
		}
	}
}

void ATAPlayerController::OnInsightsShortcut()
{
	if (UWorld* World = GetWorld())
	{
		if (UTATwinSimService* Sim = World->GetSubsystem<UTATwinSimService>())
		{
			Sim->ToggleInsights();
		}
	}
}

void ATAPlayerController::OnSimulateShortcut()
{
	if (UWorld* World = GetWorld())
	{
		if (UTATwinSimService* Sim = World->GetSubsystem<UTATwinSimService>())
		{
			Sim->TogglePanel();
		}
	}
}

void ATAPlayerController::OnCineTourShortcut()
{
	if (UWorld* World = GetWorld())
	{
		if (UTACameraDirector* Director = World->GetSubsystem<UTACameraDirector>())
		{
			Director->ToggleTour();
		}
	}
}

void ATAPlayerController::OnCinePauseShortcut()
{
	if (UWorld* World = GetWorld())
	{
		if (UTACameraDirector* Director = World->GetSubsystem<UTACameraDirector>(); Director && Director->IsPlaying())
		{
			Director->TogglePause();
		}
	}
}

void ATAPlayerController::OnShortcutsHelp()
{
	if (!ShortcutsOverlay)
	{
		ShortcutsOverlay = CreateWidget<UTAShortcutsOverlay>(this, UTAShortcutsOverlay::StaticClass());
		if (ShortcutsOverlay)
		{
			ShortcutsOverlay->OnShowTour = [this]() { if (ShortcutsOverlay) { ShortcutsOverlay->Hide(); } ShowTour(); }; // BT-141
			ShortcutsOverlay->AddToViewport(300);
		}
	}
	if (ShortcutsOverlay) { ShortcutsOverlay->Toggle(); }
}

void ATAPlayerController::OnFpsShortcut() { UTAFpsOverlayWidget::Toggle(this); }

void ATAPlayerController::OnEscapeShortcut()
{
	if (bPickingSite) { CancelPickSite(); return; } // Esc leaves the pick-site mode first
	if (BuildingInfoWidget && BuildingInfoWidget->IsShowing()) { BuildingInfoWidget->HideInfo(); ClearBuildingSelection(); return; }
	if (ShortcutsOverlay && ShortcutsOverlay->IsShowing())
	{
		ShortcutsOverlay->Hide();
		return;
	}
	// The building intelligence screen closes first (Esc).
	if (UWorld* IntelWorld = GetWorld())
	{
		if (UTABuildingIntelService* Intel = IntelWorld->GetSubsystem<UTABuildingIntelService>())
		{
			if (Intel->IsOpen())
			{
				Intel->Close();
				return;
			}
		}
	}
	// The focus highlight clears first, then the insights drawer closes (Esc), like the other panels.
	if (UWorld* SimWorld = GetWorld())
	{
		if (UTATwinSimService* Sim = SimWorld->GetSubsystem<UTATwinSimService>())
		{
			if (Sim->IsDashboardOpen())
			{
				Sim->CloseDashboard();
				return;
			}
			if (Sim->HasFocus())
			{
				Sim->ClearFocus();
				return;
			}
			if (Sim->IsDecideOpen())
			{
				Sim->CloseDecide();
				return;
			}
			if (Sim->IsInsightsOpen())
			{
				Sim->CloseInsights();
				return;
			}
		}
	}
	// The camera director first: Esc ends a cinematic and gives the screen back.
	if (bCinematicMode)
	{
		if (UWorld* World = GetWorld())
		{
			if (UTACameraDirector* Director = World->GetSubsystem<UTACameraDirector>())
			{
				Director->Stop();
			}
		}
		return;
	}
	// BT-44: Esc first disarms an armed eyedropper (colour unchanged, picker stays open).
	if (HudWidget)
	{
		if (UTAColorPickerWidget* Picker = HudWidget->GetColorPicker(); Picker && Picker->CancelEyedropper())
		{
			return;
		}
	}
	if (bDrawModeActive && DrawTool && DrawTool->IsActive())
	{
		DrawTool->CancelDraw();
		bDrawModeActive = false;
		NotifyComponentDrawEnded(false); // BT-10
		return;
	}
	// BT-43: Esc cancels a rotate/move, else clears the component selection.
	if (UTAComponentEditService* CompEdit = GetWorld() ? GetWorld()->GetSubsystem<UTAComponentEditService>() : nullptr)
	{
		if (CompEdit->HandleEscape())
		{
			return;
		}
	}
	// BT-37: Esc on an open 2D plan closes just the plan; the floor stays selected.
	if (HudWidget)
	{
		if (UTAFloorPlanPopupWidget* Plan = HudWidget->GetFloorPlanPopup(); Plan && Plan->GetVisibility() == ESlateVisibility::Visible)
		{
			Plan->SetVisibility(ESlateVisibility::Collapsed);
			return;
		}
	}
	if (UWorld* World = GetWorld())
	{
		if (UTABuildingService* BldgSvc = World->GetSubsystem<UTABuildingService>())
		{
			if (ATABuildingActor* Bldg = BldgSvc->GetActiveBuilding())
			{
				if (UTABuildAnimator* Anim = Bldg->FindComponentByClass<UTABuildAnimator>(); Anim && Anim->IsPlaying())
				{
					Anim->SkipToEnd();
					return;
				}
			}
			BldgSvc->ClearFloorSelection();
		}
	}
	if (HudWidget)
	{
		HudWidget->CloseAllPopups();
	}
}

// BT-10 (card 38)
void ATAPlayerController::StartDrawingComponent(ETAComponentType Type, UTAPanelComponents* Requester)
{
	// Switching type drops the shape in progress. Only another requester is told; the caller already knows.
	if (DrawTool && DrawTool->IsActive())
	{
		DrawTool->CancelDraw();
	}
	UTAPanelComponents* OldRequester = DrawRequester.Get();
	UTAPanelModels* OldModelRequester = ModelRequester.Get();
	PendingComponentType.Reset();
	DrawRequester.Reset();
	PendingModelId.Empty();
	ModelRequester.Reset();
	if (OldRequester && OldRequester != Requester)
	{
		OldRequester->HandleDrawEnded(false);
	}
	if (OldModelRequester)
	{
		OldModelRequester->HandleDrawEnded(false); // a component pick replaces an armed model placement
	}
	PendingComponentType = Type;
	DrawRequester = Requester;
	StartDrawing(UTAPanelComponents::GetDrawModeForComponentType(Type));
}

// BT-52: place a library model with the point draw mode.
void ATAPlayerController::StartPlacingModel(const FString& ModelId, UTAPanelModels* Requester)
{
	if (DrawTool && DrawTool->IsActive())
	{
		DrawTool->CancelDraw();
	}
	UTAPanelComponents* OldRequester = DrawRequester.Get();
	UTAPanelModels* OldModelRequester = ModelRequester.Get();
	PendingComponentType.Reset();
	DrawRequester.Reset();
	ModelRequester.Reset();
	if (OldRequester)
	{
		OldRequester->HandleDrawEnded(false);
	}
	if (OldModelRequester && OldModelRequester != Requester)
	{
		OldModelRequester->HandleDrawEnded(false);
	}
	PendingComponentType = ETAComponentType::Model;
	PendingModelId = ModelId;
	ModelRequester = Requester;
	StartDrawing(ETADrawMode::Point);
}

bool ATAPlayerController::GetPendingModelId(FString& OutId) const
{
	if (PendingComponentType.IsSet() && PendingComponentType.GetValue() == ETAComponentType::Model && !PendingModelId.IsEmpty())
	{
		OutId = PendingModelId;
		return true;
	}
	return false;
}

void ATAPlayerController::CancelDrawing()
{
	if (DrawTool && DrawTool->IsActive())
	{
		DrawTool->CancelDraw();
	}
	bDrawModeActive = false;
	CurrentMouseCursor = EMouseCursor::Default;
	NotifyComponentDrawEnded(false);
}

bool ATAPlayerController::GetPendingComponentType(ETAComponentType& OutType) const
{
	if (PendingComponentType.IsSet())
	{
		OutType = PendingComponentType.GetValue();
		return true;
	}
	return false;
}

void ATAPlayerController::NotifyComponentDrawEnded(bool bCreated)
{
	const bool bWasComponentDraw = PendingComponentType.IsSet();
	PendingComponentType.Reset();
	UTAPanelComponents* Requester = DrawRequester.Get();
	DrawRequester.Reset();
	UTAPanelModels* ModelReq = ModelRequester.Get();
	ModelRequester.Reset();
	PendingModelId.Empty();
	if (bWasComponentDraw && Requester)
	{
		Requester->HandleDrawEnded(bCreated);
	}
	if (bWasComponentDraw && ModelReq)
	{
		ModelReq->HandleDrawEnded(bCreated);
	}
}

void ATAPlayerController::StartDrawing(ETADrawMode Mode)
{
	if (!DrawTool)
	{
		DrawTool = NewObject<UTADrawTool>(this);
		DrawTool->OnDrawFinished.AddUObject(this, &ATAPlayerController::HandleDrawFinished);
	}
	bDrawModeActive = true;
	DrawTool->BeginDraw(Mode);
}

void ATAPlayerController::OnDrawFinishShortcut()
{
	// BT-43: Enter confirms a component rotate/move.
	if (!bDrawModeActive)
	{
		if (UTAComponentEditService* CompEdit = GetWorld() ? GetWorld()->GetSubsystem<UTAComponentEditService>() : nullptr)
		{
			if (CompEdit->ConfirmMode())
			{
				return;
			}
		}
	}
	if (bDrawModeActive && DrawTool && DrawTool->IsActive())
	{
		if (DrawTool->FinishDraw())
		{
			bDrawModeActive = false;
			CurrentMouseCursor = EMouseCursor::Default;
		}
		else if (UGameInstance* GI = GetGameInstance())
		{
			if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>())
			{
				Toast->Show(SelfIntersectMessage, ETAToastKind::Warning);
			}
		}
	}
}

void ATAPlayerController::OnDrawUndoShortcut()
{
	if (bDrawModeActive && DrawTool && DrawTool->IsActive())
	{
		DrawTool->UndoLastVertex();
	}
}

void ATAPlayerController::HandleDrawFinished(ETADrawMode Mode, const TArray<FTAGeoPoint>& Vertices)
{
	bDrawModeActive = false;
	CurrentMouseCursor = EMouseCursor::Default;
	// BT-10: a draw started from the Components panel becomes a component (the service shows its own toast).
	if (PendingComponentType.IsSet())
	{
		const ETAComponentType Type = PendingComponentType.GetValue();
		bool bCreated = false;
		if (UTAComponentService* CompSvc = GetWorld() ? GetWorld()->GetSubsystem<UTAComponentService>() : nullptr)
		{
			bCreated = (Type == ETAComponentType::Model)
				? (Vertices.Num() > 0 && CompSvc->CreateModelFromDraw(PendingModelId, Vertices[0]).IsValid()) // BT-52
				: CompSvc->CreateFromDraw(Type, Vertices).IsValid();
		}
		// BT-9: Shift-click keeps a point tool (trees, lights, POIs, vehicles) armed for the next placement.
		if (Mode == ETADrawMode::Point && IsShiftHeld() && DrawTool)
		{
			bDrawModeActive = true;
			CurrentMouseCursor = EMouseCursor::Crosshairs;
			DrawTool->BeginDraw(ETADrawMode::Point);
			return;
		}
		NotifyComponentDrawEnded(bCreated);
		return;
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>())
		{
			Toast->Show(FString::Printf(TEXT("Shape drawn (%d points)"), Vertices.Num()));
		}
	}
}

void ATAPlayerController::OnFloorUpShortcut()
{
	if (bDrawModeActive || !GetWorld()) { return; }
	if (UTABuildingService* B = GetWorld()->GetSubsystem<UTABuildingService>()) { B->StepFloor(+1); }
}

void ATAPlayerController::OnFloorDownShortcut()
{
	if (bDrawModeActive || !GetWorld()) { return; }
	if (UTABuildingService* B = GetWorld()->GetSubsystem<UTABuildingService>()) { B->StepFloor(-1); }
}

// BT-43 (card 39): component tools. The logic lives in UTAComponentEditService.
void ATAPlayerController::OnComponentDeleteShortcut()
{
	if (bDrawModeActive)
	{
		return;
	}
	if (UTAComponentEditService* CompEdit = GetWorld() ? GetWorld()->GetSubsystem<UTAComponentEditService>() : nullptr)
	{
		CompEdit->DeleteSelected();
	}
}

void ATAPlayerController::OnComponentUndoShortcut()
{
	if (bDrawModeActive)
	{
		return;
	}
	if (UTAComponentEditService* CompEdit = GetWorld() ? GetWorld()->GetSubsystem<UTAComponentEditService>() : nullptr)
	{
		CompEdit->Undo();
	}
}

void ATAPlayerController::OnComponentRedoShortcut()
{
	if (bDrawModeActive)
	{
		return;
	}
	if (UTAComponentEditService* CompEdit = GetWorld() ? GetWorld()->GetSubsystem<UTAComponentEditService>() : nullptr)
	{
		CompEdit->Redo();
	}
}

// ---------------------------------------------------------------- BT-9

const TCHAR* ATAPlayerController::SelfIntersectMessage = TEXT("Shape crosses itself — try again");

bool ATAPlayerController::IsShiftHeld() const
{
	if (ShiftHeldOverride.IsSet())
	{
		return ShiftHeldOverride.GetValue();
	}
	return IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift);
}

bool ATAPlayerController::ParseDrawArgument(const FString& InArg, TOptional<ETAComponentType>& OutType, ETADrawMode& OutMode)
{
	OutType.Reset();
	const FString Arg = InArg.TrimStartAndEnd().ToLower();
	if (Arg.IsEmpty() || Arg == TEXT("polygon")) { OutMode = ETADrawMode::Polygon; return true; }
	if (Arg == TEXT("point")) { OutMode = ETADrawMode::Point; return true; }
	if (Arg == TEXT("line") || Arg == TEXT("polyline")) { OutMode = ETADrawMode::Polyline; return true; }

	// Friendly aliases, then the enum names (case-insensitive).
	static const TMap<FString, ETAComponentType> Aliases = {
		{ TEXT("park"), ETAComponentType::GardenPark },
		{ TEXT("garden"), ETAComponentType::GardenPark },
		{ TEXT("tree"), ETAComponentType::Trees },
		{ TEXT("vehicle"), ETAComponentType::Vehicles },
		{ TEXT("car"), ETAComponentType::Vehicles },
		{ TEXT("poi"), ETAComponentType::PoiSigns },
		{ TEXT("sign"), ETAComponentType::PoiSigns },
		{ TEXT("light"), ETAComponentType::StreetLight },
		{ TEXT("water"), ETAComponentType::Waterway },
		{ TEXT("path"), ETAComponentType::Pedestrian },
	};
	if (const ETAComponentType* Found = Aliases.Find(Arg))
	{
		OutType = *Found;
	}
	else if (const UEnum* Enum = StaticEnum<ETAComponentType>())
	{
		for (int32 i = 0; i < Enum->NumEnums() - 1; ++i)
		{
			if (Enum->GetNameStringByIndex(i).Equals(Arg, ESearchCase::IgnoreCase))
			{
				const ETAComponentType Parsed = static_cast<ETAComponentType>(Enum->GetValueByIndex(i));
				if (Parsed != ETAComponentType::Model) // a model is placed from the "My 3D models" panel (it needs a library id)
				{
					OutType = Parsed;
				}
				break;
			}
		}
	}
	if (!OutType.IsSet())
	{
		return false;
	}
	OutMode = UTADrawTool::GetDrawModeForType(OutType.GetValue());
	return true;
}

static FAutoConsoleCommandWithWorldAndArgs GTADrawCmd(
	TEXT("ta.draw"),
	TEXT("Start drawing. ta.draw <building|road|waterway|pedestrian|park|plaza|trees|vehicles|poi|streetlight> creates that component; ta.draw point|line|polygon draws a plain shape."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		ATAPlayerController* PC = World ? Cast<ATAPlayerController>(World->GetFirstPlayerController()) : nullptr;
		if (!PC)
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("ta.draw: no Twin Architect player controller in this world"));
			return;
		}
		TOptional<ETAComponentType> Type;
		ETADrawMode Mode = ETADrawMode::Polygon;
		const FString Arg = Args.Num() > 0 ? Args[0] : FString();
		if (!ATAPlayerController::ParseDrawArgument(Arg, Type, Mode))
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("ta.draw: unknown type %s"), *Arg);
			return;
		}
		if (Type.IsSet())
		{
			PC->StartDrawingComponent(Type.GetValue());
		}
		else
		{
			PC->StartDrawing(Mode);
		}
		UE_LOG(LogTwinArchitect, Log, TEXT("ta.draw %s"), Arg.IsEmpty() ? TEXT("polygon") : *Arg);
	}));


// ---------------------------------------------------------------------------------------------------------------------
// Building colour feedback
// ---------------------------------------------------------------------------------------------------------------------

bool ATAPlayerController::EnsureInfoDataset()
{
	if (InfoDataset.IsValid()) { return true; }
	if (bInfoDatasetTried) { return false; }
	bInfoDatasetTried = true;
	TSharedPtr<FTATwinDataset> Loaded = MakeShared<FTATwinDataset>();
	FString LoadError;
	if (FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), *Loaded, LoadError)) { InfoDataset = Loaded; }
	return InfoDataset.IsValid();
}

bool ATAPlayerController::ComplexTraceAt(const FVector2D& ScreenPos, FHitResult& Out) const
{
	UWorld* World = GetWorld();
	FVector Origin, Dir;
	if (!World || !DeprojectScreenPositionToWorld(ScreenPos.X, ScreenPos.Y, Origin, Dir)) { return false; }
	FCollisionQueryParams Params(SCENE_QUERY_STAT(TABuildingPick), /*bTraceComplex=*/true);
	Params.bReturnFaceIndex = true; // the triangle that was hit
	return World->LineTraceSingleByChannel(Out, Origin, Origin + Dir * 10000000.f, ECC_Visibility, Params); // 100 km, as PickGeo: the camera can be many km up (5 km here made every hover from high up miss)
}

bool ATAPlayerController::ResolveBuilding(const FHitResult& Hit, FTAResolvedBuilding& Out)
{
	Out = FTAResolvedBuilding();
	UWorld* World = GetWorld();
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	if (!World || !Geo) { return false; }
	const FTAGeoPoint GeoPt = Geo->WorldToGeo(Hit.ImpactPoint);
	const int32 DatasetIndex = (InfoDataset.IsValid() && FMath::IsFinite(GeoPt.Lat)) ? FTABuildingInfo::FindIndexContaining(*InfoDataset, GeoPt) : INDEX_NONE;

	// 1) The Esri mesh (Settings > Map > Building highlight shape): the building is the connected piece of the tile mesh the ray hit. Works for any building.
	bool bEsri = true;
	if (const UGameInstance* GI = GetGameInstance())
	{
		if (const UTASettingsSubsystem* Settings = GI->GetSubsystem<UTASettingsSubsystem>()) { bEsri = Settings->GetSettings().UsesEsriMeshHighlight(); }
	}
	if (bEsri && Geo->ClassifyHit(Hit) != 2) // 2 = terrain or imagery
	{
		FTAMeshBuildingShape Shape;
		if (MeshCache.Resolve(Hit, Shape))
		{
			Out.bValid = true;
			Out.bFromMesh = true;
			Out.Key = Shape.Key;
			Out.RingCm = Shape.RingWorldCm;
			Out.HeightM = Shape.HeightM;
			Out.AreaM2 = Shape.AreaM2;
			Out.CentreCm = Shape.CentreCm;
			Out.SizeM = static_cast<float>(FMath::Max(Shape.BoundsCm.GetSize().X, Shape.BoundsCm.GetSize().Y) / 100.0);
			Out.FocusCm = FVector(Shape.CentreCm.X, Shape.CentreCm.Y, Shape.CentreCm.Z + Shape.HeightM * 100.0 * 0.4);
			Out.DatasetIndex = DatasetIndex;
			return true;
		}
	}

	// 2) The OpenStreetMap footprint of the West Bay data (the setting, or the fallback when the mesh gave nothing).
	if (DatasetIndex == INDEX_NONE) { return false; }
	const FTATwinBuilding& B = InfoDataset->Buildings[DatasetIndex];
	// Ground: a trace straight down from just under the hit point (it starts inside the building, so it runs through to the floor or the terrain).
	double GroundZ = Hit.ImpactPoint.Z;
	bool bGround = false;
	{
		FHitResult Down;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(TABuildingShellGround), false);
		if (World->LineTraceSingleByChannel(Down, Hit.ImpactPoint - FVector(0, 0, 100.0), Hit.ImpactPoint - FVector(0, 0, 150000.0), ECC_Visibility, Q)) { GroundZ = Down.ImpactPoint.Z; bGround = true; }
	}
	if (!bGround)
	{
		double Alt = 0.0;
		UTAElevationService* Elevation = World->GetSubsystem<UTAElevationService>();
		if (Elevation) { Elevation->Request(B.Centroid.Lat, B.Centroid.Lon); }
		if (!Elevation || !Elevation->TryGetGroundAlt(B.Centroid.Lat, B.Centroid.Lon, Alt)) { return false; }
		GroundZ = Geo->GeoToWorld(FTAGeoPoint{ B.Centroid.Lat, B.Centroid.Lon, Alt }).Z;
	}
	FBox Bounds(ForceInit);
	for (const FTAGeoPoint& P : B.Footprint)
	{
		FVector W = Geo->GeoToWorld(FTAGeoPoint{ P.Lat, P.Lon, 0.0 });
		W.Z = GroundZ;
		Out.RingCm.Add(W);
		Bounds += W;
	}
	const float DataHeight = B.HeightM > 0.f ? B.HeightM : 12.f;
	Out.HeightM = FMath::Max(DataHeight, static_cast<float>((Hit.ImpactPoint.Z - GroundZ) / 100.0) + 2.f);
	Out.AreaM2 = static_cast<float>(B.FootprintAreaM2);
	Out.CentreCm = FVector(Bounds.GetCenter().X, Bounds.GetCenter().Y, GroundZ);
	Out.SizeM = static_cast<float>(FMath::Max(Bounds.GetSize().X, Bounds.GetSize().Y) / 100.0);
	Out.FocusCm = FVector(Out.CentreCm.X, Out.CentreCm.Y, GroundZ + Out.HeightM * 100.0 * 0.4);
	Out.Key = B.Id.IsEmpty() ? FString::Printf(TEXT("osm|%d"), DatasetIndex) : B.Id;
	Out.DatasetIndex = DatasetIndex;
	Out.bFromMesh = false;
	Out.bValid = true;
	return true;
}

void ATAPlayerController::ShowResolved(int32 Slot, const FTAResolvedBuilding& R)
{
	UWorld* World = GetWorld();
	if (!World || !R.bValid) { return; }
	if (!BuildingHighlight)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		BuildingHighlight = World->SpawnActor<ATABuildingHighlightActor>(ATABuildingHighlightActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
	}
	if (!BuildingHighlight) { return; }
	BuildingHighlight->Show(static_cast<ATABuildingHighlightActor::ESlot>(Slot), R.Key, R.RingCm, R.HeightM);
	const float Size = FMath::Max(R.SizeM, R.HeightM * 0.6f);
	if (Slot == 1) { SelectedFocusWorld = R.FocusCm; SelectedFocusSizeM = Size; }
	else { HoverFocusWorld = R.FocusCm; HoverFocusSizeM = Size; }
}

void ATAPlayerController::SelectResolved(const FTAResolvedBuilding& R)
{
	SelectedKey = R.Key;
	SelectedBuildingIndex = R.DatasetIndex;
	if (BuildingHighlight) { BuildingHighlight->Hide(ATABuildingHighlightActor::ESlot::Hover); } // the selection replaces the hover shell
	HoverKey.Reset();
	HoverBuildingIndex = INDEX_NONE;
	ShowResolved(1, R);
}

void ATAPlayerController::OnFocusBuildingShortcut()
{
	const bool bUseSelected = !SelectedKey.IsEmpty();
	UWorld* World = GetWorld();
	ATAMapPawn* MapPawn = Cast<ATAMapPawn>(GetPawn());
	if (!World || !MapPawn) { return; }
	if (!bUseSelected && HoverKey.IsEmpty())
	{
		// No building under the last click: fly to the clicked point itself and centre it.
		if (!bHaveClickPoint) { return; }
		FVector CurT; float H = 0.f, P = -30.f, D = 0.f;
		MapPawn->GetPose(CurT, H, P, D);
		MapPawn->FlyToWorld(LastClickWorld, 350.f, H, -30.f, 1.4f);
		return;
	}
	const FVector Target = bUseSelected ? SelectedFocusWorld : HoverFocusWorld;
	const float SizeM = bUseSelected ? SelectedFocusSizeM : HoverFocusSizeM;
	FVector CurTarget;
	float Heading = 0.f, Pitch = -30.f, Dist = 0.f;
	MapPawn->GetPose(CurTarget, Heading, Pitch, Dist);
	const float DistanceM = FMath::Clamp(SizeM * 2.2f, 140.f, 1200.f);
	MapPawn->FlyToWorld(Target, DistanceM, Heading, -28.f, 1.4f); // keeps the way you are looking, comes in close and centres the building
}

void ATAPlayerController::ClearBuildingSelection()
{
	bHaveClickPoint = false;
	SelectedLabelName.Reset();
	SelectedKey.Reset();
	SelectedBuildingIndex = INDEX_NONE;
	PushFocusNames();
	if (BuildingHighlight) { BuildingHighlight->Hide(ATABuildingHighlightActor::ESlot::Selected); }
}

void ATAPlayerController::UpdateBuildingHover(UWorld* World)
{
	auto ClearHover = [this]()
	{
		if (!HoverKey.IsEmpty() && BuildingHighlight) { BuildingHighlight->Hide(ATABuildingHighlightActor::ESlot::Hover); }
		HoverKey.Reset();
		HoverBuildingIndex = INDEX_NONE;
		HoverLabelName.Reset();
		PushFocusNames();
	};
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	const UTACameraDirector* Director = World ? World->GetSubsystem<UTACameraDirector>() : nullptr;
	const bool bBusy = bDrawModeActive || bPickingSite || IsInputKeyDown(EKeys::LeftMouseButton) || IsInputKeyDown(EKeys::RightMouseButton) || IsInputKeyDown(EKeys::MiddleMouseButton)
		|| (Director && Director->IsPlaying());
	if (!Geo || bBusy || !Geo->IsMapReady()) { ClearHover(); return; }
	EnsureInfoDataset(); // the names and facts of West Bay (the mesh route works without it)

	FVector2D Mouse;
	if (!GetMousePosition(Mouse.X, Mouse.Y)) { ClearHover(); return; }
	int32 SizeX = 0, SizeY = 0;
	GetViewportSize(SizeX, SizeY);
	const float Scale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(this), 0.1f);
	// Not over the panels and bars (the same areas the building names keep clear).
	const FVector2D MouseSlate = Mouse / Scale;
	for (const FBox2D& R : FTABuildingNames::UiBlockedRects(FVector2D(SizeX, SizeY) / Scale))
	{
		if (R.IsInside(MouseSlate)) { ClearHover(); return; }
	}
	FHitResult Hit;
	FTAResolvedBuilding Resolved;
	if (!ComplexTraceAt(Mouse, Hit) || !ResolveBuilding(Hit, Resolved))
	{
		// Say why now and then (not every 50 ms): the answer to "why does nothing light up".
		static double LastLog = 0.0;
		const double Now = FPlatformTime::Seconds();
		if (Now - LastLog > 4.0)
		{
			LastLog = Now;
			UE_LOG(LogTwinArchitect, Log, TEXT("Building hover: nothing resolved (hit %s, tile class %d, mesh: %s, footprint data %s)"),
				Hit.GetComponent() ? *Hit.GetComponent()->GetClass()->GetName() : TEXT("none"), Hit.GetComponent() ? Geo->ClassifyHit(Hit) : -1,
				MeshCache.GetLastReason().IsEmpty() ? TEXT("-") : *MeshCache.GetLastReason(), InfoDataset.IsValid() ? TEXT("loaded") : TEXT("missing"));
		}
		ClearHover();
		return;
	}
	if (Resolved.Key == SelectedKey) { ClearHover(); return; } // the selected building keeps its own colour
	{
		// The name the hovered building has among the labels (the streamed Esri name, or the data's own).
		FString Near;
		UTABuildingNamesService* NamesSvc = World->GetSubsystem<UTABuildingNamesService>();
		HoverLabelName = (NamesSvc && NamesSvc->FindNameNear(Hit.ImpactPoint, 45.0, Near)) ? Near
			: (InfoDataset.IsValid() && InfoDataset->Buildings.IsValidIndex(Resolved.DatasetIndex) ? InfoDataset->Buildings[Resolved.DatasetIndex].Name : FString());
		HoverBuildingIndex = Resolved.DatasetIndex;
		HoverKey = Resolved.Key;
		PushFocusNames();
	}
	if (!BuildingHighlight || !BuildingHighlight->IsShown(ATABuildingHighlightActor::ESlot::Hover) || BuildingHighlight->GetShownId(ATABuildingHighlightActor::ESlot::Hover) != Resolved.Key)
	{
		ShowResolved(0, Resolved);
	}
}

void ATAPlayerController::PushFocusNames()
{
	UWorld* World = GetWorld();
	UTABuildingNamesService* Names = World ? World->GetSubsystem<UTABuildingNamesService>() : nullptr;
	if (!Names) { return; }
	FString Selected = SelectedLabelName;
	if (Selected.IsEmpty() && SelectedBuildingIndex != INDEX_NONE && InfoDataset.IsValid() && InfoDataset->Buildings.IsValidIndex(SelectedBuildingIndex)) { Selected = InfoDataset->Buildings[SelectedBuildingIndex].Name; }
	Names->SetFocusNames(!HoverKey.IsEmpty() ? HoverLabelName : FString(), Selected);
}
