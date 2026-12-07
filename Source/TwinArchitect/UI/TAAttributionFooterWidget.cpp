#include "UI/TAAttributionFooterWidget.h"
#include "UI/TAUITheme.h"
#include "Geo/TAAttributionService.h"
#include "Core/TAProjectSubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Engine/World.h"

TSharedRef<SWidget> UTAAttributionFooterWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget && false)
	{
		UBorder* Root = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("FooterRoot"));
		Root->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.f)); // no white strip across the bottom of the screen
		Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		WidgetTree->RootWidget = Root;

		// A small glass pill: the full source list is in the popup (Sources), only the required credit stays on screen.
		UBorder* Pill = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("FooterPill"));
		Pill->SetBrushColor(FLinearColor(0.03f, 0.05f, 0.10f, 0.72f));
		Pill->SetPadding(FMargin(8.f, 2.f));
		Root->SetContent(Pill);
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("FooterRow"));
		Pill->SetContent(Row);

		SourcesText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SourcesText"));
		SourcesText->SetColorAndOpacity(FSlateColor(FLinearColor(0.85f, 0.88f, 0.94f, 1.f)));
		SourcesText->SetVisibility(ESlateVisibility::Collapsed); // the long list lives in the popup
		FSlateFontInfo FontInfo = SourcesText->GetFont();
		FontInfo.Size = 11;
		SourcesText->SetFont(FontInfo);
		if (UHorizontalBoxSlot* SSlot = Row->AddChildToHorizontalBox(SourcesText))
		{
			SSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		}

		SourcesButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("SourcesInfoButton"));
		SourcesButton->OnClicked.AddDynamic(this, &UTAAttributionFooterWidget::OnSourcesClicked);
		UTextBlock* InfoTxt = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		InfoTxt->SetText(FText::FromString(TEXT("Sources ⓘ")));
		InfoTxt->SetFont(FontInfo);
		InfoTxt->SetColorAndOpacity(FSlateColor(FLinearColor(0.92f, 0.94f, 0.98f, 1.f)));
		SourcesButton->SetBackgroundColor(FLinearColor(0.1f, 0.14f, 0.22f, 1.f));
		SourcesButton->SetContent(InfoTxt);
		Row->AddChildToHorizontalBox(SourcesButton);

		EsriText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PoweredByEsriText"));
		EsriText->SetText(FText::FromString(UTAAttributionService::GetPoweredByEsriText()));
		EsriText->SetColorAndOpacity(FSlateColor(FLinearColor(0.92f, 0.94f, 0.98f, 1.f)));
		EsriText->SetFont(FontInfo);
		Row->AddChildToHorizontalBox(EsriText);

		SourcesPopup = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("SourcesPopup"));
		SourcesPopup->SetBrushColor(FLinearColor(0.03f, 0.05f, 0.10f, 0.96f));
		SourcesPopup->SetPadding(FMargin(10.f));
		SourcesPopup->SetVisibility(ESlateVisibility::Collapsed);
		UVerticalBox* PopupBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("SourcesPopupBox"));
		SourcesPopup->SetContent(PopupBox);

		/*UTextBlock* Title = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SourcesPopupTitle"));
		Title->SetText(FText::FromString(TEXT("Sources")));
		PopupBox->AddChildToVerticalBox(Title);

		SourcesPopupText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SourcesPopupText"));
		SourcesPopupText->SetText(FText::FromString(UTAAttributionService::GetPoweredByEsriText()));
		SourcesPopupText->SetAutoWrapText(true);
		SourcesPopupText->SetWrapTextAt(520.f);
		SourcesPopupText->SetColorAndOpacity(FSlateColor(FLinearColor(0.92f, 0.94f, 0.98f, 1.f)));
		Title->SetColorAndOpacity(FSlateColor(FLinearColor(0.92f, 0.94f, 0.98f, 1.f)));
		PopupBox->AddChildToVerticalBox(SourcesPopupText);*/

		UButton* CloseBtn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("SourcesCloseButton"));
		UTextBlock* CloseTxt = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		CloseTxt->SetText(FText::FromString(TEXT("Close")));
		CloseBtn->SetContent(CloseTxt);
		CloseBtn->OnClicked.AddDynamic(this, &UTAAttributionFooterWidget::OnSourcesCloseClicked);
		PopupBox->AddChildToVerticalBox(CloseBtn);
		Row->AddChildToHorizontalBox(SourcesPopup);
		UTAUITheme::ApplyPoppinsToWidgetTree(WidgetTree, 11);
	}
	return Super::RebuildWidget();
}

void UTAAttributionFooterWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (UWorld* World = GetWorld())
	{
		if (UTAGeoSubsystem* GeoSub = World->GetSubsystem<UTAGeoSubsystem>())
		{
			LayersChangedHandle = GeoSub->OnLayersChanged.AddUObject(this, &UTAAttributionFooterWidget::HandleLayersChanged);
		}
	}

	// The 3D city layer credit (Google needs its attribution on screen) follows the setting.
	if (UTASettingsSubsystem* SettingsSub = GetSettingsSubsystem())
	{
		BoundSettings = SettingsSub;
		SettingsChangedHandle = SettingsSub->OnSettingsChanged.AddUObject(this, &UTAAttributionFooterWidget::HandleSettingsChanged);
	}

	if (UTAProjectSubsystem* ProjectSub = GetProjectSubsystem())
	{
		RefreshAttribution(ProjectSub->GetProject().Layers);
	}
	else
	{
		RefreshAttribution(FTALayerState());
	}
}

void UTAAttributionFooterWidget::HandleSettingsChanged()
{
	RefreshAttribution(LastLayers);
}

void UTAAttributionFooterWidget::NativeDestruct()
{
	if (UTASettingsSubsystem* SettingsSub = BoundSettings.Get())
	{
		SettingsSub->OnSettingsChanged.Remove(SettingsChangedHandle);
	}
	SettingsChangedHandle.Reset();
	BoundSettings.Reset();
	if (UWorld* World = GetWorld())
	{
		if (UTAGeoSubsystem* GeoSub = World->GetSubsystem<UTAGeoSubsystem>())
		{
			GeoSub->OnLayersChanged.Remove(LayersChangedHandle);
		}
	}
	Super::NativeDestruct();
}

void UTAAttributionFooterWidget::HandleLayersChanged(ETALayer Layer, bool bVisible)
{
	(void)Layer;
	(void)bVisible;
	if (UTAProjectSubsystem* ProjectSub = GetProjectSubsystem())
	{
		RefreshAttribution(ProjectSub->GetProject().Layers);
	}
}

void UTAAttributionFooterWidget::RefreshAttribution(const FTALayerState& Layers)
{
	LastLayers = Layers;
	CachedSourcesText = UTAAttributionService::BuildAttributionText(Layers);
	if (const UTASettingsSubsystem* SettingsSub = GetSettingsSubsystem())
	{
		const FString CityCredit = UTAAttributionService::GetCityLayerAttribution(SettingsSub->GetSettings().CityLayerKind);
		if (!CityCredit.IsEmpty())
		{
			CachedSourcesText += FString(TEXT(" | ")) + CityCredit;
		}
	}
	if (SourcesText)
	{
		SourcesText->SetText(FText::FromString(CachedSourcesText));
	}
}

void UTAAttributionFooterWidget::OnSourcesClicked()
{
	if (!SourcesPopup)
	{
		return;
	}
	if (SourcesPopupText)
	{
		SourcesPopupText->SetText(FText::FromString(FString::Printf(TEXT("%s\n%s"), *UTAAttributionService::GetPoweredByEsriText(), *CachedSourcesText)));
	}
	const bool bVisible = SourcesPopup->GetVisibility() == ESlateVisibility::Visible;
	SourcesPopup->SetVisibility(bVisible ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
}

void UTAAttributionFooterWidget::OnSourcesCloseClicked()
{
	if (SourcesPopup)
	{
		SourcesPopup->SetVisibility(ESlateVisibility::Collapsed);
	}
}

FString UTAAttributionFooterWidget::GetSourcesPopupText() const
{
	return SourcesPopupText ? SourcesPopupText->GetText().ToString() : FString();
}
