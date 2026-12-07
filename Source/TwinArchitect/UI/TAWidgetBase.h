#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/TAUITheme.h"
#include "TAWidgetBase.generated.h"

class UTAProjectSubsystem;
class UTASettingsSubsystem;

/**
 * Base class for all Twin Architect UMG widgets.
 * Event-driven (no per-tick property bindings).
 */
UCLASS(Abstract)
class TWINARCHITECT_API UTAWidgetBase : public UUserWidget
{
	GENERATED_BODY()

public:
	/** A widget made with CreateWidget(UWorld*) has no world until it is in a viewport: tests (and code with no player) give it one. */
	void SetContextWorld(UWorld* InWorld) { ContextWorld = InWorld; }
	virtual UWorld* GetWorld() const override;

	UFUNCTION(BlueprintCallable, Category = "TwinArchitect|UI")
	void SetTheme(UTAUITheme* InTheme);

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|UI")
	UTAUITheme* GetTheme() const { return Theme; }

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|UI")
	UTAProjectSubsystem* GetProjectSubsystem() const;

	UFUNCTION(BlueprintPure, Category = "TwinArchitect|UI")
	UTASettingsSubsystem* GetSettingsSubsystem() const;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UFUNCTION(BlueprintNativeEvent, Category = "TwinArchitect|UI")
	void OnThemeApplied(UTAUITheme* InTheme);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TwinArchitect|UI")
	TObjectPtr<UTAUITheme> Theme;

private:
	/** BT-134: dark glass pass for the widgets built for the light look (see FTAGlassSkin). */
	void ApplyGlassSkinNow();
	TSet<TWeakObjectPtr<UWidget>> SkinnedWidgets;
	float SkinElapsed = 0.f;
	TWeakObjectPtr<UWorld> ContextWorld;
};
