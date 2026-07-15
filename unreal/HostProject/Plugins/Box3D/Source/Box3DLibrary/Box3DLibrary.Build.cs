// Copyright 2026 kerinzeebart. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

// External module wrapping the prebuilt Box3D static library.
// Populate lib/ and include/ by running scripts/build_ue_lib.sh (or .bat) at
// the repo root. On macOS/Linux the script also writes BuildProvenance.txt next
// to the copied artifact so a release can verify revision, CMake options, and
// archive/header hashes. The library MUST be built with
// BOX3D_DOUBLE_PRECISION=ON to match the define below -- Box3D renames
// b3CreateWorld per precision, so a mismatch fails at link time by design.
public class Box3DLibrary : ModuleRules
{
	public Box3DLibrary(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;

		PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "include"));
		PublicDefinitions.Add("BOX3D_DOUBLE_PRECISION=1");

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			// Windows links Box3D as a DLL: box3d.lib here is the IMPORT lib, and
			// BOX3D_DLL makes the headers use __declspec(dllimport). Every UE
			// module that references b3* resolves against this import lib and
			// binds at runtime to the single box3d.dll (one copy of Box3D global
			// state -- architecture-contract invariant #1). box3d.dll is
			// delay-loaded and staged next to the plugin binaries; Box3DRuntime's
			// StartupModule loads it explicitly (the Windows loader searches next
			// to the .exe, not next to a plugin module).
			PublicAdditionalLibraries.Add(Path.Combine(ModuleDirectory, "lib", "Win64", "box3d.lib"));
			PublicDefinitions.Add("BOX3D_DLL");
			PublicDelayLoadDLLs.Add("box3d.dll");
			RuntimeDependencies.Add(
				Path.Combine("$(BinaryOutputDir)", "box3d.dll"),
				Path.Combine(ModuleDirectory, "bin", "Win64", "box3d.dll"));
		}
		else if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			PublicAdditionalLibraries.Add(Path.Combine(ModuleDirectory, "lib", "Mac", "libbox3d.a"));
		}
		else if (Target.Platform == UnrealTargetPlatform.Linux)
		{
			PublicAdditionalLibraries.Add(Path.Combine(ModuleDirectory, "lib", "Linux", "libbox3d.a"));
		}
	}
}
