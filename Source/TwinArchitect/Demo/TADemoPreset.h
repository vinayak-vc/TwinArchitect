#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Core/TAProjectTypes.h"
#include "TADemoPreset.generated.h"

/** One 3D model that ships with the demo preset (Content/Data/Demo/Models/<File>). */
struct TWINARCHITECT_API FTADemoModel
{
	/** The fixed library id the preset's Model components name (lower-case letters and digits). */
	const TCHAR* Id;
	/** The name shown in "My 3D models". */
	const TCHAR* Name;
	/** The .glb in Content/Data/Demo/Models, written by Tools/MakeDemoModels.py. */
	const TCHAR* File;
};

/**
 * The built-in demo preset: a ready-made Doha project for one real district (BT-127: the land of West Bay up to its real
 * shoreline), built from the app's own components and 16 bundled 3D models, so a demonstration never starts on an empty map.
 *
 * Placement follows the REAL map (see FTADemoLand, Content/Data/Demo/district_source.json from OpenStreetMap): villas, apartments
 * and towers stand beside real roads and face them, lamps / trees / palms line the real streets, parks have their real outline;
 * nothing stands in the sea, inside a real building footprint or on a road, and there is no grid.
 *
 * The preset is data: Build() produces the same project every time (fixed ids, fixed random seed), and the committed file
 * Content/Data/Demo/DohaDemo.tajson is exactly its output (an automation test fails if they differ; "ta.demo.export"
 * rewrites the file). The installer copies the file into Saved/Projects (where the Console lists it) and the models into the
 * model library under their fixed ids.
 */
class TWINARCHITECT_API FTADemoPreset
{
public:
	/** Bumped when the layout or the models change in a way that should reach existing installs. */
	static constexpr int32 Version = 2; // 2: the layout moved onto real land (version 1 had buildings and roads in the sea); an install of version 1 is replaced

	/** The map's centre of the project (also where the camera starts). */
	static constexpr double CentreLat = 25.3060;
	static constexpr double CentreLon = 51.5216;
	/** The area the preset spreads over: this many km on a side, centred on the map's origin. */
	static constexpr double AreaKm = 50.0;

	static const TArray<FTADemoModel>& GetModels();
	static FGuid GetProjectId();
	static FString GetProjectName();
	/** "<project id>.tajson" */
	static FString GetProjectFileName();

	/** <Project>/Content/Data/Demo and the files in it. */
	static FString GetBundledDir();
	static FString GetBundledModelPath(const FTADemoModel& Model);
	static FString GetBundledProjectPath();

	/** The whole preset project. Deterministic: two calls give identical data. */
	static FTAProjectData Build();

	/** The project as the JSON text of the committed file. */
	static FString ToJson(const FTAProjectData& Data);

	/**
	 * How many ground-elevation points (UTAElevationService lattice nodes) showing this project asks ArcGIS for: the nodes under
	 * every point, along every line and over every area, shared between neighbours. The service watches at most
	 * UTAElevationService::MaxMonitors; the preset is built to stay well below.
	 */
	static int32 EstimateElevationNodes(const FTAProjectData& Data);

	/** Everything Build() uses is in this box (degrees): half of AreaKm each way from the centre. */
	static void GetAreaBounds(double& OutMinLat, double& OutMaxLat, double& OutMinLon, double& OutMaxLon);
};

/**
 * Installs and opens the demo preset.
 *
 *  - EnsureInstalledOnce(): the first start only (a marker file in Saved/Demo): copies the models and the project in, so the
 *    demo is in the Console's project list. Does nothing in an automated test, and never again after the user deletes it.
 *  - Install(): always: puts back what is missing (models and, unless it exists, the project). Used by "ta.demo".
 *  - Install(..., bResetProject): also rewrites the project file from the bundled preset (discarding edits to the demo).
 */
UCLASS()
class TWINARCHITECT_API UTADemoSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	struct FInstallResult
	{
		bool bOk = false;
		/** One sentence for the log / a toast. */
		FString Message;
		int32 ModelsPresent = 0;
		int32 ModelsInstalled = 0;
		bool bProjectWritten = false;
		FString ProjectPath;
	};

	/** ProjectsDir empty = UTAProjectSubsystem::GetProjectsDir(). Tests pass a temporary folder. */
	FInstallResult Install(const FString& ProjectsDir = FString(), bool bResetProject = false);

	/** First-start install; true if it installed. */
	bool EnsureInstalledOnce(const FString& ProjectsDir = FString());

	/** Install(), then open the demo project. */
	/** Installs (if needed) and opens the demo project. bPristine writes the bundled project over the installed copy first (and drops its autosave): showcases always start from the real preset, never from an old or edited copy. */
	bool OpenDemo(bool bPristine = false);

	/** The marker's folder (Saved/Demo unless overridden for a test). */
	FString GetMarkerPath() const;
	void SetMarkerPathOverrideForTest(const FString& Path) { MarkerPathOverride = Path; }

private:
	FString MarkerPathOverride;
};
