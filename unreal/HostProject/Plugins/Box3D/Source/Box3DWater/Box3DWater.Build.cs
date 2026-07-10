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

		// WaterBody surface-binding mode (EBox3DWaterSurfaceMode::WaterBody) samples
		// the engine Water plugin's rendered Gerstner surface directly. Only the
		// .cpp touches Water types (the header forward-declares UWaterBodyComponent),
		// so this is a private dependency. Unrelated to the Box3DLibrary single-copy
		// rule — Water is a stock engine runtime module, not the Box3D static lib.
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Water"
		});
	}
}
