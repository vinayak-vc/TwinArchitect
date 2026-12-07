#include "UI/TAConsoleWidget.h"
#include "UI/TAStyledControls.h"
#include "Components/ButtonSlot.h"
#include "Components/SizeBox.h"
#include "UI/TAConfirmDialogWidget.h"
#include "UI/TAHudWidget.h"
#include "UI/TAProjectCardWidget.h"
#include "UI/TAToastSubsystem.h"
#include "UI/TAUITheme.h"
#include "Core/TALog.h"
#include "AI/TAChatService.h"
#include "Core/TAConsoleHome.h"
#include "Twin/TAUseCaseFlow.h"
#include "UI/TAG2Screens.h"
#include "Twin/TAUseCaseService.h"
#include "Showcase/TAShowcase.h"
#include "Showcase/TAShowcaseService.h"
#include "Demo/TADemoPreset.h"
#include "Core/TAProjectSubsystem.h"
#include "Core/TASecretStore.h"
#include "Core/TASettingsSubsystem.h"
#include "Geo/TAGeoSubsystem.h"
#include "UI/TAFloodInsightsDrawer.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WrapBox.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"

const TCHAR* UTAConsoleWidget::EmptyStateText = TEXT("No projects yet — create your first one.");

namespace
{
	const TCHAR* SortLastEdited = TEXT("Last edited");
	const TCHAR* SortName = TEXT("Name");
}

void UTAConsoleWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (ProjectsDir.IsEmpty())
	{
		ProjectsDir = UTAProjectSubsystem::GetProjectsDir();
	}
	BuildWidgetTree();
}

TSharedRef<SWidget> UTAConsoleWidget::RebuildWidget()
{
	// NativeOnInitialized only runs with a player context; build here too so the tree always exists (idempotent).
	if (ProjectsDir.IsEmpty())
	{
		ProjectsDir = UTAProjectSubsystem::GetProjectsDir();
	}
	BuildWidgetTree();
	return Super::RebuildWidget();
}

void UTAConsoleWidget::BuildWidgetTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	const UTAUITheme* Th = GetDefault<UTAUITheme>();

	UBorder* Root = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ConsoleRoot"));
	Root->SetBrushColor(UTAUITheme::PageColour());
	Root->SetPadding(FMargin(32.f, 24.f));
	WidgetTree->RootWidget = Root;

	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ConsoleCol"));
	Root->SetContent(Col);

	auto MakeButton = [&](const TCHAR* Name, const TCHAR* Label, bool bPrimary) -> UButton*
	{
		UButton* B = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		B->SetBackgroundColor(bPrimary ? Th->Accent : Th->Neutral);
		UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		T->SetText(FText::FromString(Label));
		T->SetColorAndOpacity(FSlateColor(bPrimary ? FLinearColor::White : Th->TextPrimary));
		T->SetJustification(ETextJustify::Center);
		B->SetContent(T);
		if (UButtonSlot* CS = Cast<UButtonSlot>(B->GetContentSlot())) { CS->SetHorizontalAlignment(HAlign_Center); CS->SetVerticalAlignment(VAlign_Center); }
		return B;
	};
	// The header buttons are one size (150 x 34), whatever their text: they were as wide as their words.
	auto Fixed = [&](UButton* B) -> UWidget*
	{
		USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Box->SetWidthOverride(176.f);
		Box->SetHeightOverride(34.f);
		Box->SetContent(B);
		return Box;
	};
	auto AddToRow = [](UHorizontalBox* Row, UWidget* W, float RightPad = 8.f, bool bFill = false)
	{
		if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(W))
		{
			S->SetPadding(FMargin(0.f, 0.f, RightPad, 0.f));
			S->SetVerticalAlignment(VAlign_Center);
			if (bFill)
			{
				S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			}
		}
	};

	// Header: back, title, spacer, New project
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ConsoleHeader"));
	Col->AddChildToVerticalBox(Header);
	UButton* Back = MakeButton(TEXT("BackButton"), TEXT("← Back to map"), false);
	Back->OnClicked.AddDynamic(this, &UTAConsoleWidget::OnBackClicked);
	AddToRow(Header, Fixed(Back), 16.f);
	UTextBlock* Title = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ConsoleTitle"));
	Title->SetText(FText::FromString(TEXT("Projects")));
	Title->SetColorAndOpacity(FSlateColor(Th->TextPrimary));
	AddToRow(Header, Title, 0.f, /*bFill=*/true);
	UButton* Bell = MakeButton(TEXT("BellButton"), TEXT("Alerts"), false);
	Bell->OnClicked.AddDynamic(this, &UTAConsoleWidget::OnBellClicked);
	AddToRow(Header, Fixed(Bell), 4.f);
	BellBadge = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("BellBadge"));
	BellBadge->SetColorAndOpacity(FSlateColor(FLinearColor(0.85f, 0.15f, 0.2f, 1.f)));
	AddToRow(Header, BellBadge, 16.f);
	UButton* FromTemplate = MakeButton(TEXT("NewFromTemplateButton"), TEXT("New from template"), false);
	FromTemplate->OnClicked.AddDynamic(this, &UTAConsoleWidget::OnTemplateClicked);
	AddToRow(Header, Fixed(FromTemplate), 8.f);
	UButton* New = MakeButton(TEXT("NewProjectButton"), TEXT("+ New project"), true);
	New->OnClicked.AddDynamic(this, &UTAConsoleWidget::OnNewClicked);
	AddToRow(Header, Fixed(New), 0.f);

	// Notification list (closed until the bell is pressed).
	NotificationBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("NotificationBox"));
	NotificationBox->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(NotificationBox)) { S->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f)); }

	// Hero card.
	UBorder* Hero = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ConsoleHero"));
	Hero->SetBrushColor(FLinearColor(0.04f, 0.07f, 0.14f, 1.f));
	Hero->SetPadding(FMargin(24.f, 18.f));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Hero)) { S->SetPadding(FMargin(0.f, 16.f, 0.f, 0.f)); }
	UVerticalBox* HeroCol = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("HeroCol"));
	Hero->SetContent(HeroCol);
	auto HeroText = [&](const TCHAR* Name, const FString& Text, const FLinearColor& Colour, ETAFontWeight Weight, int32 Size, float PadBottom)
	{
		UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
		T->SetText(FText::FromString(Text));
		T->SetColorAndOpacity(FSlateColor(Colour));
		T->SetFont(UTAUITheme::GetPoppinsFont(Weight, Size));
		T->SetAutoWrapText(true);
		if (UVerticalBoxSlot* S = HeroCol->AddChildToVerticalBox(T)) { S->SetPadding(FMargin(0.f, 0.f, 0.f, PadBottom)); }
		return T;
	};
	HeroText(TEXT("HeroEyebrow"), HeroEyebrow(), FLinearColor(0.35f, 0.75f, 1.f, 1.f), ETAFontWeight::SemiBold, 11, 4.f);
	HeroText(TEXT("HeroTitle"), HeroTitle(), FLinearColor::White, ETAFontWeight::SemiBold, 28, 6.f);
	HeroText(TEXT("HeroLine"), HeroLine(), FLinearColor(0.78f, 0.82f, 0.9f, 1.f), ETAFontWeight::Regular, 13, 10.f);
	UButton* Start = MakeButton(TEXT("StartBuildingButton"), TEXT("Start building →"), true);
	Start->OnClicked.AddDynamic(this, &UTAConsoleWidget::OnNewClicked);
	if (UVerticalBoxSlot* S = HeroCol->AddChildToVerticalBox(Start)) { S->SetHorizontalAlignment(HAlign_Left); S->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f)); }
	UHorizontalBox* Chips = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("StatusChips"));
	HeroCol->AddChildToVerticalBox(Chips);
	auto MakeChip = [&](const TCHAR* Name) -> UTextBlock*
	{
		UBorder* B = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		B->SetBrushColor(FLinearColor(0.10f, 0.15f, 0.25f, 1.f));
		B->SetPadding(FMargin(10.f, 4.f));
		UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
		T->SetColorAndOpacity(FSlateColor(FLinearColor::White));
		B->SetContent(T);
		AddToRow(Chips, B, 8.f);
		return T;
	};
	ChipSystem = MakeChip(TEXT("ChipSystem"));
	ChipTwins = MakeChip(TEXT("ChipTwins"));
	ChipLayers = MakeChip(TEXT("ChipLayers"));
	ChipAlerts = MakeChip(TEXT("ChipAlerts"));
	ChipTime = MakeChip(TEXT("ChipTime"));

	// Capabilities.
	UHorizontalBox* Caps = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("CapabilityCards"));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Caps)) { S->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f)); }
	auto Capability = [&](const TCHAR* Name, const TCHAR* Title, const TCHAR* Sub, bool bEnabled, int32 Kind)
	{
		UButton* B = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		B->SetBackgroundColor(bEnabled ? Th->Neutral : FLinearColor(Th->Neutral.R, Th->Neutral.G, Th->Neutral.B, 0.4f));
		B->SetIsEnabled(bEnabled);
		UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		T->SetText(FText::FromString(Title));
		T->SetColorAndOpacity(FSlateColor(Th->TextPrimary));
		T->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::SemiBold, 14));
		V->AddChildToVerticalBox(T);
		UTextBlock* Sb = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Sb->SetText(FText::FromString(Sub));
		Sb->SetColorAndOpacity(FSlateColor(Th->TextMuted));
		Sb->SetAutoWrapText(true);
		V->AddChildToVerticalBox(Sb);
		B->SetContent(V);
		if (UButtonSlot* CS = Cast<UButtonSlot>(B->GetContentSlot())) { CS->SetHorizontalAlignment(HAlign_Left); CS->SetPadding(FMargin(14.f, 8.f)); } // title and caption start at the left edge
		if (bEnabled)
		{
			if (Kind == 0) { B->OnClicked.AddDynamic(this, &UTAConsoleWidget::OnNewClicked); }
			else if (Kind == 1) { B->OnClicked.AddDynamic(this, &UTAConsoleWidget::OnTemplateClicked); }
			else if (Kind == 3) { B->OnClicked.AddDynamic(this, &UTAConsoleWidget::OnSemanticClicked); }
			else { B->OnClicked.AddDynamic(this, &UTAConsoleWidget::OnFloodTemplateClicked); }
		}
		AddToRow(Caps, B, 12.f, true);
		++CapabilityCards;
	};
	CapabilityCards = 0;
	Capability(TEXT("CapTwinBuilder"), TEXT("Twin Builder"), TEXT("Start a new project on the map."), true, 0);
	Capability(TEXT("CapUseCase"), TEXT("Use Case Designer"), TEXT("Start from a ready-made use case template."), true, 1);
	Capability(TEXT("CapSemantic"), TEXT("Semantic Mapper"), TEXT("Load an IFC, tag it and map its relationships."), true, 3);
	Capability(TEXT("CapSimulation"), TEXT("Simulation Engine"), TEXT("Open the Doha flood resilience demo."), true, 2);

	// Showcases: one click opens the right project and plays a scripted, narrated tour of a whole flow (Esc stops it).
	{
		UTextBlock* ShowHeader = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ShowcaseHeader"));
		ShowHeader->SetText(FText::FromString(TEXT("SHOWCASES: one click, fully scripted. Esc stops.")));
		ShowHeader->SetColorAndOpacity(FSlateColor(Th->TextMuted));
		ShowHeader->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::SemiBold, 11));
		if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(ShowHeader)) { S->SetPadding(FMargin(0.f, 16.f, 0.f, 0.f)); }
		UHorizontalBox* ShowRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ShowcaseCards"));
		if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(ShowRow)) { S->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f)); }
		ShowcaseCards = 0;
		for (const FTAShowcase::FEntry& E : FTAShowcase::GetCatalog())
		{
			UTAInsightsButton* B = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass(), *FString::Printf(TEXT("Showcase%d"), ShowcaseCards));
			B->SetBackgroundColor(Th->Accent.CopyWithNewOpacity(0.35f));
			const FString Id = E.Id;
			B->Setup(ShowcaseCards, [this, Id](int32) { PlayShowcase(Id); });
			UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
			UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			T->SetText(FText::FromString(FString(TEXT("> ")) + E.Title));
			T->SetColorAndOpacity(FSlateColor(Th->TextPrimary));
			T->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::SemiBold, 14));
			V->AddChildToVerticalBox(T);
			UTextBlock* Sb = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			Sb->SetText(FText::FromString(E.Blurb));
			Sb->SetColorAndOpacity(FSlateColor(Th->TextMuted));
			Sb->SetAutoWrapText(true);
			Sb->SetWrapTextAt(300.f);
			V->AddChildToVerticalBox(Sb);
			B->SetContent(V);
			if (UButtonSlot* CS = Cast<UButtonSlot>(B->GetContentSlot())) { CS->SetHorizontalAlignment(HAlign_Left); CS->SetPadding(FMargin(14.f, 8.f)); }
			AddToRow(ShowRow, B, 12.f, true);
			++ShowcaseCards;
		}
	}

	// New-project row (collapsed until "+ New project")
	NewRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("NewProjectRow"));
	NewRow->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(NewRow))
	{
		S->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));
	}
	const FTAProjectData Defaults; // default location = Doha
	NewNameBox = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("NewNameBox"));
	NewNameBox->SetHintText(FText::FromString(TEXT("Project name")));
	AddToRow(NewRow, NewNameBox, 8.f, true);
	NewLatBox = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("NewLatBox"));
	NewLatBox->SetHintText(FText::FromString(TEXT("Latitude")));
	NewLatBox->SetText(FText::FromString(FString::Printf(TEXT("%.4f"), Defaults.Location.Lat)));
	AddToRow(NewRow, NewLatBox);
	NewLonBox = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("NewLonBox"));
	NewLonBox->SetHintText(FText::FromString(TEXT("Longitude")));
	NewLonBox->SetText(FText::FromString(FString::Printf(TEXT("%.4f"), Defaults.Location.Lon)));
	AddToRow(NewRow, NewLonBox);
	UButton* Create = MakeButton(TEXT("CreateButton"), TEXT("Create"), true);
	Create->OnClicked.AddDynamic(this, &UTAConsoleWidget::OnCreateClicked);
	AddToRow(NewRow, Create);
	UButton* CancelNew = MakeButton(TEXT("CancelNewButton"), TEXT("Cancel"), false);
	CancelNew->OnClicked.AddDynamic(this, &UTAConsoleWidget::OnCancelNewClicked);
	AddToRow(NewRow, CancelNew, 0.f);

	// Toolbar: search + sort
	UHorizontalBox* Toolbar = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ConsoleToolbar"));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Toolbar))
	{
		S->SetPadding(FMargin(0.f, 16.f, 0.f, 12.f));
	}
	UEditableTextBox* Search = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("SearchBox"));
	Search->SetHintText(FText::FromString(TEXT("Search projects, layers and assets")));
	TAStyledControls::StyleTextBox(Search, Th);
	Search->OnTextChanged.AddDynamic(this, &UTAConsoleWidget::OnSearchChanged);
	AddToRow(Toolbar, Search, 12.f, true);
	SortBox = WidgetTree->ConstructWidget<UComboBoxString>(UTAStyledComboBox::StaticClass(), TEXT("SortBox"));
	SortBox->AddOption(SortLastEdited);
	SortBox->AddOption(SortName);
	SortBox->SetSelectedOption(SortLastEdited);
	SortBox->OnSelectionChanged.AddDynamic(this, &UTAConsoleWidget::OnSortChanged);
	AddToRow(Toolbar, SortBox, 0.f);

	EmptyText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("EmptyText"));
	EmptyText->SetText(FText::FromString(EmptyStateText));
	EmptyText->SetColorAndOpacity(FSlateColor(Th->TextMuted));
	EmptyText->SetVisibility(ESlateVisibility::Collapsed);
	Col->AddChildToVerticalBox(EmptyText);

	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("ConsoleScroll"));
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Scroll))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
	Grid = WidgetTree->ConstructWidget<UWrapBox>(UWrapBox::StaticClass(), TEXT("ProjectGrid"));
	Grid->SetInnerSlotPadding(FVector2D(16.f, 16.f));
	Scroll->AddChild(Grid);

	UTAUITheme::ApplyPoppinsToWidgetTree(WidgetTree, 12);
	Title->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::SemiBold, 20));
}

void UTAConsoleWidget::OpenConsole()
{
	bOpen = true;
	Refresh();
	SetVisibility(ESlateVisibility::Visible);
	SetWorldRenderingEnabled(false);
}

void UTAConsoleWidget::CloseConsole()
{
	bOpen = false;
	if (NewRow)
	{
		NewRow->SetVisibility(ESlateVisibility::Collapsed);
	}
	SetVisibility(ESlateVisibility::Collapsed);
	SetWorldRenderingEnabled(true);
}

void UTAConsoleWidget::SetWorldRenderingEnabled(bool bEnabled)
{
	// "The map stays loaded but hidden/paused": skip world rendering while the Console covers it.
	if (UWorld* World = GetWorld())
	{
		if (UGameViewportClient* Viewport = World->GetGameViewport())
		{
			Viewport->bDisableWorldRendering = !bEnabled;
		}
	}
}

void UTAConsoleWidget::Refresh()
{
	if (!Grid)
	{
		return;
	}
	TArray<FTAProjectSummary> Rows = FTAProjectCatalog::ListProjects(ProjectsDir);
	const bool bAnyProjects = Rows.Num() > 0;
	// Global search: a project is shown when its name, a layer that is on, or a model / component name inside it matches.
	if (!SearchText.TrimStartAndEnd().IsEmpty())
	{
		const TSet<FString> Matching = FTAConsoleHome::MatchingProjectPaths(FTAConsoleHome::Search(ProjectsDir, SearchText, 500));
		FTAProjectCatalog::FilterAndSort(Rows, FString(), SortMode);
		Rows.RemoveAll([&Matching](const FTAProjectSummary& R) { return !Matching.Contains(R.Path); });
	}
	else
	{
		FTAProjectCatalog::FilterAndSort(Rows, SearchText, SortMode);
	}

	Grid->ClearChildren();
	for (const FTAProjectSummary& Row : Rows)
	{
		UTAProjectCardWidget* Card = CreateWidget<UTAProjectCardWidget>(this, UTAProjectCardWidget::StaticClass());
		if (Card)
		{
			Card->Setup(Row, this, IsCurrentProject(Row.Path));
			Grid->AddChildToWrapBox(Card);
		}
	}
	VisibleCount = Rows.Num();
	RefreshHome();
	if (EmptyText)
	{
		EmptyText->SetText(FText::FromString(bAnyProjects ? TEXT("No projects match your search.") : EmptyStateText));
		EmptyText->SetVisibility(VisibleCount == 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

bool UTAConsoleWidget::IsCurrentProject(const FString& Path) const
{
	const UTAProjectSubsystem* Sub = GetProjectSubsystem();
	return Sub && FPaths::IsSamePath(Sub->GetCurrentSavePath(), Path);
}

UTAHudWidget* UTAConsoleWidget::GetHud() const
{
	return GetTypedOuter<UTAHudWidget>();
}

bool UTAConsoleWidget::IsAiConfigured() const
{
	UGameInstance* GI = GetGameInstance();
	const UTASecretStore* Secrets = GI ? GI->GetSubsystem<UTASecretStore>() : nullptr;
	const UTASettingsSubsystem* Settings = GI ? GI->GetSubsystem<UTASettingsSubsystem>() : nullptr;
	if (!Secrets || !Settings)
	{
		return false;
	}
	const FTASettingsData& S = Settings->GetSettings();
	return FTAChatService::ResolveBackend(S.AiProvider, Secrets->Has(ETASecretId::ClaudeApiKey), Secrets->Has(ETASecretId::OpenAiApiKey),
		Secrets->Has(ETASecretId::MailSocketToken), S.MailSocketWsUrl) != ETAChatBackend::None;
}

void UTAConsoleWidget::RefreshHome()
{
	const UWorld* World = GetWorld();
	const UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	const FTAConsoleStatus S = FTAConsoleHome::ComputeStatus(ProjectsDir, Geo && Geo->IsMapReady(), IsAiConfigured(), FTANotifications::GetUnreadCount(), FDateTime::UtcNow());
	auto Set = [](UTextBlock* T, const FString& Text) { if (T) { T->SetText(FText::FromString(Text)); } };
	Set(ChipSystem, FString::Printf(TEXT("System: %s"), *S.SystemText));
	Set(ChipTwins, FString::Printf(TEXT("Active twins: %d of %d"), S.ActiveTwins, S.ProjectCount));
	Set(ChipLayers, FString::Printf(TEXT("Live layers: %d"), S.LiveLayers));
	Set(ChipAlerts, FString::Printf(TEXT("Alerts: %d"), S.Alerts));
	Set(ChipTime, S.LocalTimeText);
	if (BellBadge) { BellBadge->SetText(FText::FromString(S.Alerts > 0 ? FString::Printf(TEXT("%d"), S.Alerts) : FString())); }
	RebuildNotificationList();
}

FString UTAConsoleWidget::GetChipText(const FString& Which) const
{
	const UTextBlock* T = Which == TEXT("system") ? ChipSystem.Get() : (Which == TEXT("twins") ? ChipTwins.Get() : (Which == TEXT("layers") ? ChipLayers.Get() : (Which == TEXT("alerts") ? ChipAlerts.Get() : (Which == TEXT("time") ? ChipTime.Get() : nullptr))));
	return T ? T->GetText().ToString() : FString();
}

void UTAConsoleWidget::RebuildNotificationList()
{
	NotificationRows = 0;
	if (!NotificationBox) { return; }
	NotificationBox->ClearChildren();
	const UTAUITheme* Th = GetDefault<UTAUITheme>();
	const TArray<FTANotification> Latest = FTANotifications::GetLatest();
	if (Latest.Num() == 0)
	{
		UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		T->SetText(FText::FromString(TEXT("No alerts yet.")));
		T->SetColorAndOpacity(FSlateColor(Th->TextMuted));
		NotificationBox->AddChildToVerticalBox(T);
		return;
	}
	for (int32 i = 0; i < Latest.Num(); ++i)
	{
		const FTANotification N = Latest[i];
		UTAInsightsButton* B = WidgetTree->ConstructWidget<UTAInsightsButton>(UTAInsightsButton::StaticClass());
		B->SetBackgroundColor(N.bRead ? Th->Neutral : FLinearColor(0.85f, 0.92f, 1.f, 1.f));
		UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		T->SetText(FText::FromString(FString::Printf(TEXT("%s   ·   %s"), *N.TimeUtc.ToString(TEXT("%H:%M")), *N.Text)));
		T->SetColorAndOpacity(FSlateColor(Th->TextPrimary));
		B->SetContent(T);
		B->Setup(i, [this](int32 Index)
		{
			const TArray<FTANotification> L = FTANotifications::GetLatest();
			if (L.IsValidIndex(Index))
			{
				FTANotifications::MarkRead(Index);
				if (!L[Index].ProjectPath.IsEmpty()) { OpenProjectPath(L[Index].ProjectPath); }
				RefreshHome();
			}
		});
		NotificationBox->AddChildToVerticalBox(B);
		++NotificationRows;
	}
}

void UTAConsoleWidget::ToggleNotifications()
{
	bNotificationsOpen = !bNotificationsOpen;
	if (NotificationBox)
	{
		NotificationBox->SetVisibility(bNotificationsOpen ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (bNotificationsOpen)
	{
		FTANotifications::MarkAllRead(); // opening the list reads them: the badge goes away (the rows keep their order)
		RebuildNotificationList();
		RefreshHome();
	}
}

void UTAConsoleWidget::OnBellClicked()
{
	ToggleNotifications();
}

void UTAConsoleWidget::OpenProjectPath(const FString& Path)
{
	FTAProjectSummary Row;
	if (FTAProjectCatalog::ReadSummary(Path, Row))
	{
		RequestOpen(Row);
	}
}

bool UTAConsoleWidget::CreateFromTemplateAndOpen(const FString& TemplateId, FString* OutError)
{
	FString Error;
	const FString Path = FTAProjectTemplates::CreateFromTemplate(ProjectsDir, TemplateId, Error);
	if (Path.IsEmpty())
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Console: template '%s': %s"), *TemplateId, *Error);
		if (OutError) { *OutError = Error; }
		if (UGameInstance* GI = GetGameInstance())
		{
			if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>()) { Toast->Show(Error, ETAToastKind::Error); }
		}
		return false;
	}
	FTAProjectSummary Row;
	if (!FTAProjectCatalog::ReadSummary(Path, Row))
	{
		if (OutError) { *OutError = TEXT("The new project could not be read back."); }
		return false;
	}
	if (TemplateId == FTAProjectTemplates::FloodTemplateId())
	{
		FTAUseCaseFlow::MarkProject(FPaths::GetBaseFilename(Path)); // the flood use case: its wizard opens with the project
	}
	RequestOpen(Row); // opens at the Build step: the template has no AI structure and the map goes to its camera and weather
	return true;
}

bool UTAConsoleWidget::PlayShowcase(const FString& Id)
{
	UWorld* World = GetWorld();
	UTAShowcaseService* Show = World ? World->GetSubsystem<UTAShowcaseService>() : nullptr;
	if (!Show) { return false; }
	// Showcase 3 runs on the flood-resilience project; the other three on the Doha demo project (a lively scene, never empty).
	if (Id == TEXT("showcase3_flood_resilience"))
	{
		if (!CreateFromTemplateAndOpen(FTAProjectTemplates::FloodTemplateId())) { return false; }
		if (UTAUseCaseService* Flow = World->GetSubsystem<UTAUseCaseService>()) { Flow->Close(); } // the cinematic drives the steps itself
	}
	else
	{
		UTADemoSubsystem* Demo = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTADemoSubsystem>() : nullptr;
		if (!Demo || !Demo->OpenDemo(/*bPristine=*/true)) // a showcase always starts from the real preset (an installed copy from an older build had its buildings and roads in the sea)
		{
			if (UTAToastSubsystem* Toast = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTAToastSubsystem>() : nullptr) { Toast->Show(TEXT("The demo project could not be opened."), ETAToastKind::Error); }
			return false;
		}
		CloseConsole();
	}
	Show->PlayWhenReady(Id);
	return true;
}

void UTAConsoleWidget::OnTemplateClicked()
{
	CreateFromTemplateAndOpen(FTAProjectTemplates::FloodTemplateId());
}

void UTAConsoleWidget::OnSemanticClicked()
{
	TAG2Screens::OpenMapper(GetWorld());
}

void UTAConsoleWidget::OnFloodTemplateClicked()
{
	CreateFromTemplateAndOpen(FTAProjectTemplates::FloodTemplateId());
}

void UTAConsoleWidget::OnBackClicked()
{
	CloseConsole();
}

void UTAConsoleWidget::OnNewClicked()
{
	if (NewRow)
	{
		NewRow->SetVisibility(ESlateVisibility::Visible);
	}
}

void UTAConsoleWidget::OnCancelNewClicked()
{
	if (NewRow)
	{
		NewRow->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UTAConsoleWidget::OnCreateClicked()
{
	const FTAProjectData Defaults;
	FTAGeoPoint Location = Defaults.Location;
	const FString LatStr = NewLatBox ? NewLatBox->GetText().ToString().TrimStartAndEnd() : FString();
	const FString LonStr = NewLonBox ? NewLonBox->GetText().ToString().TrimStartAndEnd() : FString();
	if (LatStr.IsNumeric() && LonStr.IsNumeric())
	{
		const double Lat = FCString::Atod(*LatStr);
		const double Lon = FCString::Atod(*LonStr);
		if (Lat >= -90.0 && Lat <= 90.0 && Lon >= -180.0 && Lon <= 180.0)
		{
			Location.Lat = Lat;
			Location.Lon = Lon;
		}
	}
	const FString Name = NewNameBox ? NewNameBox->GetText().ToString() : FString();
	const FString Path = FTAProjectCatalog::CreateProject(ProjectsDir, Name, Location);
	if (Path.IsEmpty())
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Console: could not create project"));
		return;
	}
	if (NewNameBox)
	{
		NewNameBox->SetText(FText::GetEmpty());
	}
	FTAProjectSummary Row;
	if (FTAProjectCatalog::ReadSummary(Path, Row))
	{
		RequestOpen(Row); // a new project opens straight away
	}
}

void UTAConsoleWidget::OnSearchChanged(const FText& Text)
{
	SearchText = Text.ToString();
	Refresh();
}

void UTAConsoleWidget::OnSortChanged(FString SelectedItem, ESelectInfo::Type SelectionType)
{
	SortMode = SelectedItem == SortName ? ETAProjectSort::Name : ETAProjectSort::LastEdited;
	Refresh();
}

void UTAConsoleWidget::RequestOpen(const FTAProjectSummary& Row)
{
	UTAProjectSubsystem* Sub = GetProjectSubsystem();
	if (!Sub)
	{
		return;
	}
	// Unsaved changes were already handled when entering the Console (ConfirmUnsavedThen in the HUD).
	if (!IsCurrentProject(Row.Path) && !Sub->Load(Row.Path))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Console: could not open %s"), *Row.Path);
		return;
	}
	CloseConsole();
	// A project with the flood use case opens its wizard (and resumes its step); any other project closes the wizard.
	if (UWorld* World = GetWorld())
	{
		if (UTAUseCaseService* Flow = World->GetSubsystem<UTAUseCaseService>())
		{
			const FString Id = FPaths::GetBaseFilename(Row.Path);
			if (FTAUseCaseFlow::HasUseCase(Id)) { FString E; Flow->Open(Id, &E); }
			else { Flow->Close(); }
		}
	}
}

void UTAConsoleWidget::RequestRename(const FTAProjectSummary& Row, const FString& NewName)
{
	if (!FTAProjectCatalog::RenameProject(ProjectsDir, Row.Path, NewName))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Console: rename failed for %s"), *Row.Path);
	}
	else if (IsCurrentProject(Row.Path))
	{
		// Keep the open project in sync so a later Save doesn't restore the old name.
		if (UTAProjectSubsystem* Sub = GetProjectSubsystem())
		{
			Sub->RenameProject(NewName.TrimStartAndEnd());
		}
	}
	Refresh();
}

void UTAConsoleWidget::RequestDuplicate(const FTAProjectSummary& Row)
{
	if (FTAProjectCatalog::DuplicateProject(ProjectsDir, Row.Path).IsEmpty())
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Console: duplicate failed for %s"), *Row.Path);
	}
	Refresh();
}

void UTAConsoleWidget::RequestDelete(const FTAProjectSummary& Row)
{
	UTAHudWidget* Hud = GetHud();
	UTAConfirmDialogWidget* Dialog = Hud ? Hud->GetConfirmDialog() : nullptr;
	if (!Dialog)
	{
		return; // never delete without the confirmation
	}
	TWeakObjectPtr<UTAConsoleWidget> WeakThis(this);
	const FString Path = Row.Path;
	Dialog->ShowDialog(
		FText::FromString(FString::Printf(TEXT("Move %s to trash?"), *Row.Name)),
		FText::FromString(TEXT("The project is moved to Saved/Projects/Trash. You can restore it from there.")),
		{ FText::FromString(TEXT("Move to trash")), FText::FromString(TEXT("Cancel")) },
		[WeakThis, Path](int32 Choice)
		{
			UTAConsoleWidget* Self = WeakThis.Get();
			if (!Self || Choice != 0)
			{
				return;
			}
			const bool bWasCurrent = Self->IsCurrentProject(Path);
			if (FTAProjectCatalog::MoveToTrash(Self->ProjectsDir, Path) && bWasCurrent)
			{
				if (UTAProjectSubsystem* Sub = Self->GetProjectSubsystem())
				{
					Sub->NewProject(); // the open project no longer exists on disk
				}
			}
			Self->Refresh();
		});
}
