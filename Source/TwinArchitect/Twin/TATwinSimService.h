#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Decide/TAAgencyInsight.h"
#include "Decide/TABriefExport.h"
#include "Decide/TADashboardModel.h"
#include "Decide/TADecideModel.h"
#include "Twin/TADepthLabels.h"
#include "Twin/TAInsightsModel.h"
#include "Twin/TASimDriver.h"
#include "TATwinSimService.generated.h"

class ATAFloodVisualActor;
class UTASimPanelWidget;
class UTAConfirmDialogWidget;
class UTAFloodInsightsDrawer;
class UTADepthLabelWidget;
class UTADecideDrawer;
class UTAAgencyDashboard;
class UTAMapLegendWidget;
class ATAFocusActor;

/**
 * G3 flood simulation in the world (BT-77/78/79/80/82). Loads the real city data, builds the terrain from the map's elevation
 * (an estimate where the elevation is not known yet, and it says so), runs the storm scenario in real time, draws it with
 * ATAFloodVisualActor, drives the weather from the rainfall, and shows the Simulate panel.
 *
 * Console: ta.sim start | play | pause | restart | stop | speed <1-60> | seek <min> | cars on|off | status.   Key: F6 opens / closes it.
 * Everything shown is a SIMULATION: "SIMULATION - not an official alert".
 */
UCLASS()
class TWINARCHITECT_API UTATwinSimService : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override { return bRunning && !IsTemplate(); }
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UTATwinSimService, STATGROUP_Tickables); }
	virtual void Deinitialize() override;

	/** Cells in the flood grid (the map's elevation can be watched for only a few thousand points). */
	static constexpr int32 TerrainMaxCells = 1500;
	/** Views refresh at most this often (seconds) while playing. */
	static constexpr float ViewRefreshSec = 0.25f;

	/** Loads the data, sets up the simulation, opens the panel and the visuals. False (OutError says why) on failure. */
	bool Start(FString* OutError = nullptr);
	/** Starts if needed, then plays. */
	bool Play(FString* OutError = nullptr);
	void Pause();
	void Restart();
	/** Hides everything and gives the weather back. */
	void Stop();
	void SetSpeed(float MinPerSec);
	void SeekTo(float TimeMin);
	void SetCarsVisible(bool bVisible);
	/** F6: opens the simulation when it is closed, closes it when it is open. */
	void TogglePanel();

	bool IsRunning() const { return bRunning; }
	bool IsPlaying() const { return Driver.IsPlaying(); }
	const FTASimDriver& GetDriver() const { return Driver; }
	FTASimDriver& GetDriverMutable() { return Driver; }
	ATAFloodVisualActor* GetVisuals() const { return Visuals.Get(); }
	UTASimPanelWidget* GetPanel() const { return Panel.Get(); }

	// ---- Disseminate (BT-84 / BT-89) ----

	/** The briefs for the run as it stands now (all enabled agencies in agencies.json). False (OutError says why) when there is no run or no definitions. */
	bool GenerateBriefs(TArray<FTAAgencyBrief>& OutBriefs, FString* OutError = nullptr);
	/** Asks first: a dialog lists the agencies, the MailSocket app and the run. Nothing is written or sent before "Send". */
	void RequestDisseminate();
	/**
	 * Writes the files, then posts one text message per agency (parallel, retried once). bMailbox false: files only.
	 * Public so tests can drive it with a fake sender; the dialog calls it with the real one.
	 */
	bool ExecuteDisseminate(const TArray<FTAAgencyBrief>& Briefs, const FString& RunId, bool bMailbox, FTADisseminator::FSendFn Sender, FString* OutError = nullptr);
	/** Sends again only the messages that failed. */
	void RetryDisseminate();
	const FTADisseminator* GetDisseminator() const { return Disseminator.Get(); }
	const FString& GetLastExportDir() const { return LastExportDir; }

	// ---- Flood insights drawer (BT-83) ----

	/** Opens the drawer (starts the simulation first when needed). While open it replaces the Simulate card. */
	void OpenInsights();
	void CloseInsights();
	void ToggleInsights();
	bool IsInsightsOpen() const;
	void SetInsightsTab(ETAInsightsTab Tab);
	/** Isolates a class on the map (buildings: the depth band; roads: the road group) and frames the camera on it. Selecting it again clears it. */
	void SelectInsightsSlice(int32 SliceIndex);
	void ClearInsightsFilter();
	/** Flies to a facility or sensor. */
	void FocusInsightsRow(const FTAInsightsRow& Row);
	FTAInsightsModel BuildInsightsModel() const;
	const FTAInsightsFilter& GetInsightsFilter() const { return InsightsFilter; }
	const TSet<FString>& GetInsightsBuildingIds() const { return InsightsBuildingIds; }
	const TSet<int32>& GetInsightsLinkIds() const { return InsightsLinkIds; }
	UTAFloodInsightsDrawer* GetInsights() const { return Insights.Get(); }

	// ---- Rainfall slider, scrubber, legend (BT-80) ----

	/** Re-runs the storm with this total rainfall (25-300 mm) right away: back to minute 0, playing again when it was playing. */
	void SetRainfallTotal(float TotalMm);
	/** The slider path: re-runs 300 ms after the last request (the latest value wins). */
	void RequestRainfall(float TotalMm);
	bool IsRainfallPending() const { return RainDebounce.IsPending(); }
	/** Jumps to a fraction (0..1) of the storm. RequestScrub waits 50 ms for the latest value while you drag. */
	void ScrubToFraction(float Fraction);
	void RequestScrub(float Fraction);
	void SetShowReroutes(bool bShow);
	bool GetShowReroutes() const { return bShowReroutes; }
	UTAMapLegendWidget* GetMapLegend() const { return MapLegend.Get(); }

	// ---- Decide step (BT-85) ----

	/** Opens the Decide card: pauses the storm where it is, writes the briefs, shows them with their delivery status. */
	void OpenDecide();
	void CloseDecide();
	void ToggleDecide();
	bool IsDecideOpen() const { return bDecideOpen; }
	/** The view-model for the current run (briefs from agencies.json, delivery status from the last Disseminate). */
	FTADecideModel BuildDecideModel() const;
	UTADecideDrawer* GetDecide() const { return Decide.Get(); }

	// ---- Agency dashboards (BT-86, BT-87) ----

	/** Opens one agency's dashboard (the briefs of the current run). False (OutError says why) when there is no run or no such agency. */
	bool OpenDashboard(const FString& AgencyId, FString* OutError = nullptr);
	void CloseDashboard();
	bool IsDashboardOpen() const { return bDashboardOpen; }
	const FString& GetDashboardAgency() const { return DashboardAgency; }
	FTADashboardModel BuildDashboardModel(const FString& AgencyId) const;
	/** What a click on a dashboard row does: closes the dashboard, then focuses / highlights. */
	void ExecuteDashRow(const FTADashRow& Row);
	/** Focus a plain point (a ponding spot). */
	bool FocusPoint(const FString& Label, const FTAGeoPoint& Point);
	UTAAgencyDashboard* GetDashboard() const { return Dashboard.Get(); }

	// ---- Depth labels (BT-81) ----

	/** White "1.2 m" pills over the flooded buildings (also shown, for just the set, while an insights building filter is active). */
	void SetDepthLabels(bool bOn);
	bool AreDepthLabelsOn() const { return bDepthLabels; }
	/** Buildings that currently have a label candidate (before decluttering). */
	int32 GetLabelCandidateCount() const { return LabelWorld.Num(); }
	int32 GetShownLabelCount() const { return ShownLabels; }

	// ---- Focus (BT-88): one thing at a time ----

	bool FocusBuilding(const FString& Id, FString* OutError = nullptr);
	bool FocusLink(int32 LinkIndex, FString* OutError = nullptr);
	bool FocusFacility(const FString& Id, FString* OutError = nullptr);
	bool FocusSensor(const FString& Id, FString* OutError = nullptr);
	void ClearFocus();
	bool HasFocus() const;
	const FString& GetFocusLabel() const { return FocusLabel; }
	const FString& GetFocusId() const { return FocusId; }

	/** One line for the console / logs. */
	FString DescribeStatus() const;

	/** Tests: use this ground function (lat, lon -> metres, false = unknown) instead of the map's elevation, and skip the widgets and actors. */
	void SetHeadlessForTest(TFunction<bool(double, double, double&)> InAltFn);

private:
	bool EnsureSetup(FString* OutError);
	void RebuildTerrainIfBetter();
	void RefreshViews(bool bForce);
	void RefreshRoadsIfChanged(bool bForce);
	double GroundAlt(double Lat, double Lon) const;
	bool QueryAlt(double Lat, double Lon, double& OutAlt);
	void ShowPanel(bool bShow);
	void PushToPanel();
	void ApplyWeather();
	void ReportDisseminate();
	void PushToDecide();
	bool LabelsWanted() const;
	void RebuildLabelCandidates();
	void UpdateScreenLabels();
	void EnsureFocusVisual();

	enum class EFocusKind : uint8 { None, Building, Link, Facility, Sensor, Point };
	void FinishFocus(EFocusKind Kind, const FString& Id, const FString& Label, const FVector& AnchorCm_, bool bAnchorValid, const FTAGeoPoint& FlyPoint, float DistanceM);
	bool FocusPointEntity(EFocusKind Kind, const FString& Id, const FString& Label, const FTAGeoPoint& Point);

	struct FLabelWorld
	{
		FString Id;
		FVector Cm = FVector::ZeroVector;
		float Depth = 0.f;
	};
	FTAAgencyContext MakeContext() const;
	void RefreshInsightFilterSets();
	void PushToInsights();
	void FrameOnBounds(double South, double West, double North, double East);

	FTASimDriver Driver;
	TSharedPtr<FTATwinDataset> Data;
	bool bRunning = false;
	bool bHeadless = false;
	TFunction<bool(double, double, double&)> TestAltFn;
	float SinceViewRefresh = 0.f;
	float SinceTerrainCheck = 0.f;
	uint32 LastElevationRevision = 0;
	uint32 DrawnRoadRevision = MAX_uint32;
	bool bWeatherDriven = false;
	FVector AnchorCm = FVector::ZeroVector;
	TSharedPtr<FTADisseminator> Disseminator;
	FString LastExportDir;
	FTAInsightsFilter InsightsFilter;
	TSet<FString> InsightsBuildingIds;
	TSet<int32> InsightsLinkIds;
	bool bInsightsOpen = false;
	bool bDepthLabels = false;
	FTADebounce RainDebounce;
	FTADebounce ScrubDebounce;
	bool bRainDragging = false;
	float SinceScrubInput = 10.f;
	bool bShowReroutes = true;
	bool bFinishNotified = false;
	bool bDecideOpen = false;
	bool bDashboardOpen = false;
	FString DashboardAgency;
	TArray<FTAAgencyBrief> DecideBriefs;
	TArray<FLabelWorld> LabelWorld;
	int32 ShownLabels = 0;
	float SinceLabelUpdate = 0.f;
	EFocusKind FocusKind = EFocusKind::None;
	FString FocusId;
	FString FocusLabel;
	FVector FocusAnchorCm = FVector::ZeroVector;
	bool bFocusAnchorValid = false;
	bool bDisseminateReported = false;

	UPROPERTY(Transient)
	TWeakObjectPtr<ATAFloodVisualActor> Visuals;

	UPROPERTY(Transient)
	TWeakObjectPtr<UTASimPanelWidget> Panel;

	UPROPERTY(Transient)
	TWeakObjectPtr<UTAConfirmDialogWidget> Confirm;

	UPROPERTY(Transient)
	TWeakObjectPtr<UTAFloodInsightsDrawer> Insights;

	UPROPERTY(Transient)
	TWeakObjectPtr<UTADepthLabelWidget> LabelsWidget;

	UPROPERTY(Transient)
	TWeakObjectPtr<UTADecideDrawer> Decide;

	UPROPERTY(Transient)
	TWeakObjectPtr<UTAMapLegendWidget> MapLegend;

	UPROPERTY(Transient)
	TWeakObjectPtr<UTAAgencyDashboard> Dashboard;

	UPROPERTY(Transient)
	TWeakObjectPtr<ATAFocusActor> FocusVisual;
};
