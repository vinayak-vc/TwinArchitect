#include "UI/TAComponentListView.h"

#include "Blueprint/UserWidget.h"
#include "Styling/UMGCoreStyle.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

UTAComponentListView::UTAComponentListView(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, EntryPool(*this)
{
	SetVisibility(ESlateVisibility::Visible);
}

TSharedRef<SWidget> UTAComponentListView::RebuildWidget()
{
	// A rebuilt Slate list owns new rows: the old entries are no longer on screen.
	RowEntries.Reset();
	EntryPool.ResetPool();

	// Rows handle their own clicks (expand, rename, buttons), so the list itself does not select or take focus.
	ListWidget = SNew(SListView<UObject*>)
		.ListItemsSource(&SlateItems)
		.SelectionMode(ESelectionMode::None)
		.IsFocusable(false)
		.ListViewStyle(&FUMGCoreStyle::Get().GetWidgetStyle<FTableViewStyle>("ListView"))
		.ScrollBarStyle(&FUMGCoreStyle::Get().GetWidgetStyle<FScrollBarStyle>("ScrollBar"))
		.ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
		.OnGenerateRow_UObject(this, &UTAComponentListView::HandleGenerateRow)
		.OnRowReleased_UObject(this, &UTAComponentListView::HandleRowReleased);
	return ListWidget.ToSharedRef();
}

void UTAComponentListView::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	ListWidget.Reset();
	RowEntries.Reset();
	EntryPool.ResetPool(); // cached SObjectWidgets would keep the entries (and everything they reference) alive
}

void UTAComponentListView::SetListItemObjects(const TArray<UObject*>& InItems)
{
	ItemObjects.Reset(InItems.Num());
	SlateItems.Reset(InItems.Num());
	for (UObject* Item : InItems)
	{
		if (Item)
		{
			ItemObjects.Add(Item);
			SlateItems.Add(Item);
		}
	}
	if (ListWidget.IsValid())
	{
		ListWidget->RequestListRefresh();
	}
}

void UTAComponentListView::RequestScrollItemIntoView(UObject* Item)
{
	if (ListWidget.IsValid() && Item)
	{
		ListWidget->RequestScrollIntoView(Item);
	}
}

TSharedRef<ITableRow> UTAComponentListView::HandleGenerateRow(UObject* Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	UUserWidget* Entry = EntryWidgetClass ? EntryPool.GetOrCreateInstance(EntryWidgetClass) : nullptr;
	TSharedPtr<SWidget> Content = Entry ? Entry->GetCachedWidget() : TSharedPtr<SWidget>();
	if (Entry && !Content.IsValid())
	{
		Content = Entry->TakeWidget();
	}
	if (!Entry || !Content.IsValid())
	{
		// No usable entry class: an empty row keeps the list consistent instead of crashing.
		return SNew(STableRow<UObject*>, OwnerTable)[SNullWidget::NullWidget];
	}

	if (EntryBinder)
	{
		EntryBinder(*Entry, Item);
	}

	TSharedRef<STableRow<UObject*>> Row = SNew(STableRow<UObject*>, OwnerTable)
		.ShowSelection(false)
		[
			Content.ToSharedRef()
		];
	RowEntries.Add(&Row.Get(), Entry);
	return Row;
}

void UTAComponentListView::HandleRowReleased(const TSharedRef<ITableRow>& Row)
{
	TWeakObjectPtr<UUserWidget> Entry;
	const SWidget* Key = &Row->AsWidget().Get();
	if (RowEntries.RemoveAndCopyValue(Key, Entry) && Entry.IsValid())
	{
		EntryPool.Release(Entry.Get()); // back to the pool; its Slate stays cached for the next row
	}
}

void UTAComponentListView::LayoutForTest(const FVector2D& Size)
{
	const TSharedRef<SWidget> Widget = TakeWidget();
	const FGeometry Geometry = FGeometry::MakeRoot(Size, FSlateLayoutTransform());
	// Rows are generated in Tick and measured in the prepass that follows: two rounds settle a short list.
	for (int32 Round = 0; Round < 3; ++Round)
	{
		Widget->SlatePrepass(1.f);
		Widget->Tick(Geometry, 0.0, 0.016f);
	}
}
