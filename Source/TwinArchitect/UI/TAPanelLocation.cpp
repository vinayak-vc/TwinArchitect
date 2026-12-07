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
