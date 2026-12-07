#pragma once

#include "CoreMinimal.h"

/**
 * Console home (BT-91) and project templates (BT-92): the pure helpers behind the hero card, the status chips, the global search, the
 * notification bell and "New from template". No widgets, no world; tested against temp folders.
 */

/** A bundled project template (BT-92): Content/Data/Templates/<id>.tajson, a normal project file used as a starting point. */
struct TWINARCHITECT_API FTAProjectTemplates
{
	static constexpr int32 SupportedSchemaVersion = 3;
	static const TCHAR* FloodTemplateId() { return TEXT("doha_flood_resilience"); }

	static FString GetTemplateDir();
	static FString GetTemplatePath(const FString& TemplateId);
	static bool TemplateExists(const FString& TemplateId);

	/** Checks a template's JSON: parses, schema version supported, a name, a valid location. OutError says what is wrong. */
	static bool Validate(const FString& Json, FString& OutError);

	/**
	 * Copies a template into ProjectsDir as a new project: a new project id (so it never overwrites anything), fresh created / modified
	 * times. Returns the new file's path; empty (OutError says why) when the template is missing or invalid. TemplateDir overrides the folder (tests).
	 */
	static FString CreateFromTemplate(const FString& ProjectsDir, const FString& TemplateId, FString& OutError, const FString& TemplateDir = FString());
};

/** One thing the global search found. */
struct TWINARCHITECT_API FTASearchHit
{
	FString ProjectPath;
	FString ProjectName;
	/** "Project", "Layer" or "Model". */
	FString Kind;
	/** What matched: the project name, the layer name or the component / model name. */
	FString Match;
};

struct TWINARCHITECT_API FTAConsoleStatus
{
	bool bSystemOk = false;
	FString SystemText;
	int32 ProjectCount = 0;
	/** Projects whose location is inside a twin data area (a place with real buildings, roads and facilities loaded). */
	int32 ActiveTwins = 0;
	/** Layers switched on in the most recently edited project. */
	int32 LiveLayers = 0;
	int32 Alerts = 0;
	/** "UTC+3 15:13": the time at the most recent project's location. */
	FString LocalTimeText;
};

struct TWINARCHITECT_API FTAConsoleHome
{
	/** Standard-time hours east of UTC for a longitude (round(lon / 15)), as the environment service does. */
	static int32 UtcOffsetHours(double Lon);
	/** "UTC+3 15:13" (the offset is signed; minutes are zero padded). */
	static FString FormatLocalTime(double Lon, const FDateTime& UtcNow);

	/** Names of the layers switched on in a project JSON ("Satellite", "3D buildings", ...). */
	static TArray<FString> LayerNamesOn(const FString& ProjectJson);
	/** Component / model names inside a project JSON (components with a name or a model id). */
	static TArray<FString> ModelAndComponentNames(const FString& ProjectJson);

	/** Searches every project in Dir by name, by layer that is on, and by component / model name. Empty query: nothing. Case-insensitive. */
	static TArray<FTASearchHit> Search(const FString& ProjectsDir, const FString& Query, int32 MaxHits = 60);
	/** The paths of projects with any hit (what the project grid filters to). */
	static TSet<FString> MatchingProjectPaths(const TArray<FTASearchHit>& Hits);

	/** Is a point inside a twin data area? Areas come from Content/Data/Twin/*_manifest.json. */
	static bool IsInsideTwinArea(double Lat, double Lon, const FString& TwinDir = FString());

	static FTAConsoleStatus ComputeStatus(const FString& ProjectsDir, bool bMapReady, bool bAiConfigured, int32 UnreadAlerts, const FDateTime& UtcNow, const FString& TwinDir = FString());
};

/** The notification bell's list (BT-91): in-memory, newest first. Dissemination results and finished flood runs add to it. */
struct TWINARCHITECT_API FTANotification
{
	FString Text;
	/** The project to open when it is clicked (may be empty). */
	FString ProjectPath;
	FDateTime TimeUtc;
	bool bRead = false;
};

class TWINARCHITECT_API FTANotifications
{
public:
	static constexpr int32 MaxKept = 100;
	static constexpr int32 MaxShown = 20;

	static void Add(const FString& Text, const FString& ProjectPath = FString());
	/** The latest MaxShown, newest first. */
	static TArray<FTANotification> GetLatest();
	static int32 GetUnreadCount();
	static void MarkAllRead();
	/** Marks one (index into GetLatest()) as read. */
	static void MarkRead(int32 Index);
	static void Clear();
};
