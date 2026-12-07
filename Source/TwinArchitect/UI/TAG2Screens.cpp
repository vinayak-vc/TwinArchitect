#include "UI/TAG2Screens.h"

#include "Core/TALog.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Rules/TARuleSubsystem.h"
#include "Twin/TADesignerLink.h"
#include "UI/TASemanticMapperScreen.h"
#include "UI/TAUseCaseDesignerScreen.h"

namespace TAG2ScreensPrivate
{
	static TWeakObjectPtr<UTAUseCaseDesignerScreen> GDesigner;
	static TWeakObjectPtr<UTASemanticMapperScreen> GMapper;
	static TWeakObjectPtr<APlayerController> GController;

	static APlayerController* ControllerFor(UWorld* World)
	{
		if (GController.IsValid() && GController->GetWorld() == World) { return GController.Get(); }
		return World ? World->GetFirstPlayerController() : nullptr;
	}
}

UTAUseCaseDesignerScreen* TAG2Screens::OpenDesigner(UWorld* World, const FGuid& OpenUseCase)
{
	using namespace TAG2ScreensPrivate;
	UTARuleSubsystem* Rules = World ? World->GetSubsystem<UTARuleSubsystem>() : nullptr;
	APlayerController* PC = ControllerFor(World);
	if (!Rules || !PC) { UE_LOG(LogTwinArchitect, Display, TEXT("Use Case Designer: no rule engine or player in this world")); return nullptr; }
	if (!GDesigner.IsValid() || GDesigner->GetWorld() != World)
	{
		UTAUseCaseDesignerScreen* W = CreateWidget<UTAUseCaseDesignerScreen>(PC, UTAUseCaseDesignerScreen::StaticClass());
		if (!W) { return nullptr; }
		W->SetRules(Rules);
		W->AddToViewport(250);
		GDesigner = W;
	}
	GDesigner->ShowScreen(OpenUseCase);
	return GDesigner.Get();
}

UTASemanticMapperScreen* TAG2Screens::OpenMapper(UWorld* World)
{
	using namespace TAG2ScreensPrivate;
	APlayerController* PC = ControllerFor(World);
	if (!PC) { UE_LOG(LogTwinArchitect, Display, TEXT("Semantic Mapper: no player in this world")); return nullptr; }
	if (!GMapper.IsValid() || GMapper->GetWorld() != World)
	{
		UTASemanticMapperScreen* W = CreateWidget<UTASemanticMapperScreen>(PC, UTASemanticMapperScreen::StaticClass());
		if (!W) { return nullptr; }
		W->AddToViewport(250);
		GMapper = W;
	}
	GMapper->ShowScreen();
	return GMapper.Get();
}

void TAG2Screens::RegisterDesignerLink(APlayerController* Controller)
{
	using namespace TAG2ScreensPrivate;
	GController = Controller;
	FTADesignerLink::Register([](const FString& /*ProjectId*/, ETADesignerReturn /*Return*/)
	{
		UWorld* World = GController.IsValid() ? GController->GetWorld() : nullptr;
		UTAUseCaseDesignerScreen* S = OpenDesigner(World);
		if (S) { S->SelectTab(0); }
		return S != nullptr;
	});
}

void TAG2Screens::UnregisterDesignerLink()
{
	FTADesignerLink::Unregister();
	TAG2ScreensPrivate::GController.Reset();
}

static FAutoConsoleCommandWithWorldAndArgs GTADesignerCmd(
	TEXT("ta.designer"), TEXT("Opens the Use Case Designer screen."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World) { TAG2Screens::OpenDesigner(World); }));

static FAutoConsoleCommandWithWorldAndArgs GTAMapperCmd(
	TEXT("ta.mapper"), TEXT("Opens the Semantic Mapper screen."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World) { TAG2Screens::OpenMapper(World); }));
