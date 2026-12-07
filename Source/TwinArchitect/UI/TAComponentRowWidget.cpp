#include "UI/TAComponentRowWidget.h"
#include "UI/TAPanelComponents.h"
#include "UI/TAColorPickerWidget.h"
#include "UI/TAUITheme.h"
#include "Core/TAProjectSubsystem.h"
#include "Components/TAComponentService.h"
#include "Components/TAComponentEditService.h"
#include "Components/TAComponentMeshBuilder.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformTime.h"

namespace TARowPrivate
{
	/** Two header clicks closer than this are a double-click (rename). */
	constexpr double DoubleClickSeconds = 0.4;

	const UTAUITheme* ResolveTheme(const UTAUITheme* Theme)
	{
		return Theme ? Theme : GetDefault<UTAUITheme>();
	}
}

// ---------------------------------------------------------------------------------------------
// Static helpers
// ---------------------------------------------------------------------------------------------

ETARowSizeSlider UTAComponentRowWidget::GetSizeSliderKind(ETAComponentType Type)
{
	if (Type == ETAComponentType::Building)
	{
		return ETARowSizeSlider::Height;
	}
	if (Type == ETAComponentType::Model)
	{
		return ETARowSizeSlider::Scale;
	}
	return FTAComponentMeshBuilder::IsLineType(Type) ? ETARowSizeSlider::Width : ETARowSizeSlider::None;
}

float UTAComponentRowWidget::SliderToScale(float Slider01)
{
	const double T = FMath::Clamp(static_cast<double>(Slider01), 0.0, 1.0);
	const double Min = UTAComponentService::MinModelScale;
	const double Max = UTAComponentService::MaxModelScale;
	return static_cast<float>(Min * FMath::Pow(Max / Min, T));
}

float UTAComponentRowWidget::ScaleToSlider(float Scale)
{
	const double Min = UTAComponentService::MinModelScale;
	const double Max = UTAComponentService::MaxModelScale;
	const double S = FMath::Clamp(static_cast<double>(Scale), Min, Max);
	return static_cast<float>(FMath::Loge(S / Min) / FMath::Loge(Max / Min));
}

FString UTAComponentRowWidget::FormatScale(float Scale)
{
	if (Scale >= 100.f) { return FString::Printf(TEXT("x%d"), FMath::RoundToInt(Scale)); }
	if (Scale >= 10.f)  { return FString::Printf(TEXT("x%.1f"), Scale); }
	return FString::Printf(TEXT("x%.2f"), Scale);
}

void UTAComponentRowWidget::GetSizeRange(ETAComponentType Type, float& OutMin, float& OutMax)
{
	switch (GetSizeSliderKind(Type))
	{
	case ETARowSizeSlider::Height:
		OutMin = FTAComponentMeshBuilder::MinBuildingHeightM;
		OutMax = FTAComponentMeshBuilder::MaxBuildingHeightM;
		return;
	case ETARowSizeSlider::Width:
		// ClampWidth is the single source of the limits: probe both ends.
		OutMin = FTAComponentMeshBuilder::ClampWidth(Type, 0.f);
		OutMax = FTAComponentMeshBuilder::ClampWidth(Type, 100000.f);
		return;
	case ETARowSizeSlider::Scale:
		OutMin = 0.f; // logarithmic: see SliderToScale
		OutMax = 1.f;
		return;
	default:
		OutMin = 0.f;
		OutMax = 1.f;
		return;
	}
}

FString UTAComponentRowWidget::FormatMetres(float ValueM)
{
	return FString::Printf(TEXT("%d m"), FMath::RoundToInt(ValueM));
}

FString UTAComponentRowWidget::FormatPercent(float Opacity01)
{
	return FString::Printf(TEXT("%d%%"), FMath::RoundToInt(FMath::Clamp(Opacity01, 0.f, 1.f) * 100.f));
}

// ---------------------------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------------------------

TSharedRef<SWidget> UTAComponentRowWidget::RebuildWidget()
{
	// CreateWidget'd native widgets may have no tree yet in NativeOnInitialized: build here too (no-op once built).
	BuildWidgetTree();
	return Super::RebuildWidget();
}

void UTAComponentRowWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildWidgetTree();
}

void UTAComponentRowWidget::NativeDestruct()
{
	EndSliderInteraction();
	Super::NativeDestruct();
}

UTextBlock* UTAComponentRowWidget::MakeLabel(const FString& Text, int32 Size, bool bMuted)
{
	const UTAUITheme* T = TARowPrivate::ResolveTheme(Theme);
	UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	Label->SetText(FText::FromString(Text));
	Label->SetFont(UTAUITheme::GetPoppinsFont(bMuted ? ETAFontWeight::Regular : ETAFontWeight::Medium, Size));
	Label->SetColorAndOpacity(FSlateColor(bMuted ? T->TextMuted : T->TextPrimary));
	return Label;
}

UButton* UTAComponentRowWidget::MakeTextButton(const TCHAR* Name, const TCHAR* Label, const TCHAR* Tooltip)
{
	UButton* Btn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
	Btn->AddChild(MakeLabel(Label, 9, false));
	Btn->SetToolTipText(FText::FromString(Tooltip));
	return Btn;
}

void UTAComponentRowWidget::BuildWidgetTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	const UTAUITheme* T = TARowPrivate::ResolveTheme(Theme);

	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("RowCard"));
	Card->SetBrushColor(T->PanelBg);
	Card->SetPadding(FMargin(4.f, 2.f));
	WidgetTree->RootWidget = Card;

	UVerticalBox* Root = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("RowRoot"));
	Card->SetContent(Root);

	// ---- Header: [dot + name (click = expand, double-click = rename)] [visibility] ----
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("Header"));
	Root->AddChildToVerticalBox(Header);

	HeaderButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("HeaderButton"));
	HeaderButton->SetBackgroundColor(FLinearColor(1.f, 1.f, 1.f, 0.f));
	HeaderButton->SetToolTipText(FText::FromString(TEXT("Click to expand · double-click to rename")));
	HeaderButton->OnClicked.AddDynamic(this, &UTAComponentRowWidget::OnHeaderClicked);
	if (UHorizontalBoxSlot* HS = Header->AddChildToHorizontalBox(HeaderButton))
	{
		HS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		HS->SetVerticalAlignment(VAlign_Center);
	}

	UHorizontalBox* NameRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("NameRow"));
	HeaderButton->AddChild(NameRow);

	USizeBox* DotBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("DotBox"));
	DotBox->SetWidthOverride(10.f);
	DotBox->SetHeightOverride(10.f);
	Dot = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Dot"));
	DotBox->AddChild(Dot);
	if (UHorizontalBoxSlot* DS = NameRow->AddChildToHorizontalBox(DotBox))
	{
		DS->SetVerticalAlignment(VAlign_Center);
		DS->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
	}

	NameSwitcher = WidgetTree->ConstructWidget<UWidgetSwitcher>(UWidgetSwitcher::StaticClass(), TEXT("NameSwitcher"));
	NameText = MakeLabel(TEXT(""), 11, false);
	NameSwitcher->AddChild(NameText);
	NameInput = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("NameInput"));
	NameInput->OnTextCommitted.AddDynamic(this, &UTAComponentRowWidget::OnNameCommitted);
	NameSwitcher->AddChild(NameInput);
	if (UHorizontalBoxSlot* NS = NameRow->AddChildToHorizontalBox(NameSwitcher))
	{
		NS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		NS->SetVerticalAlignment(VAlign_Center);
	}

	VisibleCheck = WidgetTree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass(), TEXT("VisibleCheck"));
	VisibleCheck->SetToolTipText(FText::FromString(TEXT("Show / hide")));
	VisibleCheck->OnCheckStateChanged.AddDynamic(this, &UTAComponentRowWidget::OnVisibilityToggled);
	if (UHorizontalBoxSlot* VS = Header->AddChildToHorizontalBox(VisibleCheck))
	{
		VS->SetVerticalAlignment(VAlign_Center);
		VS->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
	}

	// ---- Body (expanded row only) ----
	Body = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Body"));
	Body->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* BS = Root->AddChildToVerticalBox(Body))
	{
		BS->SetPadding(FMargin(18.f, 4.f, 0.f, 4.f));
	}

	// Tool buttons
	UHorizontalBox* Tools = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("Tools"));
	Body->AddChildToVerticalBox(Tools);
	auto AddTool = [this, Tools](UButton* Btn)
	{
		if (UHorizontalBoxSlot* TS = Tools->AddChildToHorizontalBox(Btn))
		{
			TS->SetPadding(FMargin(0.f, 0.f, 4.f, 0.f));
		}
	};
	UButton* FocusBtn = MakeTextButton(TEXT("FocusBtn"), TEXT("Focus"), TEXT("Fly the camera to this component"));
	FocusBtn->OnClicked.AddDynamic(this, &UTAComponentRowWidget::OnFocusClicked);
	AddTool(FocusBtn);
	UButton* RotateBtn = MakeTextButton(TEXT("RotateBtn"), TEXT("Rotate"), TEXT("Rotate with the mouse · click or Enter to confirm · Esc cancels"));
	RotateBtn->OnClicked.AddDynamic(this, &UTAComponentRowWidget::OnRotateClicked);
	AddTool(RotateBtn);
	UButton* MoveBtn = MakeTextButton(TEXT("MoveBtn"), TEXT("Move"), TEXT("Move with the mouse · click or Enter to confirm · Esc cancels"));
	MoveBtn->OnClicked.AddDynamic(this, &UTAComponentRowWidget::OnMoveClicked);
	AddTool(MoveBtn);
	UButton* DeleteBtn = MakeTextButton(TEXT("DeleteBtn"), TEXT("Delete"), TEXT("Delete (Ctrl+Z to undo)"));
	DeleteBtn->OnClicked.AddDynamic(this, &UTAComponentRowWidget::OnDeleteClicked);
	AddTool(DeleteBtn);

	// Slider rows: [label][slider][value]
	auto AddSliderRow = [this](const TCHAR* Name, UTextBlock*& OutLabel, USlider*& OutSlider, UTextBlock*& OutValue) -> UWidget*
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), Name);
		OutLabel = MakeLabel(TEXT(""), 10, true);
		USizeBox* LabelBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		LabelBox->SetWidthOverride(56.f);
		LabelBox->AddChild(OutLabel);
		if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(LabelBox)) { S->SetVerticalAlignment(VAlign_Center); }
		OutSlider = WidgetTree->ConstructWidget<USlider>(USlider::StaticClass());
		OutSlider->OnMouseCaptureBegin.AddDynamic(this, &UTAComponentRowWidget::OnSliderCaptureBegin);
		OutSlider->OnMouseCaptureEnd.AddDynamic(this, &UTAComponentRowWidget::OnSliderCaptureEnd);
		if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(OutSlider))
		{
			S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			S->SetVerticalAlignment(VAlign_Center);
		}
		OutValue = MakeLabel(TEXT(""), 10, false);
		USizeBox* ValueBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		ValueBox->SetWidthOverride(48.f);
		ValueBox->AddChild(OutValue);
		if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(ValueBox))
		{
			S->SetVerticalAlignment(VAlign_Center);
			S->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
		}
		Body->AddChildToVerticalBox(Row);
		return Row;
	};

	UTextBlock* SizeLabelTmp = nullptr;
	USlider* SizeSliderTmp = nullptr;
	UTextBlock* SizeValueTmp = nullptr;
	SizeRow = AddSliderRow(TEXT("SizeRow"), SizeLabelTmp, SizeSliderTmp, SizeValueTmp);
	SizeLabel = SizeLabelTmp;
	SizeSlider = SizeSliderTmp;
	SizeValue = SizeValueTmp;
	SizeSlider->OnValueChanged.AddDynamic(this, &UTAComponentRowWidget::OnSizeChanged);

	UTextBlock* OpacityLabel = nullptr;
	USlider* OpacitySliderTmp = nullptr;
	UTextBlock* OpacityValueTmp = nullptr;
	AddSliderRow(TEXT("OpacityRow"), OpacityLabel, OpacitySliderTmp, OpacityValueTmp);
	OpacityLabel->SetText(FText::FromString(TEXT("Opacity")));
	OpacitySlider = OpacitySliderTmp;
	OpacityValue = OpacityValueTmp;
	OpacitySlider->SetMinValue(0.f);
	OpacitySlider->SetMaxValue(1.f);
	OpacitySlider->SetStepSize(0.01f);
	OpacitySlider->OnValueChanged.AddDynamic(this, &UTAComponentRowWidget::OnOpacityChanged);

	// Colour bar: [Colour][swatch with hex = opens the picker][hex input]
	UHorizontalBox* ColourRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ColourRow"));
	Body->AddChildToVerticalBox(ColourRow);
	ColourRowWidget = ColourRow;
	USizeBox* ColourLabelBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	ColourLabelBox->SetWidthOverride(56.f);
	ColourLabelBox->AddChild(MakeLabel(TEXT("Colour"), 10, true));
	if (UHorizontalBoxSlot* S = ColourRow->AddChildToHorizontalBox(ColourLabelBox)) { S->SetVerticalAlignment(VAlign_Center); }

	UButton* SwatchButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ColourSwatchButton"));
	SwatchButton->SetToolTipText(FText::FromString(TEXT("Open the colour picker")));
	SwatchButton->OnClicked.AddDynamic(this, &UTAComponentRowWidget::OnColourClicked);
	ColourSwatch = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ColourSwatch"));
	ColourSwatch->SetPadding(FMargin(6.f, 2.f));
	ColourSwatchText = MakeLabel(TEXT(""), 9, false);
	ColourSwatch->SetContent(ColourSwatchText);
	SwatchButton->AddChild(ColourSwatch);
	if (UHorizontalBoxSlot* S = ColourRow->AddChildToHorizontalBox(SwatchButton))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetVerticalAlignment(VAlign_Center);
	}

	HexInput = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("HexInput"));
	HexInput->SetHintText(FText::FromString(TEXT("#RRGGBB")));
	HexInput->OnTextCommitted.AddDynamic(this, &UTAComponentRowWidget::OnHexCommitted);
	USizeBox* HexBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	HexBox->SetWidthOverride(78.f);
	HexBox->AddChild(HexInput);
	if (UHorizontalBoxSlot* S = ColourRow->AddChildToHorizontalBox(HexBox))
	{
		S->SetVerticalAlignment(VAlign_Center);
		S->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
	}
	// Fonts are set per label in MakeLabel (ApplyPoppinsToWidgetTree would flatten the sizes).
}

// ---------------------------------------------------------------------------------------------
// Binding / refresh
// ---------------------------------------------------------------------------------------------

void UTAComponentRowWidget::NativeOnListItemObjectSet(UObject* ListItemObject)
{
	BindToItem(Cast<UTAComponentListItem>(ListItemObject));
}

void UTAComponentRowWidget::BindToItem(UTAComponentListItem* InItem)
{
	BuildWidgetTree();
	// A virtualised row is re-bound while scrolling: close anything that belonged to the old item.
	EndSliderInteraction();
	if (NameSwitcher)
	{
		NameSwitcher->SetActiveWidgetIndex(0);
	}
	Item = InItem;
	LastHeaderClickTime = -1.0;
	const UTAPanelComponents* Panel = GetPanel();
	bExpanded = false;
	SetExpanded(Panel && Item && Panel->GetExpandedId() == Item->Id);
	RefreshFromData();
}

FGuid UTAComponentRowWidget::GetComponentId() const
{
	return Item ? Item->Id : FGuid();
}

UTAPanelComponents* UTAComponentRowWidget::GetPanel() const
{
	return Item ? Item->Panel.Get() : nullptr;
}

UTAComponentService* UTAComponentRowWidget::GetComponentService() const
{
	const UTAPanelComponents* Panel = GetPanel();
	return Panel ? Panel->GetComponentService() : nullptr;
}

UTAComponentEditService* UTAComponentRowWidget::GetEditService() const
{
	const UTAPanelComponents* Panel = GetPanel();
	return Panel ? Panel->GetEditService() : nullptr;
}

const FTAPlacedComponent* UTAComponentRowWidget::FindData() const
{
	const UTAPanelComponents* Panel = GetPanel();
	return (Panel && Item) ? Panel->FindComponentData(Item->Id) : nullptr;
}

void UTAComponentRowWidget::RefreshFromData()
{
	const FTAPlacedComponent* Data = FindData();
	if (!Data || !NameText)
	{
		return;
	}
	TGuardValue<bool> Guard(bRefreshing, true);

	NameText->SetText(FText::FromString(Data->Name));
	Dot->SetBrushColor(Data->Colour.CopyWithNewOpacity(1.f));
	VisibleCheck->SetIsChecked(Data->bVisible);

	SizeKind = GetSizeSliderKind(Data->Type);
	SizeRow->SetVisibility(SizeKind == ETARowSizeSlider::None ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	if (SizeKind != ETARowSizeSlider::None)
	{
		float MinV = 0.f;
		float MaxV = 1.f;
		GetSizeRange(Data->Type, MinV, MaxV);
		const bool bScale = SizeKind == ETARowSizeSlider::Scale;
		const float Value = bScale ? ScaleToSlider(Data->Scale) : (SizeKind == ETARowSizeSlider::Height ? Data->Height : Data->Width);
		SizeLabel->SetText(FText::FromString(bScale ? TEXT("Scale") : (SizeKind == ETARowSizeSlider::Height ? TEXT("Height") : TEXT("Width"))));
		SizeValue->SetText(FText::FromString(bScale ? FormatScale(Data->Scale) : FormatMetres(Value)));
		if (!bSliderInteraction) // never fight the user's drag
		{
			SizeSlider->SetMinValue(MinV);
			SizeSlider->SetMaxValue(MaxV);
			SizeSlider->SetStepSize(bScale ? 0.001f : 1.f);
			SizeSlider->SetValue(Value);
		}
	}

	OpacityValue->SetText(FText::FromString(FormatPercent(Data->Opacity)));
	if (!bSliderInteraction)
	{
		OpacitySlider->SetValue(Data->Opacity);
	}
	if (ColourRowWidget)
	{
		// A 3D model keeps the colours of its own materials; a colour control would do nothing.
		ColourRowWidget->SetVisibility(Data->Type == ETAComponentType::Model ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	}

	const FString Hex = UTAColorPickerWidget::ToHexColor(Data->Colour);
	ColourSwatch->SetBrushColor(Data->Colour.CopyWithNewOpacity(1.f));
	// Readable text on any swatch: dark on light colours, white on dark ones.
	const bool bLight = Data->Colour.GetLuminance() > 0.35f;
	ColourSwatchText->SetColorAndOpacity(FSlateColor(bLight ? FLinearColor(0.05f, 0.06f, 0.1f) : FLinearColor::White));
	ColourSwatchText->SetText(FText::FromString(Hex));
	if (!HexInput->HasKeyboardFocus())
	{
		HexInput->SetText(FText::FromString(Hex));
	}
}

void UTAComponentRowWidget::SetExpanded(bool bInExpanded)
{
	bExpanded = bInExpanded;
	if (Body)
	{
		Body->SetVisibility(bExpanded ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (!bExpanded)
	{
		EndSliderInteraction();
	}
}

// ---------------------------------------------------------------------------------------------
// Getters for tests
// ---------------------------------------------------------------------------------------------

FString UTAComponentRowWidget::GetDisplayedName() const { return NameText ? NameText->GetText().ToString() : FString(); }
FString UTAComponentRowWidget::GetSizeLabelText() const { return SizeLabel ? SizeLabel->GetText().ToString() : FString(); }
FString UTAComponentRowWidget::GetSizeValueText() const { return SizeValue ? SizeValue->GetText().ToString() : FString(); }
FString UTAComponentRowWidget::GetOpacityValueText() const { return OpacityValue ? OpacityValue->GetText().ToString() : FString(); }
FString UTAComponentRowWidget::GetHexText() const { return ColourSwatchText ? ColourSwatchText->GetText().ToString() : FString(); }
bool UTAComponentRowWidget::IsVisibleChecked() const { return VisibleCheck && VisibleCheck->IsChecked(); }
bool UTAComponentRowWidget::IsRenaming() const { return NameSwitcher && NameSwitcher->GetActiveWidgetIndex() == 1; }

// ---------------------------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------------------------

void UTAComponentRowWidget::OnHeaderClicked()
{
	UTAPanelComponents* Panel = GetPanel();
	if (!Panel || !Item)
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	if (LastHeaderClickTime >= 0.0 && Now - LastHeaderClickTime < TARowPrivate::DoubleClickSeconds)
	{
		// Second click of a double-click: rename, and keep the expand state of the first click.
		LastHeaderClickTime = -1.0;
		BeginRename();
		return;
	}
	LastHeaderClickTime = Now;
	Panel->ToggleExpanded(Item->Id);
}

void UTAComponentRowWidget::BeginRename()
{
	const FTAPlacedComponent* Data = FindData();
	if (!Data || !NameSwitcher)
	{
		return;
	}
	NameInput->SetText(FText::FromString(Data->Name));
	NameSwitcher->SetActiveWidgetIndex(1);
	if (FSlateApplication::IsInitialized() && NameInput->GetCachedWidget().IsValid())
	{
		NameInput->SetKeyboardFocus();
	}
}

void UTAComponentRowWidget::OnNameCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (!IsRenaming())
	{
		return;
	}
	NameSwitcher->SetActiveWidgetIndex(0);
	if (CommitMethod == ETextCommit::OnCleared) // Esc: keep the old name
	{
		return;
	}
	const FString NewName = Text.ToString().TrimStartAndEnd();
	const FTAPlacedComponent* Data = FindData();
	if (Data && !NewName.IsEmpty() && NewName != Data->Name)
	{
		if (UTAComponentService* Svc = GetComponentService())
		{
			Svc->RenameComponent(Item->Id, NewName.Left(64));
		}
	}
	RefreshFromData();
}

void UTAComponentRowWidget::OnFocusClicked()
{
	if (UTAComponentEditService* Edit = GetEditService(); Edit && Item)
	{
		Edit->Select(Item->Id);
		Edit->FocusComponent(Item->Id);
	}
}

void UTAComponentRowWidget::OnRotateClicked()
{
	if (UTAComponentEditService* Edit = GetEditService(); Edit && Item)
	{
		Edit->BeginRotate(Item->Id);
	}
}

void UTAComponentRowWidget::OnMoveClicked()
{
	if (UTAComponentEditService* Edit = GetEditService(); Edit && Item)
	{
		Edit->BeginMove(Item->Id);
	}
}

void UTAComponentRowWidget::OnDeleteClicked()
{
	if (UTAComponentEditService* Edit = GetEditService(); Edit && Item)
	{
		const FGuid Id = Item->Id; // this row may be re-bound by the list refresh inside the call
		Edit->DeleteComponent(Id);
	}
}

void UTAComponentRowWidget::OnColourClicked()
{
	if (UTAPanelComponents* Panel = GetPanel(); Panel && Item)
	{
		Panel->OpenColourPicker(Item->Id);
	}
}

void UTAComponentRowWidget::OnVisibilityToggled(bool bIsChecked)
{
	if (bRefreshing || !Item)
	{
		return;
	}
	if (UTAComponentService* Svc = GetComponentService())
	{
		Svc->SetComponentVisible(Item->Id, bIsChecked);
	}
	RefreshFromData();
}

void UTAComponentRowWidget::OnSliderCaptureBegin()
{
	if (bSliderInteraction)
	{
		return;
	}
	if (UTAComponentEditService* Edit = GetEditService())
	{
		Edit->BeginInteraction();
		bSliderInteraction = true;
	}
}

void UTAComponentRowWidget::OnSliderCaptureEnd()
{
	EndSliderInteraction();
	RefreshFromData(); // snap the slider to the clamped stored value
}

void UTAComponentRowWidget::EndSliderInteraction()
{
	if (!bSliderInteraction)
	{
		return;
	}
	bSliderInteraction = false;
	if (UTAComponentEditService* Edit = GetEditService())
	{
		Edit->EndInteraction();
	}
}

void UTAComponentRowWidget::OnSizeChanged(float Value)
{
	if (bRefreshing || !Item)
	{
		return;
	}
	UTAComponentService* Svc = GetComponentService();
	if (!Svc)
	{
		return;
	}
	if (SizeKind == ETARowSizeSlider::Height)
	{
		Svc->SetComponentHeight(Item->Id, Value);
	}
	else if (SizeKind == ETARowSizeSlider::Width)
	{
		Svc->SetComponentWidth(Item->Id, Value);
	}
	else if (SizeKind == ETARowSizeSlider::Scale)
	{
		Svc->SetComponentScale(Item->Id, SliderToScale(Value));
	}
	RefreshFromData(); // live "128 m" while dragging (the slider itself is left alone)
}

void UTAComponentRowWidget::OnOpacityChanged(float Value)
{
	if (bRefreshing || !Item)
	{
		return;
	}
	if (UTAComponentService* Svc = GetComponentService())
	{
		Svc->SetComponentOpacity(Item->Id, Value);
	}
	RefreshFromData();
}

void UTAComponentRowWidget::OnHexCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (bRefreshing || !Item || CommitMethod == ETextCommit::OnCleared)
	{
		RefreshFromData();
		return;
	}
	FLinearColor Parsed;
	const FTAPlacedComponent* Data = FindData();
	if (Data && UTAColorPickerWidget::ParseHexColor(Text.ToString().TrimStartAndEnd(), Parsed))
	{
		Parsed.A = 1.f;
		if (!Parsed.Equals(Data->Colour, 0.002f))
		{
			if (UTAComponentService* Svc = GetComponentService())
			{
				Svc->SetComponentColour(Item->Id, Parsed);
			}
		}
	}
	RefreshFromData(); // invalid input snaps back to the stored colour
}
