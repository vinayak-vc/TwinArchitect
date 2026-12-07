#include "UI/TAPanelEnvironment.h"
#include "UI/TAGlassSkin.h"
#include "UI/TAUITheme.h"
#include "Blueprint/WidgetTree.h"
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
#include "Engine/Texture2D.h"
#include "Engine/World.h"

namespace TAEnvUI
{
	static const FLinearColor Navy = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("1F2A44")));
	static const FLinearColor AccentDefault = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("5D5FEF")));

	FTAEnvTile MakeTile(UWidgetTree* Tree, const FString& Name, const FString& Label, const TCHAR* IconPath)
	{
		FTAEnvTile Tile;
		Tile.Button = Tree->ConstructWidget<UButton>(UButton::StaticClass(), *(Name + TEXT("Btn")));
		Tile.Button->SetToolTipText(FText::FromString(Label));

		UHorizontalBox* Row = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), *(Name + TEXT("Row")));
		Tile.Button->AddChild(Row);

		Tile.Icon = Tree->ConstructWidget<UImage>(UImage::StaticClass(), *(Name + TEXT("Icon")));
		if (UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, IconPath))
		{
			Tile.Icon->SetBrushFromTexture(Tex);
		}
		else
		{
			Tile.Icon->SetVisibility(ESlateVisibility::Collapsed);
		}
		Tile.Icon->SetDesiredSizeOverride(FVector2D(18.f, 18.f));
		if (UHorizontalBoxSlot* IconSlot = Row->AddChildToHorizontalBox(Tile.Icon))
		{
			IconSlot->SetVerticalAlignment(VAlign_Center);
			IconSlot->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
		}

		Tile.Label = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *(Name + TEXT("Label")));
		Tile.Label->SetText(FText::FromString(Label));
		Tile.Label->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		if (UHorizontalBoxSlot* TextSlot = Row->AddChildToHorizontalBox(Tile.Label))
		{
			TextSlot->SetVerticalAlignment(VAlign_Center);
			TextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		}
		return Tile;
	}

	void StyleTile(const FTAEnvTile& Tile, bool bActive, const UTAUITheme* Theme)
	{
		if (!Tile.Button)
		{
			return;
		}
		const FLinearColor Accent = Theme ? Theme->Accent : AccentDefault;
		const FLinearColor Text = Theme ? Theme->TextPrimary : Navy;
		// Active = light accent tint (SunPosActivate look) with accent text; the navy line icons stay readable on it.
		const FLinearColor ActiveFill = FMath::Lerp(FLinearColor::White, Accent, 0.18f);
		Tile.Button->SetBackgroundColor(bActive ? (UTAUITheme::IsGlassMode() ? FTAGlassSkin::SelectedFill(Accent) : ActiveFill) : FTAGlassSkin::IdleFill());
		if (Tile.Label)
		{
			Tile.Label->SetColorAndOpacity(FSlateColor(UTAUITheme::IsGlassMode() ? FLinearColor::White : (bActive ? Accent : Text)));
		}
	}

	static void AddToGrid(UUniformGridPanel* Grid, UWidget* W, int32 Row, int32 Col)
	{
		if (UUniformGridSlot* S = Grid->AddChildToUniformGrid(W, Row, Col))
		{
			S->SetHorizontalAlignment(HAlign_Fill);
			S->SetVerticalAlignment(VAlign_Fill);
		}
	}
}

// ===========================================================================
// Time of day
// ===========================================================================

FString UTAPanelTimeOfDay::FormatHHMM(float Hours)
{
	const int32 TotalMin = FMath::Clamp(FMath::RoundToInt(FMath::Clamp(Hours, 0.f, 24.f) * 60.f), 0, 24 * 60);
	return FString::Printf(TEXT("%02d:%02d"), TotalMin / 60, TotalMin % 60);
}

float UTAPanelTimeOfDay::SnapToStep(float Hours)
{
	return FMath::Clamp(FMath::RoundToFloat(Hours / SliderStepHours) * SliderStepHours, 0.f, 24.f);
}

bool UTAPanelTimeOfDay::PresetForHours(float Hours, ETATimePreset& OutPreset)
{
	for (ETATimePreset P : { ETATimePreset::Morning, ETATimePreset::Afternoon, ETATimePreset::Evening, ETATimePreset::Night })
	{
		if (FMath::Abs(UTAEnvironmentService::GetPresetHours(P) - Hours) < 0.5f / 60.f)
		{
			OutPreset = P;
			return true;
		}
	}
	return false;
}

UTAEnvironmentService* UTAPanelTimeOfDay::GetEnvironment() const
{
	UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UTAEnvironmentService>() : nullptr;
}

TSharedRef<SWidget> UTAPanelTimeOfDay::RebuildWidget()
{
	BuildWidgetTree(); // no-op once built
	UTAUITheme::ApplyTextStyles(WidgetTree); // BT-63 theme text styles
	return Super::RebuildWidget();
}

void UTAPanelTimeOfDay::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildWidgetTree();
	UTAUITheme::ApplyTextStyles(WidgetTree); // BT-63 theme text styles
	BindService();
}

void UTAPanelTimeOfDay::NativeConstruct()
{
	Super::NativeConstruct();
	BindService();
}

void UTAPanelTimeOfDay::NativeDestruct()
{
	if (UTAEnvironmentService* Env = BoundService.Get())
	{
		Env->OnTimeOfDayChanged.Remove(TimeHandle);
	}
	TimeHandle.Reset();
	BoundService.Reset();
	Super::NativeDestruct();
}

void UTAPanelTimeOfDay::BindService()
{
	UTAEnvironmentService* Env = GetEnvironment();
	if (!Env || BoundService.Get() == Env)
	{
		return;
	}
	TimeHandle = Env->OnTimeOfDayChanged.AddUObject(this, &UTAPanelTimeOfDay::HandleTimeChanged);
	BoundService = Env;
	RefreshFromHours(Env->GetTimeOfDay()); // project load: show the restored time
}

void UTAPanelTimeOfDay::BuildWidgetTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	UVerticalBox* Root = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("TimeOfDayRoot"));
	WidgetTree->RootWidget = Root;

	UUniformGridPanel* Grid = WidgetTree->ConstructWidget<UUniformGridPanel>(UUniformGridPanel::StaticClass(), TEXT("TimePresetGrid"));
	Grid->SetSlotPadding(FMargin(3.f));
	Root->AddChildToVerticalBox(Grid);

	struct FDef { const TCHAR* Name; const TCHAR* Label; const TCHAR* Icon; int32 Row; int32 Col; };
	static const FDef Defs[4] = {
		{ TEXT("Morning"),   TEXT("Morning"),   TEXT("/Game/UI/Textures/Icons/T_UI_Icon_TimeSunrise.T_UI_Icon_TimeSunrise"), 0, 0 },
		{ TEXT("Afternoon"), TEXT("Afternoon"), TEXT("/Game/UI/Textures/Icons/T_UI_Icon_TimeNoon.T_UI_Icon_TimeNoon"),       0, 1 },
		{ TEXT("Evening"),   TEXT("Evening"),   TEXT("/Game/UI/Textures/Icons/T_UI_Icon_TimeSunrise.T_UI_Icon_TimeSunrise"), 1, 0 },
		{ TEXT("Night"),     TEXT("Night"),     TEXT("/Game/UI/Textures/Icons/T_UI_Icon_TimeNight.T_UI_Icon_TimeNight"),     1, 1 },
	};
	PresetTiles.Reset();
	for (const FDef& D : Defs)
	{
		FTAEnvTile Tile = TAEnvUI::MakeTile(WidgetTree, FString(TEXT("Time")) + D.Name, D.Label, D.Icon);
		TAEnvUI::AddToGrid(Grid, Tile.Button, D.Row, D.Col);
		PresetTiles.Add(Tile);
	}
	PresetTiles[(int32)ETATimePreset::Morning].Button->OnClicked.AddDynamic(this, &UTAPanelTimeOfDay::OnMorningClicked);
	PresetTiles[(int32)ETATimePreset::Afternoon].Button->OnClicked.AddDynamic(this, &UTAPanelTimeOfDay::OnAfternoonClicked);
	PresetTiles[(int32)ETATimePreset::Evening].Button->OnClicked.AddDynamic(this, &UTAPanelTimeOfDay::OnEveningClicked);
	PresetTiles[(int32)ETATimePreset::Night].Button->OnClicked.AddDynamic(this, &UTAPanelTimeOfDay::OnNightClicked);

	UHorizontalBox* SliderRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("TimeSliderRow"));
	if (UVerticalBoxSlot* RowSlot = Root->AddChildToVerticalBox(SliderRow))
	{
		RowSlot->SetPadding(FMargin(3.f, 8.f, 3.f, 0.f));
	}
	TimeSlider = WidgetTree->ConstructWidget<USlider>(USlider::StaticClass(), TEXT("TimeSlider"));
	TimeSlider->SetMinValue(0.f);
	TimeSlider->SetMaxValue(24.f);
	TimeSlider->SetStepSize(SliderStepHours);
	TimeSlider->SetValue(15.f);
	TimeSlider->OnValueChanged.AddDynamic(this, &UTAPanelTimeOfDay::OnSliderChanged);
	if (UHorizontalBoxSlot* S = SliderRow->AddChildToHorizontalBox(TimeSlider))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetVerticalAlignment(VAlign_Center);
	}
	TimeLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TimeLabel"));
	TimeLabel->SetText(FText::FromString(FormatHHMM(15.f)));
	TimeLabel->SetColorAndOpacity(FSlateColor(GetTheme() ? GetTheme()->TextPrimary : TAEnvUI::Navy));
	if (UHorizontalBoxSlot* S = SliderRow->AddChildToHorizontalBox(TimeLabel))
	{
		S->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
		S->SetVerticalAlignment(VAlign_Center);
	}
	RefreshFromHours(15.f);
}

void UTAPanelTimeOfDay::ClickPreset(ETATimePreset Preset)
{
	// Highlight at once; the service animates the clock over 1.5 s and the slider follows its events.
	bHasActivePreset = true;
	ActivePreset = Preset;
	for (int32 i = 0; i < PresetTiles.Num(); ++i)
	{
		TAEnvUI::StyleTile(PresetTiles[i], i == (int32)Preset, GetTheme());
	}
	if (UTAEnvironmentService* Env = GetEnvironment())
	{
		Env->ApplyPreset(Preset);
	}
	else
	{
		RefreshFromHours(UTAEnvironmentService::GetPresetHours(Preset));
	}
}

void UTAPanelTimeOfDay::DragSliderTo(float Hours)
{
	const float Snapped = SnapToStep(Hours);
	if (UTAEnvironmentService* Env = GetEnvironment())
	{
		Env->SetTimeOfDay(Snapped); // broadcasts -> RefreshFromHours
	}
	else
	{
		RefreshFromHours(Snapped);
	}
}

void UTAPanelTimeOfDay::OnSliderChanged(float Value)
{
	if (!bUpdatingUI)
	{
		DragSliderTo(Value);
	}
}

void UTAPanelTimeOfDay::OnMorningClicked()   { ClickPreset(ETATimePreset::Morning); }
void UTAPanelTimeOfDay::OnAfternoonClicked() { ClickPreset(ETATimePreset::Afternoon); }
void UTAPanelTimeOfDay::OnEveningClicked()   { ClickPreset(ETATimePreset::Evening); }
void UTAPanelTimeOfDay::OnNightClicked()     { ClickPreset(ETATimePreset::Night); }

void UTAPanelTimeOfDay::HandleTimeChanged(float Hours)
{
	RefreshFromHours(Hours);
}

void UTAPanelTimeOfDay::RefreshFromHours(float Hours)
{
	{
		TGuardValue<bool> Guard(bUpdatingUI, true);
		if (TimeSlider)
		{
			TimeSlider->SetValue(Hours);
		}
		if (TimeLabel)
		{
			TimeLabel->SetText(FText::FromString(FormatHHMM(Hours)));
		}
	}

	// While a preset animation runs, keep the clicked preset lit; otherwise a preset is lit only when the
	// time sits exactly on it (dragging off a preset deselects it).
	const UTAEnvironmentService* Env = BoundService.Get();
	ETATimePreset P;
	if (Env && Env->IsAnimating() && PresetForHours(Env->GetAnimationTargetHours(), P))
	{
		bHasActivePreset = true;
		ActivePreset = P;
	}
	else
	{
		bHasActivePreset = PresetForHours(Hours, P);
		if (bHasActivePreset)
		{
			ActivePreset = P;
		}
	}
	for (int32 i = 0; i < PresetTiles.Num(); ++i)
	{
		TAEnvUI::StyleTile(PresetTiles[i], bHasActivePreset && i == (int32)ActivePreset, GetTheme());
	}
}

bool UTAPanelTimeOfDay::GetActivePreset(ETATimePreset& OutPreset) const
{
	OutPreset = ActivePreset;
	return bHasActivePreset;
}

float UTAPanelTimeOfDay::GetSliderHours() const
{
	return TimeSlider ? TimeSlider->GetValue() : 0.f;
}

FString UTAPanelTimeOfDay::GetTimeLabel() const
{
	return TimeLabel ? TimeLabel->GetText().ToString() : FString();
}

// ===========================================================================
// Weather
// ===========================================================================

UTAEnvironmentService* UTAPanelWeather::GetEnvironment() const
{
	UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UTAEnvironmentService>() : nullptr;
}

TSharedRef<SWidget> UTAPanelWeather::RebuildWidget()
{
	BuildWidgetTree(); // no-op once built
	UTAUITheme::ApplyTextStyles(WidgetTree); // BT-63 theme text styles
	return Super::RebuildWidget();
}

void UTAPanelWeather::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildWidgetTree();
	UTAUITheme::ApplyTextStyles(WidgetTree); // BT-63 theme text styles
	BindService();
}

void UTAPanelWeather::NativeConstruct()
{
	Super::NativeConstruct();
	BindService();
}

void UTAPanelWeather::NativeDestruct()
{
	if (UTAEnvironmentService* Env = BoundService.Get())
	{
		Env->OnWeatherChanged.Remove(WeatherHandle);
	}
	WeatherHandle.Reset();
	BoundService.Reset();
	Super::NativeDestruct();
}

void UTAPanelWeather::BindService()
{
	UTAEnvironmentService* Env = GetEnvironment();
	if (!Env || BoundService.Get() == Env)
	{
		return;
	}
	WeatherHandle = Env->OnWeatherChanged.AddUObject(this, &UTAPanelWeather::HandleWeatherChanged);
	BoundService = Env;
	HandleWeatherChanged(Env->GetWeather()); // project load: show the restored weather
}

void UTAPanelWeather::BuildWidgetTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	UVerticalBox* Root = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("WeatherRoot"));
	WidgetTree->RootWidget = Root;
	UUniformGridPanel* Grid = WidgetTree->ConstructWidget<UUniformGridPanel>(UUniformGridPanel::StaticClass(), TEXT("WeatherGrid"));
	Grid->SetSlotPadding(FMargin(3.f));
	Root->AddChildToVerticalBox(Grid);

	struct FDef { const TCHAR* Name; const TCHAR* Icon; int32 Row; int32 Col; };
	static const FDef Defs[5] = {
		{ TEXT("Sunny"),  TEXT("/Game/UI/Textures/Icons/T_UI_Icon_WeatherSunny.T_UI_Icon_WeatherSunny"),   0, 0 },
		{ TEXT("Cloudy"), TEXT("/Game/UI/Textures/Icons/T_UI_Icon_WeatherCloudy.T_UI_Icon_WeatherCloudy"), 0, 1 },
		{ TEXT("Rainy"),  TEXT("/Game/UI/Textures/Icons/T_UI_Icon_WeatherRainy.T_UI_Icon_WeatherRainy"),   1, 0 },
		{ TEXT("Snowy"),  TEXT("/Game/UI/Textures/Icons/T_UI_Icon_WeatherSnowy.T_UI_Icon_WeatherSnowy"),   1, 1 },
		{ TEXT("Foggy"),  TEXT("/Game/UI/Textures/Icons/T_UI_Icon_WeatherFoggy.T_UI_Icon_WeatherFoggy"),   2, 0 },
	};
	WeatherTiles.Reset();
	for (const FDef& D : Defs)
	{
		FTAEnvTile Tile = TAEnvUI::MakeTile(WidgetTree, FString(TEXT("Weather")) + D.Name, D.Name, D.Icon);
		TAEnvUI::AddToGrid(Grid, Tile.Button, D.Row, D.Col);
		WeatherTiles.Add(Tile);
	}
	WeatherTiles[(int32)ETAWeather::Sunny].Button->OnClicked.AddDynamic(this, &UTAPanelWeather::OnSunnyClicked);
	WeatherTiles[(int32)ETAWeather::Cloudy].Button->OnClicked.AddDynamic(this, &UTAPanelWeather::OnCloudyClicked);
	WeatherTiles[(int32)ETAWeather::Rainy].Button->OnClicked.AddDynamic(this, &UTAPanelWeather::OnRainyClicked);
	WeatherTiles[(int32)ETAWeather::Snowy].Button->OnClicked.AddDynamic(this, &UTAPanelWeather::OnSnowyClicked);
	WeatherTiles[(int32)ETAWeather::Foggy].Button->OnClicked.AddDynamic(this, &UTAPanelWeather::OnFoggyClicked);
	RefreshTiles();
}

void UTAPanelWeather::ClickWeather(ETAWeather Weather)
{
	if (UTAEnvironmentService* Env = GetEnvironment())
	{
		Env->SetWeather(Weather); // 2 s blend; broadcasts -> HandleWeatherChanged
	}
	else
	{
		HandleWeatherChanged(Weather);
	}
}

void UTAPanelWeather::HandleWeatherChanged(ETAWeather Weather)
{
	ActiveWeather = Weather;
	RefreshTiles();
}

void UTAPanelWeather::RefreshTiles()
{
	for (int32 i = 0; i < WeatherTiles.Num(); ++i)
	{
		TAEnvUI::StyleTile(WeatherTiles[i], i == (int32)ActiveWeather, GetTheme());
	}
}

void UTAPanelWeather::OnSunnyClicked()  { ClickWeather(ETAWeather::Sunny); }
void UTAPanelWeather::OnCloudyClicked() { ClickWeather(ETAWeather::Cloudy); }
void UTAPanelWeather::OnRainyClicked()  { ClickWeather(ETAWeather::Rainy); }
void UTAPanelWeather::OnSnowyClicked()  { ClickWeather(ETAWeather::Snowy); }
void UTAPanelWeather::OnFoggyClicked()  { ClickWeather(ETAWeather::Foggy); }
