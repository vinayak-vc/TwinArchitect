#pragma once

#include "CoreMinimal.h"
#include "Core/TAProjectTypes.h"
#include "Semantic/TAIfcParser.h"
#include "Semantic/TAOntology.h"
#include "Semantic/TASemanticTypes.h"

struct FTATwinDataset;

/**
 * G2-13..G2-20 (BT-108, 110, 111, 112, 113, 114, 115): the logic of the Semantic Mapper, without widgets:
 *  - FTAAutoTagger          rule-based IFC -> ontology classification with default tags (+ an optional AI assist hook)
 *  - FTAMetadataEditor      the metadata editor's rules (class dropdown, tag chips, key / value grid, save)
 *  - FTARelationshipGraph   force-directed layout, focus, inspector operations
 *  - FTAIfcViewerState      legend, isolate / ghost, orbit and fit, the transform panel, picking
 *  - FTASemanticAssist      the Ask-AI context + local answers scoped to the loaded model
 *  - FTAIfcLink             placing the IFC building in the twin and linking it to the inventory
 */

// ---------------------------------------------------------------------------------------------------------------------
// Auto-tagging (G2-17)
// ---------------------------------------------------------------------------------------------------------------------

/** An optional AI helper for classes the rules do not know. Off by default; v1 ships without a provider. */
class TWINARCHITECT_API ITAAiTagger
{
public:
	virtual ~ITAAiTagger() = default;
	/** Suggests tags for an IFC class the rules do not map. Return empty for "no idea". */
	virtual TArray<FString> SuggestTags(const FString& IfcClass, const FString& CategoryName) = 0;
};

struct TWINARCHITECT_API FTAAutoTagReport
{
	int32 CategoriesTagged = 0;
	int32 CategoriesUntagged = 0;
	int32 ElementsClassified = 0;
	int32 ElementsUnclassified = 0;
	int32 AiAssisted = 0;
	/** IFC classes the rules do not map (and the AI, if any, did not help with). */
	TArray<FString> UnmappedClasses;
	/** "Classifying 5 / 10 categories" style stage texts the UI showed, in order. */
	TArray<FString> Stages;
};

struct TWINARCHITECT_API FTAAutoTagger
{
	static constexpr int32 MaxTagsPerAsset = 12;

	/**
	 * Classifies the building and its category assets in the store: ontology class from the dominant IFC class of the category, default
	 * tags from the mapping of every class in it, confidence = share of elements whose class is mapped. Marks them tagged by Rule (or
	 * Ai for the assist). Manually tagged assets are left alone unless bOverwriteManual. Progress(stage text, fraction) is called as it goes.
	 */
	static FTAAutoTagReport Run(FTASemanticStore& Store, const FTAOntology& Ontology, bool bOverwriteManual = false, ITAAiTagger* Ai = nullptr,
		const TFunction<void(const FString&, float)>& Progress = nullptr);
	/** Counters for the UI: how many assets are tagged. */
	static void CountTagged(const FTASemanticStore& Store, int32& OutTagged, int32& OutTotal);
	/** The "IFC classes" metadata of a category asset ("IfcWall:812, IfcCurtainWall:3") parsed back. */
	static TArray<TPair<FString, int32>> ParseClassSummary(const FString& Text);
};

// ---------------------------------------------------------------------------------------------------------------------
// Metadata editor (G2-16)
// ---------------------------------------------------------------------------------------------------------------------

class TWINARCHITECT_API FTAMetadataEditor
{
public:
	static constexpr int32 MaxTags = 20;
	static constexpr int32 MaxKeyLength = 60;
	static constexpr int32 MaxValueLength = 500;
	static constexpr int32 MaxUserEntries = 60;

	void Open(const FTASemanticAsset& Asset) { Work = Asset; bDirty = false; }
	const FTASemanticAsset& Get() const { return Work; }
	bool IsDirty() const { return bDirty; }

	/** The class dropdown: false for a class the ontology does not know. */
	bool SetOntologyClass(const FString& ClassId, const FTAOntology& Ontology);
	/** Tag chips: normalised, de-duplicated, at most MaxTags; false for an empty / duplicate / over-limit tag. */
	bool AddTag(const FString& Raw);
	bool RemoveTag(const FString& Tag);
	/** The key / value grid. Source metadata (Metadata) is read-only: only UserMetadata changes. Empty key or a key of the source is refused. */
	bool SetUserMetadata(const FString& Key, const FString& Value);
	bool RemoveUserMetadata(const FString& Key);
	/** "Save metadata to twin": the asset marked tagged by a person (TagMethod Manual, confidence 1). */
	FTASemanticAsset BuildSaved() const;
	/** What the grid shows: the source rows first (read-only), then the editable ones. */
	struct FRow { FString Key; FString Value; bool bReadOnly = false; };
	TArray<FRow> GetRows() const;

private:
	FTASemanticAsset Work;
	bool bDirty = false;
};

// ---------------------------------------------------------------------------------------------------------------------
// Relationships graph (G2-18)
// ---------------------------------------------------------------------------------------------------------------------

struct TWINARCHITECT_API FTAGraphNode
{
	FGuid Id;
	FString Label;
	ETASemanticKind Kind = ETASemanticKind::Element;
	FVector2D Pos = FVector2D::ZeroVector;
	/** Edges attached to this node. */
	int32 Degree = 0;
};

struct TWINARCHITECT_API FTAGraphEdge
{
	FGuid Id;
	int32 From = INDEX_NONE;
	int32 To = INDEX_NONE;
	FName Type;
	bool bUserCreated = false;
};

class TWINARCHITECT_API FTARelationshipGraph
{
public:
	/** The six relationship types of the model. */
	static const TArray<FName>& GetTypes();
	static constexpr int32 MaxNodes = 500;

	/** Builds nodes from the assets (only those that take part in a relationship, plus every building / district / agency) and edges. */
	void Build(const FTASemanticStore& Store);
	/** Deterministic force-directed layout: repulsion between nodes, springs on edges, gravity to the centre. Positions end up in [-Extent, Extent]. */
	void Layout(int32 Iterations = 200, double Extent = 400.0, int32 Seed = 7);
	const TArray<FTAGraphNode>& GetNodes() const { return Nodes; }
	const TArray<FTAGraphEdge>& GetEdges() const { return Edges; }
	int32 FindNode(const FGuid& AssetId) const;
	/** Focus-on-click: the node and its direct neighbours; everything else is dimmed. */
	TSet<int32> GetFocusSet(int32 NodeIndex) const;
	/** The inspector text of an edge: "Hospital  contains  Walls". */
	FString DescribeEdge(int32 EdgeIndex) const;

	// Inspector operations (they change the STORE; call Build + Layout again).
	static bool CanCreate(const FTASemanticStore& Store, const FGuid& From, FName Type, const FGuid& To, FString& OutWhy);
	static bool Create(FTASemanticStore& Store, const FGuid& From, FName Type, const FGuid& To, FString& OutWhy);
	/** Changes the type of a USER-created relationship; imported ones (contains from the IFC) are not editable. */
	static bool SetType(FTASemanticStore& Store, const FGuid& RelationshipId, FName Type, FString& OutWhy);
	static bool Delete(FTASemanticStore& Store, const FGuid& RelationshipId, FString& OutWhy);

private:
	TArray<FTAGraphNode> Nodes;
	TArray<FTAGraphEdge> Edges;
	TMap<FGuid, int32> NodeOf;
};

// ---------------------------------------------------------------------------------------------------------------------
// Viewer model (G2-15)
// ---------------------------------------------------------------------------------------------------------------------

enum class ETACategoryView : uint8 { Normal, Ghost, Hidden };

class TWINARCHITECT_API FTAIfcViewerState
{
public:
	static constexpr double MinPitchDeg = -89.0;
	static constexpr double MaxPitchDeg = 89.0;
	static constexpr double MinScale = 0.01;
	static constexpr double MaxScale = 100.0;
	static constexpr float GhostOpacity = 0.12f;

	void SetModel(const TSharedPtr<const FTAIfcModel>& InModel);
	const FTAIfcModel* GetModel() const { return Model.Get(); }

	// legend
	struct FLegendRow { int32 Category = 0; FString Name; FLinearColor Colour; int32 Elements = 0; ETACategoryView View = ETACategoryView::Normal; };
	TArray<FLegendRow> GetLegend() const;
	/** Isolate one category: it is shown normally, every other one is a ghost. Isolating the same one again shows all. */
	void Isolate(int32 Category);
	void ShowAll();
	void SetCategoryView(int32 Category, ETACategoryView View);
	ETACategoryView GetCategoryView(int32 Category) const;
	int32 GetIsolated() const { return IsolatedCategory; }

	// camera: orbit around the model centre, Z up
	void Orbit(double DeltaYawDeg, double DeltaPitchDeg);
	void Zoom(double Factor);
	/** "Fit": a distance at which the whole model is in view with this vertical field of view and aspect ratio. */
	void Fit(double VerticalFovDeg = 50.0, double Aspect = 900.0 / 560.0);
	FVector GetCameraPosition() const;
	/** The point the camera looks at and orbits: the visual centre of the model (outlier elements ignored) plus the pan offset. */
	FVector GetTarget() const;
	/** Moves the look-at point sideways / up in the view plane, as a share of the current distance (drag with the right / middle button). */
	void Pan(double RightFraction, double UpFraction);
	/** The robust centre and radius used by Fit and the orbit (model space, metres). */
	FVector GetFocusCenter() const { return FocusCenter; }
	double GetFocusRadius() const { return FocusRadius; }
	double GetDistance() const { return Distance; }
	double GetYawDeg() const { return YawDeg; }
	double GetPitchDeg() const { return PitchDeg; }

	// transform panel (metres / degrees / scale)
	struct FTransformPanel { FVector Size = FVector::ZeroVector; FVector Location = FVector::ZeroVector; FVector Rotation = FVector::ZeroVector; FVector Scale = FVector::OneVector; };
	FTransformPanel GetTransformPanel() const;
	/** Sets a uniform scale from a wanted overall size in metres (the size fields). Clamped to [MinScale, MaxScale]. */
	void SetSizeX(double Metres);
	void SetLocation(const FVector& Metres);
	void SetRotation(const FVector& Degrees);
	void SetScale(const FVector& Scale);
	/** The FTAIfcModelRef fields for saving. */
	void WriteToRef(FTAIfcModelRef& Ref) const;
	void ReadFromRef(const FTAIfcModelRef& Ref);

	// picking: the nearest ELEMENT whose bounds the ray (model space, metres) hits; INDEX_NONE for none. Ghost / hidden categories are skipped.
	int32 PickElement(const FVector& RayOrigin, const FVector& RayDir) const;
	void SelectElement(int32 ElementIndex) { Selected = ElementIndex; }
	int32 GetSelected() const { return Selected; }

private:
	TSharedPtr<const FTAIfcModel> Model;
	TArray<ETACategoryView> Views;
	int32 IsolatedCategory = INDEX_NONE;
	int32 Selected = INDEX_NONE;
	double YawDeg = 35.0;
	double PitchDeg = 25.0;
	double Distance = 50.0;
	FVector FocusCenter = FVector::ZeroVector;
	double FocusRadius = 25.0;
	FVector PanOffset = FVector::ZeroVector;
	FVector Location = FVector::ZeroVector;
	FVector Rotation = FVector::ZeroVector;
	FVector Scale = FVector::OneVector;
};

// ---------------------------------------------------------------------------------------------------------------------
// Ask AI (G2-19): scoped context and local answers
// ---------------------------------------------------------------------------------------------------------------------

struct TWINARCHITECT_API FTAAskAnswer
{
	bool bAnswered = false;
	FString Text;
};

struct TWINARCHITECT_API FTASemanticAssist
{
	static constexpr int32 MaxContextChars = 6000;
	/**
	 * The context an AI provider gets: the loaded model's summary, the ontology classes in use, the tags and the relationships, and
	 * NOTHING else (no secrets, no file paths, no other projects). Truncated to MaxContextChars.
	 */
	static FString BuildContext(const FTASemanticStore& Store);
	/** The full prompt = a fixed scope instruction + context + the question (question capped at 500 characters). */
	static FString BuildPrompt(const FTASemanticStore& Store, const FString& Question);
	/** Answers simple factual questions from the store without any AI ("how many categories", "what tags does X have", "which storeys"). */
	static FTAAskAnswer AnswerLocally(const FTASemanticStore& Store, const FString& Question);
	/** A starter list of questions for the empty chat. */
	static TArray<FString> GetSuggestedQuestions(const FTASemanticStore& Store);
};

// ---------------------------------------------------------------------------------------------------------------------
// Link to the twin (G2-20)
// ---------------------------------------------------------------------------------------------------------------------

struct TWINARCHITECT_API FTAIfcLinkResult
{
	bool bOk = false;
	FString Message;
	/** Where the building was placed (the IfcSite position, or the given fallback). */
	double Lat = 0.0;
	double Lon = 0.0;
	/** True when the position came from the model's own geolocation. */
	bool bFromModel = false;
	FString InventoryBuildingId;
	FString InventoryBuildingName;
	double InventoryDistanceM = 0.0;
};

struct TWINARCHITECT_API FTAIfcLink
{
	static constexpr double MaxLinkDistanceM = 80.0;
	/**
	 * Places the IFC model of a store and links its building asset to the nearest inventory building within MaxLinkDistanceM:
	 * the position is the IfcSite latitude / longitude (when the model has one) else FallbackLat / FallbackLon (a clicked site).
	 * Adds a `located_in` relationship to the district asset (created if missing) and records the placement in the model ref.
	 */
	static FTAIfcLinkResult PlaceAndLink(FTASemanticStore& Store, const FGuid& ModelRefId, const FTAIfcModel* Model, const FTATwinDataset* Inventory,
		double FallbackLat, double FallbackLon, const FString& DistrictName);
	/** Metres between two points (flat approximation, fine at city scale). */
	static double DistanceM(double LatA, double LonA, double LatB, double LonB);
};
