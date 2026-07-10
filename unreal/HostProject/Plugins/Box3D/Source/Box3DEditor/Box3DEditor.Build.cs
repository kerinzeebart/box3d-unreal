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
