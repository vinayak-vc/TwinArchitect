#include "UI/TAWidgetBase.h"
#include "Core/TAProjectSubsystem.h"
#include "Core/TASettingsSubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "Engine/GameInstance.h"
#include "UI/TAGlassSkin.h"

UWorld* UTAWidgetBase::GetWorld() const
{
	UWorld* W = Super::GetWorld();
	return W ? W : ContextWorld.Get();
}

void UTAWidgetBase::ApplyGlassSkinNow()
{
	if (WidgetTree && FTAGlassSkin::ShouldSkin(this)) { FTAGlassSkin::ApplyTree(WidgetTree, SkinnedWidgets); }
}

void UTAWidgetBase::NativeConstruct()
{
	Super::NativeConstruct();
	ApplyGlassSkinNow();
}

void UTAWidgetBase::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	// Lists and panels add buttons and text after construction: look again a few times a second (each widget is changed once).
	SkinElapsed += InDeltaTime;
	if (SkinElapsed >= 0.3f) { SkinElapsed = 0.f; ApplyGlassSkinNow(); }
}

void UTAWidgetBase::SetTheme(UTAUITheme* InTheme)
{
	Theme = InTheme;
	if (Theme)
	{
		OnThemeApplied(Theme);
	}
}

UTAProjectSubsystem* UTAWidgetBase::GetProjectSubsystem() const
{
	UGameInstance* GI = GetGameInstance();
	return GI ? GI->GetSubsystem<UTAProjectSubsystem>() : nullptr;
}

UTASettingsSubsystem* UTAWidgetBase::GetSettingsSubsystem() const
{
	UGameInstance* GI = GetGameInstance();
	return GI ? GI->GetSubsystem<UTASettingsSubsystem>() : nullptr;
}

void UTAWidgetBase::OnThemeApplied_Implementation(UTAUITheme* InTheme)
{
	(void)InTheme;
}
