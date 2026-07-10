// Copyright 2026 kerinzeebart. All Rights Reserved.

using UnrealBuildTool;

public class Box3DWater : ModuleRules
{
	public Box3DWater(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Deliberately NOT depending on Box3DLibrary: the static lib may only be
		// linked by Box3DRuntime (single copy of Box3D's global world table; see
		// Box3DRuntime.Build.cs and the architecture-contract iron rule). The
		// b3* headers and re-exported symbols arrive transitively via
		// Box3DRuntime's public include path — exactly as Box3DDemos does it.
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"Box3DRuntime"
		});
	}
}
