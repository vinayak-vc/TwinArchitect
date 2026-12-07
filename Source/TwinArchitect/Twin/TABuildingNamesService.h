#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Twin/TABuildingNames.h"
#include "Twin/TAI3sLabels.h"
#include "TABuildingNamesService.generated.h"

class UTABuildingNameWidget;

/** How the names are shown: Off; Smart = a tiered few by camera height (landmarks from high up, more as you come down) plus the hovered / selected one; Hover = only the hovered / selected building's name. */
UENUM()
enum class ETANamesMode : uint8 { Off, Smart, Hover };

/**
 * Names over the 3D buildings, like the ArcGIS Scene Viewer: as the camera flies, the labels of the area under it stream in from Esri's
 * public "Open 3D Labels" scene layer (small nodes, read on demand, kept in memory only: nothing is downloaded up front or stored). The
 * West Bay dataset is the offline fallback. Tall / important labels first, no overlaps. On by default, switched from the guide bar or
 * `ta.names on|off`, and remembered. Only in a running game: it does nothing in the editor or a test world.
 */
UCLASS()
class TWINARCHITECT_API UTABuildingNamesService : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Limits that keep the traffic small and polite. */
	static constexpr int32 MaxNodesInFlight = 6;
	static constexpr int32 MaxPagesInFlight = 3;
	static constexpr int32 MaxLoadedNodes = 600;
	static constexpr int32 MaxSelectedNodes = 80;
	static constexpr double RangeM = 5000.0;
	static constexpr double MaxCameraAltitudeM = 9000.0;

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override { return !IsTemplate() && GetWorld() && GetWorld()->IsGameWorld(); }
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UTABuildingNamesService, STATGROUP_Tickables); }

	/** On = the saved mode if it is on, else Smart; off = Off. */
	void SetEnabled(bool bOn, bool bSave = true);
	bool IsEnabled() const { return bEnabled; }
	static bool LoadEnabledSetting();
	void SetMode(ETANamesMode InMode, bool bSave = true);
	ETANamesMode GetMode() const { return Mode; }
	static ETANamesMode LoadModeSetting();
	/** Off -> Smart -> Hover -> Off (the guide bar button and `ta.names` without a word). */
	static ETANamesMode NextMode(ETANamesMode M) { return M == ETANamesMode::Off ? ETANamesMode::Smart : M == ETANamesMode::Smart ? ETANamesMode::Hover : ETANamesMode::Off; }
	/** The names of the hovered and the selected building (empty for none): they always get a label, full name, highlighted. */
	void SetFocusNames(const FString& Hover, const FString& Selected) { FocusHover = Hover; FocusSelected = Selected; }
	int32 GetLabelCount() const { return ShownCount; }
	/** What the labels are drawn from right now: the streamed Esri labels, or the offline dataset. */
	bool IsUsingStreamedLabels() const { return bUsingStreamed; }
	int32 GetLoadedNodeCount() const { return NodeLabels.Num(); }
	int32 GetLocalNameCount() const { return LocalLabels.Num(); }
	int32 GetRequestsInFlight() const { return PagesInFlight.Num() + Jobs.Num(); }

	/** The name of the building nearest to a world point (cm), if one is within MaxM metres. Used to tell what a click landed on. */
	bool FindNameNear(const FVector& Cm, double MaxM, FString& OutName) const;

	/** Adds the labels of one node (tests and the answer handler). Returns how many were kept. */
	int32 StoreNodeLabels(int32 NodeIndex, const TArray<FTAI3sLabels::FLabel>& Labels);

private:
	struct FLabelEntry
	{
		FString Text;
		FTAGeoPoint Point;
		float Priority = 0.f;
		FVector Cm = FVector::ZeroVector;
		bool bHavePosition = false;
		int32 TraceTries = 0;
		double NextTraceSeconds = 0.0;
	};
	struct FJob
	{
		TArray<uint8> Geometry, Attribute;
		bool bGeometryDone = false, bAttributeDone = false, bFailed = false;
	};

	void LoadLocalNames();
	void Update();
	void SelectNodes(double CamLat, double CamLon, double CamAlt, TArray<int32>& OutSelected);
	void EnsurePage(int32 Page);
	void RequestNode(int32 NodeIndex);
	void FinishJob(int32 NodeIndex);
	void HandleGet(int32 NodeIndex, bool bGeometry, bool bOk, int32 Code, const TArray<uint8>& Body);
	void HandlePage(int32 Page, bool bOk, int32 Code, const FString& Body);
	void Evict(double CamLat, double CamLon);
	void ResolvePositions(TArray<FLabelEntry*>& Active, double CamLat, double CamLon);

	TArray<FLabelEntry> LocalLabels;
	TMap<int32, TArray<FLabelEntry>> NodeLabels;           // the streamed nodes
	TMap<int32, FTAI3sLabels::FNode> Nodes;                // every node seen in a page
	TMap<int32, int32> NodeLevels;                         // depth, set while walking down from the root
	TSet<int32> PagesLoaded, PagesInFlight;
	TMap<int32, FJob> Jobs;                                // nodes being fetched
	TMap<int32, int32> NodeFailures;
	TMap<int32, double> NodeRetryAt;
	TMap<int32, int32> PageFailures;
	double BackoffUntil = 0.0;
	int32 ConsecutiveFailures = 0;

	bool bLocalLoaded = false;
	bool bEnabled = true;
	ETANamesMode Mode = ETANamesMode::Smart;
	FString FocusHover;
	FString FocusSelected;
	TSet<FString> PreviousKeys; // the labels placed by the last pass (they get a little hysteresis)
	bool bSettingRead = false;
	bool bUsingStreamed = false;
	float Elapsed = 0.f;
	float ElapsedSelect = 0.f;
	int32 ShownCount = 0;
	TArray<int32> LastSelected;

	UPROPERTY(Transient)
	TObjectPtr<UTABuildingNameWidget> Widget;
};
