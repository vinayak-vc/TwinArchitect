#pragma once

#include "CoreMinimal.h"
#include "UI/TAWidgetBase.h"
#include "TAAccordionWidget.generated.h"

class UScrollBox;
class UVerticalBox;
class UButton;
class UTextBlock;
class UTAAccordionWidget;

UENUM(BlueprintType)
enum class ETAAccordionSection : uint8
{
	None,
	ProjectLocation,
	AiBuilder,
	Components,
	FacadeMaterial,
	TimeOfDay,
	Weather,
	My3DModels,
	Layers
};

UCLASS()
class TWINARCHITECT_API UTAAccordionHeaderHandler : public UObject
{
	GENERATED_BODY()

public:
	ETAAccordionSection Section = ETAAccordionSection::None;
	TWeakObjectPtr<UTAAccordionWidget> Owner;

	UFUNCTION()
	void HandleClicked();
};

/**
 * Left accordion panel with 8 sections in VIDEO_SPEC order.
 * Built in C++ via WidgetTree->ConstructWidget. Only one section is open at a time.
 */
UCLASS()
class TWINARCHITECT_API UTAAccordionWidget : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Accordion")
	void ToggleSection(ETAAccordionSection Section);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Accordion")
	void OpenSection(ETAAccordionSection Section);

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|Accordion")
	void CloseAll();

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|Accordion")
	ETAAccordionSection GetOpenSection() const { return OpenSectionInternal; }

	const TArray<FString>& GetSectionTitles() const { return SectionTitles; }
	bool IsSectionBodyVisible(ETAAccordionSection Section) const;
	UVerticalBox* GetSectionBody(ETAAccordionSection Section) const { return SectionBodies.FindRef(Section); }
	UButton* GetHeaderButton(ETAAccordionSection Section) const { return HeaderButtons.FindRef(Section); }
	/** Builds the section tree now (normally deferred to RebuildWidget) so a parent can mount panels into the bodies first. */
	void EnsureBuilt();

	/** BT-63: width the panel is fixed to (USizeBox WidthOverride); 0 before the tree is built. */
	float GetPanelWidth() const;
	class UScrollBox* GetScrollContainer() const { return ScrollContainer; }
	/** BT-4: a header must never open to nothing - every empty body gets an empty-state line. Returns lines added. */
	int32 FillEmptySections();

	/** BT-52: the count badge in a header, "My 3D models (3)". Only My3DModels carries one; other sections are ignored. */
	void SetSectionCount(ETAAccordionSection Section, int32 Count);
	/** The text currently shown in a section's header. */
	FString GetHeaderTitle(ETAAccordionSection Section) const;
	static FString FormatModelsTitle(int32 Count);
	static FString GetEmptyStateText(ETAAccordionSection Section);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

	UFUNCTION(BlueprintImplementableEvent, Category = "TwinArchitect|Accordion")
	void OnSectionStateChanged(ETAAccordionSection NewOpenSection);

private:
	void BuildAccordionTree();
	void RefreshSectionVisibility();

	ETAAccordionSection OpenSectionInternal = ETAAccordionSection::None;

	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> ScrollContainer;

	UPROPERTY(Transient)
	TObjectPtr<class USizeBox> WidthBox;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> SectionsBox;

	TMap<ETAAccordionSection, TObjectPtr<UVerticalBox>> SectionBodies;
	TArray<FString> SectionTitles;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTAAccordionHeaderHandler>> HeaderHandlers;

	UPROPERTY(Transient)
	TMap<ETAAccordionSection, TObjectPtr<UButton>> HeaderButtons;

	UPROPERTY(Transient)
	TMap<ETAAccordionSection, TObjectPtr<UTextBlock>> HeaderChevrons;

	UPROPERTY(Transient)
	TMap<ETAAccordionSection, TObjectPtr<UTextBlock>> HeaderTexts;
};
