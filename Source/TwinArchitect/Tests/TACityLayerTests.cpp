#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetTree.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
#include "Components/TextBlock.h"
#include "Components/TAComponentActor.h"
#include "Components/TAComponentService.h"
#include "Core/TAProjectSubsystem.h"
#include "Core/TASecretStore.h"
#include "Core/TASettingsSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Geo/TAAttributionService.h"
#include "Geo/TAGeoSubsystem.h"
#include "Geo/TAMapActor.h"
#include "Misc/FileHelper.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/TATestIsolation.h"
#include "UI/TASettingsDialogWidget.h"

// BT-52 follow-up (owner: "3D buildings like Cesium / Google"): hide the city's building under a drawn Building, and an
// optional extra 3D city layer (Google Photorealistic 3D Tiles, any 3D Tiles URL, an Esri scene or mesh layer).

namespace TACityLayerTestsPrivate
{
	const ETACityLayerKind AllKinds[] = { ETACityLayerKind::None, ETACityLayerKind::GooglePhotorealistic, ETACityLayerKind::Tiles3D,
		ETACityLayerKind::SceneLayer, ETACityLayerKind::IntegratedMesh };

	constexpr double Lat0 = 25.30;
	constexpr double Lon0 = 51.52;
	static double MetresPerDegLon() { return 111320.0 * FMath::Cos(FMath::DegreesToRadians(Lat0)); }
	static FVector TestGeoToWorld(const FTAGeoPoint& P)
	{
		return FVector((P.Lon - Lon0) * MetresPerDegLon() * 100.0, -(P.Lat - Lat0) * 110540.0 * 100.0, P.Alt * 100.0);
	}
	static FTAGeoPoint GeoAt(double EastM, double NorthM)
	{
		return { Lat0 + NorthM / 110540.0, Lon0 + EastM / MetresPerDegLon(), 0.0 };
	}
}

// ---------------------------------------------------------------------------------------------
// Pure helpers and persistence
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTACityLayerSettingsTest, "TwinArchitect.CityLayer.Settings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTACityLayerSettingsTest::RunTest(const FString& Parameters)
{
	using namespace TACityLayerTestsPrivate;

	// Spelling in the ini, and the dropdown labels.
	TSet<FString> Labels;
	for (const ETACityLayerKind Kind : AllKinds)
	{
		const FString Word = UTASettingsSubsystem::CityLayerKindToIni(Kind);
		TestEqual(*FString::Printf(TEXT("ini round trip: %s"), *Word), UTASettingsSubsystem::CityLayerKindFromIni(Word, ETACityLayerKind::SceneLayer == Kind ? ETACityLayerKind::None : ETACityLayerKind::SceneLayer), Kind);
		TestTrue(*FString::Printf(TEXT("label for %s is not empty"), *Word), !UTASettingsSubsystem::CityLayerKindLabel(Kind).IsEmpty());
		Labels.Add(UTASettingsSubsystem::CityLayerKindLabel(Kind));
	}
	TestEqual(TEXT("every kind has its own label"), Labels.Num(), 5);
	TestEqual(TEXT("case and spaces ignored"), UTASettingsSubsystem::CityLayerKindFromIni(TEXT("  google "), ETACityLayerKind::None), ETACityLayerKind::GooglePhotorealistic);
	TestEqual(TEXT("unknown text -> fallback"), UTASettingsSubsystem::CityLayerKindFromIni(TEXT("bogus"), ETACityLayerKind::Tiles3D), ETACityLayerKind::Tiles3D);
	TestEqual(TEXT("empty text -> fallback"), UTASettingsSubsystem::CityLayerKindFromIni(TEXT(""), ETACityLayerKind::None), ETACityLayerKind::None);

	// Which kinds ask for a URL, and what gets loaded.
	TestFalse(TEXT("None needs no URL"), UTASettingsSubsystem::CityLayerNeedsUrl(ETACityLayerKind::None));
	TestFalse(TEXT("Google has a fixed URL"), UTASettingsSubsystem::CityLayerNeedsUrl(ETACityLayerKind::GooglePhotorealistic));
	TestTrue(TEXT("3D Tiles needs one"), UTASettingsSubsystem::CityLayerNeedsUrl(ETACityLayerKind::Tiles3D));
	TestTrue(TEXT("scene layer needs one"), UTASettingsSubsystem::CityLayerNeedsUrl(ETACityLayerKind::SceneLayer));
	TestTrue(TEXT("integrated mesh needs one"), UTASettingsSubsystem::CityLayerNeedsUrl(ETACityLayerKind::IntegratedMesh));
	FTASettingsData Data;
	Data.CityLayerUrl = TEXT("  https://example.com/tiles/tileset.json  ");
	TestTrue(TEXT("nothing is loaded by default"), UTASettingsSubsystem::ResolveCityLayerUrl(Data).IsEmpty());
	Data.CityLayerKind = ETACityLayerKind::GooglePhotorealistic;
	TestEqual(TEXT("Google always loads Google's root tileset, whatever URL is saved"), UTASettingsSubsystem::ResolveCityLayerUrl(Data), FString(UTASettingsSubsystem::GetGoogleTilesUrl()));
	TestTrue(TEXT("and that URL is https and carries no key"), FString(UTASettingsSubsystem::GetGoogleTilesUrl()).StartsWith(TEXT("https://")) && !FString(UTASettingsSubsystem::GetGoogleTilesUrl()).Contains(TEXT("key")));
	Data.CityLayerKind = ETACityLayerKind::Tiles3D;
	TestEqual(TEXT("a URL kind loads the trimmed saved URL"), UTASettingsSubsystem::ResolveCityLayerUrl(Data), FString(TEXT("https://example.com/tiles/tileset.json")));

	// Validation: https only, no whitespace, no keys in the URL.
	FString Error;
	TestTrue(TEXT("None accepts anything (nothing is saved)"), UTASettingsSubsystem::ValidateCityLayerUrl(ETACityLayerKind::None, TEXT("garbage"), Error));
	TestTrue(TEXT("Google accepts anything (its URL is fixed)"), UTASettingsSubsystem::ValidateCityLayerUrl(ETACityLayerKind::GooglePhotorealistic, FString(), Error));
	TestFalse(TEXT("a URL kind with no URL is refused"), UTASettingsSubsystem::ValidateCityLayerUrl(ETACityLayerKind::Tiles3D, FString(), Error));
	TestFalse(TEXT("blank is refused"), UTASettingsSubsystem::ValidateCityLayerUrl(ETACityLayerKind::Tiles3D, TEXT("   "), Error));
	TestFalse(TEXT("plain http is refused"), UTASettingsSubsystem::ValidateCityLayerUrl(ETACityLayerKind::Tiles3D, TEXT("http://example.com/t.json"), Error));
	TestTrue(TEXT("the refusal says https"), Error.Contains(TEXT("https")));
	TestFalse(TEXT("ftp is refused"), UTASettingsSubsystem::ValidateCityLayerUrl(ETACityLayerKind::SceneLayer, TEXT("ftp://example.com/t"), Error));
	TestFalse(TEXT("file paths are refused"), UTASettingsSubsystem::ValidateCityLayerUrl(ETACityLayerKind::SceneLayer, TEXT("C:\\data\\tiles\\tileset.json"), Error));
	TestTrue(TEXT("https is fine"), UTASettingsSubsystem::ValidateCityLayerUrl(ETACityLayerKind::Tiles3D, TEXT("https://example.com/tiles/tileset.json"), Error));
	TestTrue(TEXT("HTTPS in capitals is fine"), UTASettingsSubsystem::ValidateCityLayerUrl(ETACityLayerKind::Tiles3D, TEXT("HTTPS://EXAMPLE.COM/T.JSON"), Error));
	TestTrue(TEXT("a query without a key is fine"), UTASettingsSubsystem::ValidateCityLayerUrl(ETACityLayerKind::IntegratedMesh, TEXT("https://example.com/SceneServer?f=json&version=2"), Error));
	TestTrue(TEXT("a path that merely contains 'key' is fine"), UTASettingsSubsystem::ValidateCityLayerUrl(ETACityLayerKind::SceneLayer, TEXT("https://example.com/monkey/SceneServer"), Error));
	for (const TCHAR* Bad : { TEXT("https://example.com/t.json?key=ABC123"), TEXT("https://example.com/t.json?a=1&key=ABC123"), TEXT("https://example.com/t.json?token=xyz"),
		TEXT("https://example.com/t.json?apikey=xyz"), TEXT("https://example.com/t.json?API_KEY=xyz"), TEXT("https://example.com/t.json?access_token=xyz"),
		TEXT("https://example.com/t.json?signature=xyz") })
	{
		TestFalse(*FString::Printf(TEXT("a key in the URL is refused: %s"), Bad), UTASettingsSubsystem::ValidateCityLayerUrl(ETACityLayerKind::Tiles3D, Bad, Error));
		TestTrue(TEXT("the refusal points at the key field"), Error.Contains(TEXT("key field")));
	}
	TestFalse(TEXT("a space inside is refused"), UTASettingsSubsystem::ValidateCityLayerUrl(ETACityLayerKind::Tiles3D, TEXT("https://example.com/a b.json"), Error));
	TestFalse(TEXT("a control character is refused"), UTASettingsSubsystem::ValidateCityLayerUrl(ETACityLayerKind::Tiles3D, FString::Printf(TEXT("https://example.com/a%cb"), 7), Error));
	TestFalse(TEXT("an absurdly long URL is refused"), UTASettingsSubsystem::ValidateCityLayerUrl(ETACityLayerKind::Tiles3D, TEXT("https://example.com/") + FString::ChrN(3000, TEXT('a')), Error));

	// Saved and restored through the ini; the default stays "off".
	FTATestIsolation Isolation;
	UGameInstance* GI1 = NewObject<UGameInstance>();
	GI1->Init();
	UTASettingsSubsystem* Sub1 = GI1->GetSubsystem<UTASettingsSubsystem>();
	if (!TestNotNull(TEXT("settings 1"), Sub1)) { GI1->Shutdown(); return false; }
	TestEqual(TEXT("off by default"), Sub1->GetSettings().CityLayerKind, ETACityLayerKind::None);
	FTASettingsData S = Sub1->GetSettings();
	S.CityLayerKind = ETACityLayerKind::Tiles3D;
	S.CityLayerUrl = TEXT("https://example.com/tiles/tileset.json");
	Sub1->UpdateSettings(S);
	GI1->Shutdown();

	UGameInstance* GI2 = NewObject<UGameInstance>();
	GI2->Init();
	if (UTASettingsSubsystem* Sub2 = GI2->GetSubsystem<UTASettingsSubsystem>())
	{
		TestEqual(TEXT("kind restored"), Sub2->GetSettings().CityLayerKind, ETACityLayerKind::Tiles3D);
		TestEqual(TEXT("URL restored"), Sub2->GetSettings().CityLayerUrl, FString(TEXT("https://example.com/tiles/tileset.json")));
		for (const ETACityLayerKind Kind : AllKinds)
		{
			FTASettingsData Each = Sub2->GetSettings();
			Each.CityLayerKind = Kind;
			Sub2->UpdateSettings(Each);
			Sub2->LoadSettings();
			TestEqual(*FString::Printf(TEXT("restored after reload: %s"), *UTASettingsSubsystem::CityLayerKindToIni(Kind)), Sub2->GetSettings().CityLayerKind, Kind);
		}
	}
	FString IniText;
	FFileHelper::LoadFileToString(IniText, *Isolation.IniPath);
	TestTrue(TEXT("the ini stores the kind as a word"), IniText.Contains(TEXT("CityLayerKind=IntegratedMesh")));
	GI2->Shutdown();
	return true;
}

// ---------------------------------------------------------------------------------------------
// The key is a secret
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTACityLayerSecretTest, "TwinArchitect.CityLayer.Secret",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTACityLayerSecretTest::RunTest(const FString& Parameters)
{
	FTATestIsolation Isolation;
	const FString CityKey = TEXT("AIza-test-city-1111");
	const FString Claude = TEXT("sk-ant-test-2222");

	UGameInstance* GI1 = NewObject<UGameInstance>();
	GI1->Init();
	UTASecretStore* Store1 = GI1->GetSubsystem<UTASecretStore>();
	if (!TestNotNull(TEXT("store 1"), Store1)) { GI1->Shutdown(); return false; }
	TestFalse(TEXT("no city key at the start"), Store1->Has(ETASecretId::CityLayerKey));
	Store1->Set(ETASecretId::CityLayerKey, CityKey);
	Store1->Set(ETASecretId::ClaudeApiKey, Claude);
	TestFalse(TEXT("the mask hides the key"), Store1->Mask(ETASecretId::CityLayerKey).Contains(CityKey));
	GI1->Shutdown();

	UGameInstance* GI2 = NewObject<UGameInstance>();
	GI2->Init();
	if (UTASecretStore* Store2 = GI2->GetSubsystem<UTASecretStore>())
	{
		TestEqual(TEXT("the city key persists"), Store2->Get(ETASecretId::CityLayerKey), CityKey);
		TestEqual(TEXT("and is not mixed up with another key"), Store2->Get(ETASecretId::ClaudeApiKey), Claude);
		Store2->Clear(ETASecretId::CityLayerKey);
		TestFalse(TEXT("cleared"), Store2->Has(ETASecretId::CityLayerKey));
		TestTrue(TEXT("clearing it leaves the other key"), Store2->Has(ETASecretId::ClaudeApiKey));
	}
	GI2->Shutdown();

	// The saved file holds the key encrypted, never as text.
	FString Raw;
	if (FFileHelper::LoadFileToString(Raw, *Isolation.SecretsPath))
	{
		TestFalse(TEXT("the secrets file does not contain the key as text"), Raw.Contains(CityKey));
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Settings dialog: Map tab
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTACityLayerDialogTest, "TwinArchitect.CityLayer.Dialog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTACityLayerDialogTest::RunTest(const FString& Parameters)
{
	using namespace TACityLayerTestsPrivate;
	FTATestIsolation Isolation;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	// The widget first (its outer is then the world), then the game instance it reads its subsystems from.
	UTASettingsDialogWidget* Dialog = CreateWidget<UTASettingsDialogWidget>(World, UTASettingsDialogWidget::StaticClass());
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	GI->Init();
	World->SetGameInstance(GI);
	if (!TestNotNull(TEXT("dialog"), Dialog))
	{
		World->SetGameInstance(nullptr);
		GI->Shutdown();
		return false;
	}
	TSharedRef<SWidget> Keep = Dialog->TakeWidget();

	UComboBoxString* Combo = Cast<UComboBoxString>(Dialog->WidgetTree->FindWidget(TEXT("CityKindCombo")));
	if (TestNotNull(TEXT("3D city layer dropdown"), Combo))
	{
		TestEqual(TEXT("5 options"), Combo->GetOptionCount(), 5);
		for (int32 i = 0; i < 5; ++i)
		{
			TestEqual(*FString::Printf(TEXT("option %d"), i + 1), Combo->GetOptionAtIndex(i), UTASettingsSubsystem::CityLayerKindLabel(AllKinds[i]));
		}
		const UTextBlock* Label = Dialog->GetFieldLabel(Combo);
		TestTrue(TEXT("dropdown is labelled '3D city layer'"), Label && Label->GetText().ToString() == TEXT("3D city layer"));
	}
	TestNotNull(TEXT("URL box"), Dialog->GetCityUrlBox());
	TestNotNull(TEXT("key field"), Dialog->GetSecretBox(ETASecretId::CityLayerKey));

	// Off: nothing to fill in. Each kind shows exactly what it needs.
	TestEqual(TEXT("None by default"), Dialog->GetSelectedCityLayerKind(), ETACityLayerKind::None);
	TestFalse(TEXT("None: no fields"), Dialog->IsCityGroupVisible());
	TestTrue(TEXT("None: the help says it is optional"), Dialog->GetCityHelpText().StartsWith(TEXT("Optional")));

	Dialog->SelectCityLayerKind(ETACityLayerKind::GooglePhotorealistic);
	TestEqual(TEXT("selection reported"), Dialog->GetSelectedCityLayerKind(), ETACityLayerKind::GooglePhotorealistic);
	TestTrue(TEXT("Google: the key field shows"), Dialog->IsCityGroupVisible());
	TestFalse(TEXT("Google: no URL to type (it is fixed)"), Dialog->IsCityUrlVisible());
	TestTrue(TEXT("Google: the help names Google's key, billing and terms"), Dialog->GetCityHelpText().Contains(TEXT("Google")) && Dialog->GetCityHelpText().Contains(TEXT("key")));

	for (const ETACityLayerKind Kind : { ETACityLayerKind::Tiles3D, ETACityLayerKind::SceneLayer, ETACityLayerKind::IntegratedMesh })
	{
		Dialog->SelectCityLayerKind(Kind);
		TestTrue(TEXT("URL kinds show the URL field and the key field"), Dialog->IsCityGroupVisible() && Dialog->IsCityUrlVisible());
	}
	Dialog->SelectCityLayerKind(ETACityLayerKind::None);
	TestFalse(TEXT("back to None: hidden again"), Dialog->IsCityGroupVisible());

	// Draft and validation.
	UEditableTextBox* Url = Dialog->GetCityUrlBox();
	Dialog->SelectCityLayerKind(ETACityLayerKind::Tiles3D);
	FString Error;
	if (Url)
	{
		Url->SetText(FText::FromString(TEXT("http://example.com/t.json")));
		TestFalse(TEXT("an http URL blocks saving"), Dialog->ValidateDraft(Error));
		TestTrue(TEXT("with a message about https"), Error.Contains(TEXT("https")));
		Url->SetText(FText::FromString(TEXT("https://example.com/t.json?key=SECRET123")));
		TestFalse(TEXT("a key in the URL blocks saving"), Dialog->ValidateDraft(Error));
		Url->SetText(FText::FromString(TEXT("  https://example.com/t.json  ")));
		TestTrue(TEXT("a clean https URL saves"), Dialog->ValidateDraft(Error));
		TestEqual(TEXT("the draft carries the trimmed URL"), Dialog->CollectDraftSettings().CityLayerUrl, FString(TEXT("https://example.com/t.json")));
		TestEqual(TEXT("and the kind"), Dialog->CollectDraftSettings().CityLayerKind, ETACityLayerKind::Tiles3D);
		Dialog->SelectCityLayerKind(ETACityLayerKind::None);
		Url->SetText(FText::FromString(TEXT("not a url at all")));
		TestTrue(TEXT("None ignores whatever is left in the URL box"), Dialog->ValidateDraft(Error));
	}

	// The key field behaves like the others: Show/Hide and a confirmed Clear.
	Dialog->SelectCityLayerKind(ETACityLayerKind::GooglePhotorealistic);
	TestFalse(TEXT("key hidden (dots) at first"), Dialog->IsKeyRevealed(ETASecretId::CityLayerKey));
	Dialog->SetKeyRevealed(ETASecretId::CityLayerKey, true);
	TestTrue(TEXT("key shown"), Dialog->IsKeyRevealed(ETASecretId::CityLayerKey));
	Dialog->SetKeyRevealed(ETASecretId::CityLayerKey, false);
	Dialog->RequestClearSecret(ETASecretId::CityLayerKey);
	TestTrue(TEXT("Clear asks first"), Dialog->IsClearConfirmVisible(ETASecretId::CityLayerKey));
	Dialog->CancelClearSecret();

	// Save: the typed key goes to the secret store (never the ini), the kind goes to the settings.
	const FString TypedKey = TEXT("LEAKCHECK-city-key-5555");
	if (UEditableTextBox* KeyBox = Dialog->GetSecretBox(ETASecretId::CityLayerKey))
	{
		KeyBox->SetText(FText::FromString(TypedKey));
	}
	if (UFunction* Save = Dialog->FindFunction(TEXT("OnSaveClicked")))
	{
		Dialog->ProcessEvent(Save, nullptr);
	}
	if (const UTASecretStore* Store = GI->GetSubsystem<UTASecretStore>())
	{
		TestEqual(TEXT("Save stored the typed key"), Store->Get(ETASecretId::CityLayerKey), TypedKey);
	}
	if (const UTASettingsSubsystem* Settings = GI->GetSubsystem<UTASettingsSubsystem>())
	{
		TestEqual(TEXT("Save stored the kind"), Settings->GetSettings().CityLayerKind, ETACityLayerKind::GooglePhotorealistic);
	}
	FString IniText;
	FFileHelper::LoadFileToString(IniText, *Isolation.IniPath);
	TestTrue(TEXT("the ini has the kind"), IniText.Contains(TEXT("CityLayerKind=Google")));
	TestFalse(TEXT("the ini never has the key"), IniText.Contains(TEXT("LEAKCHECK")));
	TestTrue(TEXT("typed text is dropped after saving"), Dialog->GetSecretBox(ETASecretId::CityLayerKey)->GetText().IsEmpty());

	World->SetGameInstance(nullptr);
	GI->Shutdown();
	return true;
}

// ---------------------------------------------------------------------------------------------
// Attribution, and which kinds replace the OSM buildings
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTACityLayerAttributionTest, "TwinArchitect.CityLayer.Attribution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTACityLayerAttributionTest::RunTest(const FString& Parameters)
{
	using namespace TACityLayerTestsPrivate;
	TestTrue(TEXT("None: no credit line"), UTAAttributionService::GetCityLayerAttribution(ETACityLayerKind::None).IsEmpty());
	const FString Google = UTAAttributionService::GetCityLayerAttribution(ETACityLayerKind::GooglePhotorealistic);
	TestTrue(TEXT("Google tiles carry Google's attribution"), Google.Contains(TEXT("Google")) && Google.Contains(TEXT("Photorealistic 3D Tiles")));
	for (const ETACityLayerKind Kind : { ETACityLayerKind::Tiles3D, ETACityLayerKind::SceneLayer, ETACityLayerKind::IntegratedMesh })
	{
		TestTrue(TEXT("a custom layer is named in the credits (the source is never hidden)"), UTAAttributionService::GetCityLayerAttribution(Kind).Contains(TEXT("3D city layer")));
	}

	// Photoreal tiles and meshes draw the buildings themselves: the OSM extrusions would double them.
	TestFalse(TEXT("None keeps the OSM buildings"), ATAMapActor::CityLayerCoversBuildings(ETACityLayerKind::None));
	TestTrue(TEXT("Google replaces them"), ATAMapActor::CityLayerCoversBuildings(ETACityLayerKind::GooglePhotorealistic));
	TestTrue(TEXT("3D Tiles replaces them"), ATAMapActor::CityLayerCoversBuildings(ETACityLayerKind::Tiles3D));
	TestTrue(TEXT("an integrated mesh replaces them"), ATAMapActor::CityLayerCoversBuildings(ETACityLayerKind::IntegratedMesh));
	TestFalse(TEXT("a scene layer may be trees or anything: the OSM buildings stay"), ATAMapActor::CityLayerCoversBuildings(ETACityLayerKind::SceneLayer));
	return true;
}

// ---------------------------------------------------------------------------------------------
// The Building footprints that hide the city's own buildings
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTABuildingFootprintsTest, "TwinArchitect.CityLayer.Footprints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTABuildingFootprintsTest::RunTest(const FString& Parameters)
{
	using namespace TACityLayerTestsPrivate;
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTAComponentService* Service = World ? World->GetSubsystem<UTAComponentService>() : nullptr;
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("component service"), Service) || !TestNotNull(TEXT("geo subsystem"), Geo)) { return false; }
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	GI->Init();
	World->SetGameInstance(GI);
	UTAProjectSubsystem* Project = GI->GetSubsystem<UTAProjectSubsystem>();
	if (!TestNotNull(TEXT("project"), Project))
	{
		World->SetGameInstance(nullptr);
		GI->Shutdown();
		return false;
	}
	Project->NewProject();
	Service->SetGeoToWorldOverrideForTest(&TestGeoToWorld);
	TestEqual(TEXT("nothing to hide at the start"), Geo->GetRequestedFootprints().Num(), 0);

	const FGuid B1 = Service->CreateFromDraw(ETAComponentType::Building, { GeoAt(0, 0), GeoAt(40, 0), GeoAt(40, 30), GeoAt(0, 30) }, false);
	TestEqual(TEXT("one Building: one footprint"), Geo->GetRequestedFootprints().Num(), 1);
	if (Geo->GetRequestedFootprints().Num() == 1)
	{
		TestEqual(TEXT("with its 4 corners"), Geo->GetRequestedFootprints()[0].Num(), 4);
		TestEqual(TEXT("at the drawn place"), Geo->GetRequestedFootprints()[0][1].Lon, GeoAt(40, 0).Lon, 1e-9);
	}
	const FGuid B2 = Service->CreateFromDraw(ETAComponentType::Building, { GeoAt(100, 0), GeoAt(140, 0), GeoAt(140, 30) }, false);
	TestEqual(TEXT("a second Building (a triangle)"), Geo->GetRequestedFootprints().Num(), 2);

	// Only Buildings count, and only visible ones.
	Service->CreateFromDraw(ETAComponentType::GardenPark, { GeoAt(0, 100), GeoAt(40, 100), GeoAt(40, 140), GeoAt(0, 140) }, false);
	Service->CreateFromDraw(ETAComponentType::Road, { GeoAt(0, 200), GeoAt(80, 200) }, false);
	Service->CreateFromDraw(ETAComponentType::Trees, { GeoAt(10, 300) }, false);
	TestEqual(TEXT("gardens, roads and trees hide nothing"), Geo->GetRequestedFootprints().Num(), 2);
	Service->SetComponentVisible(B1, false);
	TestEqual(TEXT("a hidden Building hides nothing"), Geo->GetRequestedFootprints().Num(), 1);
	Service->SetComponentVisible(B1, true);
	TestEqual(TEXT("shown again"), Geo->GetRequestedFootprints().Num(), 2);
	Service->RemoveComponent(B2);
	TestEqual(TEXT("a deleted Building stops hiding"), Geo->GetRequestedFootprints().Num(), 1);

	// A Building with a corrupt outline (hand-edited project file): kept in the project, not drawn, hides nothing, no crash.
	FTAPlacedComponent Bad;
	Bad.Id = FGuid::NewGuid();
	Bad.Type = ETAComponentType::Building;
	Bad.Name = TEXT("Corrupt");
	Bad.Height = 30.f;
	Bad.Points = { GeoAt(0, 400), GeoAt(40, 400), { 9999.0, 51.52, 0.0 }, GeoAt(0, 430) };
	Project->AddComponent(Bad);
	TestEqual(TEXT("the corrupt Building hides nothing"), Geo->GetRequestedFootprints().Num(), 1);
	TestNull(TEXT("and is not drawn"), Service->FindActor(Bad.Id));
	FTAPlacedComponent NaNBuilding = Bad;
	NaNBuilding.Id = FGuid::NewGuid();
	NaNBuilding.Points = { GeoAt(0, 500), GeoAt(40, 500), { 25.3, std::numeric_limits<double>::quiet_NaN(), 0.0 }, GeoAt(0, 530) };
	Project->AddComponent(NaNBuilding);
	TestEqual(TEXT("a NaN corner hides nothing either"), Geo->GetRequestedFootprints().Num(), 1);
	TestNull(TEXT("and is not drawn"), Service->FindActor(NaNBuilding.Id));
	TestTrue(TEXT("the good Building is still there"), Service->FindActor(B1) != nullptr);

	// Moving a Building updates its footprint.
	const double OldLon = Geo->GetRequestedFootprints()[0][0].Lon;
	FTAPlacedComponent Moved = *Project->GetProject().Components.FindByPredicate([&B1](const FTAPlacedComponent& C) { return C.Id == B1; });
	for (FTAGeoPoint& P : Moved.Points) { P.Lon += 0.001; }
	Project->UpdateComponent(Moved);
	TestTrue(TEXT("a moved Building's footprint follows"), Geo->GetRequestedFootprints().Num() == 1 && Geo->GetRequestedFootprints()[0][0].Lon > OldLon + 0.0009);

	Project->NewProject(); // while the map mapping is still available, so the service re-reconciles
	TestEqual(TEXT("a new project hides nothing"), Geo->GetRequestedFootprints().Num(), 0);
	Service->SetGeoToWorldOverrideForTest(nullptr);
	World->SetGameInstance(nullptr);
	GI->Shutdown();
	return true;
}
