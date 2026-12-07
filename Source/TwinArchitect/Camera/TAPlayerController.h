#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Twin/TAMeshBuilding.h"
#include "Components/SlateWrapperTypes.h"
#include "TAPlayerController.generated.h"

class ATASitePinActor;
class UTAHudWidget;
class UTAPanelComponents; // BT-10
class UTAPanelModels;     // BT-52

/**
 * PlayerController for Twin Architect: enables mouse cursor, spawns WBP_TA_HUD,
 * handles global shortcuts (Ctrl+S save, Esc close popups), and click-to-set build site.
 */
enum class ETADrawMode : uint8;
enum class ETAComponentType : uint8; // BT-10
struct FTAGeoPoint;

UCLASS()
class TWINARCHITECT_API ATAPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ATAPlayerController();

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Input")
	static bool IsClickWithoutDrag(const FVector2D& PressPos, const FVector2D& ReleasePos, float MaxDragPixels = 5.0f);
	static void MoveAiStructureTo(UGameInstance* GI, const FTAGeoPoint& NewSite);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Input")
	void SetDrawModeActive(bool bInDrawMode) { bDrawModeActive = bInDrawMode; }

protected:
	virtual void BeginPlay() override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual void SetupInputComponent() override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TwinArchitect|UI")
	TSubclassOf<UTAHudWidget> HudWidgetClass;

public:
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Draw")
	void StartDrawing(ETADrawMode Mode);

	// BT-10 (card 38): the Components panel starts the draw tool for a type; the finished shape becomes a
	// component through UTAComponentService::CreateFromDraw. Requester is told when the draw ends.
	void StartDrawingComponent(ETAComponentType Type, UTAPanelComponents* Requester = nullptr);
	void CancelDrawing();
	bool GetPendingComponentType(ETAComponentType& OutType) const;

	/**
	 * BT-52: "click a model, then click the map". Arms the point draw tool for a library model; the click becomes a
	 * placed model through UTAComponentService::CreateModelFromDraw. Shift-click keeps it armed, Esc cancels.
	 */
	void StartPlacingModel(const FString& ModelId, UTAPanelModels* Requester = nullptr);
	/** The library id being placed; false when no model placement is armed. */
	bool GetPendingModelId(FString& OutId) const;

	/** BT-60: places / moves the site pin at Project.BuildSite, or removes it when the project has no site. Runs on BeginPlay, Location and ProjectLoaded. */
	void RestoreSitePinFromProject();

	/** The "Pick site on map" mode: a dot follows the cursor on the ground and a ring shows the area that will be picked; a click sets the site and ends the mode (Esc cancels). */
	void BeginPickSite();
	void CancelPickSite();
	bool IsPickingSite() const { return bPickingSite; }
	/** The draw preview and the pick ring are drawn every frame from the last hover trace (the trace itself runs 20 times a second). */
	static bool IsViewportWidgetType(const FString& SlateType);
	ATASitePinActor* GetSitePinActor() const { return SitePinActor; }

	/** BT-9: "ta.draw <arg>": a component type (or alias) -> that type, else point / line / polygon. False if unknown. */
	static bool ParseDrawArgument(const FString& Arg, TOptional<ETAComponentType>& OutType, ETADrawMode& OutMode);
	/** BT-9: toast shown when a click or Enter would make the shape cross itself. */
	static const TCHAR* SelfIntersectMessage;
	class UTADrawTool* GetDrawTool() const { return DrawTool; }
	bool IsDrawModeActive() const { return bDrawModeActive; }

	/** Showcase (BT-133): hides the HUD and the cursor while the camera director plays; restores them after. */
	void SetShowcaseMode(bool bOn);
	bool IsShowcaseMode() const { return bCinematicMode; }
	/** Tests: force the Shift state used by "Shift-click keeps a point tool active". Unset = real keyboard. */
	void SetShiftHeldForTest(TOptional<bool> bHeld) { ShiftHeldOverride = bHeld; }

private:
	void OnSaveShortcut();
	void OnEscapeShortcut();
	void OnFpsShortcut(); // F10: the frame-rate counter
	void OnCineTourShortcut();
	void OnSimulateShortcut();
	void OnInsightsShortcut();
	void OnDecideShortcut();
	void OnBuildingIntelShortcut();
	void OnCinePauseShortcut();
	bool bCinematicMode = false;
	ESlateVisibility HudVisibilityBeforeCinematic = ESlateVisibility::SelfHitTestInvisible;
	void OnLeftMousePressed();
	void OnLeftMouseReleased();
	void OnDrawFinishShortcut();
	void OnDrawUndoShortcut();
	// BT-43 (card 39): forwarded to UTAComponentEditService.
	void OnComponentDeleteShortcut();
	// BT-130: Page Up / Page Down walk the floors of the active building.
	void OnFloorUpShortcut();
	// BT-132: F1 shows the shortcuts list.
	void OnShortcutsHelp();
	void OnFloorDownShortcut();
	UPROPERTY(Transient)
	TObjectPtr<class UTAShortcutsOverlay> ShortcutsOverlay;
	// BT-132: the bottom guide bar (status line + five big buttons) and the first-run tour.
	UPROPERTY(Transient)
	TObjectPtr<class UTAGuideBar> GuideBar;
	UPROPERTY(Transient)
	TObjectPtr<class UTATourOverlay> TourOverlay;
	// BT-137: the small bar that follows the selected component.
	UPROPERTY(Transient)
	TObjectPtr<class UTAContextBar> ContextBar;
	// BT-140: the camera paths panel; K adds a keyframe to the path being recorded, P shows / hides the panel.
	UPROPERTY(Transient)
	TObjectPtr<class UTACameraPathPanel> CameraPathPanel;
	FGuid RecordingPathId;
	void OnCameraKeyShortcut();
	void OnCameraPanelShortcut();
	/** Adds a keyframe at the current view to the recording path (a new "Path n" when there is none). False with a toast when it cannot. */
	bool AddCameraKeyframe();
	bool PlayCameraPath(const FGuid& PathId);
	// BT-138: the model gallery (opened by the guide bar's Add button) and its thumbnails.
	UPROPERTY(Transient)
	TObjectPtr<class UTAModelGallery> ModelGallery;
	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<class UTexture2D>> GalleryThumbs;
	/** Places a library model at the site pin (a spiral keeps copies apart) or at the cursor. Selects the new copy. */
	bool PlaceGalleryModel(const FString& ModelId, bool bAtCursor);
	void CreateGuide();

public:
	/** Shows the guided tour from step 1 (also `ta.tour`). */
	void ShowTour();

private:
	void OnComponentUndoShortcut();
	void OnComponentRedoShortcut();
	void HandleDrawFinished(ETADrawMode Mode, const TArray<FTAGeoPoint>& Vertices);

	FVector2D PressMousePos = FVector2D::ZeroVector;
	/** True between a left press that reached the game (so not on a UI widget) and its release. */
	bool bLeftPressedInViewport = false;
	bool IsShiftHeld() const;
	TOptional<bool> ShiftHeldOverride;
	bool bDrawModeActive = false;

	UPROPERTY(Transient)
	TObjectPtr<UTAHudWidget> HudWidget;

	/** The card a click on a building opens (name and facts), and the West Bay dataset it reads (loaded on the first click). */
	UPROPERTY(Transient)
	TObjectPtr<class UTABuildingInfoWidget> BuildingInfoWidget;
	TSharedPtr<struct FTATwinDataset> InfoDataset;
	bool bInfoDatasetTried = false;

	UPROPERTY(Transient)
	TObjectPtr<ATASitePinActor> SitePinActor;
	bool bPickingSite = false;
	double SitePulseUntil = 0.0;
	FVector CachedHover = FVector::ZeroVector;
	bool bHaveCachedHover = false;
	void DrawSitePickPreview(UWorld* World) const;

	/** The colour feedback on buildings: hover (cyan) and selected (amber) shells with an elastic pop, drawn over the footprint from the West Bay data. */
	UPROPERTY(Transient)
	TObjectPtr<class ATABuildingHighlightActor> BuildingHighlight;
	int32 HoverBuildingIndex = INDEX_NONE;     // the OpenStreetMap building under the mouse (names), if any
	int32 SelectedBuildingIndex = INDEX_NONE;
	FString HoverKey;                          // the building under the mouse (from the Esri mesh or the footprints): empty for none
	FString SelectedKey;
	bool EnsureInfoDataset();
	void UpdateBuildingHover(UWorld* World);
	/** A complex trace under a screen point (the triangle is known, so the building can be read from the mesh). */
	bool ComplexTraceAt(const FVector2D& ScreenPos, FHitResult& Out) const;
	/** The building a hit landed on: from the Esri mesh (Settings > Map > Building highlight shape), or the OpenStreetMap footprint; the other one when the first finds nothing. */
	bool ResolveBuilding(const FHitResult& Hit, struct FTAResolvedBuilding& Out);
	void ShowResolved(int32 Slot, const struct FTAResolvedBuilding& R);
	void SelectResolved(const struct FTAResolvedBuilding& R);
	FTAMeshBuildingCache MeshCache;
	/** F: flies the camera to the selected (else the hovered) building and centres it. */
	void OnFocusBuildingShortcut();
	/** The last place clicked on the map (F flies there when no building is selected). */
	FVector LastClickWorld = FVector::ZeroVector;
	bool bHaveClickPoint = false;
	FVector SelectedFocusWorld = FVector::ZeroVector;
	float SelectedFocusSizeM = 100.f;
	FVector HoverFocusWorld = FVector::ZeroVector;
	float HoverFocusSizeM = 100.f;
	void ClearBuildingSelection();
	/** Tells the names service which building is hovered / selected, so those two always have a label (full name, highlighted). */
	void PushFocusNames();
	FString HoverLabelName;
	FString SelectedLabelName;
	float HoverTraceAccum = 0.f;
	TWeakObjectPtr<class UTAFloorComponent> HoveredFloor;

	UPROPERTY(Transient)
	TObjectPtr<class UTADrawTool> DrawTool;

	// BT-10
	void NotifyComponentDrawEnded(bool bCreated);
	TOptional<ETAComponentType> PendingComponentType;
	TWeakObjectPtr<UTAPanelComponents> DrawRequester;
	// BT-52
	FString PendingModelId;
	TWeakObjectPtr<UTAPanelModels> ModelRequester;
};
