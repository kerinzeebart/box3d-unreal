using UnrealBuildTool;

public class Box3DDemos : ModuleRules
{
	public Box3DDemos(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"UMG",
			"Box3DRuntime",
			"Box3DLibrary"
		});
	}
}
