#include "UI/TAPanelModels.h"
#include "UI/TAGlassSkin.h"
#include "Camera/TAPlayerController.h"
#include "Components/TAComponentEditService.h"
#include "Components/TAComponentService.h"
#include "Core/TALog.h"
#include "Core/TAProjectSubsystem.h"
#include "UI/TAConfirmDialogWidget.h"
#include "UI/TAFilePicker.h"
#include "UI/TAHudWidget.h"
#include "UI/TAStyledControls.h"
#include "UI/TAToastSubsystem.h"
#include "UI/TAUITheme.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"

namespace TAPanelModelsPrivate
{
	constexpr float ThumbSize = 44.f;
	/** Status line text is cut to this many characters (a status never grows the panel). */
	constexpr int32 MaxStatusChars = 160;

	const UTAUITheme* ResolveTheme(const UTAUITheme* Theme)
	{
		return Theme ? Theme : GetDefault<UTAUITheme>();
	}

	static void ShowToast(const UWidget* Widget, const FString& Text, ETAToastKind Kind)
	{
		if (UGameInstance* GI = Widget ? Widget->GetGameInstance() : nullptr)
		{
			if (UTAToastSubsystem* Toasts = GI->GetSubsystem<UTAToastSubsystem>())
			{
				Toasts->Show(Text, Kind);
			}
		}
	}
}

void UTAModelRowRelay::HandlePlace()
{
	if (UTAPanelModels* P = Panel.Get())
	{
		if (P->IsPlacing() && P->GetPlacingId() == ModelId)
		{
			P->CancelPlacing(); // a second click on the armed model cancels, as in the Components grid
		}
		else
		{
			P->BeginPlacing(ModelId);
		}
	}
}

void UTAModelRowRelay::HandleDelete()
{
	if (UTAPanelModels* P = Panel.Get())
	{
		P->RequestDelete(ModelId);
	}
}

// ---------------------------------------------------------------------------------------------
// Static text
// ---------------------------------------------------------------------------------------------

FString UTAPanelModels::GetEmptyText()
{
	return TEXT("No 3D models yet — use Import model to add a .glb or .gltf file.");
}

FString UTAPanelModels::GetHintText()
{
	return TEXT("Import a .glb or .gltf, click a model, then click the map to place it.");
}

FString UTAPanelModels::FormatStats(const FTAModelEntry& Entry)
{
	const FString Tris = Entry.Triangles >= 1000
		? FString::Printf(TEXT("%.1fk"), Entry.Triangles / 1000.0)
		: FString::FromInt(Entry.Triangles);
	return FString::Printf(TEXT("%s triangles · %.1f × %.1f × %.1f m"), *Tris, Entry.SizeM.X, Entry.SizeM.Y, Entry.SizeM.Z);
}

// ---------------------------------------------------------------------------------------------
// Construction / lifetime
// ---------------------------------------------------------------------------------------------

TSharedRef<SWidget> UTAPanelModels::RebuildWidget()
{
	BuildWidgetTree();
	UTAUITheme::ApplyTextStyles(WidgetTree);
	return Super::RebuildWidget();
}

void UTAPanelModels::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildWidgetTree();
	UTAUITheme::ApplyTextStyles(WidgetTree);
}

void UTAPanelModels::NativeConstruct()
{
	Super::NativeConstruct();
	BindLibrary();
	Refresh();
}

void UTAPanelModels::NativeDestruct()
{
	UnbindLibrary();
	Super::NativeDestruct();
}

UTAModelLibrary* UTAPanelModels::GetLibrary() const
{
	UGameInstance* GI = GetGameInstance();
	return GI ? GI->GetSubsystem<UTAModelLibrary>() : nullptr;
}

void UTAPanelModels::BindLibrary()
{
	UTAModelLibrary* Library = GetLibrary();
	if (Library == BoundLibrary.Get())
	{
		return;
	}
	UnbindLibrary();
	if (Library)
	{
		BoundLibrary = Library;
		LibraryChangedHandle = Library->OnChanged.AddUObject(this, &UTAPanelModels::Refresh);
	}
}

void UTAPanelModels::UnbindLibrary()
{
	if (UTAModelLibrary* Library = BoundLibrary.Get())
	{
		Library->OnChanged.Remove(LibraryChangedHandle);
	}
	LibraryChangedHandle.Reset();
	BoundLibrary.Reset();
}

void UTAPanelModels::BuildWidgetTree()
{
	using namespace TAPanelModelsPrivate;
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	const UTAUITheme* T = ResolveTheme(Theme);

	RootBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ModelsRootBox"));
	WidgetTree->RootWidget = RootBox;

	HintText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ModelsHintCaption"));
	HintText->SetText(FText::FromString(GetHintText()));
	HintText->SetColorAndOpacity(FSlateColor(T->TextMuted));
	HintText->SetAutoWrapText(true);
	HintText->SetWrapTextAt(300.f);
	if (UVerticalBoxSlot* S = RootBox->AddChildToVerticalBox(HintText))
	{
		S->SetPadding(FMargin(8.f, 6.f, 8.f, 4.f));
	}

	ImportButton = TAStyledControls::MakeButton(WidgetTree, TEXT("ImportModelButton"), TEXT("Import model"), ETAButtonVariant::Primary, T);
	ImportButton->SetToolTipText(FText::FromString(TEXT("Import a .glb or .gltf (up to 200 MB). Self-contained files only; animations are ignored.")));
	ImportButton->OnClicked.AddDynamic(this, &UTAPanelModels::OnImportClicked);
	if (UVerticalBoxSlot* S = RootBox->AddChildToVerticalBox(ImportButton))
	{
		S->SetPadding(FMargin(8.f, 2.f, 8.f, 4.f));
	}

	StatusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ModelsStatusHint"));
	StatusText->SetColorAndOpacity(FSlateColor(T->TextMuted));
	StatusText->SetAutoWrapText(true);
	StatusText->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* S = RootBox->AddChildToVerticalBox(StatusText))
	{
		S->SetPadding(FMargin(8.f, 0.f, 8.f, 4.f));
	}

	EmptyText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ModelsEmptyHint"));
	EmptyText->SetText(FText::FromString(GetEmptyText()));
	EmptyText->SetColorAndOpacity(FSlateColor(T->TextMuted));
	EmptyText->SetAutoWrapText(true);
	if (UVerticalBoxSlot* S = RootBox->AddChildToVerticalBox(EmptyText))
	{
		S->SetPadding(FMargin(8.f, 6.f));
	}

	ListBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ModelsList"));
	RootBox->AddChildToVerticalBox(ListBox);
}

// ---------------------------------------------------------------------------------------------
// List
// ---------------------------------------------------------------------------------------------

UTexture2D* UTAPanelModels::GetThumbnail(const FString& Id)
{
	if (const TObjectPtr<UTexture2D>* Cached = Thumbnails.Find(Id))
	{
		return Cached->Get();
	}
	UTAModelLibrary* Library = GetLibrary();
	TArray<uint8> Bytes;
	if (!Library || !FFileHelper::LoadFileToArray(Bytes, *Library->GetThumbnailPath(Id)) || Bytes.Num() == 0 || Bytes.Num() > 4 * 1024 * 1024)
	{
		return nullptr;
	}
	UTexture2D* Tex = FImageUtils::ImportBufferAsTexture2D(Bytes);
	if (Tex)
	{
		Thumbnails.Add(Id, Tex);
	}
	return Tex;
}

void UTAPanelModels::Refresh()
{
	using namespace TAPanelModelsPrivate;
	BuildWidgetTree();
	if (!ListBox)
	{
		return;
	}
	const UTAUITheme* T = ResolveTheme(Theme);
	UTAModelLibrary* Library = GetLibrary();
	const TArray<FTAModelEntry> Models = Library ? Library->GetModels() : TArray<FTAModelEntry>();

	ListBox->ClearChildren();
	RowIds.Reset();
	PlaceButtons.Reset();
	DeleteButtons.Reset();
	ThumbImages.Reset();
	NameTexts.Reset();
	StatsTexts.Reset();
	StatsFull.Reset();
	Relays.Reset();
	for (auto It = Thumbnails.CreateIterator(); It; ++It)
	{
		if (!Models.ContainsByPredicate([&It](const FTAModelEntry& E) { return E.Id == It.Key(); }))
		{
			It.RemoveCurrent();
		}
	}
	if (!PlacingId.IsEmpty() && !Models.ContainsByPredicate([this](const FTAModelEntry& E) { return E.Id == PlacingId; }))
	{
		PlacingId.Empty(); // the armed model was deleted
	}

	for (const FTAModelEntry& Entry : Models)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), NAME_None);

		UButton* PlaceBtn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), NAME_None);
		PlaceBtn->SetToolTipText(FText::FromString(TEXT("Click, then click the map to place · Shift-click keeps placing · Esc cancels")));
		UHorizontalBox* Inner = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), NAME_None);

		USizeBox* ThumbBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), NAME_None);
		ThumbBox->SetWidthOverride(ThumbSize);
		ThumbBox->SetHeightOverride(ThumbSize);
		UImage* Thumb = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), NAME_None);
		if (UTexture2D* Tex = GetThumbnail(Entry.Id))
		{
			Thumb->SetBrushFromTexture(Tex, false);
		}
		else
		{
			Thumb->SetColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.f)); // no thumbnail: leave the slot blank
		}
		ThumbBox->AddChild(Thumb);
		if (UHorizontalBoxSlot* S = Inner->AddChildToHorizontalBox(ThumbBox))
		{
			S->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
			S->SetVerticalAlignment(VAlign_Center);
		}

		UVerticalBox* Texts = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), NAME_None);
		UTextBlock* Name = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), NAME_None);
		Name->SetText(FText::FromString(Entry.Name));
		Name->SetColorAndOpacity(FSlateColor(T->TextPrimary));
		Texts->AddChildToVerticalBox(Name);
		UTextBlock* Stats = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), NAME_None);
		// Two short lines (triangles, then size): one long line wrapped over the next row.
		FString StatsA, StatsB;
		if (!FormatStats(Entry).Split(TEXT(" · "), &StatsA, &StatsB)) { StatsA = FormatStats(Entry); }
		Stats->SetText(FText::FromString(StatsA));
		Stats->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::Regular, UTAUITheme::TextSizeCaption));
		Stats->SetColorAndOpacity(FSlateColor(T->TextMuted));
		Stats->SetAutoWrapText(false);
		Stats->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		Name->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		Texts->AddChildToVerticalBox(Stats);
		if (!StatsB.IsEmpty())
		{
			UTextBlock* Size = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), NAME_None);
			Size->SetText(FText::FromString(StatsB));
			Size->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::Regular, UTAUITheme::TextSizeCaption));
			Size->SetColorAndOpacity(FSlateColor(T->TextMuted));
			Texts->AddChildToVerticalBox(Size);
		}
		if (UHorizontalBoxSlot* S = Inner->AddChildToHorizontalBox(Texts))
		{
			S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			S->SetVerticalAlignment(VAlign_Center);
		}
		PlaceBtn->SetContent(Inner);

		UTAModelRowRelay* Relay = NewObject<UTAModelRowRelay>(this);
		Relay->ModelId = Entry.Id;
		Relay->Panel = this;
		PlaceBtn->OnClicked.AddDynamic(Relay, &UTAModelRowRelay::HandlePlace);
		if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(PlaceBtn))
		{
			S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		}

		UButton* DeleteBtn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), NAME_None);
		UTextBlock* DeleteTxt = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), NAME_None);
		DeleteTxt->SetText(FText::FromString(TEXT("✕")));
		DeleteBtn->SetContent(DeleteTxt);
		DeleteBtn->SetToolTipText(FText::FromString(TEXT("Delete this model from the library")));
		DeleteBtn->OnClicked.AddDynamic(Relay, &UTAModelRowRelay::HandleDelete);
		if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(DeleteBtn))
		{
			S->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
			S->SetVerticalAlignment(VAlign_Center);
		}

		if (UVerticalBoxSlot* S = ListBox->AddChildToVerticalBox(Row))
		{
			S->SetPadding(FMargin(8.f, 2.f));
		}
		RowIds.Add(Entry.Id);
		PlaceButtons.Add(PlaceBtn);
		DeleteButtons.Add(DeleteBtn);
		ThumbImages.Add(Thumb);
		NameTexts.Add(Name);
		StatsTexts.Add(Stats);
		StatsFull.Add(FormatStats(Entry));
		Relays.Add(Relay);
	}

	if (EmptyText)
	{
		EmptyText->SetVisibility(Models.Num() == 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	UTAUITheme::ApplyTextStyles(WidgetTree);
	UpdateRowHighlight();
	OnCountChanged.Broadcast(Models.Num());
}

FString UTAPanelModels::GetRowName(int32 Index) const
{
	return NameTexts.IsValidIndex(Index) && NameTexts[Index] ? NameTexts[Index]->GetText().ToString() : FString();
}

FString UTAPanelModels::GetRowStats(int32 Index) const
{
	return StatsFull.IsValidIndex(Index) ? StatsFull[Index] : FString();
}

bool UTAPanelModels::RowHasThumbnail(int32 Index) const
{
	if (!ThumbImages.IsValidIndex(Index) || !ThumbImages[Index])
	{
		return false;
	}
	return Cast<UTexture2D>(ThumbImages[Index]->GetBrush().GetResourceObject()) != nullptr;
}

FString UTAPanelModels::GetStatusText() const
{
	return StatusText ? StatusText->GetText().ToString() : FString();
}

FString UTAPanelModels::GetHintString() const
{
	return HintText ? HintText->GetText().ToString() : FString();
}

bool UTAPanelModels::IsEmptyStateVisible() const
{
	return EmptyText && EmptyText->GetVisibility() == ESlateVisibility::Visible;
}

void UTAPanelModels::SetStatus(const FString& Text)
{
	if (StatusText)
	{
		StatusText->SetText(FText::FromString(Text.Left(TAPanelModelsPrivate::MaxStatusChars)));
		StatusText->SetVisibility(Text.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	}
}

void UTAPanelModels::SetHint(const FString& Text)
{
	if (HintText)
	{
		HintText->SetText(FText::FromString(Text));
	}
}

void UTAPanelModels::UpdateRowHighlight()
{
	const UTAUITheme* T = TAPanelModelsPrivate::ResolveTheme(Theme);
	for (int32 i = 0; i < PlaceButtons.Num(); ++i)
	{
		if (PlaceButtons[i])
		{
			PlaceButtons[i]->SetBackgroundColor(RowIds[i] == PlacingId ? TAStyledControls::TintedAccent(T, 0.25f) : FTAGlassSkin::IdleFill());
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Import
// ---------------------------------------------------------------------------------------------

void UTAPanelModels::OnImportClicked()
{
	FString Path;
	const ETAFilePickResult Result = TAFilePicker::PickFile(
		TEXT("Select a 3D model"), TEXT("3D models (*.glb;*.gltf)|*.glb;*.gltf"), Path);
	if (Result == ETAFilePickResult::Picked)
	{
		ImportFromPath(Path);
	}
	else if (Result == ETAFilePickResult::Unavailable)
	{
		const FString Message = TEXT("The file dialog is not available here.");
		SetStatus(Message);
		TAPanelModelsPrivate::ShowToast(this, Message, ETAToastKind::Warning);
	}
	// Cancelled: nothing to do.
}

FTAModelImportResult UTAPanelModels::ImportFromPath(const FString& Path)
{
	UTAModelLibrary* Library = GetLibrary();
	if (!Library)
	{
		FTAModelImportResult None;
		None.Error = TEXT("The model library is not available.");
		SetStatus(None.Error);
		return None;
	}
	FTAModelImportResult Result = Library->ImportFile(Path);
	if (Result.bOk)
	{
		FString Status = FString::Printf(TEXT("Imported %s (%s)."), *Result.Entry.Name, *FormatStats(Result.Entry));
		if (Result.Warnings.Num() > 0)
		{
			Status += TEXT(" Note: ") + Result.Warnings[0];
		}
		SetStatus(Status);
		TAPanelModelsPrivate::ShowToast(this, FString::Printf(TEXT("Imported %s — click it, then click the map to place."), *Result.Entry.Name), ETAToastKind::Success);
	}
	else
	{
		SetStatus(TEXT("Not imported: ") + Result.Error);
		TAPanelModelsPrivate::ShowToast(this, TEXT("Model not imported: ") + Result.Error, ETAToastKind::Error);
	}
	return Result;
}

// ---------------------------------------------------------------------------------------------
// Placement
// ---------------------------------------------------------------------------------------------

bool UTAPanelModels::BeginPlacing(const FString& ModelId)
{
	UTAModelLibrary* Library = GetLibrary();
	const FTAModelEntry* Entry = Library ? Library->Find(ModelId) : nullptr;
	if (!Entry)
	{
		return false;
	}
	PlacingId = ModelId;
	SetHint(FString::Printf(TEXT("Click on the map to place %s · Shift-click keeps placing · Esc cancels."), *Entry->Name));
	UpdateRowHighlight();
	if (ATAPlayerController* PC = Cast<ATAPlayerController>(GetOwningPlayer()))
	{
		PC->StartPlacingModel(ModelId, this);
	}
	return true;
}

void UTAPanelModels::CancelPlacing()
{
	const bool bWasPlacing = IsPlacing();
	PlacingId.Empty();
	SetHint(GetHintText());
	UpdateRowHighlight();
	if (bWasPlacing)
	{
		if (ATAPlayerController* PC = Cast<ATAPlayerController>(GetOwningPlayer()))
		{
			PC->CancelDrawing();
		}
	}
}

void UTAPanelModels::HandleDrawEnded(bool bCreated)
{
	// One placement per pick (Shift keeps the tool armed inside the controller, so this only fires when it ends).
	PlacingId.Empty();
	SetHint(GetHintText());
	UpdateRowHighlight();
}

// ---------------------------------------------------------------------------------------------
// Delete
// ---------------------------------------------------------------------------------------------

int32 UTAPanelModels::CountPlacedCopies(const FString& ModelId) const
{
	int32 Count = 0;
	if (const UTAProjectSubsystem* Project = GetProjectSubsystem())
	{
		for (const FTAPlacedComponent& C : Project->GetProject().Components)
		{
			Count += (C.Type == ETAComponentType::Model && C.ModelId == ModelId) ? 1 : 0;
		}
	}
	return Count;
}

void UTAPanelModels::SetConfirmDialogForTest(UTAConfirmDialogWidget* Dialog)
{
	ConfirmDialogOverride = Dialog;
}

bool UTAPanelModels::RequestDelete(const FString& ModelId)
{
	UTAModelLibrary* Library = GetLibrary();
	const FTAModelEntry* Entry = Library ? Library->Find(ModelId) : nullptr;
	UTAHudWidget* Hud = GetTypedOuter<UTAHudWidget>();
	UTAConfirmDialogWidget* Dialog = ConfirmDialogOverride ? ConfirmDialogOverride.Get() : (Hud ? Hud->GetConfirmDialog() : nullptr);
	if (!Entry || !Dialog)
	{
		return false; // never delete without the confirmation
	}
	const int32 Copies = CountPlacedCopies(ModelId);
	const FString Message = Copies > 0
		? FString::Printf(TEXT("The model is removed from your library, and its %d placed %s in this project %s removed too. This can't be undone."),
			Copies, Copies == 1 ? TEXT("copy") : TEXT("copies"), Copies == 1 ? TEXT("is") : TEXT("are"))
		: FString(TEXT("The model is removed from your library. This can't be undone."));
	TWeakObjectPtr<UTAPanelModels> WeakThis(this);
	Dialog->ShowDialog(
		FText::FromString(FString::Printf(TEXT("Delete %s?"), *Entry->Name)),
		FText::FromString(Message),
		{ FText::FromString(TEXT("Delete")), FText::FromString(TEXT("Cancel")) },
		[WeakThis, ModelId](int32 Choice)
		{
			if (UTAPanelModels* Self = WeakThis.Get())
			{
				if (Choice == 0)
				{
					Self->DeleteModel(ModelId);
				}
			}
		});
	return true;
}

bool UTAPanelModels::DeleteModel(const FString& ModelId)
{
	UTAModelLibrary* Library = GetLibrary();
	const FTAModelEntry* Entry = Library ? Library->Find(ModelId) : nullptr;
	if (!Entry)
	{
		return false;
	}
	const FString Name = Entry->Name;
	if (PlacingId == ModelId)
	{
		CancelPlacing();
	}
	// Placed copies first, so nothing is left pointing at a deleted model. One undo step, one scene rebuild.
	if (UTAProjectSubsystem* Project = GetProjectSubsystem())
	{
		TArray<FGuid> Ids;
		for (const FTAPlacedComponent& C : Project->GetProject().Components)
		{
			if (C.Type == ETAComponentType::Model && C.ModelId == ModelId)
			{
				Ids.Add(C.Id);
			}
		}
		UWorld* World = GetWorld();
		UTAComponentEditService* Edit = World ? World->GetSubsystem<UTAComponentEditService>() : nullptr;
		UTAComponentService* Components = World ? World->GetSubsystem<UTAComponentService>() : nullptr;
		if (Edit && Ids.Num() > 0) { Edit->BeginInteraction(); }
		if (Components) { Components->BeginBatch(); }
		for (const FGuid& Id : Ids)
		{
			Project->RemoveComponent(Id);
		}
		if (Components) { Components->EndBatch(); }
		if (Edit && Ids.Num() > 0) { Edit->EndInteraction(); }
	}
	const bool bRemoved = Library->RemoveModel(ModelId); // fires OnChanged -> Refresh
	if (bRemoved)
	{
		SetStatus(FString::Printf(TEXT("Deleted %s."), *Name));
		TAPanelModelsPrivate::ShowToast(this, FString::Printf(TEXT("Deleted %s"), *Name), ETAToastKind::Info);
	}
	return bRemoved;
}
