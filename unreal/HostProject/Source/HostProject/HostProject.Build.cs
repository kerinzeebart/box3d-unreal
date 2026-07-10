// Copyright 2026 kerinzeebart. All Rights Reserved.

using UnrealBuildTool;

public class HostProject : ModuleRules
{
	public HostProject(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Box3DRuntime re-exports the b3* symbols and the plugin's UE-facing API
		// (body/shape/joint components, world subsystem). Box3DWater adds the
		// buoyancy component. Never depend on Box3DLibrary directly (iron rule:
		// exactly one copy of Box3D's global world table lives in Box3DRuntime).
		// EnhancedInput + InputCore drive the chopper (mapping contexts/actions
		// are built in C++ — no editor input assets).
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"Box3DRuntime",
			"Box3DWater",
			"EnhancedInput",
			"InputCore"
		});
	}
}
