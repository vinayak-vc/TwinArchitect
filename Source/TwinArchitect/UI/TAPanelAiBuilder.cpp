#include "UI/TAPanelAiBuilder.h"
#include "UI/TAGlassSkin.h"
#include "Camera/TAPlayerController.h"
#include "UI/TAUITheme.h"
#include "Core/TAProjectSubsystem.h"
#include "Core/TALog.h"
#include "Core/TASettingsSubsystem.h"
#include "UI/TAHudWidget.h"
#include "UI/TAStatusPillWidget.h"
#include "UI/TAToastSubsystem.h"
#include "AI/TAProviderChain.h"
#include "AI/TAAiModelRunner.h"
#include "Camera/TAMapPawn.h"
#include "Components/TAComponentService.h"
#include "GameFramework/PlayerController.h"
#if WITH_EDITOR
#include "DesktopPlatformModule.h"
#include "IDesktopPlatform.h"
#include "Framework/Application/SlateApplication.h"
#endif
#include "AI/TASpecValidator.h"
#include "Blueprint/WidgetTree.h"
#include "Building/TABuildingService.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/MultiLineEditableTextBox.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/VerticalBox.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "UI/TAStatusPillWidget.h"

void UTAPanelAiBuilder::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildWidgetTree();
	UTAUITheme::ApplyPoppinsToWidgetTree(WidgetTree, 12);
}

void UTAPanelAiBuilder::NativeConstruct()
{
	Super::NativeConstruct();
	RefreshStatusPill();
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTASettingsSubsystem* SettingsSub = GI->GetSubsystem<UTASettingsSubsystem>())
		{
			SettingsSub->OnSettingsChanged.Remove(SettingsChangedHandle);
			SettingsChangedHandle = SettingsSub->OnSettingsChanged.AddUObject(this, &UTAPanelAiBuilder::RefreshStatusPill);
		}
	}
	if (UWorld* World = GetWorld())
	{
		if (UTABuildingService* BldgSvc = World->GetSubsystem<UTABuildingService>())
		{
			BldgSvc->OnFloorSelected.Remove(FloorSelectedHandle);
			FloorSelectedHandle = BldgSvc->OnFloorSelected.AddUObject(this, &UTAPanelAiBuilder::HandleFloorSelected);
		}
	}
	if (FloorInput)
	{
		FloorInput->OnTextCommitted.AddUniqueDynamic(this, &UTAPanelAiBuilder::OnFloorInputCommitted);
	}
}

void UTAPanelAiBuilder::NativeDestruct()
{
	if (UWorld* World = GetWorld())
	{
		if (UTABuildingService* BldgSvc = World->GetSubsystem<UTABuildingService>())
		{
			BldgSvc->OnFloorSelected.Remove(FloorSelectedHandle);
		}
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTASettingsSubsystem* SettingsSub = GI->GetSubsystem<UTASettingsSubsystem>())
		{
			SettingsSub->OnSettingsChanged.Remove(SettingsChangedHandle);
		}
	}
	Super::NativeDestruct();
}

void UTAPanelAiBuilder::RefreshStatusPill()
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTAProviderChain* Chain = GI->GetSubsystem<UTAProviderChain>())
		{
			if (StatusPill)
			{
				StatusPill->SetStatus(FLinearColor(0.36f, 0.37f, 0.94f, 1.f), Chain->GetActiveTierDescription());
			}
		}
	}
}

TSharedRef<SWidget> UTAPanelAiBuilder::RebuildWidget()
{
	// NativeOnInitialized only runs with a player context (not in editor tests); build here too (idempotent).
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildWidgetTree();
		UTAUITheme::ApplyPoppinsToWidgetTree(WidgetTree, 12);
	}
	return Super::RebuildWidget();
}

void UTAPanelAiBuilder::BuildWidgetTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}

	UVerticalBox* RootBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("AiBuilderRoot"));
	WidgetTree->RootWidget = RootBox;

	StatusPill = WidgetTree->ConstructWidget<UTAStatusPillWidget>(UTAStatusPillWidget::StaticClass(), TEXT("StatusPill"));
	RootBox->AddChildToVerticalBox(StatusPill);

	// BT-121: what to build (a tower, or any model / small scene).
	UTextBlock* ModeHeader = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ModeHeader"));
	ModeHeader->SetText(FText::FromString(TEXT("WHAT TO BUILD")));
	RootBox->AddChildToVerticalBox(ModeHeader);
	UHorizontalBox* ModeRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ModeRow"));
	RootBox->AddChildToVerticalBox(ModeRow);
	{
		auto MakeModeBtn = [this](const TCHAR* Name, const TCHAR* Label) -> UButton*
		{
			UButton* Btn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
			UTextBlock* Txt = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			Txt->SetText(FText::FromString(Label));
			Txt->SetColorAndOpacity(FSlateColor(FLinearColor(0.08f, 0.1f, 0.14f, 1.f)));
			Btn->AddChild(Txt);
			return Btn;
		};
		ModeTowerButton = MakeModeBtn(TEXT("ModeTowerBtn"), TEXT("Tower"));
		ModeTowerButton->OnClicked.AddDynamic(this, &UTAPanelAiBuilder::OnModeTowerClicked);
		ModeRow->AddChildToHorizontalBox(ModeTowerButton);
		ModeModelButton = MakeModeBtn(TEXT("ModeModelBtn"), TEXT("Model / scene"));
		ModeModelButton->OnClicked.AddDynamic(this, &UTAPanelAiBuilder::OnModeModelClicked);
		ModeRow->AddChildToHorizontalBox(ModeModelButton);
	}

	PromptInput = WidgetTree->ConstructWidget<UMultiLineEditableTextBox>(UMultiLineEditableTextBox::StaticClass(), TEXT("PromptInput"));
	PromptInput->SetHintText(FText::FromString(TEXT("Describe the building \u2014 e.g. a 40-storey twisted glass tower, 38\u00d738 m plate, 3-storey podium, helipad\u2026")));
	PromptInput->OnTextChanged.AddDynamic(this, &UTAPanelAiBuilder::OnPromptChanged);
	RootBox->AddChildToVerticalBox(PromptInput);

	PromptCounterText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PromptCounterText"));
	PromptCounterText->SetText(FText::FromString(TEXT("0 / 1000")));
	PromptCounterText->SetVisibility(ESlateVisibility::Collapsed);
	RootBox->AddChildToVerticalBox(PromptCounterText);

	// Image / 2D plan buttons
	UHorizontalBox* AttachRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("AttachRow"));
	RootBox->AddChildToVerticalBox(AttachRow);

	auto MakeBtn = [this](const TCHAR* Name, const FString& Label) -> UButton*
	{
		UButton* Btn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		UTextBlock* Txt = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Txt->SetText(FText::FromString(Label));
		Txt->SetColorAndOpacity(FSlateColor(FLinearColor(0.08f, 0.1f, 0.14f, 1.f)));
		Btn->AddChild(Txt);
		return Btn;
	};

	UButton* BldgImgBtn = MakeBtn(TEXT("BuildingImageBtn"), TEXT("Building image"));
	BldgImgBtn->OnClicked.AddDynamic(this, &UTAPanelAiBuilder::OnBuildingImageClicked);
	AttachRow->AddChildToHorizontalBox(BldgImgBtn);

	UButton* Plan2DBtn = MakeBtn(TEXT("Plan2DBtn"), TEXT("2D plan"));
	Plan2DBtn->OnClicked.AddDynamic(this, &UTAPanelAiBuilder::OnPlan2DClicked);
	AttachRow->AddChildToHorizontalBox(Plan2DBtn);

	AttachChipRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("AttachChipRow"));
	AttachChipRow->SetVisibility(ESlateVisibility::Collapsed);
	AttachChipText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("AttachChipText"));
	AttachChipRow->AddChildToHorizontalBox(AttachChipText);
	UButton* ClearAttachBtn = MakeBtn(TEXT("ClearAttachBtn"), TEXT("✕"));
	ClearAttachBtn->OnClicked.AddDynamic(this, &UTAPanelAiBuilder::OnClearAttachmentClicked);
	AttachChipRow->AddChildToHorizontalBox(ClearAttachBtn);
	RootBox->AddChildToVerticalBox(AttachChipRow);

	// 12-form grid (BT-63: 2 columns x 6 rows so the labels fit the 340 px panel)
	FormHeaderText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("FormHeader"));
	FormHeaderText->SetText(FText::FromString(TEXT("FORM \u2014 building type")));
	RootBox->AddChildToVerticalBox(FormHeaderText);

	FormGrid = WidgetTree->ConstructWidget<UUniformGridPanel>(UUniformGridPanel::StaticClass(), TEXT("FormGrid"));
	FormGrid->SetSlotPadding(FMargin(2.f));
	RootBox->AddChildToVerticalBox(FormGrid);

	const TCHAR* FormLabels[12] = {
		TEXT("AUTO"), TEXT("BOX"), TEXT("TAPER"), TEXT("TWIST"),
		TEXT("SETBACK"), TEXT("ROUND"), TEXT("OVAL"), TEXT("CRYSTAL"),
		TEXT("BULGE"), TEXT("LEAN"), TEXT("TWIN"), TEXT("PODIUM")
	};
	FormTileButtons.Reset();
	for (int32 i = 0; i < 12; ++i)
	{
		UButton* Tile = MakeBtn(*FString::Printf(TEXT("FormTile_%d"), i), FormLabels[i]);
		Tile->OnClicked.AddDynamic(this, &UTAPanelAiBuilder::OnFormTileClicked);
		FormGrid->AddChildToUniformGrid(Tile, i / UTAUITheme::TileGridColumns, i % UTAUITheme::TileGridColumns);
		FormTileButtons.Add(Tile);
	}

	// Pick site on map button
	PickSiteButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("PickSiteButton"));
	UTextBlock* PickSiteText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PickSiteButtonText"));
	PickSiteText->SetText(FText::FromString(TEXT("Pick site on map")));
	PickSiteText->SetColorAndOpacity(FSlateColor(FLinearColor(0.12f, 0.16f, 0.27f, 1.f)));
	PickSiteButton->AddChild(PickSiteText);
	PickSiteButton->OnClicked.AddDynamic(this, &UTAPanelAiBuilder::OnPickSiteClicked);
	RootBox->AddChildToVerticalBox(PickSiteButton);

	// Build with AI button
	BuildButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("BuildButton"));
	BuildButtonText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("BuildButtonText"));
	BuildButtonText->SetText(FText::FromString(TEXT("Build with AI")));
	BuildButtonText->SetColorAndOpacity(FSlateColor(FLinearColor(0.08f, 0.1f, 0.14f, 1.f)));
	BuildButton->AddChild(BuildButtonText);
	BuildButton->OnClicked.AddDynamic(this, &UTAPanelAiBuilder::OnBuildClicked);
	RootBox->AddChildToVerticalBox(BuildButton);

	// Post-build result section
	ResultSection = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ResultSection"));
	ResultSection->SetVisibility(ESlateVisibility::Collapsed);
	RootBox->AddChildToVerticalBox(ResultSection);

	ResultChipText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ResultChipText"));
	ResultSection->AddChildToVerticalBox(ResultChipText);

	FloorLabelText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("FloorLabelText"));
	FloorLabelText->SetText(FText::FromString(TEXT("FLOOR")));
	ResultSection->AddChildToVerticalBox(FloorLabelText);

	UHorizontalBox* FloorRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("FloorRow"));
	ResultSection->AddChildToVerticalBox(FloorRow);

	FloorInput = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("FloorInput"));
	FloorInput->SetHintText(FText::FromString(TEXT("FLOOR")));
	FloorRow->AddChildToHorizontalBox(FloorInput);
	UButton* View2DBtn = MakeBtn(TEXT("View2DPlanBtn"), TEXT("View 2D plan"));
	View2DBtn->OnClicked.AddDynamic(this, &UTAPanelAiBuilder::OnView2DPlanClicked);
	FloorRow->AddChildToHorizontalBox(View2DBtn);

	UTextBlock* FloorHint = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("FloorHint"));
	FloorHint->SetText(FText::FromString(TEXT("Or click any floor directly in the 3D scene.")));
	ResultSection->AddChildToVerticalBox(FloorHint);

	UButton* ClearBtn = MakeBtn(TEXT("ClearStructureBtn"), TEXT("Clear AI structure"));
	ClearBtn->OnClicked.AddDynamic(this, &UTAPanelAiBuilder::OnClearClicked);
	ResultSection->AddChildToVerticalBox(ClearBtn);
}

void UTAPanelAiBuilder::SelectForm(ETABuildingForm Form)
{
	SelectedForm = Form;
}

FString UTAPanelAiBuilder::FormatResultChip(ETABuildingForm Form, int32 Floors, float HeightM)
{
	return FString::Printf(TEXT("%s \u00b7 %d fl \u00b7 %d m"),
		*UTASpecValidator::FormToString(Form),
		Floors,
		FMath::RoundToInt(HeightM));
}

FString UTAPanelAiBuilder::ClampPromptText(const FString& InText)
{
	return (InText.Len() > 1000) ? InText.Left(1000) : InText;
}

void UTAPanelAiBuilder::OnPromptChanged(const FText& NewText)
{
	const FString Str = NewText.ToString();
	const FString Clamped = ClampPromptText(Str);
	if (Clamped.Len() != Str.Len() && PromptInput)
	{
		PromptInput->SetText(FText::FromString(Clamped));
	}
	if (PromptCounterText)
	{
		PromptCounterText->SetText(FText::FromString(FString::Printf(TEXT("%d / 1000"), Clamped.Len())));
		PromptCounterText->SetVisibility(Clamped.Len() >= 850 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
}

void UTAPanelAiBuilder::SetBuildResult(ETABuildingForm Form, int32 Floors, float HeightM)
{
	SelectForm(Form);
	if (ResultChipText)
	{
		ResultChipText->SetText(FText::FromString(FormatResultChip(Form, Floors, HeightM)));
	}
	if (ResultSection)
	{
		ResultSection->SetVisibility(ESlateVisibility::Visible);
	}
	if (FloorInput)
	{
		FloorInput->SetText(FText::AsNumber(FMath::Max(1, Floors / 2)));
	}
}

void UTAPanelAiBuilder::ClearBuildResult()
{
	if (ResultSection)
	{
		ResultSection->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UTAPanelAiBuilder::SetBuildMode(ETAAiBuildMode Mode)
{
	BuildMode = Mode;
	ApplyBuildMode();
}

void UTAPanelAiBuilder::OnModeTowerClicked()
{
	SetBuildMode(ETAAiBuildMode::Tower);
}

void UTAPanelAiBuilder::OnModeModelClicked()
{
	SetBuildMode(ETAAiBuildMode::Model);
}

void UTAPanelAiBuilder::ApplyBuildMode()
{
	const bool bModel = BuildMode == ETAAiBuildMode::Model;
	const ESlateVisibility TowerOnly = bModel ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible;
	if (FormHeaderText) { FormHeaderText->SetVisibility(TowerOnly); }
	if (FormGrid) { FormGrid->SetVisibility(TowerOnly); }
	if (PromptInput)
	{
		PromptInput->SetHintText(FText::FromString(bModel
			? TEXT("Describe what to build \u2014 e.g. a villa compound with palms, a bus stop, a mosque with a fountain, 3 wind turbines\u2026")
			: TEXT("Describe the building \u2014 e.g. a 40-storey twisted glass tower, 38\u00d738 m plate, 3-storey podium, helipad\u2026")));
	}
	const FLinearColor Selected = UTAUITheme::IsGlassMode() ? FTAGlassSkin::SelectedFill(GetDefault<UTAUITheme>()->Accent) : FLinearColor(0.72f, 0.78f, 1.f, 1.f);
	if (ModeTowerButton) { ModeTowerButton->SetBackgroundColor(bModel ? FTAGlassSkin::IdleFill() : Selected); }
	if (ModeModelButton) { ModeModelButton->SetBackgroundColor(bModel ? Selected : FTAGlassSkin::IdleFill()); }
}

void UTAPanelAiBuilder::StartModelBuild()
{
	UWorld* World = GetWorld();
	UGameInstance* GI = GetGameInstance();
	UTAToastSubsystem* Toast = GI ? GI->GetSubsystem<UTAToastSubsystem>() : nullptr;
	const FString Prompt = PromptInput ? PromptInput->GetText().ToString().TrimStartAndEnd() : FString();
	UE_LOG(LogTwinArchitect, Log, TEXT("AI Builder: Model build requested (world=%d, prompt %d chars)"), World ? 1 : 0, Prompt.Len());
	if (!World || Prompt.IsEmpty())
	{
		if (Toast) { Toast->Show(TEXT("Describe what to build first."), ETAToastKind::Info, 3.0f); }
		return;
	}

	FTAGeoPoint Site;
	if (UTAProjectSubsystem* Proj = GetProjectSubsystem())
	{
		Site = Proj->GetBuildSite();
	}

	bIsBuilding = true;
	if (BuildButtonText) { BuildButtonText->SetText(FText::FromString(TEXT("Building\u2026 (Cancel)"))); }
	const int32 RunId = ++ModelRunId;
	TWeakObjectPtr<UTAPanelAiBuilder> WeakThis(this);
	FTAAiModelRunner::Run(World, Prompt, PendingAttachments, Site, [WeakThis, RunId](const FTAAiModelOutcome& Outcome)
	{
		UTAPanelAiBuilder* Self = WeakThis.Get();
		if (!Self || Self->ModelRunId != RunId)
		{
			return;
		}
		Self->bIsBuilding = false;
		if (Self->BuildButtonText) { Self->BuildButtonText->SetText(FText::FromString(TEXT("Build with AI"))); }

		UGameInstance* Game = Self->GetGameInstance();
		if (UTAToastSubsystem* T = Game ? Game->GetSubsystem<UTAToastSubsystem>() : nullptr)
		{
			const ETAToastKind Kind = Outcome.bCancelled ? ETAToastKind::Info
				: !Outcome.bOk ? ETAToastKind::Error
				: Outcome.bUsedAi ? ETAToastKind::Success : ETAToastKind::Warning;
			T->Show(FTAAiModelRunner::DescribeOutcome(Outcome), Kind, 6.0f);
		}
		if (!Outcome.bOk)
		{
			return;
		}

		// Frame everything that was just placed (no fly-out: the bounds are on the site).
		UWorld* W = Self->GetWorld();
		UTAComponentService* Components = W ? W->GetSubsystem<UTAComponentService>() : nullptr;
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		ATAMapPawn* Pawn = PC ? Cast<ATAMapPawn>(PC->GetPawn()) : nullptr;
		if (Components && Pawn)
		{
			FBox All(ForceInit);
			for (const FGuid& Id : Outcome.Build.Placed)
			{
				FBox One;
				if (Components->GetComponentBounds(Id, One) && One.IsValid)
				{
					All += One;
				}
			}
			if (All.IsValid)
			{
				Pawn->FrameBounds(All);
			}
		}
	});
}

void UTAPanelAiBuilder::OnPickSiteClicked()
{
	// Arms the pick mode: a dot and a ring follow the cursor on the ground, a click sets the site.
	if (ATAPlayerController* PC = Cast<ATAPlayerController>(GetOwningPlayer()))
	{
		PC->BeginPickSite();
		return;
	}
	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>())
			{
				Toast->Show(TEXT("Click on the map to set the build site"), ETAToastKind::Info, 3.0f);
			}
		}
	}
}

void UTAPanelAiBuilder::OnBuildClicked()
{
	UGameInstance* GI = GetGameInstance();
	UTAProviderChain* Chain = GI ? GI->GetSubsystem<UTAProviderChain>() : nullptr;
	if (!Chain)
	{
		return;
	}

	if (bIsBuilding)
	{
		Chain->Cancel();
		++ModelRunId; // a late reply of the cancelled Model run must not touch the panel
		bIsBuilding = false;
		if (BuildButtonText) { BuildButtonText->SetText(FText::FromString(TEXT("Build with AI"))); }
		return;
	}

	if (BuildMode == ETAAiBuildMode::Model)
	{
		StartModelBuild();
		return;
	}

	bIsBuilding = true;
	if (BuildButtonText) { BuildButtonText->SetText(FText::FromString(TEXT("Building\u2026 (Cancel)"))); }

	FTABuildRequest Req;
	Req.Prompt = PromptInput ? PromptInput->GetText().ToString() : FString();
	Req.PreferredForm = SelectedForm;
	Req.Attachments = PendingAttachments;
	if (UTAProjectSubsystem* Proj = GetProjectSubsystem())
	{
		Req.Site = Proj->GetBuildSite();
	}

	UWorld* World = GetWorld();
	UTABuildingService* Service = World ? World->GetSubsystem<UTABuildingService>() : nullptr;
	if (!Service)
	{
		bIsBuilding = false;
		if (BuildButtonText) { BuildButtonText->SetText(FText::FromString(TEXT("Build with AI"))); }
		if (UTAToastSubsystem* Toast = GI ? GI->GetSubsystem<UTAToastSubsystem>() : nullptr)
		{
			Toast->Show(TEXT("Building service unavailable."), ETAToastKind::Error, 4.0f);
		}
		return;
	}

	Service->BuildWithAI(Req);
	bIsBuilding = false;
	if (BuildButtonText) { BuildButtonText->SetText(FText::FromString(TEXT("Build with AI"))); }
}

void UTAPanelAiBuilder::OnClearClicked()
{
	if (UWorld* World = GetWorld())
	{
		if (UTABuildingService* Service = World->GetSubsystem<UTABuildingService>())
		{
			Service->Clear();
		}
	}
	ClearBuildResult();
}

void UTAPanelAiBuilder::AttachImageFromPath(const FString& FilePath, ETAAttachmentKind Kind)
{
	TWeakObjectPtr<UTAPanelAiBuilder> WeakThis(this);
	UTAImageAttachmentLibrary::LoadAndPrepareAttachmentAsync(FilePath, Kind, [WeakThis](bool bSuccess, FTAAttachment Attachment, FString Error)
	{
		UTAPanelAiBuilder* Self = WeakThis.Get();
		if (!Self) { return; }
		if (bSuccess)
		{
			Self->PendingAttachments.Add(MoveTemp(Attachment));
			if (Self->AttachChipText)
			{
				Self->AttachChipText->SetText(FText::FromString(Self->PendingAttachments.Last().FileName));
			}
			if (Self->AttachChipRow)
			{
				Self->AttachChipRow->SetVisibility(ESlateVisibility::Visible);
			}
		}
		else if (UGameInstance* GI = Self->GetGameInstance())
		{
			if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>())
			{
				Toast->Show(Error, ETAToastKind::Error, 4.0f);
			}
		}
	});
}

void UTAPanelAiBuilder::OnBuildingImageClicked()
{
#if WITH_EDITOR
	if (IDesktopPlatform* DP = FDesktopPlatformModule::Get())
	{
		TArray<FString> OutFiles;
		const void* ParentHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);
		if (DP->OpenFileDialog(ParentHandle, TEXT("Select Building Image"), FString(), FString(), TEXT("Images (*.png;*.jpg;*.jpeg;*.webp)|*.png;*.jpg;*.jpeg;*.webp"), EFileDialogFlags::None, OutFiles) && OutFiles.Num() > 0)
		{
			AttachImageFromPath(OutFiles[0], ETAAttachmentKind::BuildingImage);
			return;
		}
	}
#endif
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>())
		{
			Toast->Show(TEXT("Attach building image (PNG/JPG/WEBP <= 20 MB)"), ETAToastKind::Info, 3.0f);
		}
	}
}

void UTAPanelAiBuilder::OnPlan2DClicked()
{
#if WITH_EDITOR
	if (IDesktopPlatform* DP = FDesktopPlatformModule::Get())
	{
		TArray<FString> OutFiles;
		const void* ParentHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);
		if (DP->OpenFileDialog(ParentHandle, TEXT("Select 2D Plan"), FString(), FString(), TEXT("Images (*.png;*.jpg;*.jpeg;*.webp)|*.png;*.jpg;*.jpeg;*.webp"), EFileDialogFlags::None, OutFiles) && OutFiles.Num() > 0)
		{
			AttachImageFromPath(OutFiles[0], ETAAttachmentKind::Plan2D);
			return;
		}
	}
#endif
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTAToastSubsystem* Toast = GI->GetSubsystem<UTAToastSubsystem>())
		{
			Toast->Show(TEXT("Attach 2D plan image (PNG/JPG/WEBP <= 20 MB)"), ETAToastKind::Info, 3.0f);
		}
	}
}

void UTAPanelAiBuilder::OnFormTileClicked()
{
	for (int32 i = 0; i < FormTileButtons.Num(); ++i)
	{
		if (FormTileButtons[i] && FormTileButtons[i]->IsHovered())
		{
			SelectForm(static_cast<ETABuildingForm>(i));
			return;
		}
	}
}

void UTAPanelAiBuilder::OnClearAttachmentClicked()
{
	PendingAttachments.Reset();
	if (AttachChipRow)
	{
		AttachChipRow->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UTAPanelAiBuilder::HandleFloorSelected(int32 TowerIndex, int32 FloorNumber)
{
	if (FloorNumber <= 0)
	{
		return;
	}
	if (FloorInput)
	{
		FloorInput->SetText(FText::AsNumber(FloorNumber));
	}
	if (FloorLabelText)
	{
		const TCHAR TowerChar = static_cast<TCHAR>(TEXT('A') + FMath::Max(0, TowerIndex));
		FloorLabelText->SetText(FText::FromString(FString::Printf(TEXT("Tower %c \u00b7 Floor %d"), TowerChar, FloorNumber)));
	}
}

void UTAPanelAiBuilder::OnFloorInputCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	const int32 Floor = FCString::Atoi(*Text.ToString());
	if (Floor > 0)
	{
		if (UWorld* World = GetWorld())
		{
			if (UTABuildingService* BldgSvc = World->GetSubsystem<UTABuildingService>())
			{
				BldgSvc->SelectFloor(BldgSvc->GetSelectedTower(), Floor);
			}
		}
	}
}

void UTAPanelAiBuilder::OnView2DPlanClicked()
{
	int32 Floor = 1;
	if (FloorInput)
	{
		Floor = FMath::Max(1, FCString::Atoi(*FloorInput->GetText().ToString()));
	}
	// BT-37: open the plan of the selected tower (Twin: A or B), not always tower A.
	int32 Tower = 0;
	if (UWorld* World = GetWorld())
	{
		if (const UTABuildingService* BldgSvc = World->GetSubsystem<UTABuildingService>())
		{
			Tower = FMath::Max(0, BldgSvc->GetSelectedTower());
		}
	}
	if (UTAHudWidget* Hud = GetTypedOuter<UTAHudWidget>())
	{
		Hud->OpenFloorPlan(Tower, Floor);
	}
}
