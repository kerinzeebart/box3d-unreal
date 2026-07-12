// Copyright 2026 kerinzeebart. All Rights Reserved.

using UnrealBuildTool;

public class Box3DEditor : ModuleRules
{
	public Box3DEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"Box3DRuntime"
		});

		// Take module names verified against UE 5.8:
		// Engine/Plugins/VirtualProduction/Takes/Source (UTakeRecorderSubsystem
		// lives in TakeRecorder). Tier-2 recorder work will add
		// TakeTrackRecorders/TakeMovieScene.
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"UnrealEd",
			"Box3DDemos",
			// Component visualizer (FBox3DFloodingVisualizer) needs the flooding /
			// buoyancy component types. Box3DWater is a runtime module that does NOT
			// link Box3DLibrary, so this does not violate the single-static-lib rule.
			"Box3DWater",
			"LevelSequence",
			"TakesCore",
			"TakeRecorder",
			// Simulate-mode viewport input (FBox3DSimInputProcessor):
			// IInputProcessor/FSlateApplication live in Slate/SlateCore,
			// EKeys in InputCore.
			"Slate",
			"SlateCore",
			"InputCore"
		});
	}
}
