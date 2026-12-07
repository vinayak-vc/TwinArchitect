#include "UI/TAPanelLayers.h"
#include "Core/TAProjectSubsystem.h"
#include "UI/TAFilePicker.h"
#include "UI/TAToastSubsystem.h"
#include "UI/TAUITheme.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

void UTALayerToggleHandler::HandleCheckChanged(bool bIsChecked)
{
	if (Owner.IsValid())
	{
		Owner->SetLayerVisibleFromUI(Layer, bIsChecked);
	}
}

void UTARoadSwatchHandler::HandleClicked()
{
	if (Owner.IsValid())
	{
		Owner->SetRoadColorFromUI(Color);
	}
}

TSharedRef<SWidget> UTAPanelLayers::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildTree();
		UTAUITheme::ApplyPoppinsToWidgetTree(WidgetTree, 13);
	}
	return Super::RebuildWidget();
}

void UTAPanelLayers::BuildTree()
{
	RootBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("LayersRootBox"));
	WidgetTree->RootWidget = RootBox;

	struct FLayerRowDef
	{
		ETALayer Layer;
		const TCHAR* Label;
		bool bDefaultOn;
	};

	const FLayerRowDef Rows[] = {
		{ ETALayer::Satellite,      TEXT("Satellite imagery"), true },
		{ ETALayer::Buildings3D,    TEXT("3D buildings"),      false },
		{ ETALayer::RoadNetwork,    TEXT("Road network"),      true },
		{ ETALayer::UploadedRoads,  TEXT("Uploaded roads"),    true }, // BT-47: own row under Road network
		{ ETALayer::TrafficSignals, TEXT("Traffic signals"),   true },
		{ ETALayer::StreetLights,   TEXT("Street lights"),     true },
		{ ETALayer::PowerGrid,      TEXT("Power grid"),        true },
		{ ETALayer::MyComponents,   TEXT("My components"),     true },
	};

	LayerCheckBoxes.Reset();
	ToggleHandlers.Reset();
	SwatchHandlers.Reset();
	SwatchButtons.Reset();

	for (const FLayerRowDef& Def : Rows)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UCheckBox* CB = WidgetTree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass());
		CB->SetIsChecked(Def.bDefaultOn); // replaced by SyncFromProject() on construct

		UTALayerToggleHandler* Handler = NewObject<UTALayerToggleHandler>(this);
		Handler->Layer = Def.Layer;
		Handler->Owner = this;
		CB->OnCheckStateChanged.AddDynamic(Handler, &UTALayerToggleHandler::HandleCheckChanged);
		ToggleHandlers.Add(Handler);
		LayerCheckBoxes.Add(Def.Layer, CB);

		if (UHorizontalBoxSlot* CbSlot = Row->AddChildToHorizontalBox(CB))
		{
			CbSlot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
			CbSlot->SetVerticalAlignment(VAlign_Center);
		}

		UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Label->SetText(FText::FromString(Def.Label));
		Label->SetColorAndOpacity(FSlateColor(FLinearColor(0.12f, 0.16f, 0.27f, 1.f)));
		if (UHorizontalBoxSlot* TxtSlot = Row->AddChildToHorizontalBox(Label))
		{
			TxtSlot->SetVerticalAlignment(VAlign_Center);
		}

		const bool bUploadedRow = Def.Layer == ETALayer::UploadedRoads;
		if (UVerticalBoxSlot* RowSlot = RootBox->AddChildToVerticalBox(Row))
		{
			RowSlot->SetPadding(bUploadedRow ? FMargin(20.f, 4.f, 0.f, 4.f) : FMargin(0.f, 4.f));
		}
		if (bUploadedRow)
		{
			// Only shown once the project has an uploaded roads file (UpdateUploadedRoadsRow).
			UploadedRoadsRow = Row;
			Row->SetVisibility(ESlateVisibility::Collapsed);
		}

		if (Def.Layer == ETALayer::RoadNetwork)
		{
			UVerticalBox* RoadSub = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
			if (UVerticalBoxSlot* SubSlot = RootBox->AddChildToVerticalBox(RoadSub))
			{
				SubSlot->SetPadding(FMargin(20.f, 2.f, 0.f, 6.f));
			}

			UTextBlock* ColorLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			ColorLabel->SetText(FText::FromString(TEXT("Road colour")));
			ColorLabel->SetColorAndOpacity(FSlateColor(FLinearColor(0.62f, 0.68f, 0.78f, 1.f)));
			RoadSub->AddChildToVerticalBox(ColorLabel);

			UHorizontalBox* SwatchRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			RoadSub->AddChildToVerticalBox(SwatchRow);

			const TArray<FLinearColor> Swatches = UTAGeoSubsystem::GetRoadColorSwatches();
			for (const FLinearColor& C : Swatches)
			{
				UButton* SwatchBtn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
				SwatchBtn->SetBackgroundColor(C);
				UTARoadSwatchHandler* SH = NewObject<UTARoadSwatchHandler>(this);
				SH->Color = C;
				SH->Owner = this;
				SwatchBtn->OnClicked.AddDynamic(SH, &UTARoadSwatchHandler::HandleClicked);
				SwatchHandlers.Add(SH);
				SwatchButtons.Add(SwatchBtn);
				if (UHorizontalBoxSlot* SSlot = SwatchRow->AddChildToHorizontalBox(SwatchBtn))
				{
					SSlot->SetPadding(FMargin(0.f, 2.f, 4.f, 2.f));
				}
			}

			ResetRoadColorButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ResetRoadColorButton"));
			UTextBlock* ResetTxt = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			ResetTxt->SetText(FText::FromString(TEXT("Reset")));
			ResetTxt->SetColorAndOpacity(FSlateColor(FLinearColor(0.12f, 0.16f, 0.27f, 1.f)));
			ResetRoadColorButton->SetContent(ResetTxt);
			ResetRoadColorButton->OnClicked.AddDynamic(this, &UTAPanelLayers::OnResetRoadColorClicked);
			SwatchRow->AddChildToHorizontalBox(ResetRoadColorButton);

			UploadRoadsButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("UploadRoadsButton"));
			UTextBlock* UploadTxt = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			UploadTxt->SetText(FText::FromString(TEXT("Upload roads (GeoJSON)")));
			UploadTxt->SetColorAndOpacity(FSlateColor(FLinearColor(0.12f, 0.16f, 0.27f, 1.f)));
			UploadRoadsButton->SetContent(UploadTxt);
			UploadRoadsButton->OnClicked.AddDynamic(this, &UTAPanelLayers::OnUploadRoadsClicked);
			UploadRoadsButton->SetToolTipText(FText::FromString(TEXT("Import your own road lines: .geojson or .json, WGS84 (EPSG:4326), up to 50 MB.")));
			if (UVerticalBoxSlot* UpSlot = RoadSub->AddChildToVerticalBox(UploadRoadsButton))
			{
				UpSlot->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
			}
		}
	}

	// BT-48: start from the saved-project defaults (NativeConstruct re-syncs from the open project).
	SyncFromState(FTALayerState());
}

void UTAPanelLayers::SetLayerVisibleFromUI(ETALayer Layer, bool bVisible)
{
	if (UWorld* World = GetWorld())
	{
		if (UTAGeoSubsystem* Geo = World->GetSubsystem<UTAGeoSubsystem>())
		{
			Geo->SetLayerVisible(Layer, bVisible);
		}
	}
}

void UTAPanelLayers::SetRoadColorFromUI(const FLinearColor& Color)
{
	if (UWorld* World = GetWorld())
	{
		if (UTAGeoSubsystem* Geo = World->GetSubsystem<UTAGeoSubsystem>())
		{
			Geo->SetRoadColor(Color);
		}
	}
}

void UTAPanelLayers::OnResetRoadColorClicked()
{
	const TArray<FLinearColor> Swatches = UTAGeoSubsystem::GetRoadColorSwatches();
	SetRoadColorFromUI(Swatches.Num() > 0 ? Swatches[0] : FLinearColor(0.96f, 0.62f, 0.04f, 1.f));
}

void UTAPanelLayers::OnUploadRoadsClicked()
{
	FString Path;
	const ETAFilePickResult Result = TAFilePicker::PickFile(
		TEXT("Select roads GeoJSON"), TEXT("GeoJSON (*.geojson;*.json)|*.geojson;*.json"), Path);
	if (Result == ETAFilePickResult::Picked)
	{
		ImportRoadsFromPath(Path);
	}
	else if (Result == ETAFilePickResult::Unavailable)
	{
		if (UWorld* World = GetWorld())
		{
			if (UGameInstance* GI = World->GetGameInstance())
			{
				if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>())
				{
					Toast->Show(TEXT("This build has no file dialog, so roads cannot be uploaded."), ETAToastKind::Warning, 4.0f);
				}
			}
		}
	}
	// Cancelled: nothing to do.
}

void UTAPanelLayers::ImportRoadsFromPath(const FString& Path)
{
	if (UWorld* World = GetWorld())
	{
		if (UTAGeoSubsystem* Geo = World->GetSubsystem<UTAGeoSubsystem>())
		{
			Geo->ImportUploadedRoads(Path);
		}
	}
}

bool UTAPanelLayers::IsUploadedRoadsRowVisible() const
{
	return UploadedRoadsRow && UploadedRoadsRow->GetVisibility() != ESlateVisibility::Collapsed && UploadedRoadsRow->GetVisibility() != ESlateVisibility::Hidden;
}

void UTAPanelLayers::UpdateUploadedRoadsRow(const FString& UploadedRoadsPath)
{
	if (UploadedRoadsRow)
	{
		UploadedRoadsRow->SetVisibility(UploadedRoadsPath.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	}
}

void UTAPanelLayers::NativeConstruct()
{
	Super::NativeConstruct();
	UTAProjectSubsystem* ProjectSub = GetProjectSubsystem();
	if (ProjectSub && !ProjectChangedHandle.IsValid())
	{
		ProjectChangedHandle = ProjectSub->OnProjectChanged.AddUObject(this, &UTAPanelLayers::HandleProjectChanged);
	}
	SyncFromProject();
}

void UTAPanelLayers::NativeDestruct()
{
	if (UTAProjectSubsystem* ProjectSub = GetProjectSubsystem())
	{
		ProjectSub->OnProjectChanged.Remove(ProjectChangedHandle);
	}
	ProjectChangedHandle.Reset();
	Super::NativeDestruct();
}

void UTAPanelLayers::HandleProjectChanged(ETAChangeKind Kind)
{
	if (Kind == ETAChangeKind::Layers || Kind == ETAChangeKind::ProjectLoaded)
	{
		SyncFromProject();
	}
}

void UTAPanelLayers::SyncFromProject()
{
	if (const UTAProjectSubsystem* ProjectSub = GetProjectSubsystem())
	{
		SyncFromState(ProjectSub->GetProject().Layers);
		UpdateUploadedRoadsRow(ProjectSub->GetProject().UploadedRoadsPath);
	}
}

void UTAPanelLayers::SyncFromState(const FTALayerState& State)
{
	for (const TPair<ETALayer, TObjectPtr<UCheckBox>>& Pair : LayerCheckBoxes)
	{
		if (Pair.Value)
		{
			// SetIsChecked does not broadcast OnCheckStateChanged, so syncing never writes the project back.
			Pair.Value->SetIsChecked(UTAGeoSubsystem::GetLayerFromState(State, Pair.Key));
		}
	}

	// Dim the swatches that do not match the saved road colour.
	const TArray<FLinearColor> Swatches = UTAGeoSubsystem::GetRoadColorSwatches();
	SelectedSwatch = INDEX_NONE;
	for (int32 i = 0; i < Swatches.Num(); ++i)
	{
		if (Swatches[i].Equals(State.RoadColour, 0.01f))
		{
			SelectedSwatch = i;
		}
	}
	for (int32 i = 0; i < SwatchButtons.Num(); ++i)
	{
		if (UButton* Btn = SwatchButtons[i])
		{
			Btn->SetRenderOpacity(SelectedSwatch == INDEX_NONE || SelectedSwatch == i ? 1.f : 0.55f);
		}
	}
}
