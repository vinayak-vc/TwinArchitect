#include "Models/TAModelSceneBuilder.h"
#include "Components/TAComponentService.h"
#include "Core/TALog.h"
#include "Demo/TADemoPreset.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Geo/TAGeoSubsystem.h"
#include "Models/TAModelLibrary.h"
#include "Models/TAModelSpecCompiler.h"

namespace TAModelSceneBuilderPrivate
{
	struct FPlan
	{
		FString ModelId;
		FVector SizeM = FVector::ZeroVector;
		FVector2D OffsetM = FVector2D::ZeroVector;
		float YawDeg = 0.f;
		float Scale = 1.f;
	};

	/** Makes sure a bundled template model is in the library (the demo installer may not have run). */
	static bool EnsureBundledTemplate(UTAModelLibrary& Library, const FString& Id)
	{
		if (Library.Find(Id))
		{
			return true;
		}
		for (const FTADemoModel& Model : FTADemoPreset::GetModels())
		{
			if (Id == Model.Id)
			{
				return Library.ImportBundled(Model.Id, FTADemoPreset::GetBundledModelPath(Model), Model.Name).bOk && Library.Find(Id) != nullptr;
			}
		}
		return false;
	}
}

FTAModelSceneBuildResult FTAModelSceneBuilder::Build(UWorld* World, const FTASceneSpec& Scene, const FTAGeoPoint& Site, const FTAModelSpecLimits& L)
{
	using namespace TAModelSceneBuilderPrivate;
	FTAModelSceneBuildResult R;
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	UTAModelLibrary* Library = GI ? GI->GetSubsystem<UTAModelLibrary>() : nullptr;
	UTAComponentService* Components = World ? World->GetSubsystem<UTAComponentService>() : nullptr;
	if (!Library || !Components)
	{
		R.Error = TEXT("The model library or the component service is not available.");
		return R;
	}
	if (Scene.Items.Num() == 0)
	{
		R.Error = TEXT("The scene has no items.");
		return R;
	}
	if (Scene.Items.Num() > L.MaxSceneItems)
	{
		R.Error = FString::Printf(TEXT("Too many scene items (%d, the limit is %d)."), Scene.Items.Num(), L.MaxSceneItems);
		return R;
	}
	if (!UTAGeoSubsystem::IsValidLatLon(Site.Lat, Site.Lon))
	{
		R.Error = TEXT("The build site is not a valid location.");
		return R;
	}

	// Pass 1: compile every custom model (nothing is stored or placed yet, so a bad item changes nothing).
	TArray<FTAModelCompileResult> Compiled;
	Compiled.SetNum(Scene.Items.Num());
	for (int32 i = 0; i < Scene.Items.Num(); ++i)
	{
		if (Scene.Items[i].bHasModel)
		{
			Compiled[i] = FTAModelSpecCompiler::Compile(Scene.Items[i].Model, L);
			if (!Compiled[i].bOk)
			{
				R.Error = FString::Printf(TEXT("Item %d (%s): %s"), i, *Scene.Items[i].Model.Name, *Compiled[i].Error);
				return R;
			}
		}
	}

	// Pass 2: store the models / resolve the templates.
	TArray<FPlan> Plans;
	TArray<FString> StoredThisBuild;
	for (int32 i = 0; i < Scene.Items.Num(); ++i)
	{
		const FTASceneItem& Item = Scene.Items[i];
		FPlan Plan;
		Plan.OffsetM = Item.OffsetM;
		Plan.YawDeg = Item.YawDeg;
		Plan.Scale = Item.Scale;
		if (Item.bHasModel)
		{
			const FTAModelImportResult Imported = Library->ImportGenerated(Compiled[i].Glb, Item.Model.Name);
			if (!Imported.bOk)
			{
				for (const FString& Stored : StoredThisBuild)
				{
					Library->RemoveModel(Stored); // do not leave half a scene's models behind
				}
				R.Error = FString::Printf(TEXT("Item %d (%s): %s"), i, *Item.Model.Name, *Imported.Error);
				return R;
			}
			StoredThisBuild.Add(Imported.Entry.Id);
			Plan.ModelId = Imported.Entry.Id;
			Plan.SizeM = Imported.Entry.SizeM;
			++R.ModelsGenerated;
		}
		else
		{
			const FString Id = FTAModelSpecs::TemplateIdForKeyword(Item.Template);
			if (Id.IsEmpty() || !EnsureBundledTemplate(*Library, Id))
			{
				R.Warnings.Add(FString::Printf(TEXT("Item %d: the template '%s' is not available and was skipped."), i, *Item.Template));
				continue;
			}
			Plan.ModelId = Id;
			Plan.SizeM = Library->Find(Id)->SizeM;
			++R.TemplatesUsed;
		}
		Plans.Add(Plan);
	}
	if (Plans.Num() == 0)
	{
		R.Error = TEXT("None of the scene's items could be built.");
		return R;
	}

	// Pass 3: place them (one reconcile for the whole scene).
	Components->BeginBatch();
	for (const FPlan& Plan : Plans)
	{
		FTAGeoPoint Point = Site;
		FTAModelSpecs::OffsetToLatLon(Site.Lat, Site.Lon, Plan.OffsetM, Point.Lat, Point.Lon);
		const FGuid Id = Components->CreateModelFromDraw(Plan.ModelId, Point, /*bShowToast=*/false);
		if (!Id.IsValid())
		{
			R.Warnings.Add(TEXT("One item could not be placed."));
			continue;
		}
		Components->SetComponentScale(Id, UTAComponentService::SuggestPlacementScale(Plan.SizeM) * Plan.Scale);
		if (!FMath::IsNearlyZero(Plan.YawDeg))
		{
			Components->SetComponentYaw(Id, Plan.YawDeg);
		}
		R.Placed.Add(Id);
	}
	Components->EndBatch();

	if (R.Placed.Num() == 0)
	{
		R.Error = TEXT("Nothing could be placed.");
		return R;
	}
	UE_LOG(LogTwinArchitect, Log, TEXT("AI scene '%s': %d placed (%d generated, %d templates)."), *Scene.Name, R.Placed.Num(), R.ModelsGenerated, R.TemplatesUsed);
	R.bOk = true;
	return R;
}
