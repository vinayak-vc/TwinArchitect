#include "UI/TASettingsDialogWidget.h"
#include "Camera/TAPlayerController.h"
#include "AI/TAAppGateway.h"
#include "AI/TAAiConnectionTest.h"
#include "AI/TAMailSocketProvider.h"
#include "AI/TAProviderChain.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/GameInstance.h"
#include "Scalability.h"
#include "UI/TAStyledControls.h"
#include "UI/TAUITheme.h"

namespace
{
	/** Input boxes and dropdowns are 36 px tall (BT-58). */
	constexpr float FieldHeight = 36.f;
	const ETAAiProvider AllProviders[] = { ETAAiProvider::ClaudeApi, ETAAiProvider::OpenAiApi, ETAAiProvider::MailSocket, ETAAiProvider::None };
	const ETACityLayerKind AllCityKinds[] = { ETACityLayerKind::None, ETACityLayerKind::GooglePhotorealistic, ETACityLayerKind::Tiles3D,
		ETACityLayerKind::SceneLayer, ETACityLayerKind::IntegratedMesh };
}

void UTASettingsDialogWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildWidgetTree();
	RefreshFromSubsystems();
}

TSharedRef<SWidget> UTASettingsDialogWidget::RebuildWidget()
{
	// NativeOnInitialized only runs with a player context (not in editor tests); build here too (idempotent).
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildWidgetTree();
		RefreshFromSubsystems();
	}
	return Super::RebuildWidget();
}

UTextBlock* UTASettingsDialogWidget::GetFieldLabel(const UWidget* Field) const
{
	for (const TPair<TObjectPtr<UWidget>, TObjectPtr<UTextBlock>>& Pair : FieldLabels)
	{
		if (Pair.Key == Field)
		{
			return Pair.Value;
		}
	}
	return nullptr;
}

FVector2D UTASettingsDialogWidget::GetCardSize() const
{
	return CardSizeBox ? FVector2D(CardSizeBox->GetWidthOverride(), CardSizeBox->GetHeightOverride()) : FVector2D::ZeroVector;
}

FString UTASettingsDialogWidget::SecretDisplayName(ETASecretId Id)
{
	switch (Id)
	{
	case ETASecretId::OpenAiApiKey: return TEXT("OpenAI API key");
	case ETASecretId::MailSocketToken: return TEXT("MailSocket token");
	case ETASecretId::ArcGisApiKey: return TEXT("ArcGIS API key");
	case ETASecretId::CityLayerKey: return TEXT("3D layer key");
	default: return TEXT("Claude API key");
	}
}

void UTASettingsDialogWidget::BuildWidgetTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}
	FieldLabels.Reset();
	SecretFields.Reset();
	TabButtons.Reset();
	TestButtons.Reset();
	const UTAUITheme* UITheme = GetDefault<UTAUITheme>();

	// Fixed card (SizeBox) -> padded rounded card -> [title, tabs, scrolling tab body, footer].
	// The footer sits outside the scroll box, so Save / Cancel are always on screen.
	CardSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("SettingsCardSize"));
	CardSizeBox->SetWidthOverride(UTAUITheme::SettingsDialogWidth);
	CardSizeBox->SetHeightOverride(UTAUITheme::SettingsDialogHeight);
	WidgetTree->RootWidget = CardSizeBox;

	UBorder* ModalCard = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ModalCard"));
	ModalCard->SetBrush(TAStyledControls::MakeRoundedBrush(UITheme->PanelBg, UITheme->Border, 10.f, 1.f));
	ModalCard->SetPadding(FMargin(20.f));
	CardSizeBox->SetContent(ModalCard);

	UVerticalBox* MainBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("MainBox"));
	ModalCard->SetContent(MainBox);

	auto AddSpaced = [](UVerticalBox* Box, UWidget* W, float Bottom)
	{
		if (UVerticalBoxSlot* S = Box->AddChildToVerticalBox(W))
		{
			S->SetPadding(FMargin(0.f, 0.f, 0.f, Bottom));
		}
	};
	// A 36 px tall holder for an input or a dropdown.
	auto Sized = [this](UWidget* W) -> USizeBox*
	{
		USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Box->SetHeightOverride(FieldHeight);
		Box->SetContent(W);
		return Box;
	};
	auto MakeCaption = [this, UITheme](const FString& Name, const FString& Text) -> UTextBlock*
	{
		UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *Name);
		T->SetText(FText::FromString(Text));
		T->SetColorAndOpacity(FSlateColor(UITheme->TextMuted));
		return T;
	};
	auto MakeInput = [this, UITheme](const TCHAR* Name, const TCHAR* Hint, bool bPassword) -> UEditableTextBox*
	{
		UEditableTextBox* Box = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), Name);
		TAStyledControls::StyleTextBox(Box, UITheme);
		Box->SetIsPassword(bPassword);
		Box->SetHintText(FText::FromString(Hint));
		return Box;
	};
	auto MakeCombo = [this](const TCHAR* Name) -> UComboBoxString*
	{
		return WidgetTree->ConstructWidget<UTAStyledComboBox>(UTAStyledComboBox::StaticClass(), Name);
	};
	// Label above the field (every input has one: no hint-text-only fields). Input = the widget tests look up; Shown = what is laid out.
	auto AddField = [this, &AddSpaced, &MakeCaption](UVerticalBox* Box, const FString& Label, UWidget* Input, UWidget* Shown, float Bottom = 12.f)
	{
		UTextBlock* Caption = MakeCaption(FString::Printf(TEXT("FieldCaption_%s"), *Input->GetName()), Label);
		AddSpaced(Box, Caption, 4.f);
		AddSpaced(Box, Shown, Bottom);
		FieldLabels.Add(Input, Caption);
	};
	auto MakeTestButton = [this, UITheme](const TCHAR* Name) -> UButton*
	{
		UButton* Btn = TAStyledControls::MakeButton(WidgetTree, Name, TEXT("Test connection"), ETAButtonVariant::Primary, UITheme);
		Btn->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnTestClicked);
		TestButtons.Add(Btn);
		return Btn;
	};
	auto AddLeftAligned = [](UVerticalBox* Box, UWidget* W, float Bottom)
	{
		if (UVerticalBoxSlot* S = Box->AddChildToVerticalBox(W))
		{
			S->SetHorizontalAlignment(HAlign_Left);
			S->SetPadding(FMargin(0.f, 0.f, 0.f, Bottom));
		}
	};

	// Key field: [input][Show/Hide][Clear], with an inline "Remove ...?" confirmation under it.
	auto AddSecretField = [this, UITheme, &AddField, &AddSpaced, &Sized, &MakeInput](UVerticalBox* Box, ETASecretId Id, const TCHAR* BoxName, const FString& Label)
	{
		FTASecretField Field;
		Field.Box = MakeInput(BoxName, TEXT("Not set"), true);
		Field.Box->OnTextChanged.AddDynamic(this, &UTASettingsDialogWidget::OnDraftTextChanged);

		const FString Prefix = BoxName;
		Field.EyeButton = TAStyledControls::MakeButton(WidgetTree, *(Prefix + TEXT("_Eye")), TEXT("Show"), ETAButtonVariant::Link, UITheme);
		Field.EyeText = Cast<UTextBlock>(Field.EyeButton->GetContent());
		Field.ClearButton = TAStyledControls::MakeButton(WidgetTree, *(Prefix + TEXT("_Clear")), TEXT("Clear"), ETAButtonVariant::Link, UITheme);
		switch (Id)
		{
		case ETASecretId::ClaudeApiKey:
			Field.EyeButton->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnEyeClaudeClicked);
			Field.ClearButton->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnClearClaudeClicked);
			break;
		case ETASecretId::OpenAiApiKey:
			Field.EyeButton->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnEyeOpenAiClicked);
			Field.ClearButton->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnClearOpenAiClicked);
			break;
		case ETASecretId::MailSocketToken:
			Field.EyeButton->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnEyeMailSocketClicked);
			Field.ClearButton->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnClearMailSocketClicked);
			break;
		case ETASecretId::CityLayerKey:
			Field.EyeButton->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnEyeCityClicked);
			Field.ClearButton->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnClearCityClicked);
			break;
		default:
			Field.EyeButton->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnEyeArcGisClicked);
			Field.ClearButton->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnClearArcGisClicked);
			break;
		}

		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), *(Prefix + TEXT("_Row")));
		if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(Sized(Field.Box)))
		{
			S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			S->SetVerticalAlignment(VAlign_Center);
		}
		for (UButton* B : { Field.EyeButton.Get(), Field.ClearButton.Get() })
		{
			if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(B))
			{
				S->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
				S->SetVerticalAlignment(VAlign_Center);
			}
		}
		AddField(Box, Label, Field.Box, Row, 4.f);

		// "Remove the saved ...?" [Remove] [Keep]: hidden until Clear is pressed.
		Field.ConfirmRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), *(Prefix + TEXT("_Confirm")));
		Field.ConfirmRow->SetVisibility(ESlateVisibility::Collapsed);
		Field.ConfirmText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *(Prefix + TEXT("_ConfirmText")));
		Field.ConfirmText->SetText(FText::FromString(FString::Printf(TEXT("Remove the saved %s?"), *SecretDisplayName(Id))));
		Field.ConfirmText->SetColorAndOpacity(FSlateColor(UITheme->Danger));
		if (UHorizontalBoxSlot* S = Field.ConfirmRow->AddChildToHorizontalBox(Field.ConfirmText))
		{
			S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			S->SetVerticalAlignment(VAlign_Center);
		}
		UButton* Yes = TAStyledControls::MakeButton(WidgetTree, *(Prefix + TEXT("_ConfirmYes")), TEXT("Remove"), ETAButtonVariant::Primary, UITheme);
		Yes->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnClearConfirmedClicked);
		UButton* No = TAStyledControls::MakeButton(WidgetTree, *(Prefix + TEXT("_ConfirmNo")), TEXT("Keep"), ETAButtonVariant::Secondary, UITheme);
		No->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnClearKeptClicked);
		for (UButton* B : { Yes, No })
		{
			if (UHorizontalBoxSlot* S = Field.ConfirmRow->AddChildToHorizontalBox(B))
			{
				S->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
			}
		}
		AddSpaced(Box, Field.ConfirmRow, 12.f);
		SecretFields.Add(Id, Field);
	};

	UTextBlock* Title = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SettingsTitle"));
	Title->SetText(FText::FromString(TEXT("Settings")));
	Title->SetColorAndOpacity(FSlateColor(UITheme->TextPrimary));
	AddSpaced(MainBox, Title, 12.f);

	// Tab bar: four equal buttons.
	UHorizontalBox* TabBar = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("TabBar"));
	AddSpaced(MainBox, TabBar, 14.f);
	struct FTabDef { const TCHAR* Name; const TCHAR* Label; };
	const FTabDef Tabs[] = { { TEXT("TabAI"), TEXT("AI") }, { TEXT("TabMap"), TEXT("Map") }, { TEXT("TabGraphics"), TEXT("Graphics") }, { TEXT("TabAbout"), TEXT("About") } };
	for (int32 i = 0; i < 4; ++i)
	{
		UButton* TabBtn = TAStyledControls::MakeButton(WidgetTree, Tabs[i].Name, Tabs[i].Label, ETAButtonVariant::Secondary, UITheme);
		if (i == 0) { TabBtn->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnTabAIClicked); }
		else if (i == 1) { TabBtn->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnTabMapClicked); }
		else if (i == 2) { TabBtn->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnTabGraphicsClicked); }
		else { TabBtn->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnTabAboutClicked); }
		TabButtons.Add(TabBtn);
		if (UHorizontalBoxSlot* S = TabBar->AddChildToHorizontalBox(TabBtn))
		{
			S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			S->SetPadding(FMargin(0.f, 0.f, i < 3 ? 6.f : 0.f, 0.f));
		}
	}

	// The tab body scrolls inside the fixed card instead of spilling outside it.
	UScrollBox* BodyScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("SettingsBodyScroll"));
	if (UVerticalBoxSlot* S = MainBox->AddChildToVerticalBox(BodyScroll))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
	TabSwitcher = WidgetTree->ConstructWidget<UWidgetSwitcher>(UWidgetSwitcher::StaticClass(), TEXT("TabSwitcher"));
	BodyScroll->AddChild(TabSwitcher);

	// ---- 0: AI tab -------------------------------------------------------------------------------------------
	UVerticalBox* AITab = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("AITab"));
	TabSwitcher->AddChild(AITab);

	ProviderCombo = MakeCombo(TEXT("ProviderCombo"));
	for (ETAAiProvider P : AllProviders)
	{
		ProviderCombo->AddOption(UTASettingsSubsystem::AiProviderLabel(P));
	}
	ProviderCombo->SetSelectedOption(UTASettingsSubsystem::AiProviderLabel(ETAAiProvider::ClaudeApi));
	ProviderCombo->OnSelectionChanged.AddDynamic(this, &UTASettingsDialogWidget::OnProviderSelectionChanged);
	AddField(AITab, TEXT("AI provider"), ProviderCombo, Sized(ProviderCombo), 4.f);

	ProviderHelpText = MakeCaption(TEXT("ProviderHelpCaption"), TEXT("Choose where AI requests go. MailSocket sends them to an agent on your machine."));
	AddSpaced(AITab, ProviderHelpText, 16.f);

	// Claude group
	ClaudeGroup = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ClaudeGroup"));
	AITab->AddChildToVerticalBox(ClaudeGroup);
	AddSecretField(ClaudeGroup, ETASecretId::ClaudeApiKey, TEXT("ClaudeKeyBox"), TEXT("Claude API key"));
	ClaudeModelCombo = MakeCombo(TEXT("ClaudeModelCombo"));
	ClaudeModelCombo->AddOption(TEXT("claude-opus-5-5"));
	ClaudeModelCombo->AddOption(TEXT("claude-sonnet-5-5"));
	ClaudeModelCombo->AddOption(TEXT("claude-haiku-5-5"));
	ClaudeModelCombo->SetSelectedOption(TEXT("claude-opus-5-5"));
	ClaudeModelCombo->OnSelectionChanged.AddDynamic(this, &UTASettingsDialogWidget::OnProviderSelectionChanged);
	AddField(ClaudeGroup, TEXT("Claude model"), ClaudeModelCombo, Sized(ClaudeModelCombo));
	ClaudeEffortCombo = MakeCombo(TEXT("ClaudeEffortCombo"));
	ClaudeEffortCombo->AddOption(TEXT("low"));
	ClaudeEffortCombo->AddOption(TEXT("medium"));
	ClaudeEffortCombo->AddOption(TEXT("high"));
	ClaudeEffortCombo->SetSelectedOption(TEXT("medium"));
	AddField(ClaudeGroup, TEXT("Claude effort"), ClaudeEffortCombo, Sized(ClaudeEffortCombo));
	AddLeftAligned(ClaudeGroup, MakeTestButton(TEXT("TestClaudeBtn")), 12.f);

	// OpenAI group
	OpenAiGroup = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("OpenAiGroup"));
	AITab->AddChildToVerticalBox(OpenAiGroup);
	AddSecretField(OpenAiGroup, ETASecretId::OpenAiApiKey, TEXT("OpenAiKeyBox"), TEXT("OpenAI API key"));
	OpenAiModelBox = MakeInput(TEXT("OpenAiModelBox"), TEXT("gpt-4o"), false);
	OpenAiModelBox->OnTextChanged.AddDynamic(this, &UTASettingsDialogWidget::OnDraftTextChanged);
	AddField(OpenAiGroup, TEXT("OpenAI model"), OpenAiModelBox, Sized(OpenAiModelBox));
	AddLeftAligned(OpenAiGroup, MakeTestButton(TEXT("TestOpenAiBtn")), 12.f);

	// MailSocket group
	MailSocketGroup = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("MailSocketGroup"));
	AITab->AddChildToVerticalBox(MailSocketGroup);
	// App gateway (APP_GATEWAY_GUIDE.md): the broker's WebSocket, the app name from the dashboard's Apps tab and its token.
	MailSocketWsBox = MakeInput(TEXT("MailSocketWsBox"), TEXT("ws://127.0.0.1:8765"), false);
	MailSocketWsBox->OnTextChanged.AddDynamic(this, &UTASettingsDialogWidget::OnDraftTextChanged);
	AddField(MailSocketGroup, TEXT("MailSocket WebSocket URL"), MailSocketWsBox, Sized(MailSocketWsBox));
	MailSocketAppBox = MakeInput(TEXT("MailSocketAppBox"), TEXT("twinarchitect"), false);
	MailSocketAppBox->OnTextChanged.AddDynamic(this, &UTASettingsDialogWidget::OnDraftTextChanged);
	AddField(MailSocketGroup, TEXT("MailSocket app name"), MailSocketAppBox, Sized(MailSocketAppBox));
	AddSecretField(MailSocketGroup, ETASecretId::MailSocketToken, TEXT("MailSocketTokenBox"), TEXT("MailSocket app token"));
	DefaultTokenWarningText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("DefaultTokenWarningText"));
	DefaultTokenWarningText->SetText(FText::FromString(TEXT("Warning: the MailSocket token is the public default. Set your own token.")));
	DefaultTokenWarningText->SetColorAndOpacity(FSlateColor(UITheme->Danger));
	AddSpaced(MailSocketGroup, DefaultTokenWarningText, 8.f);
	AddLeftAligned(MailSocketGroup, MakeTestButton(TEXT("TestMailSocketBtn")), 12.f);

	// None group: a note instead of fields.
	NoneGroup = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("NoneGroup"));
	AITab->AddChildToVerticalBox(NoneGroup);
	UTextBlock* NoneNote = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("NoneNote"));
	NoneNote->SetText(FText::FromString(TEXT("No AI provider. \"Build with AI\" makes the default 18-storey twin tower, and the chat assistant is off.")));
	NoneNote->SetColorAndOpacity(FSlateColor(UITheme->TextPrimary));
	AddSpaced(NoneGroup, NoneNote, 12.f);

	// One status line (shared function), then the last Test connection result.
	StatusLineText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ProviderStatusText"));
	StatusLineText->SetColorAndOpacity(FSlateColor(UITheme->TextPrimary));
	AddSpaced(AITab, StatusLineText, 6.f);
	TestResultText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TestResultText"));
	TestResultText->SetColorAndOpacity(FSlateColor(UITheme->TextMuted));
	TestResultText->SetVisibility(ESlateVisibility::Collapsed);
	AddSpaced(AITab, TestResultText, 8.f);

	// ---- 1: Map tab ------------------------------------------------------------------------------------------
	UVerticalBox* MapTab = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("MapTab"));
	TabSwitcher->AddChild(MapTab);
	AddSecretField(MapTab, ETASecretId::ArcGisApiKey, TEXT("ArcGisKeyBox"), TEXT("ArcGIS API key"));
	AddSpaced(MapTab, MakeCaption(TEXT("MapKeyHintCaption"), TEXT("Used for the satellite imagery, terrain and 3D buildings.")), 16.f);

	// Optional extra 3D city layer: off by default, nothing is contacted until one is chosen and saved.
	CityKindCombo = MakeCombo(TEXT("CityKindCombo"));
	for (ETACityLayerKind K : AllCityKinds)
	{
		CityKindCombo->AddOption(UTASettingsSubsystem::CityLayerKindLabel(K));
	}
	CityKindCombo->SetSelectedOption(UTASettingsSubsystem::CityLayerKindLabel(ETACityLayerKind::None));
	CityKindCombo->OnSelectionChanged.AddDynamic(this, &UTASettingsDialogWidget::OnCityKindChanged);
	// Where the hover / select highlight of a building takes its shape from.
	HighlightSourceCombo = MakeCombo(TEXT("HighlightSourceCombo"));
	HighlightSourceCombo->AddOption(TEXT("Esri map mesh (any building)"));
	HighlightSourceCombo->AddOption(TEXT("OpenStreetMap footprints (West Bay)"));
	HighlightSourceCombo->SetSelectedOption(TEXT("Esri map mesh (any building)"));
	AddField(MapTab, TEXT("Building highlight shape"), HighlightSourceCombo, Sized(HighlightSourceCombo), 16.f);
	AddField(MapTab, TEXT("3D city layer"), CityKindCombo, Sized(CityKindCombo), 4.f);
	CityHelpText = MakeCaption(TEXT("CityHelpCaption"), TEXT(""));
	AddSpaced(MapTab, CityHelpText, 12.f);

	CityGroup = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("CityGroup"));
	MapTab->AddChildToVerticalBox(CityGroup);
	CityUrlGroup = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("CityUrlGroup"));
	CityGroup->AddChildToVerticalBox(CityUrlGroup);
	CityUrlBox = MakeInput(TEXT("CityUrlBox"), TEXT("https://"), false);
	CityUrlBox->OnTextChanged.AddDynamic(this, &UTASettingsDialogWidget::OnDraftTextChanged);
	AddField(CityUrlGroup, TEXT("3D layer URL"), CityUrlBox, Sized(CityUrlBox));
	AddSecretField(CityGroup, ETASecretId::CityLayerKey, TEXT("CityKeyBox"), TEXT("3D layer key"));
	ApplyCityUi();

	// ---- 2: Graphics tab -------------------------------------------------------------------------------------
	UVerticalBox* GraphicsTab = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("GraphicsTab"));
	TabSwitcher->AddChild(GraphicsTab);
	GraphicsPresetCombo = MakeCombo(TEXT("GraphicsPresetCombo"));
	GraphicsPresetCombo->AddOption(TEXT("Low"));
	GraphicsPresetCombo->AddOption(TEXT("Medium"));
	GraphicsPresetCombo->AddOption(TEXT("High"));
	GraphicsPresetCombo->AddOption(TEXT("Epic"));
	GraphicsPresetCombo->SetSelectedOption(TEXT("High"));
	AddField(GraphicsTab, TEXT("Graphics preset"), GraphicsPresetCombo, Sized(GraphicsPresetCombo));
	// BT-141: appearance and help (they act at once; they are not part of the Save draft).
	ThemeCombo = MakeCombo(TEXT("ThemeCombo"));
	ThemeCombo->AddOption(UTAUITheme::ThemeOptionGlass());
	ThemeCombo->AddOption(UTAUITheme::ThemeOptionLight());
	ThemeCombo->SetSelectedOption(UTAUITheme::IsGlassMode() ? UTAUITheme::ThemeOptionGlass() : UTAUITheme::ThemeOptionLight());
	ThemeCombo->OnSelectionChanged.AddDynamic(this, &UTASettingsDialogWidget::OnThemeOptionChanged);
	AddField(GraphicsTab, TEXT("Appearance (panels already open update when you reopen them)"), ThemeCombo, Sized(ThemeCombo));
	UButton* TourButton = TAStyledControls::MakeButton(WidgetTree, TEXT("ShowTourButton"), TEXT("Show the tour again"), ETAButtonVariant::Secondary, UITheme);
	TourButton->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnShowTourClicked);
	GraphicsTab->AddChildToVerticalBox(TourButton);

	// ---- 3: About tab ----------------------------------------------------------------------------------------
	UVerticalBox* AboutTab = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("AboutTab"));
	TabSwitcher->AddChild(AboutTab);
	UTextBlock* AboutText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("AboutText"));
	AboutText->SetText(FText::FromString(TEXT("Twin Architect v1.0.0\nPowered by Esri\nSources: Vantor, Airbus DS, USGS, NGA, NASA, CGIAR, GEBCO, N Robinson, NCEAS, NLS, OS, NMA, Geodatastyrelsen and the GIS User Community")));
	AboutText->SetColorAndOpacity(FSlateColor(UITheme->TextPrimary));
	AboutTab->AddChildToVerticalBox(AboutText);

	// ---- Footer: Cancel / Save, right-aligned, always visible ------------------------------------------------
	UHorizontalBox* FooterBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("FooterBox"));
	if (UVerticalBoxSlot* S = MainBox->AddChildToVerticalBox(FooterBox))
	{
		S->SetHorizontalAlignment(HAlign_Right);
		S->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));
	}
	UButton* CancelBtn = TAStyledControls::MakeButton(WidgetTree, TEXT("CancelBtn"), TEXT("Cancel"), ETAButtonVariant::Secondary, UITheme);
	CancelBtn->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnCancelClicked);
	if (UHorizontalBoxSlot* S = FooterBox->AddChildToHorizontalBox(CancelBtn))
	{
		S->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
	}
	UButton* SaveBtn = TAStyledControls::MakeButton(WidgetTree, TEXT("SaveBtn"), TEXT("Save"), ETAButtonVariant::Primary, UITheme);
	SaveBtn->OnClicked.AddDynamic(this, &UTASettingsDialogWidget::OnSaveClicked);
	FooterBox->AddChildToHorizontalBox(SaveBtn);

	UTAUITheme::ApplyTextStyles(WidgetTree); // theme text styles (Title / Body / Caption / Button)

	ApplyProviderUi();
	HighlightActiveTab(ETASettingsTab::AI);
}

void UTASettingsDialogWidget::HighlightActiveTab(ETASettingsTab Tab)
{
	const UTAUITheme* UITheme = GetDefault<UTAUITheme>();
	for (int32 i = 0; i < TabButtons.Num(); ++i)
	{
		if (TabButtons[i])
		{
			// The active tab is filled with the accent colour, the others with the panel fill (a tint on a dark brush could only get darker).
			const bool bActive = i == static_cast<int32>(Tab);
			FButtonStyle St = TabButtons[i]->GetStyle();
			St.SetNormal(TAStyledControls::MakeRoundedBrush(bActive ? UITheme->Accent : UITheme->PanelBg, bActive ? UITheme->Accent : UITheme->Border));
			TabButtons[i]->SetStyle(St);
			TabButtons[i]->SetBackgroundColor(FLinearColor::White);
			if (UTextBlock* Label = Cast<UTextBlock>(TabButtons[i]->GetContent())) { Label->SetColorAndOpacity(FSlateColor(bActive ? FLinearColor::White : UITheme->TextPrimary)); }
		}
	}
}

void UTASettingsDialogWidget::SetActiveTab(ETASettingsTab Tab)
{
	if (TabSwitcher)
	{
		TabSwitcher->SetActiveWidgetIndex(static_cast<int32>(Tab));
	}
	HighlightActiveTab(Tab);
}

// ---- 3D city layer ------------------------------------------------------------------------------------------------

ETACityLayerKind UTASettingsDialogWidget::GetSelectedCityLayerKind() const
{
	if (CityKindCombo)
	{
		const int32 Index = CityKindCombo->GetSelectedIndex();
		if (Index >= 0 && Index < static_cast<int32>(UE_ARRAY_COUNT(AllCityKinds)))
		{
			return AllCityKinds[Index];
		}
	}
	return ETACityLayerKind::None;
}

void UTASettingsDialogWidget::SelectCityLayerKind(ETACityLayerKind Kind)
{
	if (CityKindCombo)
	{
		CityKindCombo->SetSelectedOption(UTASettingsSubsystem::CityLayerKindLabel(Kind));
	}
	ApplyCityUi();
}

bool UTASettingsDialogWidget::IsCityGroupVisible() const
{
	return CityGroup && CityGroup->GetVisibility() != ESlateVisibility::Collapsed && CityGroup->GetVisibility() != ESlateVisibility::Hidden;
}

bool UTASettingsDialogWidget::IsCityUrlVisible() const
{
	return IsCityGroupVisible() && CityUrlGroup && CityUrlGroup->GetVisibility() != ESlateVisibility::Collapsed && CityUrlGroup->GetVisibility() != ESlateVisibility::Hidden;
}

FString UTASettingsDialogWidget::GetCityHelpText() const
{
	return CityHelpText ? CityHelpText->GetText().ToString() : FString();
}

void UTASettingsDialogWidget::ApplyCityUi()
{
	const ETACityLayerKind Kind = GetSelectedCityLayerKind();
	if (CityGroup)
	{
		CityGroup->SetVisibility(Kind == ETACityLayerKind::None ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	}
	if (CityUrlGroup)
	{
		CityUrlGroup->SetVisibility(UTASettingsSubsystem::CityLayerNeedsUrl(Kind) ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	FString Help;
	switch (Kind)
	{
	case ETACityLayerKind::GooglePhotorealistic:
		Help = TEXT("Photoreal city from Google Photorealistic 3D Tiles. Needs your own Google Maps Platform key (Google's billing and terms apply, and its attribution is shown). Nothing loads until a key is saved.");
		break;
	case ETACityLayerKind::Tiles3D:
		Help = TEXT("Any OGC 3D Tiles tileset: the URL of its tileset.json or .3tz. Add a key only if the service needs one.");
		break;
	case ETACityLayerKind::SceneLayer:
		Help = TEXT("An Esri 3D object scene layer: the URL of its SceneServer. Add an ArcGIS API key only if it needs one.");
		break;
	case ETACityLayerKind::IntegratedMesh:
		Help = TEXT("An Esri integrated mesh (photogrammetry) layer: the URL of its SceneServer. Add an ArcGIS API key only if it needs one.");
		break;
	default:
		Help = TEXT("Optional. Esri's Open 3D Buildings (Overture and OpenStreetMap data) are always on; pick a source here to add a photoreal or extra 3D city layer on top.");
		break;
	}
	if (CityHelpText)
	{
		CityHelpText->SetText(FText::FromString(Help));
	}
	CancelClearSecret();
}

void UTASettingsDialogWidget::OnCityKindChanged(FString SelectedItem, ESelectInfo::Type SelectionType)
{
	ApplyCityUi();
}

// ---- Provider selection ------------------------------------------------------------------------------------------

ETAAiProvider UTASettingsDialogWidget::GetSelectedProvider() const
{
	if (ProviderCombo)
	{
		const int32 Index = ProviderCombo->GetSelectedIndex();
		if (Index >= 0 && Index < static_cast<int32>(UE_ARRAY_COUNT(AllProviders)))
		{
			return AllProviders[Index];
		}
	}
	return ETAAiProvider::ClaudeApi;
}

void UTASettingsDialogWidget::SelectProvider(ETAAiProvider Provider)
{
	if (ProviderCombo)
	{
		ProviderCombo->SetSelectedOption(UTASettingsSubsystem::AiProviderLabel(Provider));
	}
	ApplyProviderUi();
}

bool UTASettingsDialogWidget::IsProviderGroupVisible(ETAAiProvider Provider) const
{
	const UVerticalBox* Group = Provider == ETAAiProvider::ClaudeApi ? ClaudeGroup.Get()
		: Provider == ETAAiProvider::OpenAiApi ? OpenAiGroup.Get()
		: Provider == ETAAiProvider::MailSocket ? MailSocketGroup.Get() : NoneGroup.Get();
	return Group && Group->GetVisibility() != ESlateVisibility::Collapsed && Group->GetVisibility() != ESlateVisibility::Hidden;
}

void UTASettingsDialogWidget::ApplyProviderUi()
{
	const ETAAiProvider Selected = GetSelectedProvider();
	auto Show = [](UVerticalBox* Group, bool bShow)
	{
		if (Group)
		{
			Group->SetVisibility(bShow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		}
	};
	Show(ClaudeGroup, Selected == ETAAiProvider::ClaudeApi);
	Show(OpenAiGroup, Selected == ETAAiProvider::OpenAiApi);
	Show(MailSocketGroup, Selected == ETAAiProvider::MailSocket);
	Show(NoneGroup, Selected == ETAAiProvider::None);
	// A confirmation for a key that is no longer on screen would be confusing.
	CancelClearSecret();
	RefreshSecretStates();
}

void UTASettingsDialogWidget::OnProviderSelectionChanged(FString SelectedItem, ESelectInfo::Type SelectionType)
{
	if (TestResultText)
	{
		TestResultText->SetVisibility(ESlateVisibility::Collapsed);
	}
	ApplyProviderUi();
}

void UTASettingsDialogWidget::OnDraftTextChanged(const FText& Text)
{
	RefreshStatusLine();
}

FString UTASettingsDialogWidget::GetProviderHelpText() const
{
	return ProviderHelpText ? ProviderHelpText->GetText().ToString() : FString();
}

FString UTASettingsDialogWidget::GetStatusLineText() const
{
	return StatusLineText ? StatusLineText->GetText().ToString() : FString();
}

FString UTASettingsDialogWidget::GetTestResultText() const
{
	return TestResultText ? TestResultText->GetText().ToString() : FString();
}

// ---- Draft state ---------------------------------------------------------------------------------------------------

FTASettingsData UTASettingsDialogWidget::CollectDraftSettings() const
{
	FTASettingsData Draft;
	if (const UTASettingsSubsystem* SettingsSub = GetSettingsSubsystem())
	{
		Draft = SettingsSub->GetSettings();
	}
	Draft.AiProvider = GetSelectedProvider();
	if (ClaudeModelCombo && !ClaudeModelCombo->GetSelectedOption().IsEmpty()) { Draft.ClaudeModel = ClaudeModelCombo->GetSelectedOption(); }
	if (ClaudeEffortCombo && !ClaudeEffortCombo->GetSelectedOption().IsEmpty()) { Draft.ClaudeEffort = ClaudeEffortCombo->GetSelectedOption(); }
	auto TextOf = [](const UEditableTextBox* Box) { return Box ? Box->GetText().ToString().TrimStartAndEnd() : FString(); };
	const FString OpenAiModel = TextOf(OpenAiModelBox);
	if (!OpenAiModel.IsEmpty()) { Draft.OpenAiModel = OpenAiModel; }
	// The URL may be emptied on purpose ("MailSocket WebSocket URL not set"); the app name keeps its last value when blanked.
	if (MailSocketWsBox) { Draft.MailSocketWsUrl = TextOf(MailSocketWsBox); }
	const FString App = TextOf(MailSocketAppBox);
	if (!App.IsEmpty()) { Draft.MailSocketApp = App; }
	if (GraphicsPresetCombo && !GraphicsPresetCombo->GetSelectedOption().IsEmpty()) { Draft.GraphicsPreset = GraphicsPresetCombo->GetSelectedOption(); }
	Draft.CityLayerKind = GetSelectedCityLayerKind();
	if (HighlightSourceCombo) { Draft.BuildingHighlightSource = HighlightSourceCombo->GetSelectedIndex() == 1 ? TEXT("osm") : TEXT("esri"); }
	if (CityUrlBox) { Draft.CityLayerUrl = TextOf(CityUrlBox); }
	return Draft;
}

bool UTASettingsDialogWidget::ValidateDraft(FString& OutError) const
{
	const FTASettingsData Draft = CollectDraftSettings();
	if (!UTASettingsSubsystem::ValidateCityLayerUrl(Draft.CityLayerKind, Draft.CityLayerUrl, OutError))
	{
		return false;
	}
	if (Draft.AiProvider == ETAAiProvider::MailSocket)
	{
		const FString& Url = Draft.MailSocketWsUrl;
		if (!Url.IsEmpty() && !FTAMailSocketProvider::IsUrlAllowed(Url))
		{
			OutError = TEXT("The MailSocket URL must be wss:// unless it points at localhost or 127.0.0.1");
			return false;
		}
		if (!Url.IsEmpty() && !Url.StartsWith(TEXT("ws://"), ESearchCase::IgnoreCase) && !Url.StartsWith(TEXT("wss://"), ESearchCase::IgnoreCase))
		{
			OutError = TEXT("The MailSocket WebSocket URL must start with ws:// or wss://");
			return false;
		}
		if (!UTAAppGatewaySubsystem::IsValidAppName(Draft.MailSocketApp))
		{
			OutError = TEXT("The MailSocket app name must be 2-32 lowercase letters, digits, - or _ (as in the dashboard's Apps tab)");
			return false;
		}
	}
	return true;
}

UEditableTextBox* UTASettingsDialogWidget::GetSecretBox(ETASecretId Id) const
{
	const FTASecretField* Field = SecretFields.Find(Id);
	return Field ? Field->Box.Get() : nullptr;
}

bool UTASettingsDialogWidget::HasKey(ETASecretId Id) const
{
	const UEditableTextBox* Box = GetSecretBox(Id);
	if (Box && !Box->GetText().ToString().TrimStartAndEnd().IsEmpty())
	{
		return true; // typed, will be saved
	}
	return !GetMaskedSecret(Id).IsEmpty();
}

FString UTASettingsDialogWidget::GetKeyForTest(ETASecretId Id) const
{
	if (const UEditableTextBox* Box = GetSecretBox(Id))
	{
		const FString Typed = Box->GetText().ToString().TrimStartAndEnd();
		if (!Typed.IsEmpty())
		{
			return Typed;
		}
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		if (const UTASecretStore* SecretStore = GI->GetSubsystem<UTASecretStore>())
		{
			return SecretStore->Get(Id);
		}
	}
	return FString();
}

void UTASettingsDialogWidget::RefreshStatusLine()
{
	if (!StatusLineText)
	{
		return;
	}
	const UTAUITheme* UITheme = GetDefault<UTAUITheme>();
	const FTASettingsData Draft = CollectDraftSettings();
	const FString Line = UTAProviderChain::DescribeActiveTier(
		HasKey(ETASecretId::ClaudeApiKey), HasKey(ETASecretId::OpenAiApiKey), HasKey(ETASecretId::MailSocketToken), Draft);
	StatusLineText->SetText(FText::FromString(Line));
	const bool bReady = Line.Contains(TEXT(" ready "));
	StatusLineText->SetColorAndOpacity(FSlateColor(bReady ? UITheme->Accent : (Draft.AiProvider == ETAAiProvider::None ? UITheme->TextMuted : UITheme->Danger)));
}

void UTASettingsDialogWidget::RefreshSecretStates()
{
	for (TPair<ETASecretId, FTASecretField>& Pair : SecretFields)
	{
		const FString Masked = GetMaskedSecret(Pair.Key);
		if (Pair.Value.Box)
		{
			// Masked value as the placeholder (never the secret itself); "Not set" when empty.
			Pair.Value.Box->SetHintText(FText::FromString(Masked.IsEmpty() ? FString(TEXT("Not set")) : Masked));
		}
		if (Pair.Value.ClearButton)
		{
			Pair.Value.ClearButton->SetVisibility(Masked.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
		}
	}
	if (DefaultTokenWarningText)
	{
		DefaultTokenWarningText->SetVisibility(ShouldWarnDefaultMailSocketToken() ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	RefreshStatusLine();
}

void UTASettingsDialogWidget::RefreshFromSubsystems()
{
	FTASettingsData Data;
	if (UTASettingsSubsystem* SettingsSub = GetSettingsSubsystem())
	{
		Data = SettingsSub->GetSettings();
	}

	// Typed (unsaved) text is dropped and key fields go back to dots.
	for (TPair<ETASecretId, FTASecretField>& Pair : SecretFields)
	{
		if (Pair.Value.Box)
		{
			Pair.Value.Box->SetText(FText::GetEmpty());
		}
		SetKeyRevealed(Pair.Key, false);
	}

	auto SetCombo = [](UComboBoxString* Combo, const FString& Value)
	{
		if (Combo && !Value.IsEmpty())
		{
			if (Combo->FindOptionIndex(Value) == INDEX_NONE)
			{
				Combo->AddOption(Value); // a model typed into the ini by hand still shows up
			}
			Combo->SetSelectedOption(Value);
		}
	};
	SetCombo(ClaudeModelCombo, Data.ClaudeModel);
	SetCombo(ClaudeEffortCombo, Data.ClaudeEffort);
	SetCombo(GraphicsPresetCombo, Data.GraphicsPreset);
	if (OpenAiModelBox) { OpenAiModelBox->SetText(FText::FromString(Data.OpenAiModel)); }
	if (CityUrlBox) { CityUrlBox->SetText(FText::FromString(Data.CityLayerUrl)); }
	SelectCityLayerKind(Data.CityLayerKind);
	if (HighlightSourceCombo) { HighlightSourceCombo->SetSelectedOption(Data.UsesEsriMeshHighlight() ? TEXT("Esri map mesh (any building)") : TEXT("OpenStreetMap footprints (West Bay)")); }
	if (MailSocketWsBox) { MailSocketWsBox->SetText(FText::FromString(Data.MailSocketWsUrl)); }
	if (MailSocketAppBox) { MailSocketAppBox->SetText(FText::FromString(Data.MailSocketApp)); }
	if (TestResultText) { TestResultText->SetVisibility(ESlateVisibility::Collapsed); }

	SelectProvider(Data.AiProvider); // also refreshes secret states and the status line
}

// ---- Show / hide and Clear -----------------------------------------------------------------------------------------

void UTASettingsDialogWidget::SetKeyRevealed(ETASecretId Id, bool bRevealed)
{
	if (FTASecretField* Field = SecretFields.Find(Id))
	{
		if (Field->Box) { Field->Box->SetIsPassword(!bRevealed); }
		if (Field->EyeText) { Field->EyeText->SetText(FText::FromString(bRevealed ? TEXT("Hide") : TEXT("Show"))); }
	}
}

bool UTASettingsDialogWidget::IsKeyRevealed(ETASecretId Id) const
{
	const UEditableTextBox* Box = GetSecretBox(Id);
	return Box && !Box->GetIsPassword();
}

void UTASettingsDialogWidget::RequestClearSecret(ETASecretId Id)
{
	CancelClearSecret();
	if (FTASecretField* Field = SecretFields.Find(Id))
	{
		if (Field->ConfirmRow)
		{
			Field->ConfirmRow->SetVisibility(ESlateVisibility::Visible);
			PendingClear = Id;
		}
	}
}

void UTASettingsDialogWidget::ConfirmClearSecret()
{
	if (!PendingClear.IsSet())
	{
		return;
	}
	const ETASecretId Id = PendingClear.GetValue();
	CancelClearSecret();
	ClearSecret(Id);
	if (UEditableTextBox* Box = GetSecretBox(Id))
	{
		Box->SetText(FText::GetEmpty());
	}
	RefreshSecretStates();
}

void UTASettingsDialogWidget::CancelClearSecret()
{
	PendingClear.Reset();
	for (TPair<ETASecretId, FTASecretField>& Pair : SecretFields)
	{
		if (Pair.Value.ConfirmRow)
		{
			Pair.Value.ConfirmRow->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

bool UTASettingsDialogWidget::IsClearConfirmVisible(ETASecretId Id) const
{
	const FTASecretField* Field = SecretFields.Find(Id);
	return Field && Field->ConfirmRow && Field->ConfirmRow->GetVisibility() == ESlateVisibility::Visible;
}

// ---- Test connection -----------------------------------------------------------------------------------------------

void UTASettingsDialogWidget::ShowTestResult(const FString& Message, bool bOk)
{
	if (!TestResultText)
	{
		return;
	}
	const UTAUITheme* UITheme = GetDefault<UTAUITheme>();
	TestResultText->SetText(FText::FromString(Message));
	TestResultText->SetColorAndOpacity(FSlateColor(bOk ? UITheme->Accent : UITheme->Danger));
	TestResultText->SetVisibility(Message.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
}

void UTASettingsDialogWidget::RunConnectionTest()
{
	if (bTestRunning)
	{
		return;
	}
	const ETAAiProvider Provider = GetSelectedProvider();
	if (Provider == ETAAiProvider::None)
	{
		ShowTestResult(TEXT("Nothing to test: no AI provider is selected"), false);
		return;
	}

	const FTASettingsData Draft = CollectDraftSettings();
	const FString Key = Provider == ETAAiProvider::ClaudeApi ? GetKeyForTest(ETASecretId::ClaudeApiKey)
		: Provider == ETAAiProvider::OpenAiApi ? GetKeyForTest(ETASecretId::OpenAiApiKey)
		: GetKeyForTest(ETASecretId::MailSocketToken); // the app token goes only into the APP_AUTH frame

	bTestRunning = true;
	const uint32 Generation = ++TestGeneration;
	if (TestResultText)
	{
		TestResultText->SetText(FText::FromString(TEXT("Testing…")));
		TestResultText->SetColorAndOpacity(FSlateColor(GetDefault<UTAUITheme>()->TextMuted));
		TestResultText->SetVisibility(ESlateVisibility::Visible);
	}
	for (UButton* Btn : TestButtons)
	{
		if (Btn) { Btn->SetIsEnabled(false); }
	}

	TWeakObjectPtr<UTASettingsDialogWidget> WeakThis(this);
	FTAAiConnectionTest::Run(Provider, Key, Draft, [WeakThis, Generation](bool bOk, const FString& Message)
	{
		UTASettingsDialogWidget* Self = WeakThis.Get();
		if (!Self || Self->TestGeneration != Generation)
		{
			return; // the dialog was closed or another test started
		}
		Self->bTestRunning = false;
		for (UButton* Btn : Self->TestButtons)
		{
			if (Btn) { Btn->SetIsEnabled(true); }
		}
		Self->ShowTestResult(Message, bOk);
	});
}

// ---- Click handlers ------------------------------------------------------------------------------------------------

void UTASettingsDialogWidget::OnTabAIClicked() { SetActiveTab(ETASettingsTab::AI); }
void UTASettingsDialogWidget::OnTabMapClicked() { SetActiveTab(ETASettingsTab::Map); }
void UTASettingsDialogWidget::OnTabGraphicsClicked() { SetActiveTab(ETASettingsTab::Graphics); }

void UTASettingsDialogWidget::OnThemeOptionChanged(FString SelectedItem, ESelectInfo::Type SelectionType)
{
	if (SelectionType == ESelectInfo::Direct) { return; } // set by the code (opening the dialog), not by the user
	UTAUITheme::SaveThemeMode(UTAUITheme::IsGlassOption(SelectedItem));
}

void UTASettingsDialogWidget::OnShowTourClicked()
{
	if (ATAPlayerController* PC = Cast<ATAPlayerController>(GetOwningPlayer())) { PC->ShowTour(); }
}
void UTASettingsDialogWidget::OnTabAboutClicked() { SetActiveTab(ETASettingsTab::About); }
void UTASettingsDialogWidget::OnTestClicked() { RunConnectionTest(); }

void UTASettingsDialogWidget::OnEyeClaudeClicked() { SetKeyRevealed(ETASecretId::ClaudeApiKey, !IsKeyRevealed(ETASecretId::ClaudeApiKey)); }
void UTASettingsDialogWidget::OnEyeOpenAiClicked() { SetKeyRevealed(ETASecretId::OpenAiApiKey, !IsKeyRevealed(ETASecretId::OpenAiApiKey)); }
void UTASettingsDialogWidget::OnEyeMailSocketClicked() { SetKeyRevealed(ETASecretId::MailSocketToken, !IsKeyRevealed(ETASecretId::MailSocketToken)); }
void UTASettingsDialogWidget::OnEyeArcGisClicked() { SetKeyRevealed(ETASecretId::ArcGisApiKey, !IsKeyRevealed(ETASecretId::ArcGisApiKey)); }
void UTASettingsDialogWidget::OnEyeCityClicked() { SetKeyRevealed(ETASecretId::CityLayerKey, !IsKeyRevealed(ETASecretId::CityLayerKey)); }

void UTASettingsDialogWidget::OnClearClaudeClicked() { RequestClearSecret(ETASecretId::ClaudeApiKey); }
void UTASettingsDialogWidget::OnClearOpenAiClicked() { RequestClearSecret(ETASecretId::OpenAiApiKey); }
void UTASettingsDialogWidget::OnClearMailSocketClicked() { RequestClearSecret(ETASecretId::MailSocketToken); }
void UTASettingsDialogWidget::OnClearArcGisClicked() { RequestClearSecret(ETASecretId::ArcGisApiKey); }
void UTASettingsDialogWidget::OnClearCityClicked() { RequestClearSecret(ETASecretId::CityLayerKey); }
void UTASettingsDialogWidget::OnClearConfirmedClicked() { ConfirmClearSecret(); }
void UTASettingsDialogWidget::OnClearKeptClicked() { CancelClearSecret(); }

void UTASettingsDialogWidget::OnSaveClicked()
{
	FString Error;
	if (!ValidateDraft(Error))
	{
		ShowTestResult(Error, false); // stay open so the user can fix it
		return;
	}

	auto Typed = [this](ETASecretId Id)
	{
		const UEditableTextBox* Box = GetSecretBox(Id);
		return Box ? Box->GetText().ToString().TrimStartAndEnd() : FString();
	};
	// The 3D layer key is saved before SaveChanges tells every listener (the map re-reads it) that settings changed.
	if (const FString CityKey = Typed(ETASecretId::CityLayerKey); !CityKey.IsEmpty())
	{
		if (UGameInstance* GI = GetGameInstance())
		{
			if (UTASecretStore* SecretStore = GI->GetSubsystem<UTASecretStore>())
			{
				SecretStore->Set(ETASecretId::CityLayerKey, CityKey);
			}
		}
	}
	SaveChanges(CollectDraftSettings(),
		Typed(ETASecretId::ClaudeApiKey), Typed(ETASecretId::OpenAiApiKey),
		Typed(ETASecretId::MailSocketToken), Typed(ETASecretId::ArcGisApiKey));
	++TestGeneration; // a test still in flight no longer matters
	bTestRunning = false;
	for (UButton* Btn : TestButtons)
	{
		if (Btn) { Btn->SetIsEnabled(true); }
	}
	RefreshFromSubsystems(); // clears typed keys and shows the saved state next time
	SetVisibility(ESlateVisibility::Collapsed);
}

void UTASettingsDialogWidget::OnCancelClicked()
{
	++TestGeneration;
	bTestRunning = false;
	for (UButton* Btn : TestButtons)
	{
		if (Btn) { Btn->SetIsEnabled(true); }
	}
	RefreshFromSubsystems(); // discard everything that was typed or picked
	SetVisibility(ESlateVisibility::Collapsed);
}

void UTASettingsDialogWidget::SaveChanges(
	const FTASettingsData& NewSettings,
	const FString& NewClaudeKey,
	const FString& NewOpenAiKey,
	const FString& NewMailSocketToken,
	const FString& NewArcGisKey)
{
	// Secrets first: UpdateSettings tells every listener (AI Builder status pill, ...) that something changed,
	// and they must already see the new keys.
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTASecretStore* SecretStore = GI->GetSubsystem<UTASecretStore>())
		{
			if (!NewClaudeKey.IsEmpty()) { SecretStore->Set(ETASecretId::ClaudeApiKey, NewClaudeKey); }
			if (!NewOpenAiKey.IsEmpty()) { SecretStore->Set(ETASecretId::OpenAiApiKey, NewOpenAiKey); }
			if (!NewMailSocketToken.IsEmpty()) { SecretStore->Set(ETASecretId::MailSocketToken, NewMailSocketToken); }
			if (!NewArcGisKey.IsEmpty()) { SecretStore->Set(ETASecretId::ArcGisApiKey, NewArcGisKey); }
		}
	}

	if (UTASettingsSubsystem* SettingsSub = GetSettingsSubsystem())
	{
		SettingsSub->UpdateSettings(NewSettings);
		ApplyGraphicsPreset(NewSettings.GraphicsPreset);
	}
}

void UTASettingsDialogWidget::ClearSecret(ETASecretId Id)
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTASecretStore* SecretStore = GI->GetSubsystem<UTASecretStore>())
		{
			SecretStore->Clear(Id);
		}
	}
}

FString UTASettingsDialogWidget::GetMaskedSecret(ETASecretId Id) const
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTASecretStore* SecretStore = GI->GetSubsystem<UTASecretStore>())
		{
			return SecretStore->Mask(Id);
		}
	}
	return FString();
}

bool UTASettingsDialogWidget::ShouldWarnDefaultMailSocketToken() const
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UTASecretStore* SecretStore = GI->GetSubsystem<UTASecretStore>())
		{
			return SecretStore->IsMailSocketTokenDefault();
		}
	}
	return false;
}

void UTASettingsDialogWidget::ApplyGraphicsPreset(const FString& PresetName)
{
	int32 Level = 2; // High
	if (PresetName.Equals(TEXT("Low"), ESearchCase::IgnoreCase)) { Level = 0; }
	else if (PresetName.Equals(TEXT("Medium"), ESearchCase::IgnoreCase)) { Level = 1; }
	else if (PresetName.Equals(TEXT("Epic"), ESearchCase::IgnoreCase)) { Level = 3; }

	Scalability::FQualityLevels Levels;
	Levels.SetFromSingleQualityLevel(Level);
	Scalability::SetQualityLevels(Levels);
}
