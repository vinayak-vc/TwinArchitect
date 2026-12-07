#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "UI/TAWidgetBase.h"
#include "Semantic/TASemanticTools.h"
#include "Semantic/TAIfcImport.h"
#include "TASemanticMapperScreen.generated.h"

class UVerticalBox;
class UWidget;
class UTAIfcPreviewView;
class UTAGraphView;

/**
 * G2-12..G2-20 (BT-107..BT-115): the Semantic Mapper screen. A full-screen light-theme page: header with Load IFC and the ASSETS / TAGGED /
 * RELATIONS counters; tabs Auto-Tagging | 3D Model | Relationships; the ontology tree and the imported-assets list on the left.
 *  - Auto-Tagging: the building summary, Run auto-tagging with its staged texts, the metadata editor for the chosen asset, Ask AI.
 *  - 3D Model: a box preview of the IFC elements (drag = orbit, wheel = zoom, click = select), the category legend with Isolate, Fit, Show all,
 *    the Transform panel and Place in twin. The preview draws element BOUNDS, not the real triangles (a mesh actor is separate work).
 *  - Relationships: the force-directed graph with focus-on-click, the inspector and a form to create a relationship.
 * All rules are in FTAIfcImport / FTAAutoTagger / FTAMetadataEditor / FTARelationshipGraph / FTAIfcViewerState / FTASemanticAssist / FTAIfcLink;
 * this widget shows them. Ask AI answers factual questions locally; a question that needs a real model says the assistant is not connected.
 */
UCLASS()
class TWINARCHITECT_API UTASemanticMapperScreen : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	static constexpr float LeftWidth = 300.f;
	static constexpr float RightWidth = 320.f;

	void ShowScreen();
	void HideScreen();
	bool IsShowing() const { return bShowing; }
	void SelectTab(int32 InTab);
	int32 GetTab() const { return Tab; }
	/** True once an IFC is read (the actions that need the model wait for this). */
	bool HasModel() const { return Model.IsValid(); }
	/** Turns the 3D preview (the showcase orbits it slowly); repaints only the picture. */
	void OrbitPreview(double DeltaYawDeg);
	TFunction<void()> OnClose;

	// Actions (the buttons call these; tests drive them like a click).
	/** Starts an import of a file (the picker has chosen it). */
	void ActionImport(const FString& Path);
	void ActionLoadIfcClicked();
	void ActionCancelImport();
	void ActionRunAutoTag();
	void ActionSelectAsset(const FGuid& AssetId);
	void ActionSaveMetadata();
	void ActionIsolate(int32 Category);
	void ActionShowAll();
	void ActionFit();
	void ActionPlaceInTwin();
	void ActionSelectNode(int32 NodeIndex);
	void ActionSelectEdge(int32 EdgeIndex);
	void ActionCreateRelationship();
	void ActionDeleteSelectedEdge();
	void ActionAsk(const FString& Question);
	/** Polls the import job; true while it is running. Public for tests. */
	bool PollImport();
	void Refresh();

	const FTASemanticStore& GetStore() const { return Work; }
	FTAMetadataEditor& GetEditor() { return Editor; }
	FTAIfcViewerState* GetViewer() const { return Viewer.Get(); }
	FString GetLastMessage() const { return LastMessage; }
	FString GetAnswer() const { return Answer; }

	// What is on screen (tests).
	int32 GetAssetRowsShown() const { return AssetRowsShown; }
	int32 GetTreeRowsShown() const { return TreeRowsShown; }
	int32 GetLegendRowsShown() const { return LegendRowsShown; }
	FString GetCountersShown() const { return CountersShown; }
	FString GetSubtitleShown() const { return SubtitleShown; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void BuildTree();
	UWidget* BuildLeft();
	UWidget* BuildAutoTag();
	UWidget* BuildInspector();
	UWidget* Build3D();
	UWidget* BuildRelationships();
	bool Tick1s(float);
	void Commit();
	void Done(const FString& Message, bool bError = false);
	void Load();
	FString ProjectDir() const;
	void RebuildGraph();

	bool bShowing = false;
	int32 Tab = 0;
	FTASemanticStore Work;
	FGuid SelectedAsset;
	FTAMetadataEditor Editor;
	FTAIfcImportJob Job;
	TSharedPtr<FTAIfcModel> Model;
	TSharedPtr<FTAIfcViewerState> Viewer;
	TSharedPtr<FTARelationshipGraph> Graph;
	int32 FocusNode = INDEX_NONE;
	int32 SelectedEdge = INDEX_NONE;
	FString StageText;
	FString AutoTagStage;
	FString LastMessage;
	FString Answer;
	FString NewRelType = TEXT("located_in");
	FGuid RelFrom, RelTo;
	FTSTicker::FDelegateHandle TickerHandle;
	bool bRefreshing = false;

	int32 AssetRowsShown = 0, TreeRowsShown = 0, LegendRowsShown = 0;
	FString CountersShown, SubtitleShown;

	UPROPERTY(Transient) TObjectPtr<UVerticalBox> Root;
	UPROPERTY(Transient) TObjectPtr<UTAIfcPreviewView> Preview;
	UPROPERTY(Transient) TObjectPtr<UTAGraphView> GraphView;
};
