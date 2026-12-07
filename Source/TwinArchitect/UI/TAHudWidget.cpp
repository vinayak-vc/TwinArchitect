#include "UI/TAHudWidget.h"
#include "Core/TATime.h"
#include "UI/TAGuideBar.h"
#include "UI/TAPanelLayers.h"
#include "UI/TAPanelModels.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"
#include "UI/TAUITheme.h"
#include "UI/TAAccordionWidget.h"
#include "UI/TAAttributionFooterWidget.h"
#include "UI/TAConfirmDialogWidget.h"
#include "UI/TAConsoleWidget.h"
#include "UI/TAChatPanelWidget.h"
#include "UI/TADashboardPanelWidget.h"
#include "Core/TAProjectCatalog.h"
#include "UI/TAFloorPlanPopupWidget.h"
#include "UI/TAColorPickerWidget.h"
#include "UI/TAPanelAiBuilder.h"
#include "UI/TAPanelComponents.h"
#include "UI/TAPanelEnvironment.h"
#include "UI/TAPanelFacade.h"
#include "UI/TAPanelLocation.h"
#include "UI/TASettingsDialogWidget.h"
#include "UI/TAToastSubsystem.h"
#include "UI/TAToastWidget.h"
#include "Building/TABuildingActor.h"
#include "Building/TABuildingService.h"
#include "Building/TAFloorPlanGenerator.h"
#include "Building/TAFloorPlanOverlay.h"
#include "Camera/TAMapPawn.h"
#include "Core/TAProjectSubsystem.h"
#include "Core/TALog.h"
#include "HAL/FileManager.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/ButtonSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/** BT-4: loads a HUD icon and logs a warning when the asset is missing (a null brush renders as a blank square). */
	UTexture2D* LoadHudIcon(const TCHAR* Path)
	{
		UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, Path);
		if (!Tex)
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("HUD icon missing: %s"), Path);
		}
		return Tex;
	}
}

TSharedRef<SWidget> UTAHudWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildHudTree();
	}
	return Super::RebuildWidget();
}

void UTAHudWidget::BuildHudTree()
{
	UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("HudRootCanvas"));
	WidgetTree->RootWidget = RootCanvas;

	// Top bar
	UBorder* TopBar = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("TopBar"));
	TopBar->SetBrushColor(FLinearColor::White);
	if (UCanvasPanelSlot* TopSlot = RootCanvas->AddChildToCanvas(TopBar))
	{
		TopSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 0.f));
		TopSlot->SetOffsets(FMargin(0.f, 0.f, 0.f, 52.f));
	}

	UHorizontalBox* TopRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("TopRow"));
	TopBar->SetContent(TopRow);

	auto MakeTopBarButton = [this](const FName& BtnName, const FName& TxtName, const FString& Label, const TCHAR* IconPath, TObjectPtr<UTextBlock>& OutText) -> UButton*
	{
		UButton* Btn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), BtnName);
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());

		UImage* Icon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
		if (UTexture2D* Tex = LoadHudIcon(IconPath))
		{
			Icon->SetBrushFromTexture(Tex, false);
		}
		Icon->SetDesiredSizeOverride(FVector2D(16.f, 16.f));
		Icon->SetColorAndOpacity(GetDefault<UTAUITheme>()->TextPrimary);
		if (UHorizontalBoxSlot* IconSlot = Row->AddChildToHorizontalBox(Icon))
		{
			IconSlot->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
			IconSlot->SetVerticalAlignment(VAlign_Center);
		}

		OutText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TxtName);
		OutText->SetText(FText::FromString(Label));
		FSlateFontInfo FontInfo = OutText->GetFont();
		FontInfo.Size = 14;
		OutText->SetFont(FontInfo);
		if (UHorizontalBoxSlot* TxtSlot = Row->AddChildToHorizontalBox(OutText))
		{
			TxtSlot->SetVerticalAlignment(VAlign_Center);
		}

		Btn->SetContent(Row);
		return Btn;
	};

	ProjectNameText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ProjectNameText"));
	ProjectNameText->SetText(FText::FromString(TEXT("New project")));

	TObjectPtr<UTextBlock> ConsoleTxt = nullptr;
	UButton* ConsoleBtn = MakeTopBarButton(TEXT("ConsoleButton"), TEXT("ConsoleButtonText"), TEXT("Console"), TEXT("/Game/UI/Textures/Icons/T_UI_Icon_Collapse.T_UI_Icon_Collapse"), ConsoleTxt);
	ConsoleBtn->OnClicked.AddDynamic(this, &UTAHudWidget::OnConsoleClicked);
	TopRow->AddChild(ConsoleBtn);

	if (UPanelSlot* TitleSlot = TopRow->AddChild(ProjectNameText))
	{
		// Centred between the buttons and not touching them (it sat high and against the Console button).
		if (UHorizontalBoxSlot* HS = Cast<UHorizontalBoxSlot>(TitleSlot)) { HS->SetVerticalAlignment(VAlign_Center); HS->SetPadding(FMargin(14.f, 0.f)); }
	}

	UButton* SaveBtn = MakeTopBarButton(TEXT("SaveButton"), TEXT("SaveButtonText"), TEXT("Save"), TEXT("/Game/UI/Textures/Icons/T_UI_Icon_Upload.T_UI_Icon_Upload"), SaveButtonText);
	SaveBtn->OnClicked.AddDynamic(this, &UTAHudWidget::OnSaveClicked);
	TopRow->AddChild(SaveBtn);

	TObjectPtr<UTextBlock> SettingsTxt = nullptr;
	UButton* SettingsBtn = MakeTopBarButton(TEXT("SettingsButton"), TEXT("SettingsButtonText"), TEXT("Settings"), TEXT("/Game/UI/Textures/Icons/T_UI_Icon_Settings.T_UI_Icon_Settings"), SettingsTxt);
	SettingsBtn->OnClicked.AddDynamic(this, &UTAHudWidget::OnSettingsClicked);
	TopRow->AddChild(SettingsBtn);

	// Left accordion (340 px wide)
	AccordionWidget = WidgetTree->ConstructWidget<UTAAccordionWidget>(UTAAccordionWidget::StaticClass(), TEXT("LeftAccordion"));
	if (UCanvasPanelSlot* AccSlot = RootCanvas->AddChildToCanvas(AccordionWidget))
	{
		AccSlot->SetAnchors(FAnchors(0.f, 0.f, 0.f, 1.f));
		AccSlot->SetOffsets(FMargin(12.f, 64.f, 340.f, 44.f));
	}

	// Mount the panels into the accordion sections. The accordion normally builds in its own RebuildWidget,
	// which runs after this; build it now or every GetSectionBody() returns null (BT-46 fix).
	AccordionWidget->EnsureBuilt();
	if (UVerticalBox* LocBody = AccordionWidget->GetSectionBody(ETAAccordionSection::ProjectLocation))
	{
		PanelLocation = WidgetTree->ConstructWidget<UTAPanelLocation>(UTAPanelLocation::StaticClass(), TEXT("PanelLocation"));
		LocBody->AddChild(PanelLocation);
	}
	if (UVerticalBox* AiBody = AccordionWidget->GetSectionBody(ETAAccordionSection::AiBuilder))
	{
		PanelAiBuilder = WidgetTree->ConstructWidget<UTAPanelAiBuilder>(UTAPanelAiBuilder::StaticClass(), TEXT("PanelAiBuilder"));
		AiBody->AddChild(PanelAiBuilder);
	}
	if (UVerticalBox* CompBody = AccordionWidget->GetSectionBody(ETAAccordionSection::Components))
	{
		PanelComponents = WidgetTree->ConstructWidget<UTAPanelComponents>(UTAPanelComponents::StaticClass(), TEXT("PanelComponents"));
		CompBody->AddChild(PanelComponents);
	}
	// BT-39 / card 33: Facade / material section
	if (UVerticalBox* FacadeBody = AccordionWidget->GetSectionBody(ETAAccordionSection::FacadeMaterial))
	{
		PanelFacade = WidgetTree->ConstructWidget<UTAPanelFacade>(UTAPanelFacade::StaticClass(), TEXT("PanelFacade"));
		FacadeBody->AddChild(PanelFacade);
	}
	// BT-46 / card 43: Time of day + Weather sections
	if (UVerticalBox* TimeBody = AccordionWidget->GetSectionBody(ETAAccordionSection::TimeOfDay))
	{
		PanelTimeOfDay = WidgetTree->ConstructWidget<UTAPanelTimeOfDay>(UTAPanelTimeOfDay::StaticClass(), TEXT("PanelTimeOfDay"));
		TimeBody->AddChild(PanelTimeOfDay);
	}
	if (UVerticalBox* WeatherBody = AccordionWidget->GetSectionBody(ETAAccordionSection::Weather))
	{
		PanelWeather = WidgetTree->ConstructWidget<UTAPanelWeather>(UTAPanelWeather::StaticClass(), TEXT("PanelWeather"));
		WeatherBody->AddChild(PanelWeather);
	}
	if (UVerticalBox* LayersBody = AccordionWidget->GetSectionBody(ETAAccordionSection::Layers))
	{
		PanelLayers = WidgetTree->ConstructWidget<UTAPanelLayers>(UTAPanelLayers::StaticClass(), TEXT("PanelLayers"));
		LayersBody->AddChild(PanelLayers);
	}
	// BT-52 / card 51: My 3D models (import .glb / .gltf, list, click-to-place). The header carries a count badge.
	if (UVerticalBox* ModelsBody = AccordionWidget->GetSectionBody(ETAAccordionSection::My3DModels))
	{
		PanelModels = WidgetTree->ConstructWidget<UTAPanelModels>(UTAPanelModels::StaticClass(), TEXT("PanelModels"));
		ModelsBody->AddChild(PanelModels);
		TWeakObjectPtr<UTAAccordionWidget> WeakAccordion(AccordionWidget);
		PanelModels->OnCountChanged.AddLambda([WeakAccordion](int32 Count)
		{
			if (UTAAccordionWidget* Accordion = WeakAccordion.Get())
			{
				Accordion->SetSectionCount(ETAAccordionSection::My3DModels, Count);
			}
		});
	}

	// BT-4 / BT-63: a header must never open to nothing - empty bodies (My 3D models) get an empty-state line.
	AccordionWidget->FillEmptySections();

	// Map nav column (5 square buttons: +, -, N, Walk, Capture). BT-4: each button is a fixed 32x32 SizeBox with a
	// 20x20 dark icon (the old auto-sized buttons collapsed to ~12 px blank squares - the "dots strip" in BT-63).
	UVerticalBox* NavCol = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("MapNavColumn"));
	if (UCanvasPanelSlot* NavSlot = RootCanvas->AddChildToCanvas(NavCol))
	{
		NavSlot->SetAnchors(FAnchors(0.f, 0.f, 0.f, 0.f));
		NavSlot->SetOffsets(FMargin(12.f + UTAUITheme::LeftPanelWidth + 12.f, 64.f, UTAUITheme::NavButtonSize, 5.f * (UTAUITheme::NavButtonSize + 4.f)));
		NavSlot->SetAutoSize(true);
	}

	// BT-123: the icon textures rendered as unreadable dots; the buttons carry their key as a big letter instead.
	const TCHAR* NavLabels[5] = { TEXT("+"), TEXT("\u2212"), TEXT("N"), TEXT("W"), TEXT("C") };
	const TCHAR* NavTooltips[5] = {
		TEXT("Zoom in"),
		TEXT("Zoom out"),
		TEXT("Reset north"),
		TEXT("Pedestrian view"),
		TEXT("Capture view"),
	};
	NavButtons.Reset();
	for (int32 i = 0; i < 5; ++i)
	{
		USizeBox* NavBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), *FString::Printf(TEXT("NavButtonBox_%d"), i));
		NavBox->SetWidthOverride(UTAUITheme::NavButtonSize);
		NavBox->SetHeightOverride(UTAUITheme::NavButtonSize);
		UButton* NavBtn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), *FString::Printf(TEXT("NavButton_%d"), i));
		UTextBlock* NavImg = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *FString::Printf(TEXT("NavLabel_%d"), i));
		NavImg->SetText(FText::FromString(NavLabels[i]));
		NavImg->SetJustification(ETextJustify::Center);
		NavImg->SetColorAndOpacity(FSlateColor(GetDefault<UTAUITheme>()->TextPrimary));
		NavBtn->SetContent(NavImg);
		if (UButtonSlot* ImgSlot = Cast<UButtonSlot>(NavImg->Slot))
		{
			ImgSlot->SetPadding(FMargin(0.f));
			ImgSlot->SetHorizontalAlignment(HAlign_Center);
			ImgSlot->SetVerticalAlignment(VAlign_Center);
		}
		NavBtn->SetToolTipText(FText::FromString(NavTooltips[i]));
		NavBox->SetContent(NavBtn);
		if (UVerticalBoxSlot* BoxSlot = NavCol->AddChildToVerticalBox(NavBox))
		{
			BoxSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f));
		}
		NavButtons.Add(NavBtn);
	}
	if (NavButtons.Num() == 5)
	{
		NavButtons[0]->OnClicked.AddDynamic(this, &UTAHudWidget::OnZoomInClicked);
		NavButtons[1]->OnClicked.AddDynamic(this, &UTAHudWidget::OnZoomOutClicked);
		NavButtons[2]->OnClicked.AddDynamic(this, &UTAHudWidget::OnNorthClicked);
		NavButtons[3]->OnClicked.AddDynamic(this, &UTAHudWidget::OnPedestrianClicked);
		NavButtons[4]->OnClicked.AddDynamic(this, &UTAHudWidget::OnCaptureViewClicked);
	}

	// Bottom-right assistant button. (The empty square that sat at the bottom left was an unused placeholder for a theme switch; it did nothing and is gone: Settings has the Appearance choice.)

	UButton* ChatBtn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ChatButton"));
	if (UCanvasPanelSlot* ChatSlot = RootCanvas->AddChildToCanvas(ChatBtn))
	{
		ChatSlot->SetAnchors(FAnchors(1.f, 1.f, 1.f, 1.f));
		ChatSlot->SetOffsets(FMargin(-136.f, -76.f, 124.f, 36.f));
	}
	{
		UTextBlock* ChatLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ChatButtonText"));
		ChatLabel->SetText(FText::FromString(TEXT("Assistant")));
		ChatLabel->SetColorAndOpacity(FSlateColor(GetDefault<UTAUITheme>()->TextPrimary));
		ChatBtn->SetContent(ChatLabel);
	}
	ChatBtn->SetToolTipText(FText::FromString(TEXT("Ask the assistant about your project")));
	ChatBtn->OnClicked.AddDynamic(this, &UTAHudWidget::OnChatClicked);

	// Chat panel (BT-51): 380x520, anchored bottom-right just above the chat button. Collapsed until opened.
	ChatPanel = WidgetTree->ConstructWidget<UTAChatPanelWidget>(UTAChatPanelWidget::StaticClass(), TEXT("ChatPanel"));
	if (UCanvasPanelSlot* ChatPanelSlot = RootCanvas->AddChildToCanvas(ChatPanel))
	{
		ChatPanelSlot->SetAnchors(FAnchors(1.f, 1.f, 1.f, 1.f));
		ChatPanelSlot->SetOffsets(FMargin(-392.f, -604.f, 380.f, 520.f));
	}

	// BT-50: "Dashboard" button under the top-right (VIDEO_SPEC layout) and its 360 px slide-in panel below it.
	// The panel starts collapsed and off screen; it spans from just under the button to the footer.
	{
		const UTAUITheme* Th = GetDefault<UTAUITheme>();
		DashboardButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("DashboardButton"));
		DashboardButton->SetBackgroundColor(Th->Neutral);
		DashboardButton->SetToolTipText(FText::FromString(TEXT("Project dashboard")));
		UTextBlock* DashText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("DashboardButtonText"));
		DashText->SetText(FText::FromString(TEXT("Dashboard")));
		DashText->SetColorAndOpacity(FSlateColor(Th->TextPrimary));
		DashboardButton->SetContent(DashText);
		DashboardButton->OnClicked.AddDynamic(this, &UTAHudWidget::OnDashboardClicked);
		if (UCanvasPanelSlot* DashButtonSlot = RootCanvas->AddChildToCanvas(DashboardButton))
		{
			DashButtonSlot->SetAnchors(FAnchors(1.f, 0.f, 1.f, 0.f));
			DashButtonSlot->SetOffsets(FMargin(-132.f, 60.f, 120.f, 36.f));
		}

		DashboardPanel = WidgetTree->ConstructWidget<UTADashboardPanelWidget>(UTADashboardPanelWidget::StaticClass(), TEXT("DashboardPanel"));
		if (UCanvasPanelSlot* DashPanelSlot = RootCanvas->AddChildToCanvas(DashboardPanel))
		{
			// Stretched vertically: x = 372 px from the right edge, 360 px wide, 100 px from the top, 44 px above the bottom.
			DashPanelSlot->SetAnchors(FAnchors(1.f, 0.f, 1.f, 1.f));
			DashPanelSlot->SetOffsets(FMargin(-372.f, 100.f, UTADashboardPanelWidget::PanelWidth, 44.f));
		}
	}

	// Bottom full-width attribution footer
	AttributionFooter = WidgetTree->ConstructWidget<UTAAttributionFooterWidget>(UTAAttributionFooterWidget::StaticClass(), TEXT("AttributionFooter"));
	if (UCanvasPanelSlot* FooterSlot = RootCanvas->AddChildToCanvas(AttributionFooter))
	{
		// Bottom left, under the side panel: the bottom right belongs to the assistant button and its panel.
		FooterSlot->SetAnchors(FAnchors(0.f, 1.f, 0.f, 1.f));
		FooterSlot->SetAlignment(FVector2D(0.f, 1.f));
		FooterSlot->SetPosition(FVector2D(12.0, -6.0));
		FooterSlot->SetAutoSize(true);
	}

	// BT-132: the guide bar fills the canvas (its own card sits bottom centre). Added BEFORE the toast stack, so toasts draw over it.
	GuideBar = WidgetTree->ConstructWidget<UTAGuideBar>(UTAGuideBar::StaticClass(), TEXT("GuideBar"));
	if (UCanvasPanelSlot* GuideSlot = RootCanvas->AddChildToCanvas(GuideBar))
	{
		GuideSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		GuideSlot->SetOffsets(FMargin(0.f));
	}
	GuideBar->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	// Bottom-centre toast stack
	ToastStack = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ToastStack"));
	if (UCanvasPanelSlot* ToastSlot = RootCanvas->AddChildToCanvas(ToastStack))
	{
		ToastSlot->SetAnchors(FAnchors(0.5f, 1.f, 0.5f, 1.f));
		ToastSlot->SetAlignment(FVector2D(0.5f, 1.f));
		ToastSlot->SetOffsets(FMargin(0.f, -150.f, 420.f, 0.f)); // above the guide bar (BT-132)
		ToastSlot->SetAutoSize(true);
	}

	// Settings dialog (collapsed until gear clicked)
	SettingsDialog = WidgetTree->ConstructWidget<UTASettingsDialogWidget>(UTASettingsDialogWidget::StaticClass(), TEXT("SettingsDialog"));
	SettingsDialog->SetVisibility(ESlateVisibility::Collapsed);
	if (UCanvasPanelSlot* SettingsSlot = RootCanvas->AddChildToCanvas(SettingsDialog))
	{
		SettingsSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		SettingsSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		// BT-63: the dialog sizes itself (560x640 SizeBox); the old 440x360 slot clipped the card.
		SettingsSlot->SetOffsets(FMargin(0.f, 0.f, UTAUITheme::SettingsDialogWidth, UTAUITheme::SettingsDialogHeight));
		SettingsSlot->SetAutoSize(true);
	}

	// Floor plan popup (collapsed until a floor is clicked)
	FloorPlanPopup = WidgetTree->ConstructWidget<UTAFloorPlanPopupWidget>(UTAFloorPlanPopupWidget::StaticClass(), TEXT("FloorPlanPopup"));
	ColorPickerWidget = WidgetTree->ConstructWidget<UTAColorPickerWidget>(UTAColorPickerWidget::StaticClass(), TEXT("ColorPickerWidget"));
	if (ColorPickerWidget)
	{
		ColorPickerWidget->SetVisibility(ESlateVisibility::Collapsed);
		// BT-10: mount it (it was never added to the canvas, so it could not show). Right of the left panel.
		if (UCanvasPanelSlot* PickerSlot = RootCanvas->AddChildToCanvas(ColorPickerWidget))
		{
			PickerSlot->SetAnchors(FAnchors(0.f, 0.5f, 0.f, 0.5f));
			PickerSlot->SetAlignment(FVector2D(0.f, 0.5f));
			PickerSlot->SetAutoSize(true);
			PickerSlot->SetPosition(FVector2D(400.f, 0.f));
			PickerSlot->SetZOrder(50);
		}
	}
	FloorPlanPopup->SetVisibility(ESlateVisibility::Collapsed);
	if (UCanvasPanelSlot* PopupSlot = RootCanvas->AddChildToCanvas(FloorPlanPopup))
	{
		PopupSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		PopupSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		PopupSlot->SetAutoSize(true); // BT-37: 460 px canvas + header, legend and footer
		PopupSlot->SetZOrder(40);
	}

	// Full-screen Console (BT-49), below the confirm dialog so its delete prompt shows on top.
	ConsoleWidget = WidgetTree->ConstructWidget<UTAConsoleWidget>(UTAConsoleWidget::StaticClass(), TEXT("ConsoleView"));
	ConsoleWidget->SetVisibility(ESlateVisibility::Collapsed);
	if (UCanvasPanelSlot* ConsoleSlot = RootCanvas->AddChildToCanvas(ConsoleWidget))
	{
		ConsoleSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		ConsoleSlot->SetOffsets(FMargin(0.f));
	}

	// Confirm dialog (unsaved-changes / recover prompts). Added last so it sits above everything.
	ConfirmDialog = WidgetTree->ConstructWidget<UTAConfirmDialogWidget>(UTAConfirmDialogWidget::StaticClass(), TEXT("ConfirmDialog"));
	ConfirmDialog->SetVisibility(ESlateVisibility::Collapsed);
	if (UCanvasPanelSlot* ConfirmSlot = RootCanvas->AddChildToCanvas(ConfirmDialog))
	{
		ConfirmSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		ConfirmSlot->SetOffsets(FMargin(0.f));
	}
	UTAUITheme::ApplyPoppinsToWidgetTree(WidgetTree, 12);
	for (UButton* NavBtn : NavButtons)
	{
		if (NavBtn)
		{
			if (UTextBlock* Label = Cast<UTextBlock>(NavBtn->GetContent()))
			{
				Label->SetFont(UTAUITheme::GetPoppinsFont(ETAFontWeight::SemiBold, UTAUITheme::TextSizeTitle));
			}
		}
	}
}

void UTAHudWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (UTAProjectSubsystem* ProjectSub = GetProjectSubsystem())
	{
		ProjectChangedHandle = ProjectSub->OnProjectChanged.AddUObject(this, &UTAHudWidget::HandleProjectChanged);
		HandleProjectChanged(ETAChangeKind::ProjectLoaded);
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTAToastSubsystem* ToastSub = GI->GetSubsystem<UTAToastSubsystem>())
		{
			ToastsChangedHandle = ToastSub->OnToastsChanged.AddUObject(this, &UTAHudWidget::RebuildToastStack);
			RebuildToastStack();
		}
	}
	if (UWorld* World = GetWorld())
	{
		if (UTABuildingService* BldgSvc = World->GetSubsystem<UTABuildingService>())
		{
			FloorSelectedHandle = BldgSvc->OnFloorSelected.AddUObject(this, &UTAHudWidget::HandleFloorSelected);
		}
		// Closing the window with unsaved changes asks first (BT-13).
		if (UGameViewportClient* Viewport = World->GetGameViewport())
		{
			Viewport->OnWindowCloseRequested().BindUObject(this, &UTAHudWidget::HandleWindowCloseRequested);
		}
	}
	OfferAutosaveRecovery();
}

void UTAHudWidget::NativeDestruct()
{
	if (UTAProjectSubsystem* ProjectSub = GetProjectSubsystem())
	{
		ProjectSub->OnProjectChanged.Remove(ProjectChangedHandle);
	}
	if (UWorld* World = GetWorld())
	{
		if (UGameViewportClient* Viewport = World->GetGameViewport())
		{
			FOnWindowCloseRequested& CloseDelegate = Viewport->OnWindowCloseRequested();
			if (CloseDelegate.IsBoundToObject(this))
			{
				CloseDelegate.Unbind();
			}
		}
	}
	if (ThumbnailCaptureHandle.IsValid())
	{
		UGameViewportClient::OnScreenshotCaptured().Remove(ThumbnailCaptureHandle);
		ThumbnailCaptureHandle.Reset();
	}
	Super::NativeDestruct();
}

void UTAHudWidget::ConfirmUnsavedThen(TFunction<void()> Continue)
{
	UTAProjectSubsystem* ProjectSub = GetProjectSubsystem();
	if (!ProjectSub || !ProjectSub->IsDirty() || !ConfirmDialog)
	{
		Continue();
		return;
	}

	const FString Name = ProjectSub->GetProject().Name;
	const TArray<FText> Labels = {
		FText::FromString(TEXT("Save")),
		FText::FromString(TEXT("Don't save")),
		FText::FromString(TEXT("Cancel")),
	};
	TWeakObjectPtr<UTAHudWidget> WeakThis(this);
	ConfirmDialog->ShowDialog(
		FText::FromString(FString::Printf(TEXT("Save changes to %s?"), *Name)),
		FText::FromString(TEXT("Your changes will be lost if you don't save them.")),
		Labels,
		[WeakThis, Continue = MoveTemp(Continue)](int32 Choice)
		{
			UTAHudWidget* Self = WeakThis.Get();
			UTAProjectSubsystem* Sub = Self ? Self->GetProjectSubsystem() : nullptr;
			if (!Sub)
			{
				return;
			}
			if (Choice == 0) // Save
			{
				if (!Self->SaveProjectWithThumbnail())
				{
					UE_LOG(LogTwinArchitect, Warning, TEXT("Save failed; staying on the current project."));
					return;
				}
				Self->HandleProjectChanged(ETAChangeKind::ProjectLoaded);
				Continue();
			}
			else if (Choice == 1) // Don't save: changes are discarded, so drop the autosave too.
			{
				UTAProjectSubsystem::DiscardAutosave(UTAProjectSubsystem::GetAutosavePathFor(Sub->GetCurrentSavePath()));
				Continue();
			}
			// Choice 2 (Cancel): do nothing.
		});
}

bool UTAHudWidget::HandleWindowCloseRequested()
{
	UTAProjectSubsystem* ProjectSub = GetProjectSubsystem();
	if (bQuitConfirmed || !ProjectSub || !ProjectSub->IsDirty())
	{
		return true; // allow the close
	}
	if (ConfirmDialog && ConfirmDialog->IsShowingDialog())
	{
		return false; // a prompt is already up
	}
	TWeakObjectPtr<UTAHudWidget> WeakThis(this);
	ConfirmUnsavedThen([WeakThis]()
	{
		if (UTAHudWidget* Self = WeakThis.Get())
		{
			Self->bQuitConfirmed = true;
			UKismetSystemLibrary::QuitGame(Self, nullptr, EQuitPreference::Quit, false);
		}
	});
	return false; // keep the window open until the user answers
}

void UTAHudWidget::OfferAutosaveRecovery()
{
	UTAProjectSubsystem* ProjectSub = GetProjectSubsystem();
	if (!ProjectSub || !ConfirmDialog)
	{
		return;
	}
	const FString AutoPath = UTAProjectSubsystem::FindRecoverableAutosave(UTAProjectSubsystem::GetProjectsDir());
	if (AutoPath.IsEmpty())
	{
		return;
	}
	const FDateTime When = IFileManager::Get().GetTimeStamp(*AutoPath);
	const TArray<FText> Labels = { FText::FromString(TEXT("Recover")), FText::FromString(TEXT("Discard")) };
	TWeakObjectPtr<UTAHudWidget> WeakThis(this);
	ConfirmDialog->ShowDialog(
		FText::FromString(TEXT("Recover unsaved changes?")),
		FText::FromString(FString::Printf(TEXT("An autosave from %s IST is newer than the last save."), *TATime::FormatIst(When, TEXT("%Y-%m-%d %H:%M")))),
		Labels,
		[WeakThis, AutoPath](int32 Choice)
		{
			UTAHudWidget* Self = WeakThis.Get();
			UTAProjectSubsystem* Sub = Self ? Self->GetProjectSubsystem() : nullptr;
			if (Choice == 0 && Sub)
			{
				if (!Sub->RecoverFromAutosave(AutoPath))
				{
					UE_LOG(LogTwinArchitect, Warning, TEXT("Could not recover autosave %s"), *AutoPath);
				}
			}
			else if (Choice == 1)
			{
				UTAProjectSubsystem::DiscardAutosave(AutoPath);
			}
		});
}

void UTAHudWidget::HandleProjectChanged(ETAChangeKind Kind)
{
	(void)Kind;
	if (UTAProjectSubsystem* ProjectSub = GetProjectSubsystem())
	{
		const FString& Name = ProjectSub->GetProject().Name;
		const bool bDirty = ProjectSub->IsDirty();
		if (ProjectNameText)
		{
			// Title shows a dot while there are unsaved changes (BT-13).
			ProjectNameText->SetText(FText::FromString(bDirty ? Name + TEXT(" •") : Name));
		}
		if (SaveButtonText)
		{
			SaveButtonText->SetText(FText::FromString(bDirty ? TEXT("Save •") : TEXT("Save")));
		}
		OnProjectHeaderUpdated(Name, ComputeProjectInitials(Name), bDirty);
	}
}

void UTAHudWidget::OnSaveClicked()
{
	if (SaveProjectWithThumbnail())
	{
		HandleProjectChanged(ETAChangeKind::ProjectLoaded);
	}
}

bool UTAHudWidget::SaveProjectWithThumbnail()
{
	UTAProjectSubsystem* ProjectSub = GetProjectSubsystem();
	if (!ProjectSub || !ProjectSub->Save())
	{
		return false;
	}
	// One-shot capture of the map (no UI). While this delegate is bound the engine hands us the pixels
	// instead of writing a screenshot file, so it is removed again in HandleThumbnailCaptured.
	if (!ThumbnailCaptureHandle.IsValid() && GetWorld() && GetWorld()->GetGameViewport())
	{
		PendingThumbnailProjectPath = ProjectSub->GetCurrentSavePath();
		ThumbnailCaptureHandle = UGameViewportClient::OnScreenshotCaptured().AddUObject(this, &UTAHudWidget::HandleThumbnailCaptured);
		FScreenshotRequest::RequestScreenshot(FString(), /*bShowUI=*/false, /*bAddFilenameSuffix=*/false);
	}
	return true;
}

void UTAHudWidget::HandleThumbnailCaptured(int32 Width, int32 Height, const TArray<FColor>& Pixels)
{
	UGameViewportClient::OnScreenshotCaptured().Remove(ThumbnailCaptureHandle);
	ThumbnailCaptureHandle.Reset();
	if (!PendingThumbnailProjectPath.IsEmpty() && !FTAProjectCatalog::WriteThumbnail(PendingThumbnailProjectPath, Width, Height, Pixels))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Could not write project thumbnail for %s"), *PendingThumbnailProjectPath);
	}
	PendingThumbnailProjectPath.Reset();
	if (bOpenConsoleAfterThumbnail)
	{
		bOpenConsoleAfterThumbnail = false;
		OpenConsoleNow();
	}
}

void UTAHudWidget::OpenConsoleNow()
{
	if (ConsoleWidget)
	{
		CloseAllPopups();
		ConsoleWidget->OpenConsole();
	}
}

void UTAHudWidget::OnConsoleClicked()
{
	TWeakObjectPtr<UTAHudWidget> WeakThis(this);
	ConfirmUnsavedThen([WeakThis]()
	{
		if (UTAHudWidget* Self = WeakThis.Get())
		{
			if (Self->ThumbnailCaptureHandle.IsValid())
			{
				// The Console turns world rendering off; wait for the thumbnail of the map first.
				Self->bOpenConsoleAfterThumbnail = true;
			}
			else
			{
				Self->OpenConsoleNow();
			}
		}
	});
}

void UTAHudWidget::OnRenameCommitted(const FString& NewName)
{
	if (UTAProjectSubsystem* ProjectSub = GetProjectSubsystem())
	{
		if (!NewName.IsEmpty())
		{
			ProjectSub->RenameProject(NewName);
		}
	}
}

void UTAHudWidget::CloseAllPopups()
{
	if (AttributionFooter)
	{
		AttributionFooter->OnSourcesCloseClicked();
	}
	if (SettingsDialog)
	{
		SettingsDialog->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (FloorPlanPopup)
	{
		FloorPlanPopup->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (DashboardPanel)
	{
		DashboardPanel->ClosePanel();
	}
	if (ColorPickerWidget && ColorPickerWidget->GetVisibility() == ESlateVisibility::Visible)
	{
		ColorPickerWidget->ClosePicker();
	}
	OnPopupsClosed();
}

void UTAHudWidget::OnZoomInClicked()
{
	if (UWorld* World = GetWorld())
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (ATAMapPawn* Pawn = Cast<ATAMapPawn>(PC->GetPawn())) { Pawn->ZoomStep(1); }
		}
	}
}

void UTAHudWidget::OnZoomOutClicked()
{
	if (UWorld* World = GetWorld())
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (ATAMapPawn* Pawn = Cast<ATAMapPawn>(PC->GetPawn())) { Pawn->ZoomStep(-1); }
		}
	}
}

void UTAHudWidget::OnNorthClicked()
{
	if (UWorld* World = GetWorld())
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (ATAMapPawn* Pawn = Cast<ATAMapPawn>(PC->GetPawn())) { Pawn->ResetNorth(); }
		}
	}
}

void UTAHudWidget::OnPedestrianClicked()
{
	if (UWorld* World = GetWorld())
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (ATAMapPawn* Pawn = Cast<ATAMapPawn>(PC->GetPawn())) { Pawn->TogglePedestrianMode(); }
		}
	}
}

void UTAHudWidget::OnCaptureViewClicked()
{
	FString ProjectName = TEXT("Project");
	if (UTAProjectSubsystem* ProjectSub = GetProjectSubsystem())
	{
		ProjectName = ProjectSub->GetProject().Name;
	}
	const FString Path = FormatScreenshotPath(ProjectName, FDateTime::Now());
	FScreenshotRequest::RequestScreenshot(Path, true, false);

	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTAToastSubsystem* ToastSub = GI->GetSubsystem<UTAToastSubsystem>())
		{
			ToastSub->Show(TEXT("View captured"), ETAToastKind::Success, 3.5f);
		}
	}
}

FString UTAHudWidget::FormatScreenshotPath(const FString& ProjectName, const FDateTime& Now)
{
	FString SafeName = ProjectName;
	SafeName.ReplaceInline(TEXT(" "), TEXT("_"));
	return FPaths::ProjectSavedDir() / TEXT("Screenshots") /
		FString::Printf(TEXT("TwinArchitect_%s_%s.png"), *SafeName, *Now.ToString(TEXT("%Y%m%d-%H%M%S")));
}

FString UTAHudWidget::ComputeProjectInitials(const FString& ProjectName)
{
	FString Trimmed = ProjectName.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		return TEXT("TA");
	}

	TArray<FString> Words;
	Trimmed.ParseIntoArrayWS(Words);
	if (Words.Num() >= 2)
	{
		return (Words[0].Left(1) + Words[1].Left(1)).ToUpper();
	}
	return Trimmed.Left(2).ToUpper();
}

void UTAHudWidget::OnChatClicked()
{
	if (ChatPanel)
	{
		ChatPanel->TogglePanel();
		// One right-hand panel at a time: the chat and the dashboard would overlap in the lower right.
		if (ChatPanel->IsPanelOpen() && DashboardPanel && DashboardPanel->IsPanelOpen())
		{
			DashboardPanel->ClosePanel();
		}
	}
}

void UTAHudWidget::OnDashboardClicked()
{
	if (!DashboardPanel)
	{
		return;
	}
	DashboardPanel->TogglePanel();
	if (DashboardPanel->IsPanelOpen() && ChatPanel && ChatPanel->IsPanelOpen())
	{
		ChatPanel->ClosePanel();
	}
}

void UTAHudWidget::OnSettingsClicked()
{
	if (!SettingsDialog)
	{
		return;
	}
	const bool bVisible = SettingsDialog->GetVisibility() == ESlateVisibility::Visible;
	SettingsDialog->SetVisibility(bVisible ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
}

void UTAHudWidget::RebuildToastStack()
{
	if (!ToastStack)
	{
		return;
	}
	ToastStack->ClearChildren();
	UGameInstance* GI = GetGameInstance();
	UTAToastSubsystem* ToastSub = GI ? GI->GetSubsystem<UTAToastSubsystem>() : nullptr;
	if (!ToastSub)
	{
		return;
	}
	for (const FTAToastItem& Item : ToastSub->GetActiveToasts())
	{
		if (UTAToastWidget* W = WidgetTree->ConstructWidget<UTAToastWidget>(UTAToastWidget::StaticClass()))
		{
			W->SetToast(Item);
			ToastStack->AddChildToVerticalBox(W);
		}
	}
}

void UTAHudWidget::HandleFloorSelected(int32 TowerIndex, int32 FloorNumber)
{
	// BT-36: the 3D overlay belongs to UTABuildingService (one at a time). BT-37: selecting a floor never opens the
	// 2D popup by itself; only "View 2D plan" or a click on the overlay does. An open popup follows the selection.
	if (FloorNumber <= 0)
	{
		return;
	}
	if (FloorPlanPopup && FloorPlanPopup->GetVisibility() == ESlateVisibility::Visible)
	{
		OpenFloorPlan(TowerIndex, FloorNumber);
	}
}

bool UTAHudWidget::OpenFloorPlan(int32 TowerIndex, int32 FloorNumber)
{
	// BT-37: the single entry point for the 2D plan ("View 2D plan", a click on the 3D overlay, prev / next sync).
	UWorld* World = GetWorld();
	UTABuildingService* BldgSvc = World ? World->GetSubsystem<UTABuildingService>() : nullptr;
	if (!BldgSvc || !BldgSvc->GetActiveBuilding() || !FloorPlanPopup)
	{
		if (UTAToastSubsystem* Toast = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTAToastSubsystem>() : nullptr)
		{
			Toast->Show(TEXT("Build a structure first to see its floor plan"), ETAToastKind::Info);
		}
		return false;
	}
	const FTABuildingInstance& Inst = BldgSvc->GetActiveInstance();
	const int32 Tower = FMath::Clamp(TowerIndex, 0, FMath::Max(0, Inst.Spec.TowerCount - 1));
	FloorPlanPopup->ShowBuildingFloor(Inst.Spec, Inst.Id, Tower, FloorNumber);
	FloorPlanPopup->SetVisibility(ESlateVisibility::Visible);
	return true;
}

void UTAHudWidget::OpenFloorPlanPopup(int32 TowerIndex, int32 FloorNumber)
{
	OpenFloorPlan(TowerIndex, FloorNumber);
}
