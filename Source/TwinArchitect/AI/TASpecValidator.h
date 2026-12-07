#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "Core/TAProjectTypes.h"
#include "TASpecValidator.generated.h"

class FJsonObject;

/**
 * Validates and clamps FTABuildingSpec to ARCHITECTURE.md §3 ranges,
 * and converts between FTABuildingSpec and AI_PROTOCOL.md §1 camelCase JSON.
 */
UCLASS()
class TWINARCHITECT_API UTASpecValidator : public UObject
{
	GENERATED_BODY()

public:
	static void Clamp(FTABuildingSpec& Spec, TArray<FString>& OutWarnings);
	static bool SpecFromJson(const FString& JsonString, FTABuildingSpec& OutSpec, FString& OutError);
	static bool SpecToJson(const FTABuildingSpec& Spec, FString& OutJsonString);
	static FString FormToString(ETABuildingForm Form);
	static FString FacadeToString(ETAFacadePreset Facade);

	/**
	 * The BuildingSpec output schema shared by every AI provider (Content/AI/BuildingSpec.schema.json).
	 * Its property names are exactly the keys SpecFromJson reads; every property is required and
	 * additionalProperties is false, so it is valid for strict structured-output modes. Null if the file is missing.
	 */
	static TSharedPtr<FJsonObject> LoadSpecSchema();

	/** The system instruction shared by the Claude and OpenAI building providers. */
	static const TCHAR* GetSpecSystemPrompt();
};
