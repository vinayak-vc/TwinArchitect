#pragma once

#include "CoreMinimal.h"

/**
 * G2-14 (BT-109): the ontology on industry standards (IFC4 for building elements, Brick Schema for sensors and equipment, CityGML 3.0
 * for city objects), read from Content/Data/Semantic/ontology.json (written by Tools/MakeOntology.py). Class ids are CURIEs
 * ("ifc:IfcWall"). The display tree is the simple view of the reference video; every leaf points at a standard class.
 */
struct TWINARCHITECT_API FTAOntologyClass
{
	FString Id;
	FString Label;
	/** "ifc" | "brick" | "citygml" */
	FString Standard;
	FString Parent;
};

struct TWINARCHITECT_API FTAOntologyStandard
{
	FString Id;
	FString Name;
	FString Full;
	FString Scope;
};

struct TWINARCHITECT_API FTAOntologyNode
{
	FString Label;
	/** Empty for a grouping node. */
	FString ClassId;
	TArray<FTAOntologyNode> Children;
};

struct TWINARCHITECT_API FTAIfcClassMapping
{
	/** "IfcWall" */
	FString IfcClass;
	FString ClassId;
	TArray<FString> Tags;
};

class TWINARCHITECT_API FTAOntology
{
public:
	static FString GetSourcePath();
	/** Read once and kept; null if the file is missing or invalid. */
	static TSharedPtr<const FTAOntology> GetShared();

	bool LoadFromJson(const FString& Json, FString* OutError = nullptr);

	const TArray<FTAOntologyStandard>& GetStandards() const { return Standards; }
	const TArray<FTAOntologyClass>& GetClasses() const { return Classes; }
	const FTAOntologyNode& GetDisplayTree() const { return Tree; }
	const TArray<FTAIfcClassMapping>& GetIfcMappings() const { return Mappings; }

	const FTAOntologyClass* Find(const FString& ClassId) const;
	bool IsKnownClass(const FString& ClassId) const { return Find(ClassId) != nullptr; }
	/** The class and its parents up to the root (the class first). */
	TArray<FString> GetAncestors(const FString& ClassId) const;
	/** The classes of one standard, for the metadata editor's dropdown (sorted by label). */
	TArray<FTAOntologyClass> GetClassesOfStandard(const FString& StandardId) const;
	/** Maps an IFC class ("IfcWall") to its ontology class + default tags; false for an unmapped class. */
	bool MapIfcClass(const FString& IfcClass, FTAIfcClassMapping& Out) const;
	/** "ifc:IfcWall" -> "IfcWall" ; "brick:Water_Level_Sensor" -> "Water_Level_Sensor". */
	static FString LocalName(const FString& ClassId);
	/** A free-text tag as a normalised chip: lower case, "#" prefix, words joined by '-', only letters / digits / '-' / '_'; empty if nothing is left. */
	static FString NormaliseTag(const FString& Raw);
	/** Number of display-tree leaves (nodes with a class). */
	int32 CountDisplayLeaves() const;

private:
	TArray<FTAOntologyStandard> Standards;
	TArray<FTAOntologyClass> Classes;
	TMap<FString, int32> ClassIndex;
	FTAOntologyNode Tree;
	TArray<FTAIfcClassMapping> Mappings;
	TMap<FString, int32> MapIndex;
};
