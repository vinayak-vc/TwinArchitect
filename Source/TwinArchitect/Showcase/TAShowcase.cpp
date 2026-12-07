#include "Showcase/TAShowcase.h"
#include "Core/TAProjectTypes.h"
#include "Geo/TAGeoSubsystem.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

namespace TAShowcasePrivate
{
	enum class EArg : uint8
	{
		None,       // takes nothing
		Word,       // Arg must be one of Words
		Text,       // Arg is free text (not empty)
		Value,      // Value is a number in [Min, Max]
		WordOrValue // a word from Words, or else a number
	};

	struct FSpec
	{
		const TCHAR* Name;
		EArg Kind;
		const TCHAR* Words; // '|' separated, "*" = any non-empty word
		float Min;
		float Max;
		const TCHAR* Help;
	};

	static const FSpec Specs[] = {
		{ TEXT("weather"),       EArg::Word,        TEXT("sunny|cloudy|rainy|snowy|foggy"), 0, 0, TEXT("Sets the weather (blends over a few seconds).") },
		{ TEXT("time"),          EArg::WordOrValue, TEXT("morning|afternoon|evening|night"), 0, 24, TEXT("Moves the sun: a preset word, or an hour 0..24 in value.") },
		{ TEXT("site"),          EArg::Text,        TEXT(""), 0, 0, TEXT("Sets the build site: arg \"lat,lon\".") },
		{ TEXT("tower"),         EArg::Word,        TEXT("box|twist|taper|setback|round|oval|crystal|bulge|lean|twin|podium"), 8, 120, TEXT("Builds an AI-style tower at the site: arg = the form, value = floors.") },
		{ TEXT("facade"),        EArg::Word,        TEXT("blueglass|silverglass|greenglass|bronzeglass|smokeglass|whiteconcrete|greystone|champagnemetal|terracotta|charcoalpanel"), 0, 0, TEXT("Sets the facade of the tower.") },
		{ TEXT("explode"),       EArg::Word,        TEXT("on|off"), 0, 0, TEXT("Pulls the floors of the tower apart, or puts them back.") },
		{ TEXT("clear_tower"),   EArg::None,        TEXT(""), 0, 0, TEXT("Removes the tower.") },
		{ TEXT("sim_start"),     EArg::None,        TEXT(""), 0, 0, TEXT("Starts the flood run (the Simulate step).") },
		{ TEXT("sim_play"),      EArg::None,        TEXT(""), 0, 0, TEXT("Plays the run.") },
		{ TEXT("sim_pause"),     EArg::None,        TEXT(""), 0, 0, TEXT("Pauses the run.") },
		{ TEXT("sim_stop"),      EArg::None,        TEXT(""), 0, 0, TEXT("Stops the run and clears the water.") },
		{ TEXT("sim_seek"),      EArg::Value,       TEXT(""), 0, 1, TEXT("Jumps the run to a point: value 0..1 of its length.") },
		{ TEXT("sim_speed"),     EArg::Value,       TEXT(""), 1, 120, TEXT("Run speed in simulated minutes per second.") },
		{ TEXT("sim_rain"),      EArg::Value,       TEXT(""), 20, 400, TEXT("Rainfall total in mm.") },
		{ TEXT("insights"),      EArg::Word,        TEXT("open|close|buildings|roads|facilities|sensors"), 0, 0, TEXT("The Flood insights drawer, or one of its tabs.") },
		{ TEXT("decide"),        EArg::Word,        TEXT("open|close"), 0, 0, TEXT("The Decide board.") },
		{ TEXT("dashboard"),     EArg::Text,        TEXT(""), 0, 0, TEXT("Opens an agency dashboard (arg = agency id, for example civil_defense) or \"close\".") },
		{ TEXT("depth_labels"),  EArg::Word,        TEXT("on|off"), 0, 0, TEXT("Depth labels on the flooded buildings.") },
		{ TEXT("intel"),         EArg::Word,        TEXT("open|close|height|landuse|approval|zone|bim|floors"), 0, 0, TEXT("The building intelligence view; the word picks the colouring.") },
		{ TEXT("glow"),          EArg::Word,        TEXT("water|drain|both|off"), 0, 0, TEXT("Glowing infrastructure lines (illustrative network drawn along the real roads).") },
		{ TEXT("hud"),           EArg::Word,        TEXT("on|off"), 0, 0, TEXT("The cinematic HUD: place, weather card, layers card, risk legend.") },
		{ TEXT("names"),         EArg::Word,        TEXT("on|off"), 0, 0, TEXT("Building name labels on the map (off while a showcase plays unless a shot turns them on: they update 5 times a second, which looks jerky on a moving camera).") },
		{ TEXT("toast"),         EArg::Text,        TEXT(""), 0, 0, TEXT("Shows a short message.") },
		{ TEXT("designer"),      EArg::Text,        TEXT(""), 0, 0, TEXT("Opens the Use Case Designer with a blueprint (arg = id, for example flood_early_warning) or \"close\".") },
		{ TEXT("designer_deploy"), EArg::None,      TEXT(""), 0, 0, TEXT("Deploys the open use case.") },
		{ TEXT("designer_test"), EArg::None,        TEXT(""), 0, 0, TEXT("Runs the use case once as a test.") },
		{ TEXT("mapper"),        EArg::Word,        TEXT("open|close"), 0, 0, TEXT("The Semantic Mapper.") },
		{ TEXT("mapper_load"),   EArg::Text,        TEXT(""), 0, 0, TEXT("Imports a sample IFC (arg = file name in Content/Data/Semantic/samples).") },
		{ TEXT("mapper_tab"),    EArg::Value,       TEXT(""), 0, 2, TEXT("Mapper tab: 0 auto-tagging, 1 3D model, 2 relationships.") },
		{ TEXT("mapper_autotag"), EArg::None,       TEXT(""), 0, 0, TEXT("Runs the auto-tagging.") },
		{ TEXT("mapper_isolate"), EArg::Value,      TEXT(""), -1, 9, TEXT("3D tab: isolate one category (0 walls, 1 slabs, 2 roofs, 3 structural, 4 doors and windows, 5 stairs, 6 coverings, 7 MEP, 8 furniture, 9 site); -1 shows all.") },
		{ TEXT("mapper_orbit"),  EArg::Value,       TEXT(""), -720, 720, TEXT("3D tab: turns the model slowly by this many degrees over the shot (arg = seconds, default 6).") },
		{ TEXT("mapper_node"),   EArg::Value,       TEXT(""), -1, 60, TEXT("Relationships tab: clicks the node with this number (0 is the building); -1 clears.") },
		{ TEXT("callouts"),      EArg::Word,        TEXT("storm|off"), 0, 0, TEXT("A row of info cards at the bottom (water level, time, people, assets); every figure is labelled illustrative.") },
		{ TEXT("affected"),      EArg::Word,        TEXT("on|off"), 0, 0, TEXT("A list of the longest named roads of the area as the affected-area list.") },
		{ TEXT("reset"),         EArg::None,        TEXT(""), 0, 0, TEXT("Puts everything back: sunny, no glow, no HUD, no panels, run stopped.") },
	};

	static const FSpec* Find(const FString& Name)
	{
		for (const FSpec& S : Specs) { if (Name.Equals(S.Name, ESearchCase::IgnoreCase)) { return &S; } }
		return nullptr;
	}

	static bool InWords(const FSpec& S, const FString& Arg)
	{
		TArray<FString> Words;
		FString(S.Words).ParseIntoArray(Words, TEXT("|"));
		for (const FString& W : Words) { if (Arg.Equals(W, ESearchCase::IgnoreCase)) { return true; } }
		return false;
	}
}

const TArray<FString>& FTAShowcase::GetActionNames()
{
	static TArray<FString> Names;
	if (Names.Num() == 0)
	{
		for (const TAShowcasePrivate::FSpec& S : TAShowcasePrivate::Specs) { Names.Add(S.Name); }
	}
	return Names;
}

bool FTAShowcase::IsKnownAction(const FString& Name)
{
	return TAShowcasePrivate::Find(Name) != nullptr;
}

FString FTAShowcase::DescribeAction(const FString& Name)
{
	const TAShowcasePrivate::FSpec* S = TAShowcasePrivate::Find(Name);
	return S ? FString(S->Help) : FString();
}

FString FTAShowcase::ValidateAction(const FTACineAction& A)
{
	using namespace TAShowcasePrivate;
	const FSpec* S = Find(A.Do);
	if (!S) { return FString::Printf(TEXT("unknown action \"%s\""), *A.Do); }
	const FString Arg = A.Arg.TrimStartAndEnd();
	switch (S->Kind)
	{
	case EArg::None:
		return FString();
	case EArg::Word:
		if (!InWords(*S, Arg)) { return FString::Printf(TEXT("\"%s\" needs arg: %s"), S->Name, S->Words); }
		if (FCString::Stricmp(S->Name, TEXT("tower")) == 0 && (A.Value < S->Min || A.Value > S->Max))
		{
			return FString::Printf(TEXT("\"tower\" needs value (floors) between %.0f and %.0f"), S->Min, S->Max);
		}
		return FString();
	case EArg::Text:
		return Arg.IsEmpty() ? FString::Printf(TEXT("\"%s\" needs an arg"), S->Name) : FString();
	case EArg::Value:
		return (A.Value < S->Min || A.Value > S->Max) ? FString::Printf(TEXT("\"%s\" needs value between %.2f and %.2f"), S->Name, S->Min, S->Max) : FString();
	case EArg::WordOrValue:
		if (!Arg.IsEmpty()) { return InWords(*S, Arg) ? FString() : FString::Printf(TEXT("\"%s\" needs arg: %s (or a value)"), S->Name, S->Words); }
		return (A.Value < S->Min || A.Value > S->Max) ? FString::Printf(TEXT("\"%s\" needs value between %.0f and %.0f"), S->Name, S->Min, S->Max) : FString();
	}
	return FString();
}

TArray<FString> FTAShowcase::Validate(const FTACineScript& Script)
{
	TArray<FString> Problems;
	for (int32 I = 0; I < Script.Shots.Num(); ++I)
	{
		for (const FTACineAction& A : Script.Shots[I].Actions)
		{
			const FString P = ValidateAction(A);
			if (!P.IsEmpty()) { Problems.Add(FString::Printf(TEXT("shot %d: %s"), I, *P)); }
		}
	}
	for (const FTACineAction& A : Script.EndActions)
	{
		const FString P = ValidateAction(A);
		if (!P.IsEmpty()) { Problems.Add(FString::Printf(TEXT("end: %s"), *P)); }
	}
	return Problems;
}

bool FTAShowcase::ParseLatLon(const FString& Text, double& OutLat, double& OutLon)
{
	FString A, B;
	if (!Text.Split(TEXT(","), &A, &B)) { return false; }
	A.TrimStartAndEndInline();
	B.TrimStartAndEndInline();
	if (A.IsEmpty() || B.IsEmpty() || !A.IsNumeric() || !B.IsNumeric()) { return false; }
	const double Lat = FCString::Atod(*A), Lon = FCString::Atod(*B);
	if (!UTAGeoSubsystem::IsValidLatLon(Lat, Lon)) { return false; }
	OutLat = Lat;
	OutLon = Lon;
	return true;
}

bool FTAShowcase::ParseOnOff(const FString& Text, bool& bOut)
{
	const FString T = Text.TrimStartAndEnd();
	if (T.Equals(TEXT("on"), ESearchCase::IgnoreCase) || T.Equals(TEXT("true"), ESearchCase::IgnoreCase) || T == TEXT("1")) { bOut = true; return true; }
	if (T.Equals(TEXT("off"), ESearchCase::IgnoreCase) || T.Equals(TEXT("false"), ESearchCase::IgnoreCase) || T == TEXT("0")) { bOut = false; return true; }
	return false;
}

FString FTAShowcase::GetShippedDir()
{
	return FPaths::ProjectContentDir() / TEXT("Data/Showcase");
}

TArray<FString> FTAShowcase::ListShowcases()
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(GetShippedDir() / TEXT("*.json")), true, false);
	TArray<FString> Names;
	for (const FString& F : Files) { Names.Add(FPaths::GetBaseFilename(F)); }
	Names.Sort();
	return Names;
}

TArray<FTAShowcase::FEntry> FTAShowcase::GetCatalog()
{
	return {
		{ TEXT("showcase1_twin_builder"), TEXT("1 - Twin Builder"), TEXT("West Bay: fly in, AI tower, facades, exploded floors, weather and night.") },
		{ TEXT("showcase2_designer_mapper"), TEXT("2 - Designer and Mapper"), TEXT("A flood use case built without code, then an IFC tagged and mapped.") },
		{ TEXT("showcase3_flood_resilience"), TEXT("3 - Flood resilience"), TEXT("Sensors, trigger, flood run, insights, agencies and building intelligence.") },
		{ TEXT("showcase4_storm_story"), TEXT("4 - Storm story"), TEXT("A cinematic storm over Doha: pipelines, risk zones, affected area.") },
	};
}
