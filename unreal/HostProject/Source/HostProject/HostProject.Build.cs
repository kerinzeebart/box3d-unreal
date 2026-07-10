// Copyright 2026 kerinzeebart. All Rights Reserved.

using UnrealBuildTool;

public class HostProject : ModuleRules
{
	public HostProject(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// The host project is a bare shell: all gameplay and physics content
		// lives in the Box3D plugin (Operation Pharaon pawns/arena/tests now ship
		// in the Box3DDemos module so they deploy with the plugin). Keep the
		// minimal primary-game-module dependency set here.
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine"
		});
	}
}
