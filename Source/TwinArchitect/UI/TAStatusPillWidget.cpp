#include "UI/TAStatusPillWidget.h"
#include "UI/TAUITheme.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"

TSharedRef<SWidget> UTAStatusPillWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		UBorder* Root = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("PillRoot"));
		Root->SetBrushColor(FLinearColor(0.10f, 0.14f, 0.22f, 1.f));
		WidgetTree->RootWidget = Root;

		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("PillRow"));
		Root->SetContent(Row);

		DotImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("DotImage"));
		DotImage->SetDesiredSizeOverride(FVector2D(10.f, 10.f));
		Row->AddChild(DotImage);

		StatusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("StatusText"));
		StatusText->SetColorAndOpacity(FSlateColor(FLinearColor(0.12f, 0.16f, 0.27f, 1.f)));
		StatusText->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::Regular, UTAUITheme::TextSizeCaption));
		StatusText->SetAutoWrapText(true);
		StatusText->SetWrapTextAt(280.f);
		Row->AddChild(StatusText);
	}
	return Super::RebuildWidget();
}

void UTAStatusPillWidget::SetStatus(const FLinearColor& DotColour, const FString& Text)
{
	if (DotImage)
	{
		DotImage->SetColorAndOpacity(DotColour);
	}
	if (StatusText)
	{
		StatusText->SetText(FText::FromString(Text));
	}
	OnStatusUpdated(DotColour, Text);
}
