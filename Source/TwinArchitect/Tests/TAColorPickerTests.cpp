#include "Misc/AutomationTest.h"
#include "UI/TAColorPickerWidget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAColorPickerTest,
	"TwinArchitect.UI.ColorPicker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAColorPickerTest::RunTest(const FString& Parameters)
{
	FLinearColor Parsed;
	TestTrue(TEXT("Parse #F08A24"), UTAColorPickerWidget::ParseHexColor(TEXT("#F08A24"), Parsed));
	TestFalse(TEXT("Reject invalid hex"), UTAColorPickerWidget::ParseHexColor(TEXT("XYZ"), Parsed));
	const FString Hex = UTAColorPickerWidget::ToHexColor(FLinearColor::Red);
	TestTrue(TEXT("ToHexColor starts with #"), Hex.StartsWith(TEXT("#")));
	UTAColorPickerWidget* Picker = NewObject<UTAColorPickerWidget>();
	Picker->SetHSV(120.f, 0.5f, 0.8f);
	TestTrue(TEXT("SetHSV updates color"), !Picker->GetColor().Equals(FLinearColor::White, 0.01f));

	Picker->AddRecentColor(FLinearColor::Red);
	Picker->AddRecentColor(FLinearColor::Green);
	Picker->AddRecentColor(FLinearColor::Red);
	TestEqual(TEXT("Recent colors deduplicated"), Picker->GetRecentColors().Num(), 2);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAColorPickerOpenForTest, "TwinArchitect.UI.ColorPickerOpenFor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTAColorPickerOpenForTest::RunTest(const FString& Parameters)
{
	UTAColorPickerWidget* Picker = NewObject<UTAColorPickerWidget>();
	if (!TestNotNull(TEXT("ColorPicker created"), Picker))
	{
		return false;
	}

	FLinearColor LiveColor = FLinearColor::Black;
	FLinearColor CommittedColor = FLinearColor::Black;
	Picker->OpenFor(
		FLinearColor(0.2f, 0.4f, 0.8f, 1.f),
		[&LiveColor](const FLinearColor& C) { LiveColor = C; },
		[&CommittedColor](const FLinearColor& C) { CommittedColor = C; });
	TestEqual(TEXT("Picker visible after OpenFor"), Picker->GetVisibility(), ESlateVisibility::Visible);
	TestTrue(TEXT("BT-44: OpenFor does not fire LiveCallback"), LiveColor.Equals(FLinearColor::Black, 0.001f));
	Picker->SetColor(FLinearColor::Green);
	TestTrue(TEXT("LiveColor updated to Green"), LiveColor.Equals(FLinearColor::Green, 0.01f));
	Picker->ClosePicker();
	TestEqual(TEXT("Picker collapsed after ClosePicker"), Picker->GetVisibility(), ESlateVisibility::Collapsed);
	TestTrue(TEXT("Committed color is Green"), CommittedColor.Equals(FLinearColor::Green, 0.01f));
	return true;
}

// BT-44: silent open, eyedropper arm/cancel, hex round trip, RGB clamp, SV square / hue strip <-> RGB.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTAColorPickerBT44Test, "TwinArchitect.UI.ColorPickerControls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAColorPickerBT44Test::RunTest(const FString& Parameters)
{
	UTAColorPickerWidget* Picker = NewObject<UTAColorPickerWidget>();
	if (!TestNotNull(TEXT("picker"), Picker)) { return false; }

	int32 Broadcasts = 0;
	int32 Lives = 0;
	Picker->OnColorPicked.AddLambda([&Broadcasts](const FLinearColor&) { ++Broadcasts; });
	Picker->OpenFor(FLinearColor(0.1f, 0.2f, 0.3f, 1.f), [&Lives](const FLinearColor&) { ++Lives; });
	TestEqual(TEXT("OpenFor: no OnColorPicked"), Broadcasts, 0);
	TestEqual(TEXT("OpenFor: no live callback"), Lives, 0);
	Picker->SetColorSilently(FLinearColor::Red);
	TestEqual(TEXT("SetColorSilently: still silent"), Broadcasts + Lives, 0);
	Picker->SetColor(FLinearColor::Green);
	TestEqual(TEXT("SetColor fires OnColorPicked once"), Broadcasts, 1);
	TestEqual(TEXT("SetColor fires live once"), Lives, 1);

	// Eyedropper arm / cancel (Esc path). Cancel must not change the colour.
	const FLinearColor Before = Picker->GetColor();
	TestFalse(TEXT("not armed initially"), Picker->IsEyedropperActive());
	Picker->ArmEyedropper();
	TestTrue(TEXT("armed"), Picker->IsEyedropperActive());
	TestTrue(TEXT("cancel reports it was armed"), Picker->CancelEyedropper());
	TestFalse(TEXT("disarmed after cancel"), Picker->IsEyedropperActive());
	TestFalse(TEXT("second cancel is a no-op (Esc falls through)"), Picker->CancelEyedropper());
	TestTrue(TEXT("cancel keeps colour"), Picker->GetColor().Equals(Before, 0.0001f));
	Picker->ArmEyedropper();
	Picker->OpenFor(FLinearColor::Blue, nullptr);
	TestFalse(TEXT("OpenFor disarms the eyedropper"), Picker->IsEyedropperActive());

	// Hex round trip.
	FLinearColor Parsed;
	TestTrue(TEXT("parse #C9A227"), UTAColorPickerWidget::ParseHexColor(TEXT("#C9A227"), Parsed));
	TestEqual(TEXT("hex round trip #C9A227"), UTAColorPickerWidget::ToHexColor(Parsed), FString(TEXT("#C9A227")));
	TestTrue(TEXT("parse without # and lowercase"), UTAColorPickerWidget::ParseHexColor(TEXT(" c9a227 "), Parsed));
	TestEqual(TEXT("lowercase round trip"), UTAColorPickerWidget::ToHexColor(Parsed), FString(TEXT("#C9A227")));
	TestFalse(TEXT("reject 5 digits"), UTAColorPickerWidget::ParseHexColor(TEXT("#C9A22"), Parsed));

	// RGB clamp 0..255.
	TestEqual(TEXT("RGB clamp"), UTAColorPickerWidget::ToHexColor(UTAColorPickerWidget::ColorFromRgbInts(300, -5, 128)), FString(TEXT("#FF0080")));
	TestEqual(TEXT("RGB 201,162,39"), UTAColorPickerWidget::ToHexColor(UTAColorPickerWidget::ColorFromRgbInts(201, 162, 39)), FString(TEXT("#C9A227")));

	// SV square mapping: top-left = (S 0, V 1), bottom-right = (S 1, V 0), outside clamps.
	const FVector2D Size(180.0, 180.0);
	FVector2D V = UTAColorPad::MapLocalToValue(ETAColorPadMode::SatVal, FVector2D(0.0, 0.0), Size);
	TestTrue(TEXT("SV top-left = (0,1)"), V.Equals(FVector2D(0.0, 1.0), 0.001));
	V = UTAColorPad::MapLocalToValue(ETAColorPadMode::SatVal, FVector2D(180.0, 180.0), Size);
	TestTrue(TEXT("SV bottom-right = (1,0)"), V.Equals(FVector2D(1.0, 0.0), 0.001));
	V = UTAColorPad::MapLocalToValue(ETAColorPadMode::SatVal, FVector2D(-50.0, 400.0), Size);
	TestTrue(TEXT("SV clamps outside"), V.Equals(FVector2D(0.0, 0.0), 0.001));
	V = UTAColorPad::MapLocalToValue(ETAColorPadMode::Hue, FVector2D(5.0, 90.0), Size);
	TestEqual(TEXT("hue strip middle = 0.5"), V.X, 0.5, 0.001);

	// Hue strip + SV square drive the colour: hue 120 (green), full S/V -> #00FF00.
	Picker->HandleHuePicked(FVector2D(120.0 / 360.0, 0.0));
	Picker->HandleSatValPicked(FVector2D(1.0, 1.0));
	TestEqual(TEXT("hue 120 + S1 V1 = #00FF00"), UTAColorPickerWidget::ToHexColor(Picker->GetColor()), FString(TEXT("#00FF00")));
	Picker->HandleSatValPicked(FVector2D(0.0, 1.0));
	TestEqual(TEXT("S0 V1 = white"), UTAColorPickerWidget::ToHexColor(Picker->GetColor()), FString(TEXT("#FFFFFF")));
	TestEqual(TEXT("hue kept at 120 on white"), Picker->GetHue(), 120.f, 0.5f);
	Picker->HandleSatValPicked(FVector2D(1.0, 0.0));
	TestEqual(TEXT("V0 = black"), UTAColorPickerWidget::ToHexColor(Picker->GetColor()), FString(TEXT("#000000")));

	// RGB -> HSV back to the pads.
	Picker->SetColor(FLinearColor(FColor(255, 0, 0, 255)));
	TestEqual(TEXT("red hue 0"), Picker->GetHue(), 0.f, 0.5f);
	TestEqual(TEXT("red sat 1"), Picker->GetSat(), 1.f, 0.01f);
	TestEqual(TEXT("red val 1"), Picker->GetVal(), 1.f, 0.01f);
	return true;
}
