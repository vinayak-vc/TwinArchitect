// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class TwinArchitect : ModuleRules
{
	public TwinArchitect(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// Every file is compiled on its own. With git, adaptive unity combines the committed files and their file-local helpers
		// (anonymous-namespace names like MetresPerDegree or ChipOn) collide.
		bUseUnity = false;
		// UTAArcGISCameraComponent catches Esri::Unreal::ArcGISException thrown by the ArcGIS plugin.
		bEnableExceptions = true;

		PublicIncludePaths.Add(ModuleDirectory);
	
		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"UMG",
			"Slate",
			"SlateCore",
			"HTTP",
			"DLSSBlueprint", // DLSS super resolution (the DLSS plugin): see Core/TADlss.h
			"RHI", "RenderCore", // GPU frame time for the showcase perf report
			"Chaos", "PhysicsCore", // the map tiles' collision meshes (building shapes from the Esri mesh)
			"Json",
			"JsonUtilities",
			"WebSockets",
			"GeometryScriptingCore",
			"GeometryCore",
			"GeometryFramework",
			"DynamicMesh",
			"Niagara",
			"ArcGISMapsSDK",
			"ImageWrapper",
			"RenderCore"
		});

		PrivateDependencyModuleNames.AddRange(new string[] {
			"Draco" // reads the Draco point clouds of Esri's label scene layer (engine third-party module of the Interchange plugin)
		});

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicSystemLibraries.Add("Crypt32.lib");
			PublicSystemLibraries.Add("Comdlg32.lib"); // BT-47: system Open File dialog in packaged builds (TAFilePicker)
		}

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
			PrivateDependencyModuleNames.Add("DesktopPlatform");
		}

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });
		
		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
