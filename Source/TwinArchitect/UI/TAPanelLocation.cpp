#include "UI/TAPanelLocation.h"
#include "UI/TAUITheme.h"
#include "Blueprint/WidgetTree.h"
#include "Camera/TAMapPawn.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Core/TAProjectSubsystem.h"
#include "Core/TASecretStore.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "UI/TAFloodInsightsDrawer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Geo/TAGeoSubsystem.h"

void UTAPanelLocation::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildWidgetTree();
	UTAUITheme::ApplyTextStyles(WidgetTree); // BT-63 theme text styles
}

TSharedRef<SWidget> UTAPanelLocation::RebuildWidget()
{
	// NativeOnInitialized needs a player context; build here too (idempotent).
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildWidgetTree();
		UTAUITheme::ApplyTextStyles(WidgetTree);
	}
	return Super::RebuildWidget();
}

void UTAPanelLocation::BuildWidgetTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}

	UVerticalBox* RootBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("LocationRoot"));
	WidgetTree->RootWidget = RootBox;

	// Search by place name (above the coordinates).
	UHorizontalBox* SearchRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("SearchRow"));
	RootBox->AddChildToVerticalBox(SearchRow);
	SearchInput = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("PlaceSearchInput"));
	SearchInput->SetHintText(FText::FromString(TEXT("Search a place, e.g. West Bay Doha")));
	SearchInput->OnTextCommitted.AddDynamic(this, &UTAPanelLocation::OnSearchCommitted);
	if (UHorizontalBoxSlot* SS = SearchRow->AddChildToHorizontalBox(SearchInput)) { SS->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); SS->SetPadding(FMargin(0.f, 0.f, 6.f, 6.f)); }
	UButton* SearchBtn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("PlaceSearchButton"));
	UTextBlock* SearchLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	SearchLabel->SetText(FText::FromString(TEXT("Search")));
	SearchBtn->AddChild(SearchLabel);
	SearchBtn->OnClicked.AddDynamic(this, &UTAPanelLocation::OnSearchClicked);
	if (UHorizontalBoxSlot* BS = SearchRow->AddChildToHorizontalBox(SearchBtn)) { BS->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f)); }
	SearchStatusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PlaceSearchStatus"));
	SearchStatusText->SetColorAndOpacity(FSlateColor(FLinearColor(0.62f, 0.68f, 0.78f, 1.f)));
	SearchStatusText->SetAutoWrapText(true);
	SearchStatusText->SetWrapTextAt(280.f);
	SearchStatusText->SetVisibility(ESlateVisibility::Collapsed);
	RootBox->AddChildToVerticalBox(SearchStatusText);
	ResultsBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("PlaceSearchResults"));
	RootBox->AddChildToVerticalBox(ResultsBox);

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("LatLonRow"));
	RootBox->AddChildToVerticalBox(Row);

	LatInput = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("LatInput"));
	LatInput->SetText(FText::FromString(TEXT("25.3060")));
	LatInput->SetHintText(FText::FromString(TEXT("LAT")));
	if (UHorizontalBoxSlot* LS = Row->AddChildToHorizontalBox(LatInput)) { LS->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); LS->SetPadding(FMargin(0.f, 0.f, 6.f, 6.f)); }

	LonInput = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("LonInput"));
	LonInput->SetText(FText::FromString(TEXT("51.5216")));
	LonInput->SetHintText(FText::FromString(TEXT("LNG")));
	if (UHorizontalBoxSlot* OS = Row->AddChildToHorizontalBox(LonInput)) { OS->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); OS->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f)); }

	UButton* SetBtn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("SetLocationButton"));
	UTextBlock* BtnLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	BtnLabel->SetText(FText::FromString(TEXT("Set location")));
	BtnLabel->SetColorAndOpacity(FSlateColor(FLinearColor(0.08f, 0.1f, 0.14f, 1.f)));
	SetBtn->AddChild(BtnLabel);
	SetBtn->OnClicked.AddDynamic(this, &UTAPanelLocation::OnSetLocationClicked);
	RootBox->AddChildToVerticalBox(SetBtn);

	ValidationErrorText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ValidationErrorText"));
	ValidationErrorText->SetText(FText::FromString(TEXT("Invalid coordinates (LAT -90..90, LNG -180..180)")));
	ValidationErrorText->SetColorAndOpacity(FSlateColor(FLinearColor(0.85f, 0.15f, 0.15f, 1.f)));
	ValidationErrorText->SetVisibility(ESlateVisibility::Collapsed);
	RootBox->AddChildToVerticalBox(ValidationErrorText);
}

void UTAPanelLocation::OnSetLocationClicked()
{
	const double Lat = LatInput ? FCString::Atod(*LatInput->GetText().ToString()) : 0.0;
	const double Lon = LonInput ? FCString::Atod(*LonInput->GetText().ToString()) : 0.0;

	const bool bOk = ApplyLocation(Lat, Lon);
	if (ValidationErrorText)
	{
		ValidationErrorText->SetVisibility(bOk ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	}
}

bool UTAPanelLocation::ValidateLatLon(double Lat, double Lon)
{
	if (!FMath::IsFinite(Lat) || !FMath::IsFinite(Lon))
	{
		return false;
	}
	return Lat >= -90.0 && Lat <= 90.0 && Lon >= -180.0 && Lon <= 180.0;
}

FString UTAPanelLocation::FormatSiteToast(double Lat, double Lon)
{
	return FString::Printf(TEXT("Build site set → %.5f, %.5f. Now press \"Build with AI\"."), Lat, Lon);
}

bool UTAPanelLocation::ApplyLocation(double Lat, double Lon)
{
	if (!ValidateLatLon(Lat, Lon))
	{
		return false;
	}

	const FTAGeoPoint NewLoc = { Lat, Lon, 0.0 };
	if (UTAProjectSubsystem* ProjectSub = GetProjectSubsystem())
	{
		ProjectSub->SetLocation(NewLoc);
	}

	if (UWorld* World = GetWorld())
	{
		if (UTAGeoSubsystem* GeoSub = World->GetSubsystem<UTAGeoSubsystem>())
		{
			GeoSub->SetOrigin(NewLoc);
		}
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (ATAMapPawn* Pawn = Cast<ATAMapPawn>(PC->GetPawn()))
			{
				Pawn->FlyTo(NewLoc, 2500.f, 0.f, -35.f, 1.2f);
			}
		}
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Place-name search
// ---------------------------------------------------------------------------------------------------------------------

void UTAPanelLocation::SetSearchText(const FString& Text)
{
	if (SearchInput) { SearchInput->SetText(FText::FromString(Text)); }
}

FString UTAPanelLocation::GetSearchStatus() const
{
	return SearchStatusText && SearchStatusText->GetVisibility() != ESlateVisibility::Collapsed ? SearchStatusText->GetText().ToString() : FString();
}

void UTAPanelLocation::OnSearchClicked() { RunSearch(); }

void UTAPanelLocation::OnSearchCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (CommitMethod == ETextCommit::OnEnter) { RunSearch(); }
}

void UTAPanelLocation::RunSearch()
{
	const FString Query = FTAGeocoder::CleanQuery(SearchInput ? SearchInput->GetText().ToString() : FString());
	FString Key;
	if (const UGameInstance* GI = GetGameInstance())
	{
		if (const UTASecretStore* Secrets = GI->GetSubsystem<UTASecretStore>()) { Key = Secrets->Get(ETASecretId::ArcGisApiKey); }
	}
	if (SearchStatusText)
	{
		SearchStatusText->SetText(FText::FromString(TEXT("Searching...")));
		SearchStatusText->SetVisibility(ESlateVisibility::Visible);
	}
	TWeakObjectPtr<UTAPanelLocation> Weak(this);
	FTAGeocoder::Search(Query, Key, [Weak](const TArray<FTAGeocodeCandidate>& Found, const FString& Error)
	{
		if (UTAPanelLocation* Self = Weak.Get()) { Self->ShowSearchResults(Found, Error); }
	});
}

void UTAPanelLocation::ShowSearchResults(const TArray<FTAGeocodeCandidate>& Candidates, const FString& Error)
{
	Results = Candidates;
	if (Results.Num() > FTAGeocoder::MaxResults) { Results.SetNum(FTAGeocoder::MaxResults); }
	if (ResultsBox)
	{
		ResultsBox->ClearChildren();
		for (int32 I = 0; I < Results.Num(); ++I)
		{
			UTAInsightsButton* B = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
			UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			T->SetText(FText::FromString(Results[I].Name));
			T->SetAutoWrapText(true);
			T->SetWrapTextAt(270.f);
			B->AddChild(T);
			TWeakObjectPtr<UTAPanelLocation> Weak(this);
			B->Setup(I, [Weak](int32 Index) { if (UTAPanelLocation* Self = Weak.Get()) { Self->ChooseSearchResult(Index); } });
			if (UVerticalBoxSlot* S = ResultsBox->AddChildToVerticalBox(B)) { S->SetPadding(FMargin(0.f, 0.f, 0.f, 3.f)); }
		}
	}
	if (SearchStatusText)
	{
		const FString Msg = !Error.IsEmpty() ? Error : (Results.Num() == 0 ? FString(TEXT("No place found. Try the city or a landmark name.")) : FString::Printf(TEXT("%d found. Choose one:"), Results.Num()));
		SearchStatusText->SetText(FText::FromString(Msg));
		SearchStatusText->SetVisibility(ESlateVisibility::Visible);
	}
}

bool UTAPanelLocation::ChooseSearchResult(int32 Index)
{
	if (!Results.IsValidIndex(Index)) { return false; }
	const FTAGeocodeCandidate C = Results[Index];
	if (LatInput) { LatInput->SetText(FText::FromString(FString::Printf(TEXT("%.4f"), C.Lat))); }
	if (LonInput) { LonInput->SetText(FText::FromString(FString::Printf(TEXT("%.4f"), C.Lon))); }
	const bool bOk = ApplyLocation(C.Lat, C.Lon);
	if (bOk)
	{
		Results.Reset();
		if (ResultsBox) { ResultsBox->ClearChildren(); }
		if (SearchStatusText) { SearchStatusText->SetText(FText::FromString(FString::Printf(TEXT("Moved to %s"), *C.Name))); SearchStatusText->SetVisibility(ESlateVisibility::Visible); }
	}
	return bOk;
}
