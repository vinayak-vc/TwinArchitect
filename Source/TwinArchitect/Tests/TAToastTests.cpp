#include "Misc/AutomationTest.h"
#include "UI/TAToastSubsystem.h"
#include "UI/TAStatusPillWidget.h"
#include "Engine/GameInstance.h"
#include "Internationalization/StringTableRegistry.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAToastQueueSpamTest,
	"TwinArchitect.UI.ToastQueueSpam",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAToastQueueSpamTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>();
	UTAToastSubsystem* ToastSub = NewObject<UTAToastSubsystem>(GI);
	TestNotNull(TEXT("UTAToastSubsystem created"), ToastSub);

	TArray<FGuid> Ids;
	for (int32 i = 0; i < 20; ++i)
	{
		Ids.Add(ToastSub->Show(FString::Printf(TEXT("Toast %d"), i), ETAToastKind::Info, 3.5f));
	}

	TestEqual(TEXT("Max 2 active toasts"), ToastSub->GetActiveToasts().Num(), 2);
	TestEqual(TEXT("18 pending toasts"), ToastSub->GetPendingCount(), 18);

	ToastSub->Dismiss(Ids[0]);
	TestEqual(TEXT("Still 2 active after dismiss"), ToastSub->GetActiveToasts().Num(), 2);
	TestEqual(TEXT("17 pending after dismiss"), ToastSub->GetPendingCount(), 17);

	UTAToastSubsystem::EnsureStringTableRegistered();
	TestFalse(TEXT("BuildSiteSet resolves"), FText::FromStringTable(TEXT("ST_TwinArchitect"), TEXT("BuildSiteSet")).IsEmpty());
	TestFalse(TEXT("AiStructureBuilt resolves"), FText::FromStringTable(TEXT("ST_TwinArchitect"), TEXT("AiStructureBuilt")).IsEmpty());
	TestFalse(TEXT("AddedComponent resolves"), FText::FromStringTable(TEXT("ST_TwinArchitect"), TEXT("AddedComponent")).IsEmpty());
	TestFalse(TEXT("ProjectSaved resolves"), FText::FromStringTable(TEXT("ST_TwinArchitect"), TEXT("ProjectSaved")).IsEmpty());
	TestFalse(TEXT("AiOfflineFallback resolves"), FText::FromStringTable(TEXT("ST_TwinArchitect"), TEXT("AiOfflineFallback")).IsEmpty());
	return true;
}

#include "UI/TAToastWidget.h"
#include "Blueprint/WidgetTree.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTAToastWidgetTest,
	"TwinArchitect.UI.ToastWidget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTAToastWidgetTest::RunTest(const FString& Parameters)
{
	UTAToastWidget* Widget = NewObject<UTAToastWidget>();
	TestNotNull(TEXT("ToastWidget created"), Widget);
	FTAToastItem Item;
	Item.Id = FGuid::NewGuid();
	Item.Text = TEXT("hello");
	Item.Kind = ETAToastKind::Success;
	Widget->SetToast(Item);
	return true;
}
