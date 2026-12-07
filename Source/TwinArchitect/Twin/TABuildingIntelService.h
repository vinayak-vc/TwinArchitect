#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Twin/TABuildingIntel.h"
#include "TABuildingIntelService.generated.h"

class ATABuildingIntelActor;
class UTABuildingIntelScreen;

/**
 * Building intelligence in the world (BT-90): loads the real West Bay inventory, colours every building by the chosen attribute,
 * isolates the buildings of the rows you pick (the rest turn dark navy), and drives the full-screen intelligence layout.
 *
 * Console: ta.intel open | close | colorby <landuse|height|floors|footprint|source|approval|zone|bim> | select <group> <bucket> | clear | reset | info <id>.
 * Key: F9. Esc closes it.
 */
UCLASS()
class TWINARCHITECT_API UTABuildingIntelService : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;

	/** Loads the data, colours the buildings, shows the screen. False (OutError says why) when the map or the data is not ready. */
	bool Open(FString* OutError = nullptr);
	void Close();
	void Toggle();
	bool IsOpen() const { return bOpen; }

	void SetColorBy(ETAIntelGroup Group);
	ETAIntelGroup GetColorBy() const { return ColorBy; }
	/** Cycles to the next colour-by mode. */
	void CycleColorBy();

	/** Pins a row (or unpins it when it is already pinned). bMulti (Ctrl): adds to the selection; otherwise it replaces it. */
	void ToggleSelection(ETAIntelGroup Group, int32 Bucket, bool bMulti);
	void ClearSelection();
	/** Clears the isolation, colour-by back to Land use, camera to home. */
	void Reset();
	const TArray<FTAIntelSelection>& GetSelections() const { return Selections; }
	int32 GetMatchingCount() const { return MatchingCount; }

	/** Flies to a critical facility. */
	void FocusFacility(const FTAIntelFacilityRow& Row);

	const FTAIntelModel& GetModel() const { return Model; }
	const FTATwinDataset* GetData() const { return Data.Get(); }
	/** The info card lines of one building (id from the data); empty for an unknown id. */
	TArray<FTAIntelInfoLine> GetBuildingInfo(const FString& Id) const;
	/** The palette index of every building under the current mode and isolation (tests). Dim is the last palette entry. */
	TArray<int32> ComputePaletteIndices(TArray<FLinearColor>& OutPalette) const;

	FString DescribeStatus() const;

	/** Tests: no map, no actors, no widgets. */
	void SetHeadlessForTest() { bHeadless = true; }

private:
	bool EnsureData(FString* OutError);
	void Refresh();
	void PrepareGeometry();
	void PushToScreen();
	double GroundAlt(double Lat, double Lon);

	TSharedPtr<FTATwinDataset> Data;
	FTAIntelModel Model;
	ETAIntelGroup ColorBy = ETAIntelGroup::LandUse;
	TArray<FTAIntelSelection> Selections;
	int32 MatchingCount = 0;
	bool bOpen = false;
	bool bHeadless = false;
	FVector AnchorCm = FVector::ZeroVector;
	double KnownAltSum = 0.0;
	int32 KnownAltCount = 0;
	uint32 PreparedElevationRevision = 0;
	int32 ElevationRetries = 0;
	FTSTicker::FDelegateHandle ElevationTicker;

	UPROPERTY(Transient) TWeakObjectPtr<ATABuildingIntelActor> Visual;
	UPROPERTY(Transient) TWeakObjectPtr<UTABuildingIntelScreen> Screen;
};
