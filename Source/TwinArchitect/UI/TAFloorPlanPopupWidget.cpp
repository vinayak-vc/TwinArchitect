#include "UI/TAFloorPlanPopupWidget.h"
#include "UI/TAUITheme.h"
#include "AI/TASpecValidator.h"
#include "Blueprint/WidgetTree.h"
#include "Building/TABuildingService.h"
#include "Building/TAFloorPlanGenerator.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WrapBox.h"
#include "Core/TALog.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "UI/TAToastSubsystem.h"

namespace TAFloorPlanPopupUtil
{
	static constexpr float CanvasPx = 460.f;
	static constexpr float MarginPx = 12.f;
	static const FLinearColor Ink(0.08f, 0.10f, 0.14f, 1.f);
	static const FLinearColor Muted(0.25f, 0.30f, 0.38f, 1.f);

	static FVector2D PlateFromSpec(const FTABuildingSpec& Spec)
	{
		return FVector2D(Spec.FootprintWidth > 0.f ? Spec.FootprintWidth : 36.f, Spec.FootprintDepth > 0.f ? Spec.FootprintDepth : 36.f);
	}

	static UButton* MakeTextButton(UWidgetTree* Tree, const TCHAR* Name, const TCHAR* Label, const FString& Tooltip)
	{
		UButton* B = Tree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		UTextBlock* T = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		T->SetText(FText::FromString(Label));
		T->SetColorAndOpacity(FSlateColor(Ink));
		B->AddChild(T);
		B->SetToolTipText(FText::FromString(Tooltip));
		return B;
	}

	static FString SafeFileName(const FString& In)
	{
		FString Out;
		for (const TCHAR C : In)
		{
			Out.AppendChar(FChar::IsAlnum(C) || C == TEXT('-') || C == TEXT('_') ? C : TEXT('_'));
		}
		return Out.IsEmpty() ? FString(TEXT("TwinArchitect")) : Out;
	}
}

// ---------------- UTAFloorPlanCanvas ----------------

FVector2D UTAFloorPlanCanvas::PlanToCanvas(const FVector2D& PlanM, const FVector2D& InPlateM, const FVector2D& CanvasSize)
{
	using namespace TAFloorPlanPopupUtil;
	const double W = FMath::Max(1.0, InPlateM.X);
	const double D = FMath::Max(1.0, InPlateM.Y);
	const double Scale = FMath::Max(0.0, FMath::Min((CanvasSize.X - 2.0 * MarginPx) / W, (CanvasSize.Y - 2.0 * MarginPx) / D));
	const FVector2D Center = CanvasSize * 0.5;
	return FVector2D(Center.X + PlanM.X * Scale, Center.Y - PlanM.Y * Scale);
}

int32 UTAFloorPlanCanvas::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	using namespace TAFloorPlanPopupUtil;
	int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled) + 1;
	const FVector2D Size = AllottedGeometry.GetLocalSize();
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");

	// Plate outline.
	const FVector2D PlateMin = PlanToCanvas(FVector2D(-PlateM.X * 0.5, PlateM.Y * 0.5), PlateM, Size);
	const FVector2D PlateMax = PlanToCanvas(FVector2D(PlateM.X * 0.5, -PlateM.Y * 0.5), PlateM, Size);
	FSlateDrawElement::MakeBox(OutDrawElements, Layer, AllottedGeometry.ToPaintGeometry(PlateMax - PlateMin, FSlateLayoutTransform(PlateMin)),
		White, ESlateDrawEffect::None, FLinearColor(0.93f, 0.95f, 0.97f, 1.f));

	const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Regular", 9);
	TSharedPtr<FSlateFontMeasure> Measure;
	if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer())
	{
		Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	}

	for (const FTARoom& Room : Plan.Rooms)
	{
		if (Room.Polygon.Num() < 3)
		{
			continue;
		}
		const FLinearColor Fill = UTAFloorPlanGenerator::GetRoomColor(Room.Type);
		const FBox2D Box(Room.Polygon);
		const FVector2D A = PlanToCanvas(FVector2D(Box.Min.X, Box.Max.Y), PlateM, Size);
		const FVector2D B = PlanToCanvas(FVector2D(Box.Max.X, Box.Min.Y), PlateM, Size);
		const FVector2D BoxSize = (B - A) - FVector2D(2.0, 2.0); // 1 px gap per side
		if (BoxSize.X <= 0.0 || BoxSize.Y <= 0.0)
		{
			continue;
		}
		if (Room.Polygon.Num() == 4)
		{
			FSlateDrawElement::MakeBox(OutDrawElements, Layer + 1, AllottedGeometry.ToPaintGeometry(BoxSize, FSlateLayoutTransform(A + FVector2D(1.0, 1.0))),
				White, ESlateDrawEffect::None, Fill);
		}
		else
		{
			// Clipped (round / oval) rooms: outline the real polygon.
			TArray<FVector2D> Pts;
			for (const FVector2D& P : Room.Polygon) { Pts.Add(PlanToCanvas(P, PlateM, Size)); }
			Pts.Add(Pts[0]);
			FSlateDrawElement::MakeBox(OutDrawElements, Layer + 1, AllottedGeometry.ToPaintGeometry(BoxSize, FSlateLayoutTransform(A + FVector2D(1.0, 1.0))),
				White, ESlateDrawEffect::None, Fill.CopyWithNewOpacity(Fill.A * 0.35f));
			FSlateDrawElement::MakeLines(OutDrawElements, Layer + 2, AllottedGeometry.ToPaintGeometry(), Pts, ESlateDrawEffect::None, Fill, true, 2.f);
		}

		// Label + area, centred, only when it fits.
		const FString Text = FString::Printf(TEXT("%s\n%d m²"), *Room.Label, FMath::RoundToInt(Room.AreaM2));
		const FVector2D TextSize = Measure.IsValid() ? Measure->Measure(Text, Font) : FVector2D(1.0e6, 1.0e6);
		if (TextSize.X < BoxSize.X - 4.0 && TextSize.Y < BoxSize.Y - 4.0)
		{
			const FVector2D TextPos = A + (B - A - TextSize) * 0.5;
			FSlateDrawElement::MakeText(OutDrawElements, Layer + 3, AllottedGeometry.ToPaintGeometry(TextSize, FSlateLayoutTransform(TextPos)),
				Text, Font, ESlateDrawEffect::None, Ink);
		}
	}
	return Layer + 3;
}

// ---------------- UTAFloorPlanPopupWidget ----------------

void UTAFloorPlanPopupWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildWidgetTree();
	UTAUITheme::ApplyTextStyles(WidgetTree); // BT-63 theme text styles
}

TSharedRef<SWidget> UTAFloorPlanPopupWidget::RebuildWidget()
{
	// NativeOnInitialized only runs with a player context (not in editor tests); build here too (idempotent).
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildWidgetTree();
		UTAUITheme::ApplyTextStyles(WidgetTree); // BT-63 theme text styles
	}
	return Super::RebuildWidget();
}

void UTAFloorPlanPopupWidget::BuildWidgetTree()
{
	using namespace TAFloorPlanPopupUtil;
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}

	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("PlanPopupCard"));
	Card->SetBrushColor(FLinearColor(0.98f, 0.99f, 1.0f, 0.98f));
	Card->SetPadding(FMargin(16.f));
	WidgetTree->RootWidget = Card;

	UVerticalBox* MainBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("MainBox"));
	Card->SetContent(MainBox);

	// Header: title · ‹ › · Export PNG · ✕
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("Header"));
	MainBox->AddChildToVerticalBox(Header);

	TitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TitleText"));
	TitleText->SetColorAndOpacity(FSlateColor(Ink));
	TitleText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 16));
	if (UHorizontalBoxSlot* S = Header->AddChildToHorizontalBox(TitleText))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetVerticalAlignment(VAlign_Center);
	}

	PrevBtn = MakeTextButton(WidgetTree, TEXT("PlanPrevBtn"), TEXT("‹"), TEXT("Previous floor"));
	PrevBtn->OnClicked.AddDynamic(this, &UTAFloorPlanPopupWidget::OnPrevClicked);
	NextBtn = MakeTextButton(WidgetTree, TEXT("PlanNextBtn"), TEXT("›"), TEXT("Next floor"));
	NextBtn->OnClicked.AddDynamic(this, &UTAFloorPlanPopupWidget::OnNextClicked);
	ExportBtn = MakeTextButton(WidgetTree, TEXT("PlanExportBtn"), TEXT("Export PNG"), TEXT("Save this plan to Saved/Exports"));
	ExportBtn->OnClicked.AddDynamic(this, &UTAFloorPlanPopupWidget::OnExportClicked);
	CloseBtn = MakeTextButton(WidgetTree, TEXT("CloseBtn"), TEXT("✕"), TEXT("Close (Esc)"));
	CloseBtn->OnClicked.AddDynamic(this, &UTAFloorPlanPopupWidget::OnCloseClicked);
	for (UButton* B : { PrevBtn.Get(), NextBtn.Get(), ExportBtn.Get(), CloseBtn.Get() })
	{
		if (UHorizontalBoxSlot* S = Header->AddChildToHorizontalBox(B))
		{
			S->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
			S->SetVerticalAlignment(VAlign_Center);
		}
	}

	// Canvas
	USizeBox* CanvasBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("PlanCanvasBox"));
	CanvasBox->SetWidthOverride(CanvasPx);
	CanvasBox->SetHeightOverride(CanvasPx);
	PlanCanvas = WidgetTree->ConstructWidget<UTAFloorPlanCanvas>(UTAFloorPlanCanvas::StaticClass(), TEXT("PlanCanvas"));
	CanvasBox->AddChild(PlanCanvas);
	if (UVerticalBoxSlot* S = MainBox->AddChildToVerticalBox(CanvasBox))
	{
		S->SetPadding(FMargin(0.f, 10.f));
		S->SetHorizontalAlignment(HAlign_Center);
	}

	// Legend
	LegendBox = WidgetTree->ConstructWidget<UWrapBox>(UWrapBox::StaticClass(), TEXT("PlanLegend"));
	LegendBox->SetInnerSlotPadding(FVector2D(10.f, 4.f));
	MainBox->AddChildToVerticalBox(LegendBox);

	// Footer
	FooterText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("FooterText"));
	FooterText->SetColorAndOpacity(FSlateColor(UTAUITheme::IsGlassMode() ? GetDefault<UTAUITheme>()->TextMuted : Muted));
	if (UVerticalBoxSlot* S = MainBox->AddChildToVerticalBox(FooterText))
	{
		S->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	}
}

void UTAFloorPlanPopupWidget::OnCloseClicked()
{
	SetVisibility(ESlateVisibility::Collapsed);
}

FString UTAFloorPlanPopupWidget::FormatTitle(int32 FloorNumber, ETABuildingForm Form)
{
	return FString::Printf(TEXT("Floor %d · %s"), FloorNumber, *UTASpecValidator::FormToString(Form));
}

FString UTAFloorPlanPopupWidget::FormatTitle(int32 TowerIndex, int32 FloorNumber, ETABuildingForm Form, int32 TowerCount)
{
	if (TowerCount > 1)
	{
		return FString::Printf(TEXT("Tower %c · Floor %d · %s"), TCHAR('A' + FMath::Clamp(TowerIndex, 0, 25)), FloorNumber, *UTASpecValidator::FormToString(Form));
	}
	return FormatTitle(FloorNumber, Form);
}

FString UTAFloorPlanPopupWidget::FormatFooter(float GrossAreaM2, float CoreAreaM2)
{
	return FString::Printf(TEXT("Gross area %d m² · Core %d m²"),
		FMath::RoundToInt(GrossAreaM2),
		FMath::RoundToInt(CoreAreaM2));
}

FString UTAFloorPlanPopupWidget::GetExportPath(const FString& ProjectName, int32 FloorNumber)
{
	return FPaths::ProjectSavedDir() / TEXT("Exports") / FString::Printf(TEXT("Plan_%s_%d.png"), *TAFloorPlanPopupUtil::SafeFileName(ProjectName), FloorNumber);
}

void UTAFloorPlanPopupWidget::ShowBuildingFloor(const FTABuildingSpec& Spec, const FGuid& BuildingId, int32 TowerIndex, int32 FloorNumber)
{
	CurrentSpec = Spec;
	CurrentBuildingId = BuildingId;
	bHasBuilding = true;
	CurrentTower = FMath::Max(0, TowerIndex);
	const int32 Floors = FMath::Max(1, Spec.Floors);
	const int32 Floor = FMath::Clamp(FloorNumber, 1, Floors);
	SetPlan(UTAFloorPlanGenerator::Generate(Spec, CurrentTower, Floor, BuildingId), Spec.Form, Floors);
}

void UTAFloorPlanPopupWidget::SetPlan(const FTAFloorPlan& InPlan, ETABuildingForm InForm, int32 InMaxFloors)
{
	CurrentPlan = InPlan;
	CurrentForm = InForm;
	MaxFloors = FMath::Max(1, InMaxFloors);
	if (PlanCanvas)
	{
		PlanCanvas->Plan = CurrentPlan;
		PlanCanvas->PlateM = bHasBuilding ? TAFloorPlanPopupUtil::PlateFromSpec(CurrentSpec) : FVector2D(36.0, 36.0);
		PlanCanvas->InvalidateLayoutAndVolatility();
	}
	RefreshTexts();
}

FString UTAFloorPlanPopupWidget::GetTitleString() const
{
	return FormatTitle(CurrentTower, CurrentPlan.Floor, CurrentForm, bHasBuilding ? CurrentSpec.TowerCount : 1);
}

FString UTAFloorPlanPopupWidget::GetFooterString() const
{
	return FormatFooter(CurrentPlan.GrossAreaM2, UTAFloorPlanGenerator::GetCoreArea(CurrentPlan));
}

int32 UTAFloorPlanPopupWidget::GetLegendCount() const
{
	return LegendBox ? LegendBox->GetChildrenCount() : 0;
}

void UTAFloorPlanPopupWidget::RefreshTexts()
{
	using namespace TAFloorPlanPopupUtil;
	if (TitleText) { TitleText->SetText(FText::FromString(GetTitleString())); }
	if (FooterText) { FooterText->SetText(FText::FromString(GetFooterString())); }
	if (PrevBtn) { PrevBtn->SetIsEnabled(CurrentPlan.Floor > 1); }
	if (NextBtn) { NextBtn->SetIsEnabled(CurrentPlan.Floor < MaxFloors); }

	// Legend: one swatch + name per room type on this floor, in first-seen order.
	if (LegendBox && WidgetTree)
	{
		LegendBox->ClearChildren();
		TArray<ETARoomType> Seen;
		for (const FTARoom& R : CurrentPlan.Rooms)
		{
			if (Seen.Contains(R.Type))
			{
				continue;
			}
			Seen.Add(R.Type);
			UHorizontalBox* Item = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			UImage* Swatch = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
			Swatch->SetColorAndOpacity(UTAFloorPlanGenerator::GetRoomColor(R.Type).CopyWithNewOpacity(1.f));
			Swatch->SetDesiredSizeOverride(FVector2D(12.f, 12.f));
			if (UHorizontalBoxSlot* S = Item->AddChildToHorizontalBox(Swatch))
			{
				S->SetVerticalAlignment(VAlign_Center);
				S->SetPadding(FMargin(0.f, 0.f, 4.f, 0.f));
			}
			UTextBlock* Name = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			Name->SetText(FText::FromString(UTAFloorPlanGenerator::GetRoomTypeName(R.Type)));
			// Built after the glass pass has run, so it is styled here: light text in the glass look, and the app font at a small size.
			Name->SetColorAndOpacity(FSlateColor(UTAUITheme::IsGlassMode() ? GetDefault<UTAUITheme>()->TextMuted : Muted));
			Name->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::Regular, UTAUITheme::TextSizeCaption));
			Item->AddChildToHorizontalBox(Name);
			LegendBox->AddChildToWrapBox(Item);
		}
	}
}

void UTAFloorPlanPopupWidget::StepFloor(int32 Delta)
{
	if (!bHasBuilding)
	{
		return;
	}
	const int32 Target = FMath::Clamp(CurrentPlan.Floor + Delta, 1, MaxFloors);
	if (Target == CurrentPlan.Floor)
	{
		return;
	}
	ShowBuildingFloor(CurrentSpec, CurrentBuildingId, CurrentTower, Target);
	// Keep the 3D selection in step (the HUD re-shows the same floor, which is a no-op change).
	if (UWorld* World = GetWorld())
	{
		if (UTABuildingService* Svc = World->GetSubsystem<UTABuildingService>())
		{
			if (Svc->GetActiveBuilding())
			{
				Svc->SelectFloor(CurrentTower, Target);
			}
		}
	}
}

void UTAFloorPlanPopupWidget::OnPrevClicked()
{
	StepFloor(-1);
}

void UTAFloorPlanPopupWidget::OnNextClicked()
{
	StepFloor(+1);
}

TArray<FColor> UTAFloorPlanPopupWidget::RasterizePlan(const FTAFloorPlan& Plan, const FVector2D& PlateM, int32 SizePx)
{
	const int32 N = FMath::Clamp(SizePx, 16, 4096);
	TArray<FColor> Pixels;
	Pixels.Init(FColor::White, N * N);
	const FVector2D CanvasSize(N, N);

	for (const FTARoom& Room : Plan.Rooms)
	{
		if (Room.Polygon.Num() < 3)
		{
			continue;
		}
		// Room polygon in pixel space.
		TArray<FVector2D> Px;
		for (const FVector2D& P : Room.Polygon) { Px.Add(UTAFloorPlanCanvas::PlanToCanvas(P, PlateM, CanvasSize)); }
		const FBox2D Bounds(Px);
		const FColor Fill = UTAFloorPlanGenerator::GetRoomColor(Room.Type).CopyWithNewOpacity(1.f).ToFColor(true);
		const int32 X0 = FMath::Clamp(FMath::CeilToInt(Bounds.Min.X) + 1, 0, N - 1);
		const int32 X1 = FMath::Clamp(FMath::FloorToInt(Bounds.Max.X) - 1, 0, N - 1);
		const int32 Y0 = FMath::Clamp(FMath::CeilToInt(Bounds.Min.Y) + 1, 0, N - 1);
		const int32 Y1 = FMath::Clamp(FMath::FloorToInt(Bounds.Max.Y) - 1, 0, N - 1);
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				// Even-odd point-in-polygon at the pixel centre (rectangles and clipped ellipse rooms alike).
				const FVector2D C(X + 0.5, Y + 0.5);
				bool bInside = false;
				for (int32 i = 0, j = Px.Num() - 1; i < Px.Num(); j = i++)
				{
					if (((Px[i].Y > C.Y) != (Px[j].Y > C.Y))
						&& (C.X < (Px[j].X - Px[i].X) * (C.Y - Px[i].Y) / (Px[j].Y - Px[i].Y) + Px[i].X))
					{
						bInside = !bInside;
					}
				}
				if (bInside)
				{
					Pixels[Y * N + X] = Fill;
				}
			}
		}
	}
	return Pixels;
}

FString UTAFloorPlanPopupWidget::ExportPng(const FString& ProjectName) const
{
	const FVector2D PlateM = bHasBuilding ? TAFloorPlanPopupUtil::PlateFromSpec(CurrentSpec) : FVector2D(36.0, 36.0);
	const TArray<FColor> Pixels = RasterizePlan(CurrentPlan, PlateM, ExportSizePx);
	TArray64<uint8> Png;
	FImageUtils::PNGCompressImageArray(ExportSizePx, ExportSizePx, TArrayView64<const FColor>(Pixels.GetData(), Pixels.Num()), Png);
	const FString Path = GetExportPath(ProjectName, CurrentPlan.Floor);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	if (Png.Num() == 0 || !FFileHelper::SaveArrayToFile(Png, *Path))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Floor plan export failed: %s"), *Path);
		return FString();
	}
	UE_LOG(LogTwinArchitect, Log, TEXT("Floor plan exported: %s (%lld bytes)"), *Path, Png.Num());
	return Path;
}

void UTAFloorPlanPopupWidget::OnExportClicked()
{
	FString ProjectName;
	UGameInstance* GI = GetGameInstance();
	if (const UTAProjectSubsystem* Proj = GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr)
	{
		ProjectName = Proj->GetProject().Name;
	}
	const FString Path = ExportPng(ProjectName);
	if (UTAToastSubsystem* Toast = GI ? GI->GetSubsystem<UTAToastSubsystem>() : nullptr)
	{
		if (Path.IsEmpty())
		{
			Toast->Show(TEXT("Could not export the floor plan"), ETAToastKind::Warning);
		}
		else
		{
			Toast->Show(FString::Printf(TEXT("Saved %s"), *FPaths::GetCleanFilename(Path)));
		}
	}
}
