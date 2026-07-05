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

		// Take Recorder / Sequencer modules (LevelSequence, MovieScene, TakesCore,
		// TakeRecorder, ...) are added in Phase 3 after verifying their names
		// against the installed 5.8 engine (see PLAN.md).
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"UnrealEd"
		});
	}
}
