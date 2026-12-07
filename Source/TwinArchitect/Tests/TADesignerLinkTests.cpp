#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "Twin/TADesignerLink.h"
#include "Twin/TAUseCaseService.h"

// BT-74: the wizard's side of the Use Case Designer hand-off, tested with a fake designer (the real one, G2, does not exist yet).

namespace TADesignerTestsPrivate
{
	/** Registers a fake designer for the scope of a test and always unregisters it. */
	struct FFakeDesigner
	{
		int32 OpenCalls = 0;
		FString LastProject;
		ETADesignerReturn LastReturn = ETADesignerReturn::None;
		bool bAccept = true;
		FFakeDesigner()
		{
			FTADesignerLink::Register([this](const FString& P, ETADesignerReturn R) { ++OpenCalls; LastProject = P; LastReturn = R; return bAccept; });
		}
		~FFakeDesigner() { FTADesignerLink::Unregister(); }
	};

	static UTAUseCaseService* OpenWizard(FAutomationTestBase& T, UWorld*& OutWorld, FString& OutProject)
	{
		OutWorld = FAutomationEditorCommonUtils::CreateNewMap();
		UTAUseCaseService* Svc = OutWorld ? OutWorld->GetSubsystem<UTAUseCaseService>() : nullptr;
		if (!Svc) { return nullptr; }
		Svc->SetHeadlessForTest();
		OutProject = FString::Printf(TEXT("test-%s"), *FGuid::NewGuid().ToString());
		FString Error;
		if (!Svc->Open(OutProject, &Error)) { T.AddError(Error); return nullptr; }
		return Svc;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADesignerRoundTripTest, "TwinArchitect.Designer.RoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTADesignerRoundTripTest::RunTest(const FString& Parameters)
{
	using namespace TADesignerTestsPrivate;
	FTADesignerLink::Unregister();
	UWorld* World = nullptr;
	FString Project;
	UTAUseCaseService* Svc = OpenWizard(*this, World, Project);
	if (!TestNotNull(TEXT("wizard"), Svc)) { return false; }

	Svc->Advance();
	Svc->SetSensorEnabled(0, true);
	TestTrue(TEXT("at Configure"), Svc->Advance() && Svc->GetFlow().Step == ETAFlowStep::Configure);

	// No designer registered: no link on the card, the wizard cannot open one.
	TestFalse(TEXT("nothing registered"), FTADesignerLink::IsAvailable());
	TestFalse(TEXT("the card has no designer link"), Svc->BuildCardModel().bDesignerLink);
	TestFalse(TEXT("opening the designer does nothing"), Svc->OpenDesigner());
	TestTrue(TEXT("nothing is pending"), FTADesignerLink::GetPendingReturn() == ETADesignerReturn::None);

	{
		FFakeDesigner Fake;
		TestTrue(TEXT("registered"), FTADesignerLink::IsAvailable());
		TestTrue(TEXT("the card shows the link now"), Svc->BuildCardModel().bDesignerLink);
		// The link opens the designer for this project and remembers to come back to the flood workflow.
		TestTrue(TEXT("opens"), Svc->OpenDesigner());
		TestEqual(TEXT("the designer was called once"), Fake.OpenCalls, 1);
		TestEqual(TEXT("with this project"), Fake.LastProject, Project);
		TestTrue(TEXT("asked to return to the flood workflow"), Fake.LastReturn == ETADesignerReturn::FloodWorkflow);
		TestTrue(TEXT("and the return is pending"), FTADesignerLink::GetPendingReturn() == ETADesignerReturn::FloodWorkflow);

		// Editing the trigger in the designer flows into the wizard: chip text and a reset meter.
		const FString Err = FTADesignerLink::NotifyTriggerEdited(World, 25.f, 45.f);
		TestTrue(TEXT("the edit is accepted"), Err.IsEmpty());
		TestEqual(TEXT("threshold changed"), Svc->GetMeter().GetThreshold(), 25.f);
		TestEqual(TEXT("window changed"), Svc->GetMeter().GetWindow(), 45.f);
		TestTrue(TEXT("the chip text follows"), Svc->BuildCardModel().ThresholdText.Contains(TEXT("25")) && Svc->BuildCardModel().ThresholdText.Contains(TEXT("45")));
		TestEqual(TEXT("the meter was reset"), Svc->GetMeter().GetRiseCm(), 0.f);
		// A bad edit is refused with a message and changes nothing.
		const FString Bad = FTADesignerLink::NotifyTriggerEdited(World, -5.f, 45.f);
		TestFalse(TEXT("a bad edit gives an error"), Bad.IsEmpty());
		TestEqual(TEXT("threshold unchanged"), Svc->GetMeter().GetThreshold(), 25.f);

		// Closing the designer brings the card back exactly once and clears the pending return.
		const int32 Before = Svc->GetCardShowCount();
		FTADesignerLink::NotifyDesignerClosed(World);
		TestEqual(TEXT("the wizard card was shown again"), Svc->GetCardShowCount(), Before + 1);
		TestTrue(TEXT("pending is cleared"), FTADesignerLink::GetPendingReturn() == ETADesignerReturn::None);
		FTADesignerLink::NotifyDesignerClosed(World);
		TestEqual(TEXT("a second close does not show it again"), Svc->GetCardShowCount(), Before + 1);

		// A designer that refuses leaves nothing pending.
		Fake.bAccept = false;
		TestFalse(TEXT("refused"), Svc->OpenDesigner());
		TestTrue(TEXT("nothing pending after a refusal"), FTADesignerLink::GetPendingReturn() == ETADesignerReturn::None);
	}
	TestFalse(TEXT("the fake is gone"), FTADesignerLink::IsAvailable());
	TestEqual(TEXT("edits with the wizard closed are refused"), (int32)(FTADesignerLink::NotifyTriggerEdited(nullptr, 20.f, 30.f).IsEmpty() ? 1 : 0), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTADesignerReturnLabelTest, "TwinArchitect.Designer.ReturnLabel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTADesignerReturnLabelTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("flood workflow label"), FTADesignerLink::BackLabel(ETADesignerReturn::FloodWorkflow), FString(TEXT("← Back to flood workflow")));
	TestTrue(TEXT("no label when there is nothing to return to"), FTADesignerLink::BackLabel(ETADesignerReturn::None).IsEmpty());
	FTADesignerLink::Unregister();
	TestFalse(TEXT("OpenFor without a designer fails"), FTADesignerLink::OpenFor(TEXT("p"), ETADesignerReturn::FloodWorkflow));
	TestFalse(TEXT("OpenFor with an empty project fails"), (TADesignerTestsPrivate::FFakeDesigner(), FTADesignerLink::OpenFor(FString(), ETADesignerReturn::FloodWorkflow)));
	return true;
}
