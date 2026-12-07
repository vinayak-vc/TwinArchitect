#pragma once

#include "CoreMinimal.h"
#include "Camera/TACineScript.h"

/**
 * The showcase: a camera script (Camera/TACineScript) whose shots also DO things: turn the rain on, start the flood run, open the Decide
 * board, light up the pipelines ... This file is the pure part: the list of actions, their checks and the small parsers they share. Nothing
 * here touches a world, so it is fully unit-tested; UTAShowcaseService carries the actions out.
 */
struct TWINARCHITECT_API FTAShowcase
{
	/** Every action name a script may use ("weather", "sim_start", "glow" ...). */
	static const TArray<FString>& GetActionNames();
	static bool IsKnownAction(const FString& Name);
	/** What an action needs: a one-line description for the docs and for a bad-script message. */
	static FString DescribeAction(const FString& Name);

	/** Problems in a script: an unknown action name, or a missing / unusable argument. Empty = fine. */
	static TArray<FString> Validate(const FTACineScript& Script);
	/** The same check for one action; empty string = fine. */
	static FString ValidateAction(const FTACineAction& Action);

	/** "25.3060,51.5216" -> lat, lon. False for anything else (or a place outside the world). */
	static bool ParseLatLon(const FString& Text, double& OutLat, double& OutLon);
	/** "on" / "off" / "true" / "false" / "1" / "0" (case-insensitive). */
	static bool ParseOnOff(const FString& Text, bool& bOut);

	/** The shipped scripts folder (Content/Data/Showcase). */
	static FString GetShippedDir();
	/** Script names (file name without .json) in the shipped folder, sorted. */
	static TArray<FString> ListShowcases();

	/** The four built-in showcases the console offers, in order: id (script file name), button title, one line about it. */
	struct FEntry
	{
		FString Id;
		FString Title;
		FString Blurb;
	};
	static TArray<FEntry> GetCatalog();
};
