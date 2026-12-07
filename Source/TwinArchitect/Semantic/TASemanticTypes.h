#pragma once

#include "CoreMinimal.h"
#include "TASemanticTypes.generated.h"

/**
 * G2-00 (BT-95): the semantic model of the Semantic Mapper: assets (a building, its element categories, elements, districts,
 * agencies, sensors), tags, relationships and the IFC files linked to the project. Saved with the project (schema v3).
 * IFC GEOMETRY is never in the project file: only a reference (FTAIfcModelRef) to the stored file.
 */
UENUM(BlueprintType)
enum class ETASemanticKind : uint8 { Building, ElementCategory, Element, District, Agency, Sensor, Facility };

UENUM(BlueprintType)
enum class ETATagMethod : uint8 { None, Rule, Ai, Manual };

USTRUCT(BlueprintType)
struct FTASemanticAsset
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FGuid Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	ETASemanticKind Kind = ETASemanticKind::Element;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FString Name;
	/** "ifc:<GlobalId>" | "inv:<buildingId>" | "arcgis:<layer>/<objectid>" | "sensor:<id>" */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FString SourceRef;
	/** A standard CURIE, e.g. "ifc:IfcWall", "brick:Water_Level_Sensor", "citygml:Building". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FString OntologyClassId;
	/** Normalised, "#beams". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	TArray<FString> Tags;
	/** From the source (read-only in the UI). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	TMap<FString, FString> Metadata;
	/** Editable. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	TMap<FString, FString> UserMetadata;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	ETATagMethod TagMethod = ETATagMethod::None;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	float Confidence = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	bool bTagged = false;
	/** Category -> building. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FGuid ParentId;
};

USTRUCT(BlueprintType)
struct FTARelationship
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FGuid Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FGuid FromId;
	/** contains, located_in, served_by, monitors, owned_by, adjacent_to */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FName Type;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FGuid ToId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	bool bUserCreated = false;
};

USTRUCT(BlueprintType)
struct FTAIfcModelRef
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FGuid Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FString FileName;
	/** Project-relative, "ifc/<file>". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FString StoredRelPath;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	int64 SizeBytes = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FString Schema;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FGuid BuildingAssetId;
	/** The viewer's Transform panel (metres, degrees, scale). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FVector ViewLocation = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FVector ViewRotation = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FVector ViewScale = FVector::OneVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	bool bPlacedInTwin = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	double PlacedLat = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	double PlacedLon = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	FString LinkedInventoryId;
};

USTRUCT(BlueprintType)
struct FTASemanticStore
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	TArray<FTASemanticAsset> Assets;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	TArray<FTARelationship> Relationships;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Semantic")
	TArray<FTAIfcModelRef> IfcModels;
};
