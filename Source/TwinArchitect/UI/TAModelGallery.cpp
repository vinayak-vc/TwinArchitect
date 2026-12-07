#include "UI/TAModelGallery.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WrapBox.h"
#include "Engine/Texture2D.h"
#include "UI/TAGlassTheme.h"
#include "UI/TAScreenUi.h"
#include "UI/TAUITheme.h"

using namespace TADesignerUi;

// ---------------------------------------------------------------------------
// Pure rules
// ---------------------------------------------------------------------------

TArray<FTAModelGallery::FTile> FTAModelGallery::Tiles(const TArray<FTAModelEntry>& Models)
{
	TArray<FTile> Out;
	for (const FTAModelEntry& M : Models)
	{
		if (!UTAModelLibrary::IsValidId(M.Id)) { continue; } // never show (or later place) an id that is not a safe library id
		FTile T;
		T.Id = M.Id;
		T.Name = M.Name.IsEmpty() ? M.Id : M.Name;
		T.Caption = M.SizeM.IsNearlyZero() ? FString() : FString::Printf(TEXT("%.0f x %.0f x %.0f m"), M.SizeM.X, M.SizeM.Y, M.SizeM.Z);
		Out.Add(MoveTemp(T));
	}
	Out.Sort([](const FTile& A, const FTile& B)
	{
		const int32 C = A.Name.Compare(B.Name, ESearchCase::IgnoreCase);
		return C != 0 ? C < 0 : A.Id < B.Id;
	});
	return Out;
}

bool FTAModelGallery::IsPointValid(const FTAGeoPoint& P)
{
	if (!FMath::IsFinite(P.Lat) || !FMath::IsFinite(P.Lon)) { return false; }
	if (FMath::Abs(P.Lat) > 90.0 || FMath::Abs(P.Lon) > 180.0) { return false; }
	return !(FMath::IsNearlyZero(P.Lat) && FMath::IsNearlyZero(P.Lon)); // never 0,0: that is "no site", not a place
}

FVector2D FTAModelGallery::SpiralOffsetM(int32 N)
{
	if (N <= 0) { return FVector2D::ZeroVector; }
	const double Radius = 8.0 * FMath::Sqrt(static_cast<double>(N));
	const double Angle = FMath::DegreesToRadians(N * 137.50776405);
	return FVector2D(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle)); // X east, Y north
}

FTAGeoPoint FTAModelGallery::SpiralPoint(const FTAGeoPoint& Site, int32 N)
{
	const FVector2D O = SpiralOffsetM(N);
	FTAGeoPoint P = Site;
	P.Lat = Site.Lat + O.Y / 111320.0;
	const double CosLat = FMath::Max(0.05, FMath::Cos(FMath::DegreesToRadians(Site.Lat)));
	P.Lon = Site.Lon + O.X / (111320.0 * CosLat);
	return P;
}

int32 FTAModelGallery::CountNear(const TArray<FTAGeoPoint>& Existing, const FTAGeoPoint& Site, double RadiusM)
{
	int32 N = 0;
	const double CosLat = FMath::Max(0.05, FMath::Cos(FMath::DegreesToRadians(Site.Lat)));
	for (const FTAGeoPoint& P : Existing)
	{
		const double North = (P.Lat - Site.Lat) * 111320.0;
		const double East = (P.Lon - Site.Lon) * 111320.0 * CosLat;
		if (FMath::Sqrt(North * North + East * East) <= RadiusM) { ++N; }
	}
	return N;
}

// ---------------------------------------------------------------------------
// Widget
// ---------------------------------------------------------------------------

TSharedRef<SWidget> UTAModelGallery::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTAModelGallery::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("GalleryRoot"));
	WidgetTree->RootWidget = Root;
	Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("GalleryCard"));
	Card->SetBrush(TAStyledControls::MakeRoundedBrush(FTAGlassTheme::Glass(), FTAGlassTheme::GlassBorder(), 10.f, 1.f));
	Card->SetPadding(FMargin(14.f));
	if (UCanvasPanelSlot* S = Root->AddChildToCanvas(Card))
	{
		// Next to the left panel, above the guide bar.
		S->SetAnchors(FAnchors(0.f, 0.f, 0.f, 0.f));
		S->SetPosition(FVector2D(360.0, 90.0));
		S->SetSize(FVector2D(640.0, 520.0));
	}
	Body = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("GalleryBody"));
	Card->SetContent(Body);
	SetVisibility(ESlateVisibility::Collapsed);
}

void UTAModelGallery::Open()
{
	TakeWidget();
	bOpen = true;
	Refresh();
}

void UTAModelGallery::Close()
{
	const bool bWas = bOpen;
	bOpen = false;
	SetVisibility(ESlateVisibility::Collapsed);
	if (bWas && OnClosed) { OnClosed(); }
}

void UTAModelGallery::Refresh()
{
	if (!Body) { return; }
	Body->ClearChildren();
	Tiles = FTAModelGallery::Tiles(ModelProvider ? ModelProvider() : TArray<FTAModelEntry>());
	if (!bOpen) { SetVisibility(ESlateVisibility::Collapsed); return; }
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	UHorizontalBox* Head = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddH(Head, Txt(WidgetTree, TEXT("Add a 3D model"), UTAUITheme::TextSizeTitle, FTAGlassTheme::TextPrimary(), true, false), FMargin(0.f), true);
	AddH(Head, Btn(WidgetTree, TEXT("x"), FTAGlassTheme::ControlFill(), FTAGlassTheme::TextPrimary(), [this]() { Close(); }), FMargin(0.f));
	AddV(Body, Head, FMargin(0.f, 0.f, 0.f, 4.f));
	AddV(Body, Txt(WidgetTree, TEXT("Click a model to place it at your site, or press it and let go over the map."), UTAUITheme::TextSizeCaption, FTAGlassTheme::TextMuted(), false, true), FMargin(0.f, 0.f, 0.f, 10.f));

	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	if (UVerticalBoxSlot* S = Body->AddChildToVerticalBox(Scroll)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
	if (Tiles.Num() == 0)
	{
		Scroll->AddChild(Txt(WidgetTree, TEXT("No models yet. Open My 3D models on the left and import a .glb or .gltf file."), UTAUITheme::TextSizeBody, FTAGlassTheme::TextMuted(), false, true));
	}
	else
	{
		UWrapBox* Grid = WidgetTree->ConstructWidget<UWrapBox>(UWrapBox::StaticClass());
		Grid->SetInnerSlotPadding(FVector2D(8.f, 8.f));
		Scroll->AddChild(Grid);
		for (int32 I = 0; I < Tiles.Num(); ++I)
		{
			const FTAModelGallery::FTile& T = Tiles[I];
			UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
			UImage* Thumb = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
			UTexture2D* Tex = ThumbnailProvider ? ThumbnailProvider(T.Id) : nullptr;
			if (Tex) { Thumb->SetBrushFromTexture(Tex, false); }
			else { Thumb->SetColorAndOpacity(FTAGlassTheme::ControlFill()); }
			Thumb->SetDesiredSizeOverride(FVector2D(104.0, 78.0));
			AddV(V, Thumb, FMargin(0.f, 0.f, 0.f, 4.f));
			const float SavedWrap = GWrapAt;
			GWrapAt = 104.f;
			AddV(V, Txt(WidgetTree, T.Name, UTAUITheme::TextSizeCaption, FTAGlassTheme::TextPrimary(), true, true), FMargin(0.f));
			if (!T.Caption.IsEmpty()) { AddV(V, Txt(WidgetTree, T.Caption, 9, FTAGlassTheme::TextMuted(), false, true), FMargin(0.f)); }
			GWrapAt = SavedWrap;
			UTAInsightsButton* B = RowButton(WidgetTree, V, FTAGlassTheme::ControlFill(), [this, Id = T.Id]() { PlaceAtSite(Id); });
			B->SetPressReleaseCallbacks([this](int32 Index) { HandleTilePressed(Index); }, [this](int32 Index, bool bOver) { HandleTileReleased(Index, bOver); });
			B->Setup(I, [this, Id = T.Id](int32) { PlaceAtSite(Id); }); // sets the click and keeps the fill alignment; Index = the tile
			B->SetToolTipText(FText::FromString(FString::Printf(TEXT("%s: click to place at your site, or drag onto the map"), *T.Name)));
			Grid->AddChildToWrapBox(Sized(WidgetTree, B, 128.f));
		}
	}
	UHorizontalBox* Foot = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddH(Foot, Btn(WidgetTree, TEXT("More: trees, roads and areas"), FTAGlassTheme::ControlFill(), FTAGlassTheme::TextPrimary(), [this]() { if (OnMore) { OnMore(); } }), FMargin(0.f));
	AddV(Body, Foot, FMargin(0.f, 10.f, 0.f, 0.f));
}

bool UTAModelGallery::PlaceAtSite(const FString& ModelId)
{
	if (!Tiles.ContainsByPredicate([&ModelId](const FTAModelGallery::FTile& T) { return T.Id == ModelId; })) { return false; }
	PressedId.Empty();
	if (OnPlaceAtSite) { OnPlaceAtSite(ModelId); }
	return true;
}

bool UTAModelGallery::DropOnMap(const FString& ModelId)
{
	if (!Tiles.ContainsByPredicate([&ModelId](const FTAModelGallery::FTile& T) { return T.Id == ModelId; })) { return false; }
	PressedId.Empty();
	if (OnDropped) { OnDropped(ModelId); }
	return true;
}

void UTAModelGallery::HandleTilePressed(int32 Index)
{
	if (Tiles.IsValidIndex(Index)) { PressedId = Tiles[Index].Id; }
}

void UTAModelGallery::HandleTileReleased(int32 Index, bool bOverButton)
{
	// Released over the tile: the click handler places at the site. Released anywhere else: a drag onto the map.
	if (!bOverButton && Tiles.IsValidIndex(Index) && PressedId == Tiles[Index].Id) { DropOnMap(PressedId); }
	PressedId.Empty();
}
