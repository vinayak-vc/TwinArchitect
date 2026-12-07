#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Core/TAProjectTypes.h"
#include "Geo/TAGeocoder.h"
#include "TAPanelLocation.generated.h"

class UButton;
class UEditableTextBox;
class UTextBlock;
class UVerticalBox;

/**
 * Project location section body: LAT/LNG fields (4 decimals), validation,
 * and Set location -> SetOrigin + FlyTo.
 */
UCLASS()
class TWINARCHITECT_API UTAPanelLocation : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Location")
	bool ApplyLocation(double Lat, double Lon);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Location")
	static bool ValidateLatLon(double Lat, double Lon);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Location")
	static FString FormatSiteToast(double Lat, double Lon);

	/** Place-name search: shows these candidates as a list (at most FTAGeocoder::MaxResults); what the search reply feeds. */
	void ShowSearchResults(const TArray<FTAGeocodeCandidate>& Candidates, const FString& Error);
	/** Chooses result number Index: fills LAT / LNG and moves there. */
	bool ChooseSearchResult(int32 Index);
	int32 GetSearchResultCount() const { return Results.Num(); }
	FString GetSearchStatus() const;
	void SetSearchText(const FString& Text);

protected:
	virtual void NativeOnInitialized() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildWidgetTree();

	UFUNCTION()
	void OnSetLocationClicked();

	UFUNCTION()
	void OnSearchClicked();

	UFUNCTION()
	void OnSearchCommitted(const FText& Text, ETextCommit::Type CommitMethod);

	void RunSearch();

	UPROPERTY()
	TObjectPtr<UEditableTextBox> SearchInput;

	UPROPERTY()
	TObjectPtr<UVerticalBox> ResultsBox;

	UPROPERTY()
	TObjectPtr<UTextBlock> SearchStatusText;

	TArray<FTAGeocodeCandidate> Results;

	UPROPERTY()
	TObjectPtr<UEditableTextBox> LatInput;

	UPROPERTY()
	TObjectPtr<UEditableTextBox> LonInput;

	UPROPERTY()
	TObjectPtr<UTextBlock> ValidationErrorText;
};
