#pragma once

#include "CoreMinimal.h"
#include "Core/TAProjectTypes.h"

/**
 * BT-133 (showcase): the cinematic "scene script" and its timeline. Pure data and maths: no world, no camera, no ArcGIS, so it is
 * fully unit-tested. UTACameraDirector turns the poses it evaluates into camera moves.
 *
 * A script is a list of shots. Each shot is: fly (travel) from wherever the camera is to the shot's pose, then hold there for a
 * while, slowly orbiting. The fly eases in and out, and long hops arc up (the camera rises mid-flight, like a film fly-over).
 */
struct TWINARCHITECT_API FTACineLimits
{
	static constexpr int32 MaxShots = 100;
	static constexpr float MinTravelSec = 0.2f;
	static constexpr float MaxTravelSec = 60.f;
	static constexpr float MaxHoldSec = 120.f;
	static constexpr float MinDistanceM = 20.f;
	static constexpr float MaxDistanceM = 50000.f;
	static constexpr int32 MaxCaptionChars = 140;
	static constexpr int32 MaxActionsPerShot = 12;
	static constexpr int32 MaxJsonChars = 200000;
};

/**
 * Something the showcase does while a shot plays (turn the rain on, start the flood run, open the Decide board ...). The camera script
 * only carries these; UTAShowcaseService carries them out. Do = the action name, Arg = a word (a preset, an agency id), Value = a number.
 */
struct TWINARCHITECT_API FTACineAction
{
	FString Do;
	FString Arg;
	float Value = 0.f;
	/** False: when the shot starts (the camera begins to fly). True: when the camera has arrived (the hold begins). */
	bool bOnArrive = false;
};

struct TWINARCHITECT_API FTACineShot
{
	FString Name;
	double Lat = 0.0;
	double Lon = 0.0;
	/** Metres above the ellipsoid of the point the camera looks at. */
	double AltM = 0.0;
	/** Camera distance from that point. */
	float DistanceM = 1500.f;
	float HeadingDeg = 0.f;
	/** Negative = looking down. */
	float PitchDeg = -35.f;
	/** Seconds to fly here from the previous pose. */
	float TravelSec = 5.f;
	/** Seconds to stay (and orbit). */
	float HoldSec = 3.f;
	/** Heading change over the hold (degrees; negative = the other way). */
	float OrbitDeg = 0.f;
	/** Lower-third text while this shot plays (empty = none). */
	FString Caption;
	/** What the showcase does during this shot. */
	TArray<FTACineAction> Actions;
};

struct TWINARCHITECT_API FTACineScript
{
	FString Name = TEXT("Tour");
	/** Start again from the first shot when the last one ends (kiosk mode). */
	bool bLoop = false;
	TArray<FTACineShot> Shots;
	/** Done when the script ends or is stopped (put the weather and panels back). */
	TArray<FTACineAction> EndActions;
};

/** Where the camera looks and from where. */
struct TWINARCHITECT_API FTACinePose
{
	double Lat = 0.0;
	double Lon = 0.0;
	double AltM = 0.0;
	float DistanceM = 1500.f;
	float HeadingDeg = 0.f;
	float PitchDeg = -35.f;
};

struct TWINARCHITECT_API FTACineEval
{
	FTACinePose Pose;
	/** Index of the shot being played (the last one when finished). */
	int32 ShotIndex = 0;
	/** True during the hold part of a shot. */
	bool bHolding = false;
	FString Caption;
	bool bFinished = false;
	/** 0..1 over the whole script. */
	float Progress = 0.f;
};

struct TWINARCHITECT_API FTACineTourStop
{
	FString Name;
	FTAGeoPoint Point;
	/** Roughly how big the thing is (metres): the camera distance follows it. */
	float RadiusM = 30.f;
};

struct TWINARCHITECT_API FTACineScripts
{
	/** Parses a script file. Out-of-range numbers are clamped (listed in Warnings); a missing / invalid shot is an Error. */
	static bool Parse(const FString& Json, FTACineScript& Out, FString& Error, TArray<FString>* Warnings = nullptr);
	/** The same format, for saving shots the owner marked while flying the camera. */
	static FString ToJson(const FTACineScript& Script);

	/**
	 * An automatic tour: an overview of the project, one shot per stop (at most MaxStops, each sized by its radius), and back to the
	 * overview. Looping when bLoop.
	 */
	static FTACineScript MakeTour(const FTAGeoPoint& Overview, const TArray<FTACineTourStop>& Stops, bool bLoop, int32 MaxStops = 12);
};

class TWINARCHITECT_API FTACineTimeline
{
public:
	/** Builds the timeline; the first shot flies from StartPose. */
	void Build(const FTACineScript& Script, const FTACinePose& StartPose);

	float GetTotalSec() const { return TotalSec; }
	bool IsEmpty() const { return Segments.Num() == 0; }
	/** The pose the camera ends in (the last shot after its orbit). */
	FTACinePose GetEndPose() const { return EndPose; }

	FTACineEval Evaluate(float TimeSec) const;

	/** Easing used for the fly (cubic in-out). */
	static float Ease(float Alpha);
	/** Ground distance between two points, metres (small distances). */
	static double MetresBetween(double LatA, double LonA, double LatB, double LonB);
	/** How high a long hop arcs (extra camera distance at mid-flight), metres. 0 for short hops. */
	static float ArcLiftM(double HopMetres);

private:
	struct FSegment
	{
		float Start = 0.f;
		float Travel = 0.f;
		float Hold = 0.f;
		FTACinePose From;
		FTACinePose To;
		float OrbitDeg = 0.f;
		FString Caption;
		float Lift = 0.f;
	};
	TArray<FSegment> Segments;
	FTACinePose EndPose;
	float TotalSec = 0.f;
};
