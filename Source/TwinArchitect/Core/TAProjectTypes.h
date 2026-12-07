#pragma once

#include "CoreMinimal.h"
#include "Rules/TARuleTypes.h"
#include "Semantic/TASemanticTypes.h"
#include "TAProjectTypes.generated.h"

UENUM(BlueprintType)
enum class ETABuildingForm : uint8
{
	Auto,
	Box,
	Taper,
	Twist,
	Setback,
	Round,
	Oval,
	Crystal,
	Bulge,
	Lean,
	Twin,
	Podium
};

UENUM(BlueprintType)
enum class ETAFacadePreset : uint8
{
	BlueGlass,
	SilverGlass,
	GreenGlass,
	BronzeGlass,
	SmokeGlass,
	WhiteConcrete,
	GreyStone,
	ChampagneMetal,
	Terracotta,
	CharcoalPanel
};

UENUM(BlueprintType)
enum class ETAComponentType : uint8
{
	Building,
	Road,
	Waterway,
	Pedestrian,
	GardenPark,
	Plaza,
	Trees,
	Vehicles,
	PoiSigns,
	StreetLight,
	/** BT-52: a model from the user's 3D model library (FTAPlacedComponent::ModelId). Not one of the 10 draw-tool types. */
	Model
};

UENUM(BlueprintType)
enum class ETAWeather : uint8
{
	Sunny,
	Cloudy,
	Rainy,
	Snowy,
	Foggy
};

UENUM(BlueprintType)
enum class ETAAiSource : uint8
{
	ClaudeApi,
	MailSocket,
	StaticFallback
};

UENUM(BlueprintType)
enum class ETARoomType : uint8
{
	Suite,
	Office,
	Meeting,
	Service,
	Living,
	Dining,
	Lobby,
	Retail,
	Void,
	Lift,
	Stair
};

UENUM(BlueprintType)
enum class ETAChangeKind : uint8
{
	ProjectLoaded,
	ProjectRenamed,
	Location,
	AiStructure,
	Components,
	Environment,
	Layers,
	Facade,
	Camera,
	/** View-only building state (explode). Saved, but never respawns the building (BT-38). Not part of the load order. */
	BuildingView,
	/** G2-00: appended (existing values keep their numbers). */
	UseCases,
	WorkOrders,
	Semantic,
	/** BT-140: recorded camera fly-through paths. Saved with the project; never re-applied on load. */
	CameraPaths
};

USTRUCT(BlueprintType)
struct FTAGeoPoint
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Geo")
	double Lat = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Geo")
	double Lon = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Geo")
	double Alt = 0.0;
};

USTRUCT(BlueprintType)
struct FTABuildingSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	ETABuildingForm Form = ETABuildingForm::Twin;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	int32 Floors = 18;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	float FloorHeight = 4.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	float FootprintWidth = 32.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	float FootprintDepth = 28.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	int32 PodiumFloors = 3;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	float PodiumScale = 1.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	int32 TowerCount = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	float TowerSpacing = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	float TaperRatio = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	float TwistDegrees = 90.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	int32 SetbackEvery = 6;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	float SetbackStep = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	float BulgeAmount = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	float LeanDegrees = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	int32 CrystalFacets = 7;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	TArray<int32> SkyGardenFloors;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	bool bHelipad = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	float RotationDeg = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	ETAFacadePreset Facade = ETAFacadePreset::SilverGlass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	FString Summary;
};

USTRUCT(BlueprintType)
struct FTABuildingInstance
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	FGuid Id;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	FTAGeoPoint Site;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	FTABuildingSpec Spec;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	ETAAiSource Source = ETAAiSource::StaticFallback;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	FString Prompt;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	float Opacity = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	bool bExploded = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Building")
	int32 SelectedFloor = -1;
};

USTRUCT(BlueprintType)
struct FTARoom
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|FloorPlan")
	ETARoomType Type = ETARoomType::Office;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|FloorPlan")
	TArray<FVector2D> Polygon;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|FloorPlan")
	FString Label;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|FloorPlan")
	float AreaM2 = 0.f;
};

USTRUCT(BlueprintType)
struct FTAFloorPlan
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|FloorPlan")
	int32 Floor = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|FloorPlan")
	TArray<FTARoom> Rooms;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|FloorPlan")
	float GrossAreaM2 = 0.f;
};

USTRUCT(BlueprintType)
struct FTAPlacedComponent
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Components")
	FGuid Id;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Components")
	ETAComponentType Type = ETAComponentType::Building;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Components")
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Components")
	TArray<FTAGeoPoint> Points;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Components")
	float Height = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Components")
	float Opacity = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Components")
	FLinearColor Colour = FLinearColor(0.788f, 0.635f, 0.153f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Components")
	float YawDeg = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Components")
	bool bVisible = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Components")
	float Width = 0.f;

	/** BT-52 (Type == Model): the library id of the model (Saved/Models/<id>); empty for every other type. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Components")
	FString ModelId;

	/** BT-52 (Type == Model): uniform scale on the model's real size (1 = as exported, glTF is in metres). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Components")
	float Scale = 1.f;
};

USTRUCT(BlueprintType)
struct FTAEnvironmentState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Environment")
	float TimeOfDayHours = 15.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Environment")
	FDateTime Date;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Environment")
	ETAWeather Weather = ETAWeather::Sunny;
};

USTRUCT(BlueprintType)
struct FTALayerState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Layers")
	bool bSatellite = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Layers")
	bool bBuildings3D = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Layers")
	bool bRoadNetwork = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Layers")
	FLinearColor RoadColour = FLinearColor(0.96f, 0.62f, 0.04f, 1.f); // BT-48: = amber swatch / Reset

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Layers")
	bool bTrafficSignals = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Layers")
	bool bStreetLights = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Layers")
	bool bPowerGrid = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Layers")
	bool bMyComponents = true;

	/** BT-47: the "Uploaded roads" layer toggle (its own row under Road network). On by default so an upload shows at once. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Layers")
	bool bUploadedRoads = true;
};

/** BT-140: one keyframe of a recorded camera path: where the camera looks, from where, how long to fly there and how long to stay. */
USTRUCT(BlueprintType)
struct FTACameraPathKey
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|CameraPath")
	double Lat = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|CameraPath")
	double Lon = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|CameraPath")
	double AltM = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|CameraPath")
	float DistanceM = 1500.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|CameraPath")
	float HeadingDeg = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|CameraPath")
	float PitchDeg = -35.f;
	/** Seconds to fly here from the previous keyframe. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|CameraPath")
	float TravelSec = 4.f;
	/** Seconds to stay here. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|CameraPath")
	float HoldSec = 1.f;
};

/** BT-140: a named camera path (a list of keyframes), saved with the project and played by the camera director. */
USTRUCT(BlueprintType)
struct FTACameraPath
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|CameraPath")
	FGuid Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|CameraPath")
	FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|CameraPath")
	TArray<FTACameraPathKey> Keys;
};

USTRUCT(BlueprintType)
struct FTAProjectData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	int32 SchemaVersion = 3;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	FGuid ProjectId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	FString Name = TEXT("New project");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	FDateTime CreatedUtc;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	FDateTime ModifiedUtc;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	FTAGeoPoint Location = { 25.3060, 51.5216, 0.0 };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	FTAGeoPoint CameraTarget = { 25.3060, 51.5216, 0.0 };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	float CameraHeading = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	float CameraPitch = -35.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	float CameraDistance = 2500.f;

	// Serialised explicitly as object or null in JSON.
	TOptional<FTABuildingInstance> AiStructure;
	TOptional<FTAGeoPoint> BuildSite;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	TArray<FTAPlacedComponent> Components;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	TArray<FString> ImportedModelPaths;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	FTAEnvironmentState Environment;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	FTALayerState Layers;

	/**
	 * BT-47: the uploaded roads file, relative to Saved/Projects ("<project id>/roads.geojson"); empty = none.
	 * Always a relative path (never absolute) so a project folder can be moved.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	FString UploadedRoadsPath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	ETAFacadePreset Facade = ETAFacadePreset::SilverGlass;

	/** G2-00 (schema v3): the Use Case Designer's use cases, the work orders they raised, and the Semantic Mapper's store. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	TArray<FTAUseCaseDef> UseCases;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	TArray<FTAWorkOrder> WorkOrders;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	FTASemanticStore Semantic;

	/** BT-140: recorded camera fly-through paths (an older project without them loads with none). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TwinArchitect|Project")
	TArray<FTACameraPath> CameraPaths;
};
