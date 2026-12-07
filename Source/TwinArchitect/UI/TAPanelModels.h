#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "Models/TAModelLibrary.h"
#include "TAPanelModels.generated.h"

class UButton;
class UImage;
class UTexture2D;
class UTextBlock;
class UVerticalBox;
class UTAPanelModels;
class UTAConfirmDialogWidget;

/** Forwards one model row's button clicks with the row's library id (UButton::OnClicked has no parameters). */
UCLASS(Transient)
class TWINARCHITECT_API UTAModelRowRelay : public UObject
{
	GENERATED_BODY()

public:
	FString ModelId;
	TWeakObjectPtr<UTAPanelModels> Panel;

	UFUNCTION()
	void HandlePlace();

	UFUNCTION()
	void HandleDelete();
};

DECLARE_MULTICAST_DELEGATE_OneParam(FTAOnModelCountChanged, int32 /*Count*/);

/**
 * "My 3D models (n)" section (BT-52, card 51): an Import model button (.glb / .gltf), the list of library models
 * (thumbnail, name, size, delete), and click-model-then-click-map placement through the point draw tool.
 *
 *  - The library (UTAModelLibrary) is the source of truth; the list follows its OnChanged event.
 *  - Import never throws: a refused file shows its reason on the status line and as a toast.
 *  - Delete always asks first (confirm dialog of the HUD). Deleting a model also removes its placed copies from the
 *    current project, so nothing is left pointing at a model that is gone.
 */
UCLASS()
class TWINARCHITECT_API UTAPanelModels : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	static FString GetEmptyText();
	static FString GetHintText();
	/** "12.3k triangles · 4.0 × 2.0 × 1.5 m" */
	static FString FormatStats(const FTAModelEntry& Entry);

	UTAModelLibrary* GetLibrary() const;

	/** Import button: native file dialog, then ImportFromPath. */
	UFUNCTION()
	void OnImportClicked();

	/** Imports a file into the library (what the button does after picking). Result is also shown as status + toast. */
	FTAModelImportResult ImportFromPath(const FString& Path);

	/** Arms click-to-place for a library model (row click). False for an unknown id. */
	bool BeginPlacing(const FString& ModelId);
	void CancelPlacing();
	bool IsPlacing() const { return !PlacingId.IsEmpty(); }
	const FString& GetPlacingId() const { return PlacingId; }
	/** Called by the player controller when the placement ends (placed or cancelled). */
	void HandleDrawEnded(bool bCreated);

	/** Delete button: asks through the HUD's confirm dialog. Returns false if no dialog is available (nothing is deleted). */
	bool RequestDelete(const FString& ModelId);
	/** Deletes now: the model's placed copies in the current project, then the library entry. */
	bool DeleteModel(const FString& ModelId);
	/** Placed copies of a model in the current project. */
	int32 CountPlacedCopies(const FString& ModelId) const;
	/** Tests: ask through this dialog instead of the HUD's (a panel outside a HUD has none). */
	void SetConfirmDialogForTest(UTAConfirmDialogWidget* Dialog);

	// ---- Read-back for tests / the HUD ----
	int32 GetRowCount() const { return RowIds.Num(); }
	FString GetRowId(int32 Index) const { return RowIds.IsValidIndex(Index) ? RowIds[Index] : FString(); }
	FString GetRowName(int32 Index) const;
	FString GetRowStats(int32 Index) const;
	/** The row's thumbnail image has a texture. */
	bool RowHasThumbnail(int32 Index) const;
	UButton* GetImportButton() const { return ImportButton; }
	UButton* GetRowPlaceButton(int32 Index) const { return PlaceButtons.IsValidIndex(Index) ? PlaceButtons[Index].Get() : nullptr; }
	UButton* GetRowDeleteButton(int32 Index) const { return DeleteButtons.IsValidIndex(Index) ? DeleteButtons[Index].Get() : nullptr; }
	FString GetStatusText() const;
	FString GetHintString() const;
	bool IsEmptyStateVisible() const;
	/** Re-reads the library into the list. Runs on every library change. */
	void Refresh();

	/** The count badge: fired with the library size after every change (the HUD puts it in the section header). */
	FTAOnModelCountChanged OnCountChanged;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void BuildWidgetTree();
	void SetStatus(const FString& Text);
	void SetHint(const FString& Text);
	/** The row being placed is tinted. */
	void UpdateRowHighlight();
	UTexture2D* GetThumbnail(const FString& Id);
	void BindLibrary();
	void UnbindLibrary();

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> RootBox;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HintText;
	UPROPERTY(Transient)
	TObjectPtr<UButton> ImportButton;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StatusText;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EmptyText;
	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> ListBox;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> PlaceButtons;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> DeleteButtons;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UImage>> ThumbImages;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> NameTexts;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> StatsTexts;
	TArray<FString> StatsFull; // the whole stats line of each row (the row shows it on two lines)
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTAModelRowRelay>> Relays;
	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UTexture2D>> Thumbnails;

	UPROPERTY(Transient)
	TObjectPtr<UTAConfirmDialogWidget> ConfirmDialogOverride;

	TArray<FString> RowIds;
	FString PlacingId;
	FDelegateHandle LibraryChangedHandle;
	TWeakObjectPtr<UTAModelLibrary> BoundLibrary;
};
