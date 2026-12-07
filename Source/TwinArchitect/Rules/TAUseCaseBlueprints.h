#pragma once

#include "CoreMinimal.h"
#include "Rules/TARuleTypes.h"

/**
 * G2-03 / G2-10 (BT-98, BT-105): the urban blueprints library: 7 templates read from Content/Data/UseCases/blueprints/*.json
 * (written by Tools/MakeUseCaseBlueprints.py). A blueprint is a use case in the project's JSON shape plus the feed ids it needs.
 */
struct TWINARCHITECT_API FTABlueprint
{
	FName Id;
	FString Title;
	FString Sector;
	/** The template. Its Id is empty: Instantiate() gives a new one. */
	FTAUseCaseDef Template;
	TArray<FString> RequiredFeeds;
	FString Note;
};

struct TWINARCHITECT_API FTABlueprintLibrary
{
	/** Content/Data/UseCases/blueprints */
	static FString GetDirectory();
	/** Every *.json in the folder, sorted by the card's order (flood first), invalid files skipped with a log line. */
	static TArray<FTABlueprint> LoadAll(const FString& Directory = FString());
	static bool ParseBlueprint(const FString& Json, FTABlueprint& Out, FString& OutError);

	/** A new Draft use case from a blueprint: fresh Id, Version 0, the given district (empty = the template's), fresh action Ids. */
	static FTAUseCaseDef Instantiate(const FTABlueprint& Blueprint, const FString& DistrictId = FString());

	/** True when a Deployed (or Paused) use case made from this blueprint exists: the "LIVE" badge. */
	static bool IsLive(const FName& BlueprintId, const TArray<FTAUseCaseDef>& UseCases);
	/** The use case made from this blueprint, if any (the most recently deployed one first). */
	static const FTAUseCaseDef* FindInstance(const FName& BlueprintId, const TArray<FTAUseCaseDef>& UseCases);
};
