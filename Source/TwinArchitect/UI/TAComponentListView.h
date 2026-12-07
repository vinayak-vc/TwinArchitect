#pragma once

#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "Blueprint/UserWidgetPool.h"
#include "TAComponentListView.generated.h"

class ITableRow;
class STableViewBase;
class UUserWidget;
template <typename ItemType> class SListView;

/**
 * A virtualised vertical list whose rows are plain C++ UUserWidget classes ("Placed components", BT-10).
 *
 * Why not UListView: in editor builds UListViewBase::RebuildWidget refuses an entry class that is not a Blueprint
 * ("EntryWidgetClass [..] is not a Blueprint class") and draws that sentence instead of the list. Our rows are built
 * in code (UTAComponentRowWidget), so in PIE the list stayed empty while its header counted the components.
 * RebuildWidget is final there, so it cannot be worked around by a subclass; this widget uses the same public
 * building blocks (SListView + FUserWidgetPool) without that check, so no Blueprint asset is needed.
 *
 * Only the rows on screen exist as widgets. An entry is bound to its item by the binder the owner supplies (the engine's own
 * IUserObjectListEntry::SetListItemObject is private to UListView), so this widget knows nothing about the row type.
 */
UCLASS()
class TWINARCHITECT_API UTAComponentListView : public UWidget
{
	GENERATED_BODY()

public:
	UTAComponentListView(const FObjectInitializer& ObjectInitializer);

	/** The row widget class. Set before the Slate widget is built. */
	void SetEntryWidgetClass(TSubclassOf<UUserWidget> InClass) { EntryWidgetClass = InClass; }
	TSubclassOf<UUserWidget> GetEntryWidgetClass() const { return EntryWidgetClass; }

	/** Called every time a (possibly recycled) row widget is given an item: binds the row to it. */
	void SetEntryBinder(TFunction<void(UUserWidget& Entry, UObject* Item)> InBinder) { EntryBinder = MoveTemp(InBinder); }

	/** Replaces the items. Rows of items that survive are kept (call RefreshFromData on them when their data changed). */
	template <typename T>
	void SetListItems(const TArray<TObjectPtr<T>>& InItems)
	{
		TArray<UObject*> Raw;
		Raw.Reserve(InItems.Num());
		for (const TObjectPtr<T>& Item : InItems)
		{
			Raw.Add(Item);
		}
		SetListItemObjects(Raw);
	}
	void SetListItemObjects(const TArray<UObject*>& InItems);

	int32 GetItemCount() const { return ItemObjects.Num(); }
	/** The row widgets that currently exist (the ones on screen). */
	const TArray<UUserWidget*>& GetDisplayedEntryWidgets() const { return EntryPool.GetActiveWidgets(); }
	void RequestScrollItemIntoView(UObject* Item);

	/** True once the Slate list exists (the error text of a refused entry class would make this false). */
	bool IsListBuilt() const { return ListWidget.IsValid(); }

	/** Tests: lays the list out in a root geometry of this size so Slate generates the visible rows without a window. */
	void LayoutForTest(const FVector2D& Size);

	//~ UWidget
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	TSharedRef<ITableRow> HandleGenerateRow(UObject* Item, const TSharedRef<STableViewBase>& OwnerTable);
	void HandleRowReleased(const TSharedRef<ITableRow>& Row);

	UPROPERTY(Transient)
	TSubclassOf<UUserWidget> EntryWidgetClass;

	/** Keeps the items alive (the Slate list only holds raw pointers into SlateItems). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> ItemObjects;

	UPROPERTY(Transient)
	FUserWidgetPool EntryPool;

	TFunction<void(UUserWidget&, UObject*)> EntryBinder;
	TArray<UObject*> SlateItems;
	TSharedPtr<SListView<UObject*>> ListWidget;
	/** Slate row (as SWidget) -> the entry widget it shows, so a released row returns its entry to the pool. */
	TMap<const SWidget*, TWeakObjectPtr<UUserWidget>> RowEntries;
};
