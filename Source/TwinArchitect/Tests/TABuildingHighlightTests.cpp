#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "Tests/AutomationEditorCommon.h"
#include "Twin/TABuildingHighlightActor.h"
#include "Twin/TABuildingInfo.h"

#define TA_HL_TEST(ClassName, Path) \
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(ClassName, Path, EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

// The colour feedback on buildings: the elastic curve, the shell's life (show, pop, hide) and the footprint lookup the hover uses.

TA_HL_TEST(FTAElasticCurveTest, "TwinArchitect.Highlight.ElasticCurve")
bool FTAElasticCurveTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("starts at 0"), ATABuildingHighlightActor::ElasticOut(0.f), 0.f, 1e-5f);
	TestEqual(TEXT("ends at 1"), ATABuildingHighlightActor::ElasticOut(1.f), 1.f, 1e-5f);
	float Peak = 0.f;
	for (float T = 0.f; T <= 1.f; T += 0.01f) { Peak = FMath::Max(Peak, ATABuildingHighlightActor::ElasticOut(T)); }
	TestTrue(TEXT("it springs past 1 (the elastic overshoot) but not wildly"), Peak > 1.1f && Peak < 1.5f);
	TestTrue(TEXT("and has settled by 0.9"), FMath::Abs(ATABuildingHighlightActor::ElasticOut(0.9f) - 1.f) < 0.03f);
	TestEqual(TEXT("leaving: ease-in is 0 then 1"), ATABuildingHighlightActor::EaseIn(0.f) + ATABuildingHighlightActor::EaseIn(1.f), 1.f, 1e-5f);
	TestTrue(TEXT("and slow at first"), ATABuildingHighlightActor::EaseIn(0.5f) < 0.5f);
	return true;
}

TA_HL_TEST(FTAHighlightShellTest, "TwinArchitect.Highlight.ShellLife")
bool FTAHighlightShellTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ATABuildingHighlightActor* A = World->SpawnActor<ATABuildingHighlightActor>(FVector::ZeroVector, FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("actor"), A)) { return false; }
	const TArray<FVector> Ring = { FVector(0, 0, 0), FVector(4000, 0, 0), FVector(4000, 3000, 0), FVector(0, 3000, 0) }; // 40 x 30 m
	using ESlot = ATABuildingHighlightActor::ESlot;

	TestFalse(TEXT("nothing shown at first"), A->IsShown(ESlot::Hover));
	A->Show(ESlot::Hover, TEXT("b1"), Ring, 60.f);
	TestTrue(TEXT("shown"), A->IsShown(ESlot::Hover) && A->GetShownId(ESlot::Hover) == TEXT("b1"));
	float Peak = 0.f;
	for (int32 i = 0; i < 40; ++i) { A->Tick(0.016f); Peak = FMath::Max(Peak, A->GetPopValue(ESlot::Hover)); }
	TestTrue(TEXT("the height pops past its size"), Peak > 1.1f);
	for (int32 i = 0; i < 40; ++i) { A->Tick(0.016f); }
	TestTrue(TEXT("and settles at 1"), FMath::Abs(A->GetPopValue(ESlot::Hover) - 1.f) < 0.03f);

	A->Show(ESlot::Hover, TEXT("b1"), Ring, 60.f);
	TestTrue(TEXT("showing the same building again does not restart the pop"), FMath::Abs(A->GetPopValue(ESlot::Hover) - 1.f) < 0.03f);
	A->Show(ESlot::Hover, TEXT("b2"), Ring, 60.f);
	TestEqual(TEXT("a different building restarts it"), A->GetPopValue(ESlot::Hover), 0.f, 1e-5f);

	A->Show(ESlot::Selected, TEXT("b2"), Ring, 60.f);
	TestTrue(TEXT("the selected slot is independent"), A->IsShown(ESlot::Selected) && A->IsShown(ESlot::Hover));
	A->Hide(ESlot::Hover);
	for (int32 i = 0; i < 30; ++i) { A->Tick(0.016f); }
	TestFalse(TEXT("hidden after the fade"), A->IsShown(ESlot::Hover));
	TestTrue(TEXT("the selection stays"), A->IsShown(ESlot::Selected));

	A->Show(ESlot::Hover, TEXT("bad"), { FVector(0, 0, 0), FVector(1, 0, 0) }, 10.f);
	TestFalse(TEXT("a footprint with fewer than 3 points shows nothing"), A->IsShown(ESlot::Hover));
	return true;
}

TA_HL_TEST(FTAFindIndexContainingTest, "TwinArchitect.Highlight.FindIndexContaining")
bool FTAFindIndexContainingTest::RunTest(const FString& Parameters)
{
	FTATwinDataset Data;
	FTATwinBuilding A;
	A.Footprint = { { 25.3000, 51.5000, 0.0 }, { 25.3000, 51.5010, 0.0 }, { 25.3010, 51.5010, 0.0 }, { 25.3010, 51.5000, 0.0 } };
	FTATwinBuilding B;
	B.Footprint = { { 25.3100, 51.5100, 0.0 }, { 25.3100, 51.5110, 0.0 }, { 25.3110, 51.5110, 0.0 }, { 25.3110, 51.5100, 0.0 } };
	FTATwinBuilding Degenerate;
	Degenerate.Footprint = { { 25.4, 51.6, 0.0 }, { 25.4, 51.61, 0.0 } };
	Data.Buildings = { A, Degenerate, B };
	TestEqual(TEXT("inside the first"), FTABuildingInfo::FindIndexContaining(Data, { 25.3005, 51.5005, 0.0 }), 0);
	TestEqual(TEXT("inside the third"), FTABuildingInfo::FindIndexContaining(Data, { 25.3105, 51.5105, 0.0 }), 2);
	TestEqual(TEXT("between them"), FTABuildingInfo::FindIndexContaining(Data, { 25.3050, 51.5050, 0.0 }), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("an empty dataset"), FTABuildingInfo::FindIndexContaining(FTATwinDataset(), { 25.3, 51.5, 0.0 }), static_cast<int32>(INDEX_NONE));

	// A site polygon around a tower: the point is in both, the smaller (the tower) wins, in either order and in the info card too.
	FTATwinDataset Nested;
	FTATwinBuilding Site; Site.Name = TEXT("Site"); Site.FootprintAreaM2 = 8000.0;
	Site.Footprint = { { 25.3000, 51.5000, 0.0 }, { 25.3000, 51.5020, 0.0 }, { 25.3020, 51.5020, 0.0 }, { 25.3020, 51.5000, 0.0 } };
	FTATwinBuilding Tower; Tower.Name = TEXT("Tower"); Tower.FootprintAreaM2 = 900.0;
	Tower.Footprint = { { 25.3008, 51.5008, 0.0 }, { 25.3008, 51.5012, 0.0 }, { 25.3012, 51.5012, 0.0 }, { 25.3012, 51.5008, 0.0 } };
	Nested.Buildings = { Site, Tower };
	TestEqual(TEXT("the tower beats the site polygon (site first)"), FTABuildingInfo::FindIndexContaining(Nested, { 25.3010, 51.5010, 0.0 }), 1);
	Nested.Buildings = { Tower, Site };
	TestEqual(TEXT("and the other way round"), FTABuildingInfo::FindIndexContaining(Nested, { 25.3010, 51.5010, 0.0 }), 0);
	FTABuildingInfo::FInfo Info;
	TestTrue(TEXT("the info card picks the tower too"), FTABuildingInfo::Find(Nested, { 25.3010, 51.5010, 0.0 }, 40.0, Info) && Info.Name == TEXT("Tower"));
	return true;
}
