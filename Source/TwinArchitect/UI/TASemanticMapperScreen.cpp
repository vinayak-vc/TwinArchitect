#include "UI/TASemanticMapperScreen.h"

#include "Components/ScrollBox.h"
#include "Components/Spacer.h"
#include "Components/WrapBox.h"
#include "Core/TAProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "UI/TAFilePicker.h"
#include "UI/TAScreenControls.h"
#include "UI/TAScreenUi.h"
#include "UI/TAToastSubsystem.h"

using namespace TADesignerUi;

namespace TAMapperUi
{
	static FString ClassLabel(const FTAOntology& O, const FString& Id)
	{
		const FTAOntologyClass* C = O.Find(Id);
		return C ? FString::Printf(TEXT("%s (%s)"), *C->Label, *C->Id) : Id;
	}
	static FString ClassIdOf(const FString& Label)
	{
		int32 Open = INDEX_NONE;
		return (Label.FindLastChar(TEXT('('), Open) && Label.EndsWith(TEXT(")"))) ? Label.Mid(Open + 1, Label.Len() - Open - 2) : Label;
	}
	static void Flatten(const FTAOntologyNode& N, int32 Depth, TArray<TPair<int32, const FTAOntologyNode*>>& Out)
	{
		Out.Add(TPair<int32, const FTAOntologyNode*>(Depth, &N));
		for (const FTAOntologyNode& K : N.Children) { Flatten(K, Depth + 1, Out); }
	}
}

TSharedRef<SWidget> UTASemanticMapperScreen::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UTASemanticMapperScreen::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	UBorder* Back = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("MapperBackdrop"));
	Back->SetBrush(TAStyledControls::MakeRoundedBrush(UTAUITheme::PageColour(), UTAUITheme::PageColour(), 0.f, 0.f));
	WidgetTree->RootWidget = Back;
	Root = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("MapperRoot"));
	Back->SetContent(Root);
	SetVisibility(ESlateVisibility::Collapsed);
}

void UTASemanticMapperScreen::NativeConstruct()
{
	Super::NativeConstruct();
	if (!TickerHandle.IsValid()) { TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UTASemanticMapperScreen::Tick1s), 0.25f); }
}

void UTASemanticMapperScreen::NativeDestruct()
{
	if (TickerHandle.IsValid()) { FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle); TickerHandle.Reset(); }
	Super::NativeDestruct();
}

bool UTASemanticMapperScreen::Tick1s(float)
{
	if (bShowing && Job.IsRunning()) { PollImport(); }
	return true;
}

FString UTASemanticMapperScreen::ProjectDir() const
{
	if (const UGameInstance* GI = (GetWorld() ? GetWorld()->GetGameInstance() : nullptr))
	{
		if (const UTAProjectSubsystem* P = GI->GetSubsystem<UTAProjectSubsystem>())
		{
			return FPaths::ConvertRelativePathToFull(UTAProjectSubsystem::GetProjectsDir() / P->GetProject().ProjectId.ToString(EGuidFormats::DigitsWithHyphens));
		}
	}
	return FString();
}

void UTASemanticMapperScreen::Load()
{
	if (const UGameInstance* GI = (GetWorld() ? GetWorld()->GetGameInstance() : nullptr))
	{
		if (const UTAProjectSubsystem* P = GI->GetSubsystem<UTAProjectSubsystem>()) { Work = P->GetProject().Semantic; }
	}
}

void UTASemanticMapperScreen::Commit()
{
	if (UGameInstance* GI = (GetWorld() ? GetWorld()->GetGameInstance() : nullptr)) { if (UTAProjectSubsystem* P = GI->GetSubsystem<UTAProjectSubsystem>()) { P->SetSemanticStore(Work); } }
}

void UTASemanticMapperScreen::Done(const FString& Message, bool bError)
{
	LastMessage = Message;
	if (UGameInstance* GI = (GetWorld() ? GetWorld()->GetGameInstance() : nullptr)) { if (UTAToastSubsystem* T = GI->GetSubsystem<UTAToastSubsystem>()) { T->Show(Message, bError ? ETAToastKind::Error : ETAToastKind::Success, 4.f); } }
}

void UTASemanticMapperScreen::ShowScreen()
{
	if (!Root) { TakeWidget(); } // builds the widget tree
	Load();
	bShowing = true;
	SetVisibility(ESlateVisibility::Visible);
	if (!Viewer.IsValid()) { Viewer = MakeShared<FTAIfcViewerState>(); }
	// A project that already has an IFC but no model in memory re-reads the stored copy (off the game thread).
	if (!Model.IsValid() && Work.IfcModels.Num() > 0 && !Job.IsRunning())
	{
		FTAIfcImportOptions O;
		Job.Start(ProjectDir() / Work.IfcModels.Last().StoredRelPath, O);
		StageText = TEXT("Reading the stored IFC...");
	}
	Refresh();
}

void UTASemanticMapperScreen::HideScreen()
{
	if (!bShowing) { return; }
	bShowing = false;
	SetVisibility(ESlateVisibility::Collapsed);
	if (OnClose) { OnClose(); }
}

void UTASemanticMapperScreen::SelectTab(int32 InTab) { Tab = FMath::Clamp(InTab, 0, 2); if (Tab == 2) { RebuildGraph(); } Refresh(); }

void UTASemanticMapperScreen::RebuildGraph()
{
	Graph = MakeShared<FTARelationshipGraph>();
	Graph->Build(Work);
	Graph->Layout();
	FocusNode = INDEX_NONE;
	SelectedEdge = INDEX_NONE;
}

// ---------------------------------------------------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------------------------------------------------

void UTASemanticMapperScreen::ActionLoadIfcClicked()
{
	FString Path;
	if (TAFilePicker::PickFile(TEXT("Load IFC file"), TEXT("IFC File (*.ifc)|*.ifc"), Path) == ETAFilePickResult::Picked) { ActionImport(Path); }
	else { Done(TEXT("No file was chosen."), true); }
}

void UTASemanticMapperScreen::ActionImport(const FString& Path)
{
	if (Job.IsRunning()) { Done(TEXT("An import is already running."), true); return; }
	FTAIfcImportOptions O;
	O.ProjectDir = ProjectDir();
	Job.Start(Path, O);
	StageText = FString::Printf(TEXT("Parsing %s ..."), *FPaths::GetCleanFilename(Path));
	Refresh();
}

void UTASemanticMapperScreen::ActionCancelImport() { Job.Cancel(); }

bool UTASemanticMapperScreen::PollImport()
{
	const FTAIfcImportJob::EState S = Job.Poll();
	if (S == FTAIfcImportJob::EState::Running) { StageText = FString::Printf(TEXT("%s  %d%%"), *Job.GetStageText(), FMath::RoundToInt(Job.GetProgress() * 100.f)); Refresh(); return true; }
	if (S == FTAIfcImportJob::EState::Done)
	{
		const FTAIfcImportResult& R = Job.GetResult();
		Model = R.Model;
		const bool bReload = Work.IfcModels.ContainsByPredicate([&R](const FTAIfcModelRef& M) { return M.StoredRelPath == R.Ref.StoredRelPath; }) && Work.Assets.Num() > 0 && !R.Message.IsEmpty() && StageText.StartsWith(TEXT("Reading"));
		if (!bReload) { FTAIfcImport::ApplyToStore(R, Work); Commit(); Done(R.Message); }
		if (Viewer.IsValid()) { Viewer->SetModel(Model); }
		StageText.Reset();
		Refresh();
	}
	else if (S == FTAIfcImportJob::EState::Failed) { Done(FString::Printf(TEXT("Could not read this IFC: %s"), *Job.GetResult().Error), true); StageText.Reset(); Refresh(); }
	else if (S == FTAIfcImportJob::EState::Cancelled) { Done(TEXT("IFC import cancelled."), true); StageText.Reset(); Refresh(); }
	return false;
}

void UTASemanticMapperScreen::ActionRunAutoTag()
{
	const TSharedPtr<const FTAOntology> O = FTAOntology::GetShared();
	if (!O.IsValid()) { Done(TEXT("The ontology file is missing."), true); return; }
	const FTAAutoTagReport R = FTAAutoTagger::Run(Work, *O, false, nullptr, [this](const FString& T, float) { AutoTagStage = T; });
	Commit();
	AutoTagStage.Reset();
	Done(FString::Printf(TEXT("Auto-tagging complete - %d assets classified"), R.CategoriesTagged));
	if (SelectedAsset.IsValid()) { if (const FTASemanticAsset* A = Work.Assets.FindByPredicate([this](const FTASemanticAsset& X) { return X.Id == SelectedAsset; })) { Editor.Open(*A); } }
	Refresh();
}

void UTASemanticMapperScreen::ActionSelectAsset(const FGuid& Id)
{
	SelectedAsset = Id;
	if (const FTASemanticAsset* A = Work.Assets.FindByPredicate([&Id](const FTASemanticAsset& X) { return X.Id == Id; })) { Editor.Open(*A); }
	Refresh();
}

void UTASemanticMapperScreen::ActionSaveMetadata()
{
	if (!SelectedAsset.IsValid()) { return; }
	if (FTASemanticAsset* A = Work.Assets.FindByPredicate([this](const FTASemanticAsset& X) { return X.Id == SelectedAsset; }))
	{
		*A = Editor.BuildSaved();
		Commit();
		Done(TEXT("Metadata saved to the twin."));
	}
	Refresh();
}

void UTASemanticMapperScreen::ActionIsolate(int32 Category) { if (Viewer.IsValid()) { Viewer->Isolate(Category); Refresh(); } }
void UTASemanticMapperScreen::ActionShowAll() { if (Viewer.IsValid()) { Viewer->ShowAll(); Refresh(); } }
void UTASemanticMapperScreen::OrbitPreview(double DeltaYawDeg)
{
	if (!Viewer.IsValid()) { return; }
	Viewer->Orbit(DeltaYawDeg, 0.0);
	if (Preview) { Preview->RepaintNow(); } // only the picture: no rebuild of the screen
}
void UTASemanticMapperScreen::ActionFit() { if (Viewer.IsValid()) { Viewer->Fit(50.0, 900.0 / 560.0); Refresh(); } }

void UTASemanticMapperScreen::ActionPlaceInTwin()
{
	if (Work.IfcModels.Num() == 0) { Done(TEXT("Load an IFC first."), true); return; }
	double Lat = 0.0, Lon = 0.0;
	if (const UGameInstance* GI = (GetWorld() ? GetWorld()->GetGameInstance() : nullptr)) { if (const UTAProjectSubsystem* P = GI->GetSubsystem<UTAProjectSubsystem>()) { Lat = P->GetProject().Location.Lat; Lon = P->GetProject().Location.Lon; } }
	const FTAIfcLinkResult R = FTAIfcLink::PlaceAndLink(Work, Work.IfcModels.Last().Id, Model.Get(), nullptr, Lat, Lon, TEXT("West Bay District - Doha"));
	if (R.bOk) { Commit(); }
	Done(R.Message + (R.bOk ? TEXT(" The 3D model is not drawn on the map yet.") : TEXT("")), !R.bOk);
	Refresh();
}

void UTASemanticMapperScreen::ActionSelectNode(int32 Node) { FocusNode = (FocusNode == Node) ? INDEX_NONE : Node; SelectedEdge = INDEX_NONE; Refresh(); }
void UTASemanticMapperScreen::ActionSelectEdge(int32 Edge) { SelectedEdge = Edge; Refresh(); }

void UTASemanticMapperScreen::ActionCreateRelationship()
{
	FString Why;
	if (FTARelationshipGraph::Create(Work, RelFrom, FName(*NewRelType), RelTo, Why)) { Commit(); RebuildGraph(); Done(TEXT("Relationship created.")); }
	else { Done(Why, true); }
	Refresh();
}

void UTASemanticMapperScreen::ActionDeleteSelectedEdge()
{
	if (!Graph.IsValid() || !Graph->GetEdges().IsValidIndex(SelectedEdge)) { return; }
	FString Why;
	if (FTARelationshipGraph::Delete(Work, Graph->GetEdges()[SelectedEdge].Id, Why)) { Commit(); RebuildGraph(); Done(TEXT("Relationship removed.")); }
	else { Done(Why, true); }
	Refresh();
}

void UTASemanticMapperScreen::ActionAsk(const FString& Question)
{
	const FTAAskAnswer A = FTASemanticAssist::AnswerLocally(Work, Question);
	Answer = A.bAnswered ? A.Text : FString::Printf(TEXT("This question needs the AI assistant, which is not connected yet (its context is ready: %d characters about this model)."), FTASemanticAssist::BuildContext(Work).Len());
	Refresh();
}

// ---------------------------------------------------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------------------------------------------------

void UTASemanticMapperScreen::Refresh()
{
	if (!bShowing || !WidgetTree || !Root || bRefreshing) { return; }
	bRefreshing = true;
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	AssetRowsShown = TreeRowsShown = LegendRowsShown = 0;
	Root->ClearChildren();

	// Header.
	int32 Tagged = 0, Total = 0;
	FTAAutoTagger::CountTagged(Work, Tagged, Total);
	CountersShown = FString::Printf(TEXT("ASSETS %d   TAGGED %d   RELATIONS %d"), Work.Assets.Num(), Tagged, Work.Relationships.Num());
	const FTASemanticAsset* Building = Work.Assets.FindByPredicate([](const FTASemanticAsset& A) { return A.Kind == ETASemanticKind::Building; });
	int32 Cats = 0;
	for (const FTASemanticAsset& A : Work.Assets) { Cats += A.Kind == ETASemanticKind::ElementCategory ? 1 : 0; }
	SubtitleShown = Building ? FString::Printf(TEXT("%s - %s elements - %d categories"), *Building->Metadata.FindRef(TEXT("Schema")), *Building->Metadata.FindRef(TEXT("Elements")), Cats) : FString(TEXT("No IFC loaded"));
	UHorizontalBox* H = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddH(H, Btn(WidgetTree, TEXT("< Back to console"), Th->Neutral, Th->TextPrimary, [this]() { HideScreen(); }), FMargin(12.f, 8.f, 16.f, 8.f));
	UVerticalBox* T = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	AddV(T, Txt(WidgetTree, TEXT("Semantic Mapper"), UTAUITheme::TextSizeTitle, Th->TextPrimary, true, false), FMargin(0.f));
	AddV(T, Txt(WidgetTree, Building ? Building->Name + TEXT("  -  ") + SubtitleShown : SubtitleShown, UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), FMargin(0.f));
	AddH(H, T, FMargin(0.f), true);
	AddH(H, Txt(WidgetTree, CountersShown, UTAUITheme::TextSizeCaption, Th->TextPrimary, true, false), FMargin(0.f, 0.f, 14.f, 0.f));
	AddH(H, Btn(WidgetTree, TEXT("Load IFC"), Th->Accent, FLinearColor::White, [this]() { ActionLoadIfcClicked(); }, !Job.IsRunning()), FMargin(0.f, 0.f, 12.f, 0.f));
	AddV(Root, H, FMargin(0.f));

	// Import progress strip.
	if (Job.IsRunning() || !StageText.IsEmpty())
	{
		UHorizontalBox* P = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		AddH(P, Txt(WidgetTree, StageText, UTAUITheme::TextSizeBody, Th->TextPrimary, true, false), FMargin(12.f, 4.f, 10.f, 4.f), true);
		if (Job.IsRunning()) { AddH(P, Btn(WidgetTree, TEXT("Cancel"), Th->Neutral, Th->TextPrimary, [this]() { ActionCancelImport(); }), FMargin(0.f, 0.f, 12.f, 0.f)); }
		AddV(Root, Card(WidgetTree, P, Th, FMargin(0.f, 2.f)), FMargin(0.f));
	}

	// Tabs.
	UHorizontalBox* Tabs = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	const TCHAR* Names[3] = { TEXT("Auto-Tagging"), TEXT("3D Model"), TEXT("Relationships") };
	for (int32 I = 0; I < 3; ++I)
	{
		AddH(Tabs, Btn(WidgetTree, Names[I], Tab == I ? Th->Accent : Th->Neutral, Tab == I ? FLinearColor::White : Th->TextPrimary, [this, I]() { SelectTab(I); }), FMargin(I == 0 ? 12.f : 0.f, 6.f, 4.f, 6.f));
	}
	AddV(Root, Tabs, FMargin(0.f));

	UHorizontalBox* Body = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	auto Fill = [](UHorizontalBoxSlot* S) { if (S) { S->SetVerticalAlignment(VAlign_Fill); } };
	GWrapAt = LeftWidth - 44.f;
	UWidget* LeftCol = BuildLeft();
	GWrapAt = 0.f;
	Fill(AddH(Body, Sized(WidgetTree, LeftCol, LeftWidth), FMargin(10.f, 4.f, 5.f, 10.f)));
	GWrapAt = 700.f;
	UWidget* Mid = Tab == 0 ? BuildAutoTag() : Tab == 1 ? Build3D() : BuildRelationships();
	GWrapAt = 0.f;
	Fill(AddH(Body, Mid, FMargin(5.f, 4.f, 5.f, 10.f), true));
	if (Tab != 1)
	{
		GWrapAt = RightWidth - 44.f;
		UWidget* RightCol = BuildInspector();
		GWrapAt = 0.f;
		Fill(AddH(Body, Sized(WidgetTree, RightCol, RightWidth), FMargin(5.f, 4.f, 10.f, 10.f)));
	}
	if (UVerticalBoxSlot* S = Root->AddChildToVerticalBox(Body)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
	bRefreshing = false;
}

UWidget* UTASemanticMapperScreen::BuildLeft()
{
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	const TSharedPtr<const FTAOntology> O = FTAOntology::GetShared();
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	AddV(V, Txt(WidgetTree, TEXT("ONTOLOGY  (IFC4 + Brick + CityGML)"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, true), FMargin(0.f, 0.f, 0.f, 4.f));
	if (O.IsValid())
	{
		TArray<TPair<int32, const FTAOntologyNode*>> Rows;
		TAMapperUi::Flatten(O->GetDisplayTree(), 0, Rows);
		for (const TPair<int32, const FTAOntologyNode*>& R : Rows)
		{
			++TreeRowsShown;
			int32 Count = 0;
			if (!R.Value->ClassId.IsEmpty())
			{
				for (const FTASemanticAsset& A : Work.Assets) { if (!A.OntologyClassId.IsEmpty() && O->GetAncestors(A.OntologyClassId).Contains(R.Value->ClassId)) { ++Count; } }
			}
			const FString Line = FString::Printf(TEXT("%s%s%s"), *FString::ChrN(R.Key * 2, TEXT(' ')), *R.Value->Label, Count > 0 ? *FString::Printf(TEXT("   [%d]"), Count) : TEXT(""));
			AddV(V, Txt(WidgetTree, Line, UTAUITheme::TextSizeCaption, Count > 0 ? FLinearColor(0.45f, 0.58f, 1.f, 1.f) : Th->TextPrimary, Count > 0, true), FMargin(0.f, 0.f, 0.f, 1.f));
		}
	}
	AddV(V, Txt(WidgetTree, FString::Printf(TEXT("IMPORTED FROM IFC (%d)"), Work.Assets.Num()), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 12.f, 0.f, 4.f));
	for (const FTASemanticAsset& A : Work.Assets)
	{
		++AssetRowsShown;
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		const bool bSel = A.Id == SelectedAsset;
		const float SavedWrap = GWrapAt;
		GWrapAt = FMath::Max(60.f, GWrapAt - 90.f); // leave room for the Tagged pill
		AddH(Row, Txt(WidgetTree, A.Name, UTAUITheme::TextSizeBody, bSel ? FLinearColor::White : Th->TextPrimary, true, true), FMargin(0.f, 0.f, 6.f, 0.f), true);
		GWrapAt = SavedWrap;
		AddH(Row, Pill(WidgetTree, A.bTagged ? TEXT("Tagged") : TEXT("Untagged"), A.bTagged ? Green : Grey), FMargin(0.f));
		UTAInsightsButton* B = RowButton(WidgetTree, Row, bSel ? Th->Accent : Th->Neutral, [this, Id = A.Id]() { ActionSelectAsset(Id); });
		AddV(V, B, FMargin(0.f, 0.f, 0.f, 2.f));
	}
	if (Work.Assets.Num() == 0) { AddV(V, Txt(WidgetTree, TEXT("Press Load IFC to import a building."), UTAUITheme::TextSizeBody, Th->TextMuted)); }
	Scroll->AddChild(V);
	return Card(WidgetTree, Scroll, Th);
}

UWidget* UTASemanticMapperScreen::BuildAutoTag()
{
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	const FTASemanticAsset* B = Work.Assets.FindByPredicate([](const FTASemanticAsset& A) { return A.Kind == ETASemanticKind::Building; });
	if (B)
	{
		AddV(V, Txt(WidgetTree, B->Name, UTAUITheme::TextSizeTitle, Th->TextPrimary, true), FMargin(0.f, 0.f, 0.f, 2.f));
		AddV(V, Txt(WidgetTree, SubtitleShown, UTAUITheme::TextSizeBody, Th->TextMuted), FMargin(0.f, 0.f, 0.f, 8.f));
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		AddH(Row, Btn(WidgetTree, TEXT("Run auto-tagging"), Th->Accent, FLinearColor::White, [this]() { ActionRunAutoTag(); }), FMargin(0.f, 0.f, 10.f, 0.f));
		AddH(Row, Txt(WidgetTree, AutoTagStage.IsEmpty() ? FString(TEXT("Rule-based: IFC classes to ontology classes and default tags. Nothing is sent anywhere.")) : AutoTagStage, UTAUITheme::TextSizeCaption, Th->TextMuted, false, true), FMargin(0.f), true);
		AddV(V, Row, FMargin(0.f, 0.f, 0.f, 12.f));
		// the building's key facts
		TArray<FString> Keys;
		B->Metadata.GetKeys(Keys);
		Keys.Sort();
		for (const FString& K : Keys) { AddV(V, Txt(WidgetTree, FString::Printf(TEXT("%s: %s"), *K, *B->Metadata[K]), UTAUITheme::TextSizeCaption, Th->TextPrimary), FMargin(0.f, 0.f, 0.f, 1.f)); }
	}
	else { AddV(V, Txt(WidgetTree, TEXT("No building yet: press Load IFC (the committed sample files are in Tests/Data/ifc)."), UTAUITheme::TextSizeBody, Th->TextMuted)); }
	// Ask AI
	AddV(V, Txt(WidgetTree, TEXT("ASK AI  (about the loaded model only)"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 16.f, 0.f, 4.f));
	for (const FString& Q : FTASemanticAssist::GetSuggestedQuestions(Work)) { AddV(V, RowButton(WidgetTree, Txt(WidgetTree, Q, UTAUITheme::TextSizeCaption, Th->TextPrimary, true, true), Th->Neutral, [this, Q]() { ActionAsk(Q); }), FMargin(0.f, 0.f, 0.f, 2.f)); }
	AddV(V, Sized(WidgetTree, Field(WidgetTree, Th, FString(), TEXT("Ask about this building and press Enter"), [this](const FString& T) { if (!T.TrimStartAndEnd().IsEmpty()) { ActionAsk(T); } }), 0.f, 32.f), FMargin(0.f, 4.f, 0.f, 4.f));
	if (!Answer.IsEmpty()) { AddV(V, Card(WidgetTree, Txt(WidgetTree, Answer, UTAUITheme::TextSizeBody, Th->TextPrimary), Th, FMargin(8.f))); }
	Scroll->AddChild(V);
	return Card(WidgetTree, Scroll, Th);
}

UWidget* UTASemanticMapperScreen::BuildInspector()
{
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	const TSharedPtr<const FTAOntology> O = FTAOntology::GetShared();
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	if (Tab == 2)
	{
		AddV(V, Txt(WidgetTree, TEXT("RELATIONSHIP INSPECTOR"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 0.f, 0.f, 4.f));
		if (Graph.IsValid() && Graph->GetEdges().IsValidIndex(SelectedEdge))
		{
			const FTAGraphEdge& E = Graph->GetEdges()[SelectedEdge];
			AddV(V, Txt(WidgetTree, Graph->DescribeEdge(SelectedEdge), UTAUITheme::TextSizeBody, Th->TextPrimary, true));
			AddV(V, Txt(WidgetTree, E.bUserCreated ? TEXT("Created by you") : TEXT("From the IFC import (re-import to change it)"), UTAUITheme::TextSizeCaption, Th->TextMuted));
			if (E.bUserCreated) { AddV(V, Btn(WidgetTree, TEXT("Delete relationship"), Red, FLinearColor::White, [this]() { ActionDeleteSelectedEdge(); })); }
		}
		else { AddV(V, Txt(WidgetTree, TEXT("Click a line to inspect it, or a node to focus on it."), UTAUITheme::TextSizeCaption, Th->TextMuted)); }
		AddV(V, Txt(WidgetTree, TEXT("NEW RELATIONSHIP"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 14.f, 0.f, 4.f));
		if (!RelFrom.IsValid() || !Work.Assets.ContainsByPredicate([this](const FTASemanticAsset& A) { return A.Id == RelFrom; })) { if (const FTASemanticAsset* B0 = Work.Assets.FindByPredicate([](const FTASemanticAsset& A) { return A.Kind == ETASemanticKind::Building; })) { RelFrom = B0->Id; } }
		if (!RelTo.IsValid() || RelTo == RelFrom || !Work.Assets.ContainsByPredicate([this](const FTASemanticAsset& A) { return A.Id == RelTo; })) { for (const FTASemanticAsset& A : Work.Assets) { if (A.Id != RelFrom) { RelTo = A.Id; break; } } }
		TArray<FString> Names;
		FString FromName, ToName;
		for (const FTASemanticAsset& A : Work.Assets) { Names.Add(A.Name); if (A.Id == RelFrom) { FromName = A.Name; } if (A.Id == RelTo) { ToName = A.Name; } }
		auto IdOf = [this](const FString& Name) { for (const FTASemanticAsset& A : Work.Assets) { if (A.Name == Name) { return A.Id; } } return FGuid(); };
		AddV(V, Choice(WidgetTree, Names, FromName, [this, IdOf](const FString& N) { RelFrom = IdOf(N); }));
		TArray<FString> Types;
		for (const FName& T : FTARelationshipGraph::GetTypes()) { Types.Add(T.ToString()); }
		AddV(V, Choice(WidgetTree, Types, NewRelType, [this](const FString& T) { NewRelType = T; }));
		AddV(V, Choice(WidgetTree, Names, ToName, [this, IdOf](const FString& N) { RelTo = IdOf(N); }));
		AddV(V, Btn(WidgetTree, TEXT("Create relationship"), Th->Accent, FLinearColor::White, [this]() { ActionCreateRelationship(); }, Work.Assets.Num() > 1));
	}
	else
	{
		AddV(V, Txt(WidgetTree, TEXT("METADATA"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 0.f, 0.f, 4.f));
		const FTASemanticAsset& A = Editor.Get();
		if (SelectedAsset.IsValid() && A.Id == SelectedAsset && O.IsValid())
		{
			AddV(V, Txt(WidgetTree, A.Name, UTAUITheme::TextSizeBody, Th->TextPrimary, true));
			// class dropdown
			TArray<FString> Opts;
			for (const TCHAR* Std : { TEXT("ifc"), TEXT("brick"), TEXT("citygml") }) { for (const FTAOntologyClass& C : O->GetClassesOfStandard(Std)) { Opts.Add(TAMapperUi::ClassLabel(*O, C.Id)); } }
			AddV(V, Choice(WidgetTree, Opts, A.OntologyClassId.IsEmpty() ? FString() : TAMapperUi::ClassLabel(*O, A.OntologyClassId), [this, O](const FString& L) { Editor.SetOntologyClass(TAMapperUi::ClassIdOf(L), *O); }));
			// tag chips
			UWrapBox* Chips = WidgetTree->ConstructWidget<UWrapBox>(UWrapBox::StaticClass());
			Chips->SetInnerSlotPadding(FVector2D(3.f, 3.f));
			for (const FString& Tag : A.Tags) { Chips->AddChildToWrapBox(Btn(WidgetTree, Tag + TEXT("  x"), Th->AccentTint, FLinearColor(0.55f, 0.66f, 1.f, 1.f), [this, Tag]() { Editor.RemoveTag(Tag); Refresh(); })); }
			AddV(V, Chips, FMargin(0.f, 0.f, 0.f, 2.f));
			AddV(V, Sized(WidgetTree, Field(WidgetTree, Th, FString(), TEXT("+ add a tag"), [this](const FString& T) { if (!T.IsEmpty() && !Editor.AddTag(T)) { Done(TEXT("That tag is empty, a duplicate or over the limit of 20."), true); } Refresh(); }), 0.f, 30.f), FMargin(0.f, 0.f, 0.f, 6.f));
			AddV(V, Txt(WidgetTree, FString::Printf(TEXT("Tagged by: %s   confidence %.0f%%"), A.TagMethod == ETATagMethod::Rule ? TEXT("rule") : A.TagMethod == ETATagMethod::Manual ? TEXT("you") : A.TagMethod == ETATagMethod::Ai ? TEXT("AI") : TEXT("nobody yet"), A.Confidence * 100.f), UTAUITheme::TextSizeCaption, Th->TextMuted));
			// key / value grid
			AddV(V, Txt(WidgetTree, TEXT("IFC METADATA (read-only) and YOUR NOTES"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, true), FMargin(0.f, 8.f, 0.f, 3.f));
			for (const FTAMetadataEditor::FRow& R : Editor.GetRows())
			{
				UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
				AddH(Row, Txt(WidgetTree, FString::Printf(TEXT("%s: %s"), *R.Key, *R.Value), UTAUITheme::TextSizeCaption, R.bReadOnly ? Th->TextMuted : Th->TextPrimary), FMargin(0.f, 0.f, 4.f, 0.f), true);
				if (!R.bReadOnly) { AddH(Row, Btn(WidgetTree, TEXT("x"), Th->Neutral, Th->TextPrimary, [this, K = R.Key]() { Editor.RemoveUserMetadata(K); Refresh(); }), FMargin(0.f)); }
				AddV(V, Row, FMargin(0.f, 0.f, 0.f, 1.f));
			}
			AddV(V, Sized(WidgetTree, Field(WidgetTree, Th, FString(), TEXT("add a note as  key: value"), [this](const FString& T)
			{
				FString K, Val;
				if (T.Split(TEXT(":"), &K, &Val) && !Editor.SetUserMetadata(K, Val.TrimStartAndEnd())) { Done(TEXT("That key is empty, belongs to the IFC, or is too long."), true); }
				Refresh();
			}), 0.f, 30.f), FMargin(0.f, 4.f, 0.f, 6.f));
			AddV(V, Btn(WidgetTree, TEXT("Save metadata to twin"), Th->Accent, FLinearColor::White, [this]() { ActionSaveMetadata(); }, Editor.IsDirty()));
		}
		else { AddV(V, Txt(WidgetTree, TEXT("Choose an asset in the list to edit its class, tags and notes."), UTAUITheme::TextSizeCaption, Th->TextMuted)); }
	}
	Scroll->AddChild(V);
	return Card(WidgetTree, Scroll, Th);
}

UWidget* UTASemanticMapperScreen::Build3D()
{
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	UHorizontalBox* H = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UVerticalBox* Left = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	if (!Model.IsValid() || !Viewer.IsValid())
	{
		AddV(Left, Txt(WidgetTree, Job.IsRunning() ? TEXT("The model is being read...") : TEXT("Load an IFC to see its 3D preview."), UTAUITheme::TextSizeBody, Th->TextMuted));
		return Card(WidgetTree, Left, Th);
	}
	if (!Viewer->GetModel()) { Viewer->SetModel(Model); }
	Preview = WidgetTree->ConstructWidget<UTAIfcPreviewView>(UTAIfcPreviewView::StaticClass());
	Preview->SetViewer(Viewer);
	Preview->SetFillSize(900.f, 560.f); // fills the card: the model sits in the middle of the room it has
	Preview->OnViewChanged = [this]() { if (Preview) { Preview->SetSelectedHighlight(Viewer->GetSelected()); } };
	Preview->OnElementClicked = [this](int32) { Refresh(); };
	Preview->SetSelectedHighlight(Viewer->GetSelected());
	AddV(Left, Preview, FMargin(0.f, 0.f, 0.f, 6.f));
	if (UVerticalBoxSlot* PS = Cast<UVerticalBoxSlot>(Preview->Slot)) { PS->SetHorizontalAlignment(HAlign_Fill); PS->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
	AddV(Left, Txt(WidgetTree, TEXT("Preview: element bounds, not the real triangles. Drag to orbit, wheel to zoom, click to select."), UTAUITheme::TextSizeCaption, Th->TextMuted));
	if (Viewer->GetSelected() != INDEX_NONE && Model->Elements.IsValidIndex(Viewer->GetSelected()))
	{
		const FTAIfcElement& El = Model->Elements[Viewer->GetSelected()];
		AddV(Left, Txt(WidgetTree, FString::Printf(TEXT("%s  %s  (%s)  storey: %s"), *El.IfcClass, *El.Name, *El.GlobalId, El.Storey.IsEmpty() ? TEXT("-") : *El.Storey), UTAUITheme::TextSizeBody, Th->TextPrimary, true), FMargin(0.f, 6.f, 0.f, 2.f));
		for (const TPair<FString, FString>& P : El.Properties) { AddV(Left, Txt(WidgetTree, FString::Printf(TEXT("%s = %s"), *P.Key, *P.Value), UTAUITheme::TextSizeCaption, Th->TextMuted), FMargin(0.f, 0.f, 0.f, 1.f)); }
	}
	if (UHorizontalBoxSlot* LS = AddH(H, Card(WidgetTree, Left, Th), FMargin(0.f, 0.f, 8.f, 0.f), true)) { LS->SetVerticalAlignment(VAlign_Fill); }

	// Right: legend, camera, transform, place.
	UVerticalBox* R = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	AddV(R, Txt(WidgetTree, TEXT("CATEGORIES"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 0.f, 0.f, 4.f));
	for (const FTAIfcViewerState::FLegendRow& L : Viewer->GetLegend())
	{
		++LegendRowsShown;
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UBorder* Sw = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Sw->SetBrush(TAStyledControls::MakeRoundedBrush(L.Colour, L.Colour, 3.f, 0.f));
		AddH(Row, Sized(WidgetTree, Sw, 14.f, 14.f), FMargin(0.f, 0.f, 6.f, 0.f));
		AddH(Row, Txt(WidgetTree, FString::Printf(TEXT("%s  %d"), *L.Name, L.Elements), UTAUITheme::TextSizeCaption, L.View == ETACategoryView::Normal ? Th->TextPrimary : Th->TextMuted, false, true), FMargin(0.f, 0.f, 4.f, 0.f), true);
		AddH(Row, Btn(WidgetTree, Viewer->GetIsolated() == L.Category ? TEXT("Isolated") : TEXT("Isolate"), Viewer->GetIsolated() == L.Category ? Th->Accent : Th->Neutral, Viewer->GetIsolated() == L.Category ? FLinearColor::White : Th->TextPrimary, [this, C = L.Category]() { ActionIsolate(C); }), FMargin(0.f));
		AddV(R, Row, FMargin(0.f, 0.f, 0.f, 3.f));
	}
	UHorizontalBox* Cam = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddH(Cam, Btn(WidgetTree, TEXT("Show all"), Th->Neutral, Th->TextPrimary, [this]() { ActionShowAll(); }), FMargin(0.f, 0.f, 4.f, 0.f));
	AddH(Cam, Btn(WidgetTree, TEXT("Fit"), Th->Neutral, Th->TextPrimary, [this]() { ActionFit(); }), FMargin(0.f));
	AddV(R, Cam, FMargin(0.f, 6.f, 0.f, 6.f));
	AddV(R, Txt(WidgetTree, TEXT("TRANSFORM (metres, degrees)"), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 6.f, 0.f, 4.f));
	const FTAIfcViewerState::FTransformPanel P = Viewer->GetTransformPanel();
	auto Row3 = [this, Th](const TCHAR* Label, const FVector& V3, TFunction<void(const FVector&)> Set)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		AddH(Row, Sized(WidgetTree, Txt(WidgetTree, Label, UTAUITheme::TextSizeCaption, Th->TextMuted, false, false), 58.f), FMargin(0.f));
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			AddH(Row, Sized(WidgetTree, Field(WidgetTree, Th, Num(V3[Axis]), TEXT(""), [V3, Axis, Set](const FString& T) { FVector N = V3; N[Axis] = T.IsNumeric() ? FCString::Atod(*T) : V3[Axis]; Set(N); }), 62.f, 28.f), FMargin(0.f, 0.f, 3.f, 0.f));
		}
		return Row;
	};
	AddV(R, Row3(TEXT("Size"), P.Size, [this](const FVector& N) { Viewer->SetSizeX(N.X); Refresh(); }), FMargin(0.f, 0.f, 0.f, 3.f));
	AddV(R, Row3(TEXT("Position"), P.Location, [this](const FVector& N) { Viewer->SetLocation(N); Refresh(); }), FMargin(0.f, 0.f, 0.f, 3.f));
	AddV(R, Row3(TEXT("Rotation"), P.Rotation, [this](const FVector& N) { Viewer->SetRotation(N); Refresh(); }), FMargin(0.f, 0.f, 0.f, 3.f));
	AddV(R, Btn(WidgetTree, TEXT("Place in twin"), Th->Accent, FLinearColor::White, [this]() { ActionPlaceInTwin(); }), FMargin(0.f, 10.f, 0.f, 0.f));
	if (UHorizontalBoxSlot* RS = AddH(H, Sized(WidgetTree, Card(WidgetTree, R, Th), RightWidth), FMargin(0.f))) { RS->SetVerticalAlignment(VAlign_Top); }
	return H;
}

UWidget* UTASemanticMapperScreen::BuildRelationships()
{
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	if (!Graph.IsValid()) { RebuildGraph(); }
	AddV(V, Txt(WidgetTree, FString::Printf(TEXT("RELATIONSHIPS GRAPH  -  %d nodes, %d edges"), Graph->GetNodes().Num(), Graph->GetEdges().Num()), UTAUITheme::TextSizeCaption, Th->TextMuted, true, false), FMargin(0.f, 0.f, 0.f, 4.f));
	GraphView = WidgetTree->ConstructWidget<UTAGraphView>(UTAGraphView::StaticClass());
	GraphView->SetFillSize(900.f, 600.f);
	GraphView->SetGraph(Graph, FocusNode, SelectedEdge);
	GraphView->OnNodeClicked = [this](int32 N) { ActionSelectNode(N); };
	GraphView->OnEdgeClicked = [this](int32 E) { ActionSelectEdge(E); };
	AddV(V, GraphView, FMargin(0.f, 0.f, 0.f, 6.f));
	if (UVerticalBoxSlot* GS = Cast<UVerticalBoxSlot>(GraphView->Slot)) { GS->SetHorizontalAlignment(HAlign_Fill); GS->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
	AddV(V, Txt(WidgetTree, TEXT("Click a node to focus on it (click again to clear); click a line to inspect it. Blue lines are yours, grey ones came from the IFC."), UTAUITheme::TextSizeCaption, Th->TextMuted));
	return Card(WidgetTree, V, Th);
}
