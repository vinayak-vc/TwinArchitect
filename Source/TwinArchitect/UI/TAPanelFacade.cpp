#include "UI/TAPanelFacade.h"
#include "UI/TAGlassSkin.h"
#include "UI/TAUITheme.h"
#include "Blueprint/WidgetTree.h"
#include "Building/TABuildingService.h"
#include "Building/TAFacadeLibrary.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "TimerManager.h"

namespace TAFacadeUI
{
	static const FLinearColor Navy = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("1F2A44")));
	static const FLinearColor Muted = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("8A93A6")));
	static const FLinearColor DisabledFill = FLinearColor(0.06f, 0.08f, 0.13f, 1.f); // dark, so the muted label on a disabled control stays readable
	static constexpr int32 NumPresets = 10;
}

const TCHAR* UTAPanelFacade::HintText =
	TEXT("Build a structure, then pick a facade. Drag opacity, explode the stack — or click any floor in the scene to see its plan.");

FString UTAPanelFacade::GetPresetLabel(ETAFacadePreset Preset)
{
	return UTAFacadeLibrary::GetPresetData(Preset).DisplayName;
}

FString UTAPanelFacade::FormatPercent(float Value01)
{
	return FString::Printf(TEXT("%d%%"), FMath::RoundToInt(FMath::Clamp(Value01, 0.f, 1.f) * 100.f));
}

UTABuildingService* UTAPanelFacade::GetBuildingService() const
{
	UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UTABuildingService>() : nullptr;
}

TSharedRef<SWidget> UTAPanelFacade::RebuildWidget()
{
	BuildWidgetTree(); // no-op once built
	UTAUITheme::ApplyTextStyles(WidgetTree); // BT-63 theme text styles
	return Super::RebuildWidget();
}

void UTAPanelFacade::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildWidgetTree();
	UTAUITheme::ApplyTextStyles(WidgetTree); // BT-63 theme text styles
	BindService();
}

void UTAPanelFacade::NativeConstruct()
{
	Super::NativeConstruct();
	BindService();
}

void UTAPanelFacade::NativeDestruct()
{
	FlushPendingOpacity(); // never lose the last drag value
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(OpacityFlushTimer);
	}
	if (UTABuildingService* Svc = BoundService.Get())
	{
		Svc->OnBuildingViewChanged.Remove(ViewHandle);
	}
	ViewHandle.Reset();
	BoundService.Reset();
	Super::NativeDestruct();
}

void UTAPanelFacade::BindService()
{
	UTABuildingService* Svc = GetBuildingService();
	if (!Svc || BoundService.Get() == Svc)
	{
		return;
	}
	ViewHandle = Svc->OnBuildingViewChanged.AddUObject(this, &UTAPanelFacade::Refresh);
	BoundService = Svc;
	Refresh(); // project load / panel opened after a build: show the current state
}

UButton* UTAPanelFacade::MakeActionButton(const TCHAR* Name, TObjectPtr<UTextBlock>& OutLabel)
{
	UButton* Btn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), *(FString(Name) + TEXT("Btn")));
	OutLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *(FString(Name) + TEXT("Label")));
	OutLabel->SetJustification(ETextJustify::Center);
	Btn->SetContent(OutLabel);
	return Btn;
}

void UTAPanelFacade::BuildWidgetTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	const FLinearColor TextColor = GetTheme() ? GetTheme()->TextPrimary : TAFacadeUI::Navy;

	UVerticalBox* Root = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("FacadeRoot"));
	WidgetTree->RootWidget = Root;

	// Hint first: it stays readable while the controls below are disabled.
	HintLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("FacadeHint"));
	HintLabel->SetText(FText::FromString(HintText));
	HintLabel->SetAutoWrapText(true);
	HintLabel->SetWrapTextAt(300.f); // an explicit width: the row height is measured for the wrapped lines
	HintLabel->SetColorAndOpacity(FSlateColor(TAFacadeUI::Muted));
	if (UVerticalBoxSlot* S = Root->AddChildToVerticalBox(HintLabel))
	{
		S->SetPadding(FMargin(3.f, 0.f, 3.f, 6.f));
	}

	// 10 presets, 2 columns, enum order (Blue glass ... Charcoal panel).
	PresetGrid = WidgetTree->ConstructWidget<UUniformGridPanel>(UUniformGridPanel::StaticClass(), TEXT("FacadePresetGrid"));
	PresetGrid->SetSlotPadding(FMargin(3.f));
	Root->AddChildToVerticalBox(PresetGrid);
	PresetTiles.Reset();
	for (int32 i = 0; i < TAFacadeUI::NumPresets; ++i)
	{
		const ETAFacadePreset Preset = (ETAFacadePreset)i;
		const FTAFacadePresetData Data = UTAFacadeLibrary::GetPresetData(Preset);
		const FString Name = FString::Printf(TEXT("Facade%d"), i);

		FTAEnvTile Tile;
		Tile.Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), *(Name + TEXT("Btn")));
		Tile.Button->SetToolTipText(FText::FromString(Data.DisplayName));
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), *(Name + TEXT("Row")));
		Tile.Button->AddChild(Row);

		// Swatch: an untextured image draws a solid box in its tint.
		Tile.Icon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), *(Name + TEXT("Swatch")));
		Tile.Icon->SetColorAndOpacity(Data.BaseColor);
		Tile.Icon->SetDesiredSizeOverride(FVector2D(16.f, 16.f));
		if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(Tile.Icon))
		{
			S->SetVerticalAlignment(VAlign_Center);
			S->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
		}
		Tile.Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *(Name + TEXT("Label")));
		Tile.Label->SetText(FText::FromString(Data.DisplayName));
		if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(Tile.Label))
		{
			S->SetVerticalAlignment(VAlign_Center);
		}
		if (UUniformGridSlot* GS = PresetGrid->AddChildToUniformGrid(Tile.Button, i / UTAUITheme::TileGridColumns, i % UTAUITheme::TileGridColumns))
		{
			GS->SetHorizontalAlignment(HAlign_Fill);
			GS->SetVerticalAlignment(VAlign_Fill);
		}
		PresetTiles.Add(Tile);
	}
	PresetTiles[0].Button->OnClicked.AddDynamic(this, &UTAPanelFacade::OnBlueGlassClicked);
	PresetTiles[1].Button->OnClicked.AddDynamic(this, &UTAPanelFacade::OnSilverGlassClicked);
	PresetTiles[2].Button->OnClicked.AddDynamic(this, &UTAPanelFacade::OnGreenGlassClicked);
	PresetTiles[3].Button->OnClicked.AddDynamic(this, &UTAPanelFacade::OnBronzeGlassClicked);
	PresetTiles[4].Button->OnClicked.AddDynamic(this, &UTAPanelFacade::OnSmokeGlassClicked);
	PresetTiles[5].Button->OnClicked.AddDynamic(this, &UTAPanelFacade::OnWhiteConcreteClicked);
	PresetTiles[6].Button->OnClicked.AddDynamic(this, &UTAPanelFacade::OnGreyStoneClicked);
	PresetTiles[7].Button->OnClicked.AddDynamic(this, &UTAPanelFacade::OnChampagneMetalClicked);
	PresetTiles[8].Button->OnClicked.AddDynamic(this, &UTAPanelFacade::OnTerracottaClicked);
	PresetTiles[9].Button->OnClicked.AddDynamic(this, &UTAPanelFacade::OnCharcoalPanelClicked);

	// "Opacity" [slider] 100%
	UHorizontalBox* OpacityRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("FacadeOpacityRow"));
	if (UVerticalBoxSlot* S = Root->AddChildToVerticalBox(OpacityRow))
	{
		S->SetPadding(FMargin(3.f, 8.f, 3.f, 0.f));
	}
	UTextBlock* OpacityTitle = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("FacadeOpacityTitle"));
	OpacityTitle->SetText(FText::FromString(TEXT("Opacity")));
	OpacityTitle->SetColorAndOpacity(FSlateColor(TextColor));
	if (UHorizontalBoxSlot* S = OpacityRow->AddChildToHorizontalBox(OpacityTitle))
	{
		S->SetVerticalAlignment(VAlign_Center);
		S->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
	}
	OpacitySlider = WidgetTree->ConstructWidget<USlider>(USlider::StaticClass(), TEXT("FacadeOpacitySlider"));
	OpacitySlider->SetMinValue(0.f);
	OpacitySlider->SetMaxValue(1.f);
	OpacitySlider->SetStepSize(0.01f);
	OpacitySlider->SetValue(1.f);
	OpacitySlider->OnValueChanged.AddDynamic(this, &UTAPanelFacade::OnOpacityChanged);
	OpacitySlider->OnMouseCaptureEnd.AddDynamic(this, &UTAPanelFacade::OnOpacityCaptureEnd);
	OpacitySlider->OnControllerCaptureEnd.AddDynamic(this, &UTAPanelFacade::OnOpacityCaptureEnd);
	if (UHorizontalBoxSlot* S = OpacityRow->AddChildToHorizontalBox(OpacitySlider))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetVerticalAlignment(VAlign_Center);
	}
	OpacityLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("FacadeOpacityValue"));
	OpacityLabel->SetText(FText::FromString(FormatPercent(1.f)));
	OpacityLabel->SetColorAndOpacity(FSlateColor(TextColor));
	if (UHorizontalBoxSlot* S = OpacityRow->AddChildToHorizontalBox(OpacityLabel))
	{
		S->SetVerticalAlignment(VAlign_Center);
		S->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
	}

	// Explode + surroundings
	ExplodeButton = MakeActionButton(TEXT("FacadeExplode"), ExplodeLabel);
	ExplodeButton->OnClicked.AddDynamic(this, &UTAPanelFacade::OnExplodeClicked);
	if (UVerticalBoxSlot* S = Root->AddChildToVerticalBox(ExplodeButton))
	{
		S->SetPadding(FMargin(3.f, 8.f, 3.f, 0.f));
	}
	SurroundingsButton = MakeActionButton(TEXT("FacadeSurroundings"), SurroundingsLabel);
	SurroundingsButton->OnClicked.AddDynamic(this, &UTAPanelFacade::OnSurroundingsClicked);
	if (UVerticalBoxSlot* S = Root->AddChildToVerticalBox(SurroundingsButton))
	{
		S->SetPadding(FMargin(3.f, 4.f, 3.f, 0.f));
	}
	Refresh();
}

void UTAPanelFacade::Refresh()
{
	const UTABuildingService* Svc = BoundService.Get() ? BoundService.Get() : GetBuildingService();
	bControlsEnabled = Svc && Svc->HasActiveBuilding();
	bHasSelection = bControlsEnabled;
	if (bControlsEnabled)
	{
		SelectedPreset = Svc->GetFacadePreset(); // spec.facade after a build (static twin: Silver glass)
	}

	const FLinearColor TextColor = GetTheme() ? GetTheme()->TextPrimary : TAFacadeUI::Navy;
	for (int32 i = 0; i < PresetTiles.Num(); ++i)
	{
		TAEnvUI::StyleTile(PresetTiles[i], bHasSelection && i == (int32)SelectedPreset, GetTheme());
		if (PresetTiles[i].Button)
		{
			PresetTiles[i].Button->SetIsEnabled(bControlsEnabled);
			if (!bControlsEnabled)
			{
				PresetTiles[i].Button->SetBackgroundColor(TAFacadeUI::DisabledFill);
			}
		}
	}

	{
		TGuardValue<bool> Guard(bUpdatingUI, true);
		// Keep the thumb where the user is dragging; otherwise show the saved value.
		const float Value = bOpacityPending ? PendingOpacity : (bControlsEnabled ? Svc->GetBuildingOpacity() : 1.f);
		if (OpacitySlider)
		{
			OpacitySlider->SetValue(Value);
			OpacitySlider->SetIsEnabled(bControlsEnabled);
		}
		if (OpacityLabel)
		{
			OpacityLabel->SetText(FText::FromString(FormatPercent(Value)));
		}
	}

	const bool bExploded = Svc && Svc->IsExploded();
	const bool bHidden = Svc && Svc->AreSurroundingsHidden();
	for (UButton* Btn : { ExplodeButton.Get(), SurroundingsButton.Get() })
	{
		if (Btn)
		{
			Btn->SetIsEnabled(bControlsEnabled);
			Btn->SetBackgroundColor(bControlsEnabled ? FTAGlassSkin::IdleFill() : TAFacadeUI::DisabledFill);
		}
	}
	if (ExplodeLabel)
	{
		ExplodeLabel->SetText(FText::FromString(UTABuildingService::GetExplodeButtonLabel(bExploded)));
		ExplodeLabel->SetColorAndOpacity(FSlateColor(bControlsEnabled ? TextColor : TAFacadeUI::Muted));
	}
	if (SurroundingsLabel)
	{
		SurroundingsLabel->SetText(FText::FromString(UTABuildingService::GetSurroundingsButtonLabel(bHidden)));
		SurroundingsLabel->SetColorAndOpacity(FSlateColor(bControlsEnabled ? TextColor : TAFacadeUI::Muted));
	}
}

void UTAPanelFacade::ClickPreset(ETAFacadePreset Preset)
{
	UTABuildingService* Svc = GetBuildingService();
	if (!Svc || !Svc->HasActiveBuilding())
	{
		return; // disabled without a structure
	}
	Svc->SetFacadePreset(Preset); // applies at once, saves, broadcasts -> Refresh
}

void UTAPanelFacade::DragOpacityTo(float Value01)
{
	UTABuildingService* Svc = GetBuildingService();
	if (!Svc || !Svc->HasActiveBuilding())
	{
		return;
	}
	PendingOpacity = FMath::Clamp(Value01, 0.f, 1.f);
	bOpacityPending = true;
	if (OpacityLabel)
	{
		OpacityLabel->SetText(FText::FromString(FormatPercent(PendingOpacity))); // label is live even when throttled
	}

	const double Now = FPlatformTime::Seconds();
	if (ShouldApplyNow(LastOpacityApplySec, Now))
	{
		FlushPendingOpacity();
		return;
	}
	// Throttled: make sure the last value lands even if the drag stops here.
	UWorld* World = GetWorld();
	if (World && !World->GetTimerManager().IsTimerActive(OpacityFlushTimer))
	{
		const float Delay = FMath::Max(0.001f, (float)(OpacityApplyIntervalSec - (Now - LastOpacityApplySec)));
		World->GetTimerManager().SetTimer(OpacityFlushTimer, this, &UTAPanelFacade::FlushPendingOpacity, Delay, false);
	}
}

void UTAPanelFacade::FlushPendingOpacity()
{
	if (!bOpacityPending)
	{
		return;
	}
	bOpacityPending = false;
	LastOpacityApplySec = FPlatformTime::Seconds();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(OpacityFlushTimer);
	}
	if (UTABuildingService* Svc = GetBuildingService())
	{
		Svc->SetBuildingOpacity(PendingOpacity); // material + project (dirty); broadcasts -> Refresh
	}
}

void UTAPanelFacade::ClickExplode()
{
	if (UTABuildingService* Svc = GetBuildingService())
	{
		if (Svc->HasActiveBuilding())
		{
			Svc->ToggleExploded();
		}
	}
}

void UTAPanelFacade::ClickSurroundings()
{
	if (UTABuildingService* Svc = GetBuildingService())
	{
		if (Svc->HasActiveBuilding())
		{
			Svc->ToggleSurroundingsHidden();
		}
	}
}

void UTAPanelFacade::OnOpacityChanged(float Value)
{
	if (!bUpdatingUI)
	{
		DragOpacityTo(Value);
	}
}

void UTAPanelFacade::OnOpacityCaptureEnd() { FlushPendingOpacity(); }
void UTAPanelFacade::OnExplodeClicked()      { ClickExplode(); }
void UTAPanelFacade::OnSurroundingsClicked() { ClickSurroundings(); }

void UTAPanelFacade::OnBlueGlassClicked()      { ClickPreset(ETAFacadePreset::BlueGlass); }
void UTAPanelFacade::OnSilverGlassClicked()    { ClickPreset(ETAFacadePreset::SilverGlass); }
void UTAPanelFacade::OnGreenGlassClicked()     { ClickPreset(ETAFacadePreset::GreenGlass); }
void UTAPanelFacade::OnBronzeGlassClicked()    { ClickPreset(ETAFacadePreset::BronzeGlass); }
void UTAPanelFacade::OnSmokeGlassClicked()     { ClickPreset(ETAFacadePreset::SmokeGlass); }
void UTAPanelFacade::OnWhiteConcreteClicked()  { ClickPreset(ETAFacadePreset::WhiteConcrete); }
void UTAPanelFacade::OnGreyStoneClicked()      { ClickPreset(ETAFacadePreset::GreyStone); }
void UTAPanelFacade::OnChampagneMetalClicked() { ClickPreset(ETAFacadePreset::ChampagneMetal); }
void UTAPanelFacade::OnTerracottaClicked()     { ClickPreset(ETAFacadePreset::Terracotta); }
void UTAPanelFacade::OnCharcoalPanelClicked()  { ClickPreset(ETAFacadePreset::CharcoalPanel); }

bool UTAPanelFacade::GetSelectedPreset(ETAFacadePreset& OutPreset) const
{
	OutPreset = SelectedPreset;
	return bHasSelection;
}

float UTAPanelFacade::GetSliderValue() const
{
	return OpacitySlider ? OpacitySlider->GetValue() : 0.f;
}

FString UTAPanelFacade::GetOpacityLabel() const
{
	return OpacityLabel ? OpacityLabel->GetText().ToString() : FString();
}

FString UTAPanelFacade::GetExplodeLabel() const
{
	return ExplodeLabel ? ExplodeLabel->GetText().ToString() : FString();
}

FString UTAPanelFacade::GetSurroundingsLabel() const
{
	return SurroundingsLabel ? SurroundingsLabel->GetText().ToString() : FString();
}

FString UTAPanelFacade::GetHint() const
{
	return HintLabel ? HintLabel->GetText().ToString() : FString();
}

FLinearColor UTAPanelFacade::GetSwatchColor(ETAFacadePreset Preset) const
{
	const int32 i = (int32)Preset;
	return PresetTiles.IsValidIndex(i) && PresetTiles[i].Icon ? PresetTiles[i].Icon->GetColorAndOpacity() : FLinearColor::Transparent;
}
