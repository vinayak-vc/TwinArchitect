#include "UI/TAAccordionWidget.h"
#include "UI/TAUITheme.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Engine/Texture2D.h"

void UTAAccordionHeaderHandler::HandleClicked()
{
	if (Owner.IsValid())
	{
		Owner->ToggleSection(Section);
	}
}

TSharedRef<SWidget> UTAAccordionWidget::RebuildWidget()
{
	EnsureBuilt();
	return Super::RebuildWidget();
}

void UTAAccordionWidget::EnsureBuilt()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildAccordionTree();
		UTAUITheme::ApplyPoppinsToWidgetTree(WidgetTree, 12);
	}
}

void UTAAccordionWidget::BuildAccordionTree()
{
	// BT-63: fixed 340 px column (SizeBox) -> white card -> ScrollBox, so long sections scroll instead of clipping.
	WidthBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("AccordionWidthBox"));
	WidthBox->SetWidthOverride(UTAUITheme::LeftPanelWidth);
	WidgetTree->RootWidget = WidthBox;

	UBorder* RootBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("AccordionRootBorder"));
	RootBorder->SetBrushColor(FLinearColor::White);
	RootBorder->SetPadding(FMargin(8.f));
	WidthBox->SetContent(RootBorder);

	ScrollContainer = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("AccordionScroll"));
	RootBorder->SetContent(ScrollContainer);

	SectionsBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("SectionsBox"));
	ScrollContainer->AddChild(SectionsBox);

	struct FSectionDef
	{
		ETAAccordionSection Section;
		FString Title;
		const TCHAR* IconPath;
	};

	const FSectionDef OrderedSections[] = {
		{ ETAAccordionSection::ProjectLocation, TEXT("Project location"),  TEXT("/Game/UI/Textures/Icons/T_UI_Icon_Focus.T_UI_Icon_Focus") },
		{ ETAAccordionSection::AiBuilder,       TEXT("AI Builder"),        TEXT("/Game/UI/Textures/Icons/T_UI_Icon_AiSparkle.T_UI_Icon_AiSparkle") },
		{ ETAAccordionSection::Components,      TEXT("Components"),        TEXT("/Game/UI/Textures/Icons/T_UI_Icon_CompBuilding.T_UI_Icon_CompBuilding") },
		{ ETAAccordionSection::FacadeMaterial,  TEXT("Facade / material"), TEXT("/Game/UI/Textures/Icons/T_UI_Icon_Crystal.T_UI_Icon_Crystal") },
		{ ETAAccordionSection::TimeOfDay,       TEXT("Time of day"),       TEXT("/Game/UI/Textures/Icons/T_UI_Icon_TimeNoon.T_UI_Icon_TimeNoon") },
		{ ETAAccordionSection::Weather,         TEXT("Weather"),           TEXT("/Game/UI/Textures/Icons/T_UI_Icon_WeatherSunny.T_UI_Icon_WeatherSunny") },
		{ ETAAccordionSection::My3DModels,      FormatModelsTitle(0),      TEXT("/Game/UI/Textures/Icons/T_UI_Icon_Box.T_UI_Icon_Box") },
		{ ETAAccordionSection::Layers,          TEXT("Layers"),            TEXT("/Game/UI/Textures/Icons/T_UI_Icon_Twin.T_UI_Icon_Twin") },
	};

	SectionTitles.Reset();
	SectionBodies.Reset();
	HeaderHandlers.Reset();
	HeaderButtons.Reset();
	HeaderChevrons.Reset();
	HeaderTexts.Reset();

	for (const FSectionDef& Entry : OrderedSections)
	{
		SectionTitles.Add(Entry.Title);

		UButton* HeaderBtn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
		UHorizontalBox* HeaderRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());

		UImage* IconImg = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
		if (UTexture2D* IconTex = LoadObject<UTexture2D>(nullptr, Entry.IconPath))
		{
			IconImg->SetBrushFromTexture(IconTex, false);
		}
		IconImg->SetDesiredSizeOverride(FVector2D(16.f, 16.f));
		if (UHorizontalBoxSlot* IconSlot = HeaderRow->AddChildToHorizontalBox(IconImg))
		{
			IconSlot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
			IconSlot->SetVerticalAlignment(VAlign_Center);
		}

		UTextBlock* HeaderText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		HeaderText->SetText(FText::FromString(Entry.Title));
		HeaderText->SetColorAndOpacity(FSlateColor(FLinearColor(0.12f, 0.16f, 0.27f, 1.f)));
		HeaderTexts.Add(Entry.Section, HeaderText);
		if (UHorizontalBoxSlot* TextSlot = HeaderRow->AddChildToHorizontalBox(HeaderText))
		{
			TextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			TextSlot->SetVerticalAlignment(VAlign_Center);
		}

		UTextBlock* ChevronText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		ChevronText->SetText(FText::FromString(TEXT(">")));
		ChevronText->SetColorAndOpacity(FSlateColor(FLinearColor(0.40f, 0.45f, 0.55f, 1.f)));
		if (UHorizontalBoxSlot* ChevronSlot = HeaderRow->AddChildToHorizontalBox(ChevronText))
		{
			ChevronSlot->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
			ChevronSlot->SetVerticalAlignment(VAlign_Center);
		}
		HeaderChevrons.Add(Entry.Section, ChevronText);

		HeaderBtn->SetContent(HeaderRow);
		SectionsBox->AddChild(HeaderBtn);
		HeaderButtons.Add(Entry.Section, HeaderBtn);

		UTAAccordionHeaderHandler* Handler = NewObject<UTAAccordionHeaderHandler>(this);
		Handler->Section = Entry.Section;
		Handler->Owner = this;
		HeaderBtn->OnClicked.AddDynamic(Handler, &UTAAccordionHeaderHandler::HandleClicked);
		HeaderHandlers.Add(Handler);

		UVerticalBox* BodyBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		BodyBox->SetVisibility(ESlateVisibility::Collapsed);
		SectionsBox->AddChild(BodyBox);
		SectionBodies.Add(Entry.Section, BodyBox);
	}
}

float UTAAccordionWidget::GetPanelWidth() const
{
	return WidthBox ? WidthBox->GetWidthOverride() : 0.f;
}

FString UTAAccordionWidget::FormatModelsTitle(int32 Count)
{
	return FString::Printf(TEXT("My 3D models (%d)"), FMath::Max(0, Count));
}

void UTAAccordionWidget::SetSectionCount(ETAAccordionSection Section, int32 Count)
{
	if (Section != ETAAccordionSection::My3DModels)
	{
		return;
	}
	const FString Title = FormatModelsTitle(Count);
	if (const TObjectPtr<UTextBlock>* Found = HeaderTexts.Find(Section))
	{
		if (*Found)
		{
			(*Found)->SetText(FText::FromString(Title));
		}
	}
	// SectionTitles is in section order; My 3D models is the 7th entry.
	const int32 Index = 6;
	if (SectionTitles.IsValidIndex(Index))
	{
		SectionTitles[Index] = Title;
	}
}

FString UTAAccordionWidget::GetHeaderTitle(ETAAccordionSection Section) const
{
	const TObjectPtr<UTextBlock>* Found = HeaderTexts.Find(Section);
	return (Found && *Found) ? (*Found)->GetText().ToString() : FString();
}

FString UTAAccordionWidget::GetEmptyStateText(ETAAccordionSection Section)
{
	switch (Section)
	{
	case ETAAccordionSection::My3DModels: return TEXT("No 3D models yet — use Import model to add a .glb or .gltf file.");
	case ETAAccordionSection::Layers:     return TEXT("No layers available yet.");
	default:                              return TEXT("Nothing here yet.");
	}
}

int32 UTAAccordionWidget::FillEmptySections()
{
	int32 Added = 0;
	for (const TPair<ETAAccordionSection, TObjectPtr<UVerticalBox>>& Pair : SectionBodies)
	{
		if (!Pair.Value || Pair.Value->GetChildrenCount() > 0)
		{
			continue;
		}
		UTextBlock* Empty = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(),
			*FString::Printf(TEXT("EmptyStateHint_%d"), static_cast<int32>(Pair.Key)));
		Empty->SetText(FText::FromString(GetEmptyStateText(Pair.Key)));
		Empty->SetColorAndOpacity(FSlateColor(FLinearColor(0.42f, 0.45f, 0.50f, 1.f)));
		if (UVerticalBoxSlot* EmptySlot = Pair.Value->AddChildToVerticalBox(Empty))
		{
			EmptySlot->SetPadding(FMargin(8.f, 6.f));
		}
		++Added;
	}
	if (Added > 0)
	{
		UTAUITheme::ApplyTextStyles(WidgetTree);
	}
	return Added;
}

void UTAAccordionWidget::RefreshSectionVisibility()
{
	FillEmptySections();   // cheap no-op once every body has content

	for (const TPair<ETAAccordionSection, TObjectPtr<UVerticalBox>>& Pair : SectionBodies)
	{
		if (Pair.Value)
		{
			const bool bOpen = (Pair.Key == OpenSectionInternal);
			Pair.Value->SetVisibility(bOpen ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		}
	}
	for (const TPair<ETAAccordionSection, TObjectPtr<UTextBlock>>& Pair : HeaderChevrons)
	{
		if (Pair.Value)
		{
			const bool bOpen = (Pair.Key == OpenSectionInternal);
			Pair.Value->SetText(FText::FromString(bOpen ? TEXT("v") : TEXT(">")));
		}
	}
}

bool UTAAccordionWidget::IsSectionBodyVisible(ETAAccordionSection Section) const
{
	if (const TObjectPtr<UVerticalBox>* Found = SectionBodies.Find(Section))
	{
		return (*Found) && (*Found)->GetVisibility() == ESlateVisibility::Visible;
	}
	return false;
}

void UTAAccordionWidget::ToggleSection(ETAAccordionSection Section)
{
	if (OpenSectionInternal == Section)
	{
		CloseAll();
	}
	else
	{
		OpenSection(Section);
	}
}

void UTAAccordionWidget::OpenSection(ETAAccordionSection Section)
{
	if (OpenSectionInternal == Section)
	{
		return;
	}
	OpenSectionInternal = Section;
	RefreshSectionVisibility();
	OnSectionStateChanged(OpenSectionInternal);
}

void UTAAccordionWidget::CloseAll()
{
	if (OpenSectionInternal == ETAAccordionSection::None)
	{
		return;
	}
	OpenSectionInternal = ETAAccordionSection::None;
	RefreshSectionVisibility();
	OnSectionStateChanged(OpenSectionInternal);
}
