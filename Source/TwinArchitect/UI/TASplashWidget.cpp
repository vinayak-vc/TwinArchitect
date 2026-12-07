#include "UI/TASplashWidget.h"
#include "Geo/TAAttributionService.h"
#include "Geo/TAGeoSubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/World.h"
#include "Core/TALog.h"

TSharedRef<SWidget> UTASplashWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		UBorder* Root = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("SplashRoot"));
		Root->SetBrushColor(FLinearColor::White);
		Root->SetHorizontalAlignment(HAlign_Center);
		Root->SetVerticalAlignment(VAlign_Center);
		WidgetTree->RootWidget = Root;

		UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("SplashBox"));
		Root->SetContent(Box);

		auto CenterChild = [](UVerticalBoxSlot* InSlot)
		{
			if (InSlot)
			{
				InSlot->SetHorizontalAlignment(HAlign_Center);
				InSlot->SetPadding(FMargin(0.f, 4.f));
			}
		};

		UTextBlock* Title = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("AppTitle"));
		Title->SetText(FText::FromString(TEXT("Twin Architect")));
		Title->SetColorAndOpacity(FSlateColor(FLinearColor(0.12f, 0.16f, 0.27f, 1.f)));
		CenterChild(Box->AddChildToVerticalBox(Title));

		UTextBlock* Credits = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("CreditsText"));
		Credits->SetText(FText::FromString(UTAAttributionService::GetPoweredByEsriText()));
		Credits->SetColorAndOpacity(FSlateColor(FLinearColor(0.42f, 0.45f, 0.50f, 1.f)));
		CenterChild(Box->AddChildToVerticalBox(Credits));

		UTextBlock* Version = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("VersionText"));
		Version->SetText(FText::FromString(TEXT("v1.0.0")));
		CenterChild(Box->AddChildToVerticalBox(Version));

		DotsText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ProgressDots"));
		DotsText->SetText(FText::FromString(TEXT("Loading map...")));
		DotsText->SetColorAndOpacity(FSlateColor(FLinearColor(0.35f, 0.40f, 0.48f, 1.f)));
		CenterChild(Box->AddChildToVerticalBox(DotsText));
	}
	return Super::RebuildWidget();
}

void UTASplashWidget::NativeConstruct()
{
	Super::NativeConstruct();
	ElapsedSec = 0.f;
	FadeStartSec = -1.f;
	bFinished = false;
	SetRenderOpacity(1.f);
}

void UTASplashWidget::SetMapReady()
{
	bMapReady = true;   // the fade starts in Step() once MinShowSeconds have passed
}

float UTASplashWidget::ComputeOpacity(float Elapsed, float FadeStart)
{
	if (FadeStart < 0.f)
	{
		return 1.f;
	}
	return FMath::Clamp(1.f - (Elapsed - FadeStart) / FadeSeconds, 0.f, 1.f);
}

float UTASplashWidget::Step(float DeltaSeconds)
{
	if (bFinished)
	{
		return 0.f;
	}
	ElapsedSec += FMath::Clamp(DeltaSeconds, 0.f, MaxStepSeconds);

	if (!bMapReady)
	{
		if (UWorld* World = GetWorld())
		{
			if (const UTAGeoSubsystem* Geo = World->GetSubsystem<UTAGeoSubsystem>())
			{
				bMapReady = Geo->IsMapReady();
			}
		}
	}

	if (FadeStartSec < 0.f && ElapsedSec >= MinShowSeconds && (bMapReady || bFadeRequested || ElapsedSec >= MaxWaitSeconds))
	{
		FadeStartSec = ElapsedSec;
		UE_LOG(LogTwinArchitect, Log, TEXT("Splash: fade-out started at %.2f s"), ElapsedSec);
	}

	const float Opacity = ComputeOpacity(ElapsedSec, FadeStartSec);
	SetRenderOpacity(Opacity);
	if (DotsText)
	{
		const int32 DotCount = (FMath::FloorToInt(ElapsedSec * 2.f) % 3) + 1;
		DotsText->SetText(FText::FromString(FString::Printf(TEXT("Loading map%s"), *FString::ChrN(DotCount, TEXT('.')))));
	}
	if (Opacity <= 0.f && FadeStartSec >= 0.f)
	{
		bFinished = true;
		RemoveFromParent();
	}
	return Opacity;
}

void UTASplashWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	Step(InDeltaTime);
}

FReply UTASplashWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	RequestFade();   // still honours MinShowSeconds and the 0.4 s fade
	return FReply::Handled();
}
