#include "UI/TAFloodInsightsDrawer.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/ButtonSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ProgressBar.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/TAUITheme.h"

namespace TAInsightsDrawer
{
	static const FLinearColor CardColour(0.03f, 0.05f, 0.10f, 0.92f);
	static const FLinearColor ChipOff(0.10f, 0.14f, 0.22f, 1.f);
	static const FLinearColor ChipOn(0.16f, 0.46f, 0.92f, 1.f);
	static const FLinearColor Muted(0.72f, 0.76f, 0.84f, 1.f);
}

void UTAInsightsButton::Setup(int32 InIndex, TFunction<void(int32)> InCallback)
{
	Index = InIndex;
	Callback = MoveTemp(InCallback);
	// A button holding a row (label left, count right) must let its content fill it; the default centres it.
	if (UButtonSlot* CS = Cast<UButtonSlot>(GetContentSlot())) { CS->SetHorizontalAlignment(HAlign_Fill); CS->SetVerticalAlignment(VAlign_Fill); }
	OnClicked.AddUniqueDynamic(this, &UTAInsightsButton::HandleClicked);
}

void UTAInsightsButton::SetPressReleaseCallbacks(TFunction<void(int32)> InPressed, TFunction<void(int32, bool)> InReleased)
{
	PressedCallback = MoveTemp(InPressed);
	ReleasedCallback = MoveTemp(InReleased);
	OnPressed.AddUniqueDynamic(this, &UTAInsightsButton::HandlePressed);
	OnReleased.AddUniqueDynamic(this, &UTAInsightsButton::HandleReleased);
}

void UTAInsightsButton::HandlePressed()
{
	if (PressedCallback) { PressedCallback(Index); }
}

void UTAInsightsButton::HandleReleased()
{
	if (ReleasedCallback) { ReleasedCallback(Index, IsHovered()); }
}

void UTAInsightsButton::HandleClicked()
{
	if (Callback)
	{
		Callback(Index);
	}
}

const TCHAR* UTAFloodInsightsDrawer::TabName(ETAInsightsTab Tab)
{
	switch (Tab)
	{
	case ETAInsightsTab::Buildings: return TEXT("Buildings");
	case ETAInsightsTab::Roads: return TEXT("Roads");
	case ETAInsightsTab::Facilities: return TEXT("Facilities");
	case ETAInsightsTab::Sensors: return TEXT("Sensors");
	}
	return TEXT("");
}

FString UTAFloodInsightsDrawer::TabChipLabel(ETAInsightsTab Tab, const FTAInsightsModel& Model)
{
	return FString::Printf(TEXT("%s %d"), TabName(Tab), Model.TabCount(Tab));
}

FString UTAFloodInsightsDrawer::HintText(const FTAInsightsModel& Model, const FTAInsightsFilter& Filter)
{
	if (!Filter.IsActive())
	{
		return TEXT("Tap a class to highlight it on the map.");
	}
	const FTAInsightsTabModel* Tab = Filter.Tab == ETAInsightsTab::Buildings ? &Model.Buildings : (Filter.Tab == ETAInsightsTab::Roads ? &Model.Roads : nullptr);
	if (!Tab || !Tab->Slices.IsValidIndex(Filter.SliceIndex))
	{
		return TEXT("Tap a class to highlight it on the map.");
	}
	const FTAInsightsSlice& S = Tab->Slices[Filter.SliceIndex];
	return FString::Printf(TEXT("Showing %s · %d %s - Show all on map"), *S.Label, S.Count, Filter.Tab == ETAInsightsTab::Buildings ? TEXT("buildings") : TEXT("links"));
}

FString UTAFloodInsightsDrawer::SnapshotText(const FTAInsightsModel& Model)
{
	return FString::Printf(TEXT("FLOOD SNAPSHOT\n%.1f m peak depth  ·  %.0f ha flooded\n%d roads closed  ·  %d reroutes"), Model.PeakDepthM, Model.FloodedAreaHa, Model.RoadsClosed, Model.Reroutes);
}

TSharedRef<SWidget> UTAFloodInsightsDrawer::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

UTextBlock* UTAFloodInsightsDrawer::MakeText(const FString& Text, int32 Size, const FLinearColor& Colour, bool bBold)
{
	UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	T->SetText(FText::FromString(Text));
	T->SetColorAndOpacity(FSlateColor(Colour));
	T->SetFont(UTAUITheme::GetPoppinsFont(bBold ? ETAFontWeight::SemiBold : ETAFontWeight::Regular, Size));
	T->SetAutoWrapText(true);
	return T;
}

UTAInsightsButton* UTAFloodInsightsDrawer::MakeButton(const FString& Label, int32 Index, TFunction<void(int32)> Cb, const FLinearColor& Fill)
{
	UTAInsightsButton* B = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
	B->SetBackgroundColor(Fill);
	B->SetContent(MakeText(Label, UTAUITheme::TextSizeBody, FLinearColor::White));
	B->Setup(Index, MoveTemp(Cb));
	return B;
}

void UTAFloodInsightsDrawer::BuildTree()
{
	using namespace TAInsightsDrawer;
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	RootSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("InsightsSize"));
	RootSize->SetWidthOverride(DrawerWidth);
	RootSize->SetHeightOverride(640.f);
	WidgetTree->RootWidget = RootSize;

	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("InsightsCard"));
	Card->SetBrushColor(CardColour);
	Card->SetPadding(FMargin(14.f));
	RootSize->SetContent(Card);

	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("InsightsCol"));
	Card->SetContent(Col);

	// Header: title + close.
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("InsightsHeader"));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Header)) { S->SetPadding(FMargin(0.f, 0.f, 0.f, 2.f)); }
	if (UHorizontalBoxSlot* S = Header->AddChildToHorizontalBox(MakeText(TEXT("Flood insights"), UTAUITheme::TextSizeTitle, FLinearColor::White, true)))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
	Header->AddChildToHorizontalBox(MakeButton(TEXT("×"), 0, [this](int32) { CloseDrawer(); }, ChipOff));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(MakeText(SimulationLabel(), UTAUITheme::TextSizeCaption, FLinearColor(1.f, 0.62f, 0.15f, 1.f), true)))
	{
		S->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
	}

	TabRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("InsightsTabs"));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(TabRow)) { S->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f)); }

	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("InsightsScroll"));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Scroll)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
	ContentBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("InsightsContent"));
	Scroll->AddChild(ContentBox);

	HintBlock = MakeText(HintText(Model, Filter), UTAUITheme::TextSizeCaption, Muted);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(HintBlock)) { S->SetPadding(FMargin(0.f, 8.f, 0.f, 4.f)); }
	SnapshotBlock = MakeText(SnapshotText(Model), UTAUITheme::TextSizeCaption, FLinearColor::White);
	Col->AddChildToVerticalBox(SnapshotBlock);

	SetVisibility(ESlateVisibility::Collapsed);
	ApplySlide();
}

void UTAFloodInsightsDrawer::ApplySlide()
{
	const float Eased = SlideAlpha * SlideAlpha * (3.f - 2.f * SlideAlpha);
	SetRenderTranslation(FVector2D((1.f - Eased) * DrawerWidth, 0.f));
	SetRenderOpacity(SlideAlpha);
}

void UTAFloodInsightsDrawer::Advance(float DeltaSeconds)
{
	const float Target = bOpen ? 1.f : 0.f;
	const float Step = DeltaSeconds / SlideSeconds;
	SlideAlpha = SlideAlpha < Target ? FMath::Min(Target, SlideAlpha + Step) : FMath::Max(Target, SlideAlpha - Step);
	ApplySlide();
	if (!bOpen && SlideAlpha <= 0.f && GetVisibility() != ESlateVisibility::Collapsed)
	{
		SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UTAFloodInsightsDrawer::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (SlideAlpha != (bOpen ? 1.f : 0.f))
	{
		Advance(InDeltaTime);
	}
}

void UTAFloodInsightsDrawer::OpenDrawer()
{
	bOpen = true;
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	RebuildContent();
}

void UTAFloodInsightsDrawer::CloseDrawer()
{
	if (!bOpen)
	{
		return;
	}
	bOpen = false;
	if (OnClosed)
	{
		OnClosed();
	}
}

void UTAFloodInsightsDrawer::ToggleDrawer()
{
	if (bOpen) { CloseDrawer(); } else { OpenDrawer(); }
}

void UTAFloodInsightsDrawer::SetModel(const FTAInsightsModel& InModel, const FTAInsightsFilter& InFilter)
{
	Model = InModel;
	Filter = InFilter;
	if (bOpen)
	{
		RebuildContent();
	}
}

void UTAFloodInsightsDrawer::SetTab(ETAInsightsTab NewTab)
{
	if (Filter.Tab != NewTab)
	{
		Filter.Tab = NewTab;
		Filter.SliceIndex = INDEX_NONE; // a filter belongs to its tab
	}
	if (bOpen)
	{
		RebuildContent();
	}
}

void UTAFloodInsightsDrawer::RebuildContent()
{
	using namespace TAInsightsDrawer;
	HintShown = HintText(Model, Filter);
	RowsShown = 0;
	bEmptyShown = !Model.bHasRun;
	if (!ContentBox || !TabRow)
	{
		return; // the tree is built when the widget is first shown
	}
	ContentBox->ClearChildren();
	TabRow->ClearChildren();
	if (HintBlock) { HintBlock->SetText(FText::FromString(HintShown)); }
	if (SnapshotBlock) { SnapshotBlock->SetText(FText::FromString(Model.bHasRun ? SnapshotText(Model) : FString())); }

	if (!Model.bHasRun)
	{
		ContentBox->AddChildToVerticalBox(MakeText(EmptyText(), UTAUITheme::TextSizeBody, Muted));
		return;
	}

	// Tab chips with live counts.
	for (int32 i = 0; i < 4; ++i)
	{
		const ETAInsightsTab Tab = static_cast<ETAInsightsTab>(i);
		UTAInsightsButton* Chip = MakeButton(TabChipLabel(Tab, Model), i, [this](int32 Idx)
		{
			const ETAInsightsTab T = static_cast<ETAInsightsTab>(Idx);
			if (OnTabChosen) { OnTabChosen(T); } else { SetTab(T); }
		}, Tab == Filter.Tab ? ChipOn : ChipOff);
		if (UHorizontalBoxSlot* S = TabRow->AddChildToHorizontalBox(Chip))
		{
			S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			S->SetPadding(FMargin(0.f, 0.f, 4.f, 0.f));
		}
	}

	auto AddRow = [&](UWidget* W, float PadBottom)
	{
		if (UVerticalBoxSlot* S = ContentBox->AddChildToVerticalBox(W)) { S->SetPadding(FMargin(0.f, 0.f, 0.f, PadBottom)); }
	};

	if (Filter.Tab == ETAInsightsTab::Buildings || Filter.Tab == ETAInsightsTab::Roads || Filter.Tab == ETAInsightsTab::Sensors)
	{
		const FTAInsightsTabModel& T = Filter.Tab == ETAInsightsTab::Buildings ? Model.Buildings : (Filter.Tab == ETAInsightsTab::Roads ? Model.Roads : Model.Sensors);
		AddRow(MakeText(T.Caption, UTAUITheme::TextSizeCaption, Muted, true), 4.f);
		AddRow(MakeText(FString::Printf(TEXT("%d %s"), T.CentreValue, *T.CentreCaption), UTAUITheme::TextSizeTitle, FLinearColor::White, true), 4.f);

		// The donut's job: show the parts of the whole. A proportional bar does it without a custom brush.
		UHorizontalBox* Bar = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		int32 Max = 1;
		for (const FTAInsightsSlice& S : T.Slices) { Max = FMath::Max(Max, S.Count); }
		for (const FTAInsightsSlice& S : T.Slices)
		{
			if (S.Count <= 0) { continue; }
			UBorder* Seg = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
			Seg->SetBrushColor(S.Colour);
			Seg->SetPadding(FMargin(0.f, 7.f));
			if (UHorizontalBoxSlot* HS = Bar->AddChildToHorizontalBox(Seg))
			{
				FSlateChildSize Weight(ESlateSizeRule::Fill);
				Weight.Value = static_cast<float>(S.Count); // the fill weight is the share
				HS->SetSize(Weight);
				HS->SetPadding(FMargin(0.f));
			}
		}
		AddRow(Bar, 8.f);

		// Filter chips (buildings and roads can be isolated on the map).
		const bool bFilterable = Filter.Tab != ETAInsightsTab::Sensors;
		for (int32 i = 0; i < T.Slices.Num(); ++i)
		{
			const FTAInsightsSlice& S = T.Slices[i];
			const bool bSelected = Filter.IsActive() && Filter.SliceIndex == i;
			UTAInsightsButton* Chip = MakeButton(FString::Printf(TEXT("●  %s   (%d)"), *S.Label, S.Count), i, [this](int32 Idx) { if (OnSliceChosen) { OnSliceChosen(Idx); } }, bSelected ? ChipOn : ChipOff);
			Chip->SetIsEnabled(bFilterable && S.Count > 0);
			Chip->SetRenderOpacity(Filter.IsActive() && !bSelected ? 0.5f : 1.f);
			AddRow(Chip, 3.f);
		}
		if (Filter.IsActive())
		{
			AddRow(MakeButton(TEXT("Show all on map"), 0, [this](int32) { if (OnShowAll) { OnShowAll(); } }, ChipOff), 8.f);
		}

		// Distribution bars.
		AddRow(MakeText(TEXT("DISTRIBUTION"), UTAUITheme::TextSizeCaption, Muted, true), 4.f);
		for (const FTAInsightsSlice& S : T.Slices)
		{
			UHorizontalBox* RowBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			UTextBlock* Label = MakeText(S.Label, UTAUITheme::TextSizeCaption, Muted);
			if (UHorizontalBoxSlot* HS = RowBox->AddChildToHorizontalBox(Label)) { HS->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f)); }
			UProgressBar* PB = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
			PB->SetPercent(static_cast<float>(S.Count) / Max);
			PB->SetFillColorAndOpacity(S.Colour);
			if (UHorizontalBoxSlot* HS = RowBox->AddChildToHorizontalBox(PB)) { HS->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
			if (UHorizontalBoxSlot* HS = RowBox->AddChildToHorizontalBox(MakeText(FString::FromInt(S.Count), UTAUITheme::TextSizeCaption, FLinearColor::White)))
			{
				HS->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
			}
			AddRow(RowBox, 3.f);
		}
		if (Filter.Tab == ETAInsightsTab::Sensors)
		{
			AddRow(MakeText(TEXT("SENSORS"), UTAUITheme::TextSizeCaption, Muted, true), 4.f);
		}
	}

	// Lists: facilities, and the sensors under their chart.
	const TArray<FTAInsightsRow>* Rows = Filter.Tab == ETAInsightsTab::Facilities ? &Model.Facilities : (Filter.Tab == ETAInsightsTab::Sensors ? &Model.SensorRows : nullptr);
	if (Rows)
	{
		if (Filter.Tab == ETAInsightsTab::Facilities)
		{
			AddRow(MakeText(TEXT("FACILITIES, DEEPEST FIRST"), UTAUITheme::TextSizeCaption, Muted, true), 4.f);
		}
		const int32 Limit = FMath::Min(Rows->Num(), 60);
		for (int32 i = 0; i < Limit; ++i)
		{
			const FTAInsightsRow& R = (*Rows)[i];
			const FString Label = FString::Printf(TEXT("%s\n%s   [%s]"), *R.Name, *R.Sub, *R.Badge);
			AddRow(MakeButton(Label, i, [this, Rows = Filter.Tab](int32 Idx)
			{
				const TArray<FTAInsightsRow>& List = Rows == ETAInsightsTab::Facilities ? Model.Facilities : Model.SensorRows;
				if (List.IsValidIndex(Idx) && OnRowChosen) { OnRowChosen(List[Idx]); }
			}, R.bAlert ? FLinearColor(0.35f, 0.10f, 0.12f, 1.f) : ChipOff), 3.f);
			++RowsShown;
		}
	}
}
