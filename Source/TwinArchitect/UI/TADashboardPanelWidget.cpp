#include "UI/TADashboardPanelWidget.h"
#include "AI/TASpecValidator.h"
#include "Building/TAFloorPlanGenerator.h"
#include "Core/TAProjectSubsystem.h"
#include "UI/TAToastSubsystem.h"
#include "UI/TAUITheme.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Misc/Paths.h"

namespace
{
	/** Empty project used when no project subsystem exists (a bare test world); never mutated. */
	const FTAProjectData& EmptyProject()
	{
		static const FTAProjectData Empty;
		return Empty;
	}
}

TSharedRef<SWidget> UTADashboardPanelWidget::RebuildWidget()
{
	// NativeOnInitialized does not run without a player context (editor tests), so the tree is built here (idempotent).
	BuildWidgetTree();
	return Super::RebuildWidget();
}

UTextBlock* UTADashboardPanelWidget::MakeText(const FName& Name, const FString& Text, bool bMuted)
{
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
	T->SetText(FText::FromString(Text));
	T->SetColorAndOpacity(FSlateColor(bMuted ? Th->TextMuted : Th->TextPrimary));
	return T;
}

void UTADashboardPanelWidget::AddValueRow(UVerticalBox* Parent, const FName& Key, const TCHAR* Label)
{
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTextBlock* L = MakeText(NAME_None, Label, /*bMuted*/ true);
	L->SetAutoWrapText(true);
	if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(L))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetVerticalAlignment(VAlign_Center);
	}
	UTextBlock* V = MakeText(*FString::Printf(TEXT("DashValue_%s"), *Key.ToString()), TEXT("-"), /*bMuted*/ false);
	V->SetJustification(ETextJustify::Right);
	V->SetAutoWrapText(true);
	if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(V))
	{
		FSlateChildSize Size(ESlateSizeRule::Fill);
		Size.Value = 1.6f; // values such as "24 × 22 m (528 m²)" need more room than their labels
		S->SetSize(Size);
		S->SetHorizontalAlignment(HAlign_Right);
		S->SetVerticalAlignment(VAlign_Center);
	}
	if (UVerticalBoxSlot* S = Parent->AddChildToVerticalBox(Row))
	{
		S->SetPadding(FMargin(0.f, 2.f));
	}
	ValueTexts.Add(Key, V);
}

void UTADashboardPanelWidget::BuildWidgetTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	const UTAUITheme* Th = GetDefault<UTAUITheme>();

	USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("DashboardSize"));
	Size->SetWidthOverride(PanelWidth);
	WidgetTree->RootWidget = Size;

	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("DashboardCard"));
	Card->SetBrushColor(Th->PanelBg);
	Card->SetPadding(FMargin(12.f));
	Size->SetContent(Card);

	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("DashboardCol"));
	Card->SetContent(Col);

	// Header: title, project name, close
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("DashboardHeaderRow"));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Header))
	{
		S->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
	}
	UTextBlock* Title = MakeText(TEXT("DashboardTitle"), TEXT("Dashboard"), false);
	if (UHorizontalBoxSlot* S = Header->AddChildToHorizontalBox(Title))
	{
		S->SetVerticalAlignment(VAlign_Center);
		S->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
	}
	ProjectNameText = MakeText(TEXT("DashboardProjectCaption"), FString(), true);
	if (UHorizontalBoxSlot* S = Header->AddChildToHorizontalBox(ProjectNameText))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetVerticalAlignment(VAlign_Center);
	}
	CloseButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("DashboardClose"));
	CloseButton->SetBackgroundColor(Th->Neutral);
	CloseButton->SetToolTipText(FText::FromString(TEXT("Close")));
	CloseButton->SetContent(MakeText(NAME_None, TEXT("×"), false));
	CloseButton->OnClicked.AddDynamic(this, &UTADashboardPanelWidget::OnCloseClicked);
	Header->AddChildToHorizontalBox(CloseButton);

	// Scrolling body
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("DashboardScroll"));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Scroll))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
	UVerticalBox* Body = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("DashboardBody"));
	Scroll->AddChild(Body);

	auto AddSectionHeader = [this, Body](const TCHAR* Name, const TCHAR* Text)
	{
		UTextBlock* H = MakeText(Name, Text, false);
		if (UVerticalBoxSlot* S = Body->AddChildToVerticalBox(H))
		{
			S->SetPadding(FMargin(0.f, 12.f, 0.f, 4.f));
		}
	};

	// --- AI structure ---
	AddSectionHeader(TEXT("DashSectionHeader_Structure"), TEXT("AI structure"));
	StructureEmptyText = MakeText(TEXT("DashStructureEmptyCaption"), TEXT("No structure yet. Build one in AI Builder."), true);
	Body->AddChildToVerticalBox(StructureEmptyText);
	StructureBody = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("DashStructureBody"));
	Body->AddChildToVerticalBox(StructureBody);
	AddValueRow(StructureBody, TEXT("form"), TEXT("Form"));
	AddValueRow(StructureBody, TEXT("towers"), TEXT("Towers"));
	AddValueRow(StructureBody, TEXT("floors"), TEXT("Floors"));
	AddValueRow(StructureBody, TEXT("height"), TEXT("Height"));
	AddValueRow(StructureBody, TEXT("footprint"), TEXT("Footprint (per tower)"));
	AddValueRow(StructureBody, TEXT("gfa"), TEXT("Gross floor area"));
	AddValueRow(StructureBody, TEXT("core"), TEXT("Core (lift + stair)"));
	UTextBlock* BarsCaption = MakeText(TEXT("DashBarsCaption"), TEXT("Room areas, all floors"), true);
	if (UVerticalBoxSlot* S = StructureBody->AddChildToVerticalBox(BarsCaption))
	{
		S->SetPadding(FMargin(0.f, 8.f, 0.f, 2.f));
	}
	BarsBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("DashBarsBox"));
	StructureBody->AddChildToVerticalBox(BarsBox);

	// --- Components ---
	AddSectionHeader(TEXT("DashSectionHeader_Components"), TEXT("Components"));
	AddValueRow(Body, TEXT("components_total"), TEXT("Placed components"));
	CountsBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("DashCountsBox"));
	Body->AddChildToVerticalBox(CountsBox);
	ComponentsEmptyText = MakeText(TEXT("DashComponentsEmptyCaption"), TEXT("No components placed yet."), true);
	Body->AddChildToVerticalBox(ComponentsEmptyText);
	AddValueRow(Body, TEXT("road_km"), TEXT("Road length"));
	AddValueRow(Body, TEXT("park_area"), TEXT("Park / plaza area"));
	AddValueRow(Body, TEXT("component_gfa"), TEXT("Component floor area"));

	// --- Environment ---
	AddSectionHeader(TEXT("DashSectionHeader_Environment"), TEXT("Environment"));
	AddValueRow(Body, TEXT("time"), TEXT("Time of day"));
	AddValueRow(Body, TEXT("weather"), TEXT("Weather"));

	// Footer: export
	ExportButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("DashboardExport"));
	ExportButton->SetBackgroundColor(Th->Accent);
	ExportButton->SetToolTipText(FText::FromString(TEXT("Writes Summary_<project>.json and .csv to Saved/Exports")));
	ExportButton->SetContent(MakeText(NAME_None, TEXT("Export summary"), false));
	if (UTextBlock* ButtonText = Cast<UTextBlock>(ExportButton->GetContent()))
	{
		ButtonText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	}
	ExportButton->OnClicked.AddDynamic(this, &UTADashboardPanelWidget::OnExportClicked);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(ExportButton))
	{
		S->SetPadding(FMargin(0.f, 10.f, 0.f, 0.f));
	}
	ExportStatusText = MakeText(TEXT("DashExportCaption"), FString(), true);
	ExportStatusText->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(ExportStatusText))
	{
		S->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
	}

	UTAUITheme::ApplyTextStyles(WidgetTree);

	// Starts closed and off screen; OpenPanel slides it in.
	SetVisibility(ESlateVisibility::Collapsed);
	ApplySlide();
}

void UTADashboardPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (!ProjectChangedHandle.IsValid())
	{
		if (UTAProjectSubsystem* ProjectSub = GetProjectSubsystem())
		{
			ProjectChangedHandle = ProjectSub->OnProjectChanged.AddUObject(this, &UTADashboardPanelWidget::HandleProjectChanged);
		}
	}
}

void UTADashboardPanelWidget::NativeDestruct()
{
	if (ProjectChangedHandle.IsValid())
	{
		if (UTAProjectSubsystem* ProjectSub = GetProjectSubsystem())
		{
			ProjectSub->OnProjectChanged.Remove(ProjectChangedHandle);
		}
		ProjectChangedHandle.Reset();
	}
	Super::NativeDestruct();
}

void UTADashboardPanelWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	// Event-driven: nothing happens per frame except the short slide.
	if (bAnimating)
	{
		AdvanceSlide(InDeltaTime);
	}
}

void UTADashboardPanelWidget::HandleProjectChanged(ETAChangeKind Kind)
{
	switch (Kind)
	{
	case ETAChangeKind::ProjectLoaded:
	case ETAChangeKind::ProjectRenamed:
	case ETAChangeKind::AiStructure:
	case ETAChangeKind::Components:
	case ETAChangeKind::Environment:
		break;
	default:
		return; // location, layers, facade, camera and explode do not change any dashboard number
	}
	if (bOpen)
	{
		RefreshNow();
	}
	else
	{
		bStale = true; // refreshed on the next OpenPanel
	}
}

void UTADashboardPanelWidget::OpenPanel()
{
	bOpen = true;
	RefreshNow();
	SetVisibility(ESlateVisibility::Visible);
	bAnimating = SlideAlpha < 1.f;
}

void UTADashboardPanelWidget::ClosePanel()
{
	bOpen = false;
	bAnimating = SlideAlpha > 0.f;
	if (!bAnimating)
	{
		SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UTADashboardPanelWidget::TogglePanel()
{
	bOpen ? ClosePanel() : OpenPanel();
}

void UTADashboardPanelWidget::AdvanceSlide(float DeltaSeconds)
{
	if (!bAnimating)
	{
		return;
	}
	const float Step = FMath::Max(0.f, DeltaSeconds) / SlideSeconds;
	SlideAlpha = bOpen ? FMath::Min(1.f, SlideAlpha + Step) : FMath::Max(0.f, SlideAlpha - Step);
	ApplySlide();
	if ((bOpen && SlideAlpha >= 1.f) || (!bOpen && SlideAlpha <= 0.f))
	{
		bAnimating = false;
		if (!bOpen)
		{
			SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

void UTADashboardPanelWidget::ApplySlide()
{
	const float Eased = SlideAlpha * SlideAlpha * (3.f - 2.f * SlideAlpha);
	// Fully out = the whole card plus its 12 px margin is past the right edge.
	SetRenderTranslation(FVector2D((1.f - Eased) * (PanelWidth + 24.f), 0.f));
}

void UTADashboardPanelWidget::RefreshNow()
{
	const UTAProjectSubsystem* ProjectSub = GetProjectSubsystem();
	Metrics = FTAProjectMetrics::Compute(ProjectSub ? ProjectSub->GetProject() : EmptyProject());
	++RefreshCount;
	bStale = false;

	auto SetValue = [this](const TCHAR* Key, const FString& Text)
	{
		if (const TObjectPtr<UTextBlock>* T = ValueTexts.Find(FName(Key)))
		{
			(*T)->SetText(FText::FromString(Text));
		}
	};

	if (ProjectNameText)
	{
		ProjectNameText->SetText(FText::FromString(Metrics.ProjectName));
	}

	const FTAStructureMetrics& S = Metrics.Structure;
	if (StructureBody)
	{
		StructureBody->SetVisibility(S.bHasStructure ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (StructureEmptyText)
	{
		StructureEmptyText->SetVisibility(S.bHasStructure ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	}
	if (S.bHasStructure)
	{
		SetValue(TEXT("form"), UTASpecValidator::FormToString(S.Form));
		SetValue(TEXT("towers"), FString::FromInt(S.TowerCount));
		SetValue(TEXT("floors"), FString::FromInt(S.Floors));
		SetValue(TEXT("height"), FTAProjectMetrics::FormatHeightM(S.HeightM));
		SetValue(TEXT("footprint"), FString::Printf(TEXT("%s × %s m (%s)"),
			*FTAProjectMetrics::FormatNumber(S.FootprintWidthM), *FTAProjectMetrics::FormatNumber(S.FootprintDepthM),
			*FTAProjectMetrics::FormatAreaM2(S.FootprintAreaM2)));
		SetValue(TEXT("gfa"), FTAProjectMetrics::FormatAreaM2(S.GfaM2));
		SetValue(TEXT("core"), FString::Printf(TEXT("%s · %s"),
			*FTAProjectMetrics::FormatPercent(S.CorePercent), *FTAProjectMetrics::FormatAreaM2(S.CoreAreaM2)));
	}

	const FTAComponentMetrics& C = Metrics.Components;
	SetValue(TEXT("components_total"), FString::FromInt(C.TotalCount));
	SetValue(TEXT("road_km"), FTAProjectMetrics::FormatLengthKm(C.RoadLengthKm));
	SetValue(TEXT("park_area"), FTAProjectMetrics::FormatAreaM2(C.ParkPlazaAreaM2));
	SetValue(TEXT("component_gfa"), FTAProjectMetrics::FormatAreaM2(C.ComponentGfaM2));
	SetValue(TEXT("time"), Metrics.Environment.TimeText);
	SetValue(TEXT("weather"), Metrics.Environment.WeatherName);

	RebuildDynamicRows();
}

void UTADashboardPanelWidget::RebuildDynamicRows()
{
	if (!WidgetTree || !BarsBox || !CountsBox)
	{
		return;
	}
	// --- Room-type bar chart (drawn with UMG: a coloured Border in a SizeBox whose width is the area's share) ---
	BarsBox->ClearChildren();
	BarLabels.Reset();
	BarValues.Reset();
	BarFills.Reset();
	const FTAStructureMetrics& S = Metrics.Structure;
	const double MaxArea = S.RoomAreas.Num() > 0 ? S.RoomAreas[0].AreaM2 : 0.0; // sorted largest first
	for (const FTARoomTypeArea& Row : S.RoomAreas)
	{
		UHorizontalBox* H = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());

		USizeBox* LabelBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		LabelBox->SetWidthOverride(72.f);
		UTextBlock* L = MakeText(NAME_None, UTAFloorPlanGenerator::GetRoomTypeName(Row.Type), true);
		LabelBox->SetContent(L);
		if (UHorizontalBoxSlot* RowSlot = H->AddChildToHorizontalBox(LabelBox))
		{
			RowSlot->SetVerticalAlignment(VAlign_Center);
		}

		USizeBox* Track = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Track->SetWidthOverride(BarMaxWidth);
		Track->SetHeightOverride(10.f);
		UHorizontalBox* TrackRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		Track->SetContent(TrackRow);
		const float Fraction = MaxArea > 0.0 ? static_cast<float>(Row.AreaM2 / MaxArea) : 0.f;
		USizeBox* Fill = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Fill->SetWidthOverride(FMath::Max(2.f, Fraction * BarMaxWidth));
		Fill->SetHeightOverride(10.f);
		UBorder* Bar = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		FLinearColor BarColour = UTAFloorPlanGenerator::GetRoomColor(Row.Type);
		BarColour.A = 1.f; // the plan colours are translucent; the chart wants solid bars
		Bar->SetBrushColor(BarColour);
		Fill->SetContent(Bar);
		TrackRow->AddChildToHorizontalBox(Fill);
		if (UHorizontalBoxSlot* RowSlot = H->AddChildToHorizontalBox(Track))
		{
			RowSlot->SetVerticalAlignment(VAlign_Center);
			RowSlot->SetPadding(FMargin(4.f, 0.f, 8.f, 0.f));
		}

		const double Share = S.RoomAreaTotalM2 > 0.0 ? (Row.AreaM2 / S.RoomAreaTotalM2) * 100.0 : 0.0;
		UTextBlock* V = MakeText(NAME_None, FString::Printf(TEXT("%s · %s"),
			*FTAProjectMetrics::FormatAreaM2(Row.AreaM2), *FTAProjectMetrics::FormatPercent(Share)), false);
		V->SetJustification(ETextJustify::Right);
		if (UHorizontalBoxSlot* RowSlot = H->AddChildToHorizontalBox(V))
		{
			RowSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			RowSlot->SetHorizontalAlignment(HAlign_Right);
			RowSlot->SetVerticalAlignment(VAlign_Center);
		}

		if (UVerticalBoxSlot* RowSlot = BarsBox->AddChildToVerticalBox(H))
		{
			RowSlot->SetPadding(FMargin(0.f, 2.f));
		}
		BarLabels.Add(L);
		BarValues.Add(V);
		BarFills.Add(Fill);
	}

	// --- Component counts: one row per type that has at least one component ---
	CountsBox->ClearChildren();
	CountRowLabels.Reset();
	CountRowValues.Reset();
	const FTAComponentMetrics& C = Metrics.Components;
	for (int32 i = 0; i < FTAComponentMetrics::TypeCount; ++i)
	{
		if (C.CountByType[i] <= 0)
		{
			continue;
		}
		UHorizontalBox* H = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UTextBlock* L = MakeText(NAME_None, FTAProjectMetrics::GetComponentTypeLabel(static_cast<ETAComponentType>(i)), true);
		if (UHorizontalBoxSlot* RowSlot = H->AddChildToHorizontalBox(L))
		{
			RowSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			RowSlot->SetVerticalAlignment(VAlign_Center);
			RowSlot->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f)); // indented under "Placed components"
		}
		UTextBlock* V = MakeText(NAME_None, FString::FromInt(C.CountByType[i]), false);
		V->SetJustification(ETextJustify::Right);
		if (UHorizontalBoxSlot* RowSlot = H->AddChildToHorizontalBox(V))
		{
			RowSlot->SetHorizontalAlignment(HAlign_Right);
			RowSlot->SetVerticalAlignment(VAlign_Center);
		}
		if (UVerticalBoxSlot* RowSlot = CountsBox->AddChildToVerticalBox(H))
		{
			RowSlot->SetPadding(FMargin(0.f, 1.f));
		}
		CountRowLabels.Add(L);
		CountRowValues.Add(V);
	}
	if (ComponentsEmptyText)
	{
		ComponentsEmptyText->SetVisibility(C.TotalCount == 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}

	UTAUITheme::ApplyTextStyles(WidgetTree);
}

void UTADashboardPanelWidget::OnCloseClicked()
{
	ClosePanel();
}

void UTADashboardPanelWidget::OnExportClicked()
{
	ExportSummary();
}

bool UTADashboardPanelWidget::ExportSummary()
{
	// Export exactly the numbers the panel shows, computed from the project as it is right now.
	RefreshNow();
	FString JsonPath;
	FString CsvPath;
	FString Error;
	const bool bOk = Metrics.Export(FDateTime::UtcNow(), JsonPath, CsvPath, Error, ExportDirOverride);

	if (bOk)
	{
		LastExportJsonPath = JsonPath;
		LastExportCsvPath = CsvPath;
		ExportStatus = FString::Printf(TEXT("Saved %s and %s in Saved/Exports"),
			*FPaths::GetCleanFilename(JsonPath), *FPaths::GetCleanFilename(CsvPath));
	}
	else
	{
		ExportStatus = FString::Printf(TEXT("Export failed: %s"), *Error);
	}
	if (ExportStatusText)
	{
		ExportStatusText->SetText(FText::FromString(ExportStatus));
		ExportStatusText->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>())
		{
			Toast->Show(bOk ? FString::Printf(TEXT("Summary exported (%s, %s)"), *FPaths::GetCleanFilename(JsonPath), *FPaths::GetCleanFilename(CsvPath))
				: ExportStatus, bOk ? ETAToastKind::Success : ETAToastKind::Error);
		}
	}
	return bOk;
}

const FString& UTADashboardPanelWidget::GetExportStatusText() const
{
	return ExportStatus;
}

// ---------------------------------------------------------------------------------------------
// Read-back for tests
// ---------------------------------------------------------------------------------------------

FString UTADashboardPanelWidget::GetValueText(const FName& Key) const
{
	const TObjectPtr<UTextBlock>* T = ValueTexts.Find(Key);
	return (T && *T) ? (*T)->GetText().ToString() : FString();
}

bool UTADashboardPanelWidget::IsStructureBodyVisible() const
{
	return StructureBody && StructureBody->GetVisibility() != ESlateVisibility::Collapsed;
}

bool UTADashboardPanelWidget::IsStructureEmptyStateVisible() const
{
	return StructureEmptyText && StructureEmptyText->GetVisibility() != ESlateVisibility::Collapsed;
}

bool UTADashboardPanelWidget::IsComponentsEmptyStateVisible() const
{
	return ComponentsEmptyText && ComponentsEmptyText->GetVisibility() != ESlateVisibility::Collapsed;
}

FString UTADashboardPanelWidget::GetBarLabel(int32 Index) const
{
	return BarLabels.IsValidIndex(Index) ? BarLabels[Index]->GetText().ToString() : FString();
}

FString UTADashboardPanelWidget::GetBarValueText(int32 Index) const
{
	return BarValues.IsValidIndex(Index) ? BarValues[Index]->GetText().ToString() : FString();
}

float UTADashboardPanelWidget::GetBarFillWidth(int32 Index) const
{
	return BarFills.IsValidIndex(Index) ? BarFills[Index]->GetWidthOverride() : -1.f;
}

FString UTADashboardPanelWidget::GetCountRowLabel(int32 Index) const
{
	return CountRowLabels.IsValidIndex(Index) ? CountRowLabels[Index]->GetText().ToString() : FString();
}

FString UTADashboardPanelWidget::GetCountRowValue(int32 Index) const
{
	return CountRowValues.IsValidIndex(Index) ? CountRowValues[Index]->GetText().ToString() : FString();
}
