using System.IO;
using UnrealBuildTool;

// External module wrapping the prebuilt Box3D static library.
// Populate lib/ and include/ by running scripts/build_ue_lib.sh (or .bat) at
// the repo root. The library MUST be built with BOX3D_DOUBLE_PRECISION=ON to
// match the define below -- Box3D renames b3CreateWorld per precision, so a
// mismatch fails at link time by design.
public class Box3DLibrary : ModuleRules
{
	public Box3DLibrary(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;

		PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "include"));
		PublicDefinitions.Add("BOX3D_DOUBLE_PRECISION=1");

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicAdditionalLibraries.Add(Path.Combine(ModuleDirectory, "lib", "Win64", "box3d.lib"));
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
