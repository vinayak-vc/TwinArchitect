#include "UI/TAColorPickerWidget.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "UnrealClient.h"
#include "Widgets/SViewport.h"
#include "Blueprint/WidgetTree.h"
#include "UI/TAUITheme.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/Image.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Styling/CoreStyle.h"
#include "Rendering/DrawElements.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"

namespace TAColorPickerUtil
{
	static constexpr float PadSize = 180.f;
	static constexpr float StripWidth = 18.f;
	static constexpr int32 Cells = 24; // SV grid resolution (cells per side)
	static constexpr int32 HueCells = 36;
}

// ---------------- UTAColorPad (BT-44) ----------------

FVector2D UTAColorPad::MapLocalToValue(ETAColorPadMode InMode, const FVector2D& Local, const FVector2D& Size)
{
	const float W = FMath::Max(1.f, static_cast<float>(Size.X));
	const float H = FMath::Max(1.f, static_cast<float>(Size.Y));
	const float X = FMath::Clamp(static_cast<float>(Local.X) / W, 0.f, 1.f);
	const float Y = FMath::Clamp(static_cast<float>(Local.Y) / H, 0.f, 1.f);
	if (InMode == ETAColorPadMode::Hue)
	{
		return FVector2D(Y, 0.f); // top = 0 deg, bottom = 360 deg
	}
	return FVector2D(X, 1.f - Y); // left->right saturation, top = full value
}

int32 UTAColorPad::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	using namespace TAColorPickerUtil;
	const int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled) + 1;
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
	const FVector2D Size = AllottedGeometry.GetLocalSize();
	if (Size.X <= 0.0 || Size.Y <= 0.0)
	{
		return Layer;
	}

	if (Mode == ETAColorPadMode::SatVal)
	{
		const FVector2D Cell(Size.X / Cells, Size.Y / Cells);
		for (int32 Row = 0; Row < Cells; ++Row)
		{
			for (int32 Col = 0; Col < Cells; ++Col)
			{
				const float S = (Col + 0.5f) / Cells;
				const float V = 1.f - (Row + 0.5f) / Cells;
				const FLinearColor C = FLinearColor(Hue, S, V, 1.f).HSVToLinearRGB();
				// +1 px overlap hides seams between cells.
				FSlateDrawElement::MakeBox(OutDrawElements, Layer,
					AllottedGeometry.ToPaintGeometry(Cell + FVector2D(1.0, 1.0), FSlateLayoutTransform(FVector2D(Col * Cell.X, Row * Cell.Y))),
					White, ESlateDrawEffect::None, C);
			}
		}
	}
	else
	{
		const double CellH = Size.Y / HueCells;
		for (int32 Row = 0; Row < HueCells; ++Row)
		{
			const float H = (Row + 0.5f) / HueCells * 360.f;
			FSlateDrawElement::MakeBox(OutDrawElements, Layer,
				AllottedGeometry.ToPaintGeometry(FVector2D(Size.X, CellH + 1.0), FSlateLayoutTransform(FVector2D(0.0, Row * CellH))),
				White, ESlateDrawEffect::None, FLinearColor(H, 1.f, 1.f, 1.f).HSVToLinearRGB());
		}
	}

	// Marker: white outline with a black inner box at the current value.
	const FVector2D M(Marker.X * Size.X, Marker.Y * Size.Y);
	const FVector2D MarkerSize = Mode == ETAColorPadMode::Hue ? FVector2D(Size.X + 4.0, 4.0) : FVector2D(8.0, 8.0);
	const FVector2D TopLeft = Mode == ETAColorPadMode::Hue ? FVector2D(-2.0, M.Y - 2.0) : M - FVector2D(4.0, 4.0);
	FSlateDrawElement::MakeBox(OutDrawElements, Layer + 1, AllottedGeometry.ToPaintGeometry(MarkerSize, FSlateLayoutTransform(TopLeft)), White, ESlateDrawEffect::None, FLinearColor::White);
	FSlateDrawElement::MakeBox(OutDrawElements, Layer + 2, AllottedGeometry.ToPaintGeometry(MarkerSize - FVector2D(2.0, 2.0), FSlateLayoutTransform(TopLeft + FVector2D(1.0, 1.0))), White, ESlateDrawEffect::None, FLinearColor::Black);
	return Layer + 2;
}

void UTAColorPad::PickAt(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	const FVector2D Local = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
	const FVector2D Value = MapLocalToValue(Mode, Local, InGeometry.GetLocalSize());
	if (OnPicked)
	{
		OnPicked(Value);
	}
}

FReply UTAColorPad::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	bDragging = true;
	PickAt(InGeometry, InMouseEvent);
	return FReply::Handled().CaptureMouse(TakeWidget());
}

FReply UTAColorPad::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (bDragging)
	{
		PickAt(InGeometry, InMouseEvent);
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FReply UTAColorPad::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (bDragging)
	{
		bDragging = false;
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Unhandled();
}

// ---------------- UTAColorPickerWidget ----------------

void UTAColorPickerWidget::NativeConstruct()
{
	Super::NativeConstruct();
	BuildPickerTree();
}

TSharedRef<SWidget> UTAColorPickerWidget::RebuildWidget()
{
	// Owner PIE 2026-12-05: "the colour picker did not open at all". The tree used to be built only in NativeConstruct, which
	// runs after RebuildWidget has already made the Slate widget from an empty tree, so the picker was shown empty.
	BuildPickerTree();
	return Super::RebuildWidget();
}

void UTAColorPickerWidget::BuildPickerTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	using namespace TAColorPickerUtil;

	// A card (panel fill and padding): the picker used to be loose controls on the map.
	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ColorPickerCard"));
	Card->SetBrushColor(GetDefault<UTAUITheme>()->PanelBg);
	Card->SetPadding(FMargin(12.f));
	WidgetTree->RootWidget = Card;
	UVerticalBox* Root = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ColorPickerRoot"));
	Card->SetContent(Root);

	SwatchPreview = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("SwatchPreview"));
	SwatchPreview->SetDesiredSizeOverride(FVector2D(PadSize + StripWidth + 8.f, 24.f));
	Root->AddChildToVerticalBox(SwatchPreview);

	// BT-44: SV square + hue strip replace the old three sliders.
	UHorizontalBox* PadRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("PadRow"));
	Root->AddChildToVerticalBox(PadRow);

	USizeBox* PadBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("SatValBox"));
	PadBox->SetWidthOverride(PadSize);
	PadBox->SetHeightOverride(PadSize);
	SatValPad = WidgetTree->ConstructWidget<UTAColorPad>(UTAColorPad::StaticClass(), TEXT("SatValPad"));
	SatValPad->Mode = ETAColorPadMode::SatVal;
	SatValPad->SetVisibility(ESlateVisibility::Visible);
	SatValPad->OnPicked = [WeakThis = TWeakObjectPtr<UTAColorPickerWidget>(this)](const FVector2D& V)
	{
		if (UTAColorPickerWidget* Self = WeakThis.Get()) { Self->HandleSatValPicked(V); }
	};
	PadBox->AddChild(SatValPad);
	PadRow->AddChildToHorizontalBox(PadBox);

	USizeBox* StripBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("HueBox"));
	StripBox->SetWidthOverride(StripWidth);
	StripBox->SetHeightOverride(PadSize);
	HueStrip = WidgetTree->ConstructWidget<UTAColorPad>(UTAColorPad::StaticClass(), TEXT("HueStrip"));
	HueStrip->Mode = ETAColorPadMode::Hue;
	HueStrip->SetVisibility(ESlateVisibility::Visible);
	HueStrip->OnPicked = [WeakThis = TWeakObjectPtr<UTAColorPickerWidget>(this)](const FVector2D& V)
	{
		if (UTAColorPickerWidget* Self = WeakThis.Get()) { Self->HandleHuePicked(V); }
	};
	StripBox->AddChild(HueStrip);
	if (UHorizontalBoxSlot* StripSlot = PadRow->AddChildToHorizontalBox(StripBox))
	{
		StripSlot->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
	}

	UHorizontalBox* RgbRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("RgbRow"));
	Root->AddChildToVerticalBox(RgbRow);

	RInput = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("RInput"));
	GInput = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("GInput"));
	BInput = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("BInput"));
	HexInput = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("HexInput"));
	RInput->SetHintText(FText::FromString(TEXT("R")));
	GInput->SetHintText(FText::FromString(TEXT("G")));
	BInput->SetHintText(FText::FromString(TEXT("B")));
	HexInput->SetHintText(FText::FromString(TEXT("#RRGGBB")));
	RInput->OnTextCommitted.AddDynamic(this, &UTAColorPickerWidget::OnRgbCommitted);
	GInput->OnTextCommitted.AddDynamic(this, &UTAColorPickerWidget::OnRgbCommitted);
	BInput->OnTextCommitted.AddDynamic(this, &UTAColorPickerWidget::OnRgbCommitted);
	HexInput->OnTextCommitted.AddDynamic(this, &UTAColorPickerWidget::OnHexCommitted);
	RgbRow->AddChildToHorizontalBox(RInput);
	RgbRow->AddChildToHorizontalBox(GInput);
	RgbRow->AddChildToHorizontalBox(BInput);
	RgbRow->AddChildToHorizontalBox(HexInput);

	EyedropperBtn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("EyedropperBtn"));
	UTextBlock* EyeLbl = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("EyedropperLbl"));
	EyeLbl->SetText(FText::FromString(TEXT("Eyedropper")));
	EyeLbl->SetJustification(ETextJustify::Center);
	EyeLbl->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::Regular, 12));
	EyedropperBtn->SetToolTipText(FText::FromString(TEXT("Click the map to pick a colour from it. Esc cancels.")));
	EyedropperBtn->AddChild(EyeLbl);
	EyedropperBtn->OnClicked.AddDynamic(this, &UTAColorPickerWidget::OnEyedropperClicked);
	Root->AddChildToVerticalBox(EyedropperBtn);

	RecentBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("RecentBox"));
	Root->AddChildToVerticalBox(RecentBox);

	SyncInputsFromColor();
}

void UTAColorPickerWidget::NotifyChanged()
{
	OnColorPicked.Broadcast(CurrentColor);
	if (LiveCallback) { LiveCallback(CurrentColor); }
}

void UTAColorPickerWidget::ApplyColor(const FLinearColor& InColor, bool bNotify)
{
	CurrentColor = InColor;
	CurrentColor.A = 1.f;
	const FLinearColor HSV = CurrentColor.LinearRGBToHSV();
	// Keep the hue when the colour is grey/black so the SV square does not jump to red.
	if (HSV.G > KINDA_SMALL_NUMBER && HSV.B > KINDA_SMALL_NUMBER)
	{
		Hue = HSV.R;
	}
	Sat = HSV.G;
	Val = HSV.B;
	SyncInputsFromColor();
	if (bNotify)
	{
		NotifyChanged();
	}
}

void UTAColorPickerWidget::SetColor(const FLinearColor& InColor)
{
	ApplyColor(InColor, true);
}

void UTAColorPickerWidget::SetColorSilently(const FLinearColor& InColor)
{
	ApplyColor(InColor, false);
}

void UTAColorPickerWidget::SetHSV(float InHue, float InSat, float InVal)
{
	Hue = FMath::Clamp(InHue, 0.f, 360.f);
	Sat = FMath::Clamp(InSat, 0.f, 1.f);
	Val = FMath::Clamp(InVal, 0.f, 1.f);
	CurrentColor = FLinearColor(Hue, Sat, Val, 1.f).HSVToLinearRGB();
	SyncInputsFromColor();
	NotifyChanged();
}

void UTAColorPickerWidget::HandleSatValPicked(const FVector2D& Normalised)
{
	SetHSV(Hue, static_cast<float>(Normalised.X), static_cast<float>(Normalised.Y));
}

void UTAColorPickerWidget::HandleHuePicked(const FVector2D& Normalised)
{
	SetHSV(static_cast<float>(Normalised.X) * 360.f, Sat, Val);
}

FLinearColor UTAColorPickerWidget::ColorFromRgbInts(int32 R, int32 G, int32 B)
{
	return FLinearColor(FColor(
		static_cast<uint8>(FMath::Clamp(R, 0, 255)),
		static_cast<uint8>(FMath::Clamp(G, 0, 255)),
		static_cast<uint8>(FMath::Clamp(B, 0, 255)),
		255));
}

void UTAColorPickerWidget::AddRecentColor(const FLinearColor& InColor)
{
	RecentColors.RemoveAll([&](const FLinearColor& C) { return C.Equals(InColor, 0.01f); });
	RecentColors.Insert(InColor, 0);
	if (RecentColors.Num() > 8)
	{
		RecentColors.SetNum(8);
	}
}

void UTAColorPickerWidget::OnRgbCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (bUpdatingUI || !RInput || !GInput || !BInput) { return; }
	const FLinearColor C = ColorFromRgbInts(
		FCString::Atoi(*RInput->GetText().ToString()),
		FCString::Atoi(*GInput->GetText().ToString()),
		FCString::Atoi(*BInput->GetText().ToString()));
	AddRecentColor(C);
	SetColor(C);
}

void UTAColorPickerWidget::OnHexCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (bUpdatingUI) { return; }
	FLinearColor C;
	if (ParseHexColor(Text.ToString(), C))
	{
		AddRecentColor(C);
		SetColor(C);
	}
}

void UTAColorPickerWidget::OpenFor(const FLinearColor& InitialColor, TFunction<void(const FLinearColor&)> OnLiveChanged, TFunction<void(const FLinearColor&)> OnCommit)
{
	LiveCallback = MoveTemp(OnLiveChanged);
	CommitCallback = MoveTemp(OnCommit);
	bEyedropperActive = false;
	// BT-44: opening is not an edit - no OnColorPicked / LiveCallback.
	SetColorSilently(InitialColor);
	SetVisibility(ESlateVisibility::Visible);
}

void UTAColorPickerWidget::ClosePicker()
{
	bEyedropperActive = false;
	AddRecentColor(CurrentColor);
	if (CommitCallback)
	{
		CommitCallback(CurrentColor);
	}
	LiveCallback = nullptr;
	CommitCallback = nullptr;
	SetVisibility(ESlateVisibility::Collapsed);
}

void UTAColorPickerWidget::OnEyedropperClicked()
{
	ArmEyedropper();
}

bool UTAColorPickerWidget::CancelEyedropper()
{
	const bool bWasArmed = bEyedropperActive;
	bEyedropperActive = false;
	return bWasArmed;
}

void UTAColorPickerWidget::SampleViewportAtCursor()
{
	bEyedropperActive = false;
	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport && FSlateApplication::IsInitialized())
	{
		FViewport* VP = GEngine->GameViewport->Viewport;
		const FVector2D CursorPos = FSlateApplication::Get().GetCursorPos();
		const TSharedPtr<SViewport> ViewportWidget = GEngine->GameViewport->GetGameViewportWidget();
		const FVector2D LocalPos = ViewportWidget.IsValid() ? ViewportWidget->GetCachedGeometry().AbsoluteToLocal(CursorPos) : FVector2D::ZeroVector;
		const FIntPoint Size = VP->GetSizeXY();
		const int32 X = FMath::Clamp(FMath::RoundToInt(LocalPos.X), 0, FMath::Max(0, Size.X - 1));
		const int32 Y = FMath::Clamp(FMath::RoundToInt(LocalPos.Y), 0, FMath::Max(0, Size.Y - 1));
		TArray<FColor> Pixels;
		if (Size.X > 0 && Size.Y > 0 && VP->ReadPixels(Pixels, FReadSurfaceDataFlags(), FIntRect(X, Y, X + 1, Y + 1)) && Pixels.Num() > 0)
		{
			const FLinearColor Sampled(Pixels[0]);
			AddRecentColor(Sampled);
			SetColor(Sampled);
			return;
		}
	}
	AddRecentColor(CurrentColor);
}

void UTAColorPickerWidget::SyncInputsFromColor()
{
	bUpdatingUI = true;
	if (SwatchPreview) { SwatchPreview->SetColorAndOpacity(CurrentColor); }
	if (SatValPad) { SatValPad->Hue = Hue; SatValPad->Marker = FVector2D(Sat, 1.f - Val); }
	if (HueStrip) { HueStrip->Marker = FVector2D(0.5f, Hue / 360.f); }
	const FColor SRGB = CurrentColor.ToFColor(true);
	if (RInput) { RInput->SetText(FText::AsNumber(SRGB.R)); }
	if (GInput) { GInput->SetText(FText::AsNumber(SRGB.G)); }
	if (BInput) { BInput->SetText(FText::AsNumber(SRGB.B)); }
	if (HexInput) { HexInput->SetText(FText::FromString(ToHexColor(CurrentColor))); }
	bUpdatingUI = false;
}

bool UTAColorPickerWidget::ParseHexColor(const FString& HexStr, FLinearColor& OutColor)
{
	FString Clean = HexStr.TrimStartAndEnd();
	if (Clean.StartsWith(TEXT("#")))
	{
		Clean.RightChopInline(1);
	}
	if (Clean.Len() != 6)
	{
		return false;
	}
	const FColor SRGB = FColor::FromHex(Clean);
	OutColor = FLinearColor(SRGB);
	return true;
}

FString UTAColorPickerWidget::ToHexColor(const FLinearColor& Color)
{
	const FColor SRGB = Color.ToFColor(true);
	return FString::Printf(TEXT("#%02X%02X%02X"), SRGB.R, SRGB.G, SRGB.B);
}
