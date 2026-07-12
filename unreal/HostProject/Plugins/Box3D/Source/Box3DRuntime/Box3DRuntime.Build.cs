// Copyright 2026 kerinzeebart. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

public class Box3DRuntime : ModuleRules
{
	public Box3DRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"RenderCore",
			// UBox3DCombatSettings derives from UDeveloperSettingsBackedByCVars
			// (public header), so this is a public dependency.
			"DeveloperSettings"
		});

		// Exactly ONE copy of Box3D's global state (the world table) must exist,
		// or a world created via Box3DRuntime segfaults when touched from another
		// module's copy. Two mechanisms, one invariant:
		//
		//  - Mac/Linux: Box3DLibrary is a STATIC lib linked PRIVATELY into this
		//    single module; b3* symbols are re-exported to sibling modules
		//    (Box3DDemos/Box3DEditor) via default visibility. No other module may
		//    link Box3DLibrary directly.
		//  - Win64: Box3DLibrary is a DLL (Windows dylibs don't re-export). The
		//    single state copy lives in box3d.dll, so Box3DLibrary is a PUBLIC dep
		//    here -- its import lib + BOX3D_DLL define propagate transitively to
		//    Box3DDemos/Box3DEditor, which resolve their own b3* imports against
		//    the same box3d.dll. Only Box3DRuntime names the dependency; downstream
		//    modules still depend on Box3DRuntime only.
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicDependencyModuleNames.Add("Box3DLibrary");
			// IPluginManager (StartupModule DLL load) lives in the Projects module.
			PrivateDependencyModuleNames.Add("Projects");
		}
		else
		{
			PrivateDependencyModuleNames.Add("Box3DLibrary");
		}
		PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "..", "Box3DLibrary", "include"));
		PublicDefinitions.Add("BOX3D_DOUBLE_PRECISION=1");
	}
}
